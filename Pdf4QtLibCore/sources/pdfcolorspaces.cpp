// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfcolorspaces.h"
#include "pdfobject.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfutils.h"
#include "pdfpattern.h"
#include "pdfcms.h"
#include "pdfexecutionpolicy.h"

#include <QCryptographicHash>
#include <QMutex>
#include <QMutexLocker>

#include "pdfdbgheap.h"

#include <algorithm>
#include <cmath>
#include <execution>
#include <limits>
#include <optional>

namespace pdf
{

// Buffers of a single row of the image samples, reused by the threads converting the rows
// of an image. They live at the namespace scope, because clang refuses a thread local
// variable inside a function of an exported class.
static thread_local std::vector<float> s_rowInputColors;
static thread_local std::vector<unsigned char> s_rowOutputColors;
static thread_local std::vector<unsigned char> s_rowAlphaValues;
static thread_local std::vector<float> s_rowMaskValues;

void PDFICCProfileCache::setDocument(const PDFDocument* document)
{
    // Removed profiles are destroyed after the lock is released
    std::vector<Item> removedItems;
    removedItems.reserve(CACHE_SIZE + 1);

    QMutexLocker lock(&m_mutex);
    m_document = document;
    ++m_documentChangeCount;
    removedItems.swap(m_items);
}

PDFDecodedICCProfile PDFICCProfileCache::getProfile(const PDFDocument* document, const PDFObject& streamObject) const
{
    Q_ASSERT(streamObject.isStream());
    const PDFStream* stream = streamObject.getStream();

    auto findItem = [this, stream]()
    {
        return std::find_if(m_items.begin(), m_items.end(), [stream](const Item& item) { return item.streamObject.getStream() == stream; });
    };

    size_t documentChangeCount = 0;

    {
        QMutexLocker lock(&m_mutex);
        if (m_document != document)
        {
            // Profile of another document
            lock.unlock();
            return decodeProfile(document, streamObject);
        }

        auto it = findItem();
        if (it != m_items.end())
        {
            std::rotate(m_items.begin(), it, std::next(it));
            return m_items.front().profile;
        }

        documentChangeCount = m_documentChangeCount;
    }

    // Decode the profile without the lock, it is an expensive operation. If more threads
    // need the same new profile at the same time, then each of them decodes it.
    Item item;
    item.streamObject = streamObject;
    item.profile = decodeProfile(document, streamObject);
    PDFDecodedICCProfile profile = item.profile;

    // Item removed from the cache is destroyed after the lock is released
    Item removedItem;

    QMutexLocker lock(&m_mutex);
    if (m_documentChangeCount == documentChangeCount && findItem() == m_items.end())
    {
        m_items.insert(m_items.begin(), qMove(item));
        if (m_items.size() > CACHE_SIZE)
        {
            removedItem = qMove(m_items.back());
            m_items.pop_back();
        }
    }

    return profile;
}

PDFDecodedICCProfile PDFICCProfileCache::decodeProfile(const PDFDocument* document, const PDFObject& streamObject)
{
    Q_ASSERT(streamObject.isStream());

    PDFDecodedICCProfile profile;
    profile.data = document->getDecodedStream(streamObject.getStream());
    profile.checksum = QCryptographicHash::hash(profile.data, QCryptographicHash::Md5);
    return profile;
}

namespace colorspaces
{

class PDFDecodeTransform
{
public:
    explicit PDFDecodeTransform(std::vector<PDFReal> decode, unsigned int componentCount, unsigned int bitsPerComponent) :
        m_decode(qMove(decode))
    {
        if (m_decode.empty() || bitsPerComponent > 16)
        {
            return;
        }

        const PDFBitReader::Value max = (PDFBitReader::Value(1) << bitsPerComponent) - 1;
        m_tableSize = static_cast<size_t>(max) + 1;
        m_decodeLookupTable.resize(componentCount * m_tableSize);

        for (unsigned int k = 0; k < componentCount; ++k)
        {
            float* table = m_decodeLookupTable.data() + k * m_tableSize;
            for (size_t value = 0; value < m_tableSize; ++value)
            {
                table[value] = static_cast<float>(interpolate(value, 0.0, max, m_decode[2 * k], m_decode[2 * k + 1]));
            }
        }
    }

    bool hasDecode() const { return !m_decode.empty(); }

    float decode(PDFBitReader::Value value, unsigned int componentIndex, double max) const
    {
        Q_ASSERT(hasDecode());

        if (!m_decodeLookupTable.empty())
        {
            return m_decodeLookupTable[componentIndex * m_tableSize + static_cast<size_t>(value)];
        }

        return static_cast<float>(interpolate(value, 0.0, max, m_decode[2 * componentIndex], m_decode[2 * componentIndex + 1]));
    }

private:
    std::vector<PDFReal> m_decode;
    std::vector<float> m_decodeLookupTable;
    size_t m_tableSize = 0;
};

/// Reads rows of an image and decodes its samples to the values of the color components
/// (ISO 32000-2, 8.9.5.2). Rows can be read from more threads at once.
class PDFImageRowReader
{
public:
    explicit PDFImageRowReader(const PDFImageData& imageData, const PDFAbstractColorSpace* colorSpace) :
        m_imageData(imageData),
        m_componentCount(imageData.getComponents()),
        m_decodeTransform(getDecode(imageData, colorSpace), imageData.getComponents(), imageData.getBitsPerComponent())
    {

    }

    /// Returns the index for the sample of an image with an Indexed color space
    float decodeIndex(PDFBitReader::Value sample) const
    {
        // The indices are never fractions of 1, so they have always a decoding
        Q_ASSERT(m_decodeTransform.hasDecode());

        const PDFBitReader reader(&m_imageData.getData(), m_imageData.getBitsPerComponent());
        return m_decodeTransform.decode(sample, 0, reader.max());
    }

    /// Reads the row of the image
    /// \param row Index of the row
    /// \param[out] colors Values of the color components of the row
    /// \param[out] alphaValues If it is not nullptr, then it is filled by zero for the pixels
    ///             masked by the color key mask of the image, and by 255 for the other ones
    void readRow(unsigned int row, std::vector<float>& colors, unsigned char* alphaValues) const
    {
        PDFBitReader reader(&m_imageData.getData(), m_imageData.getBitsPerComponent());
        reader.seek(row * m_imageData.getStride());

        const unsigned int width = m_imageData.getWidth();
        const double max = reader.max();
        const double coefficient = 1.0 / max;
        const std::vector<PDFInteger>& colorKeyMask = m_imageData.getColorKeyMask();

        colors.resize(size_t(width) * m_componentCount);

        auto it = colors.begin();
        for (unsigned int i = 0; i < width; ++i)
        {
            unsigned int maskedColors = 0;

            for (unsigned int k = 0; k < m_componentCount; ++k)
            {
                const PDFBitReader::Value value = reader.read();
                *it++ = m_decodeTransform.hasDecode() ? m_decodeTransform.decode(value, k, max) : float(value * coefficient);

                if (alphaValues && PDFInteger(value) >= colorKeyMask[2 * k] && PDFInteger(value) <= colorKeyMask[2 * k + 1])
                {
                    ++maskedColors;
                }
            }

            if (alphaValues)
            {
                alphaValues[i] = (maskedColors == m_componentCount) ? 0x00 : 0xFF;
            }
        }
    }

private:
    /// Returns checked decode array of the image, or an empty array, if samples are
    /// just fractions of 1.
    static std::vector<PDFReal> getDecode(const PDFImageData& imageData, const PDFAbstractColorSpace* colorSpace)
    {
        const unsigned int componentCount = imageData.getComponents();
        if (componentCount != colorSpace->getColorComponentCount())
        {
            throw PDFException(PDFTranslationContext::tr("Invalid colors for color space. Color space has %1 colors. Provided color count is %2.").arg(colorSpace->getColorComponentCount()).arg(componentCount));
        }

        const std::vector<PDFReal>& decode = imageData.getDecode();
        if (decode.empty())
        {
            return colorSpace->isDefaultDecode01() ? std::vector<PDFReal>() : colorSpace->getDefaultDecode(imageData.getBitsPerComponent());
        }

        if (decode.size() != componentCount * 2)
        {
            throw PDFException(PDFTranslationContext::tr("Invalid size of the decode array. Expected %1, actual %2.").arg(componentCount * 2).arg(decode.size()));
        }

        return decode;
    }

    const PDFImageData& m_imageData;
    unsigned int m_componentCount;
    PDFDecodeTransform m_decodeTransform;
};

/// Removes the matte color of a soft mask from the colors of an image (ISO 32000-2, 11.6.5.2). It
/// works with the values of the color components in the color space of the image (or in the
/// base color space of an Indexed one), before these values are converted.
class PDFImageMatteRemover
{
public:
    explicit PDFImageMatteRemover(const PDFImageData& imageData,
                                  const PDFImageData& softMask,
                                  const PDFAbstractColorSpace* colorSpace,
                                  PDFRenderErrorReporter* reporter) :
        m_width(imageData.getWidth()),
        m_height(imageData.getHeight()),
        m_maskWidth(softMask.getWidth()),
        m_maskHeight(softMask.getHeight())
    {
        const std::vector<PDFReal>& matte = softMask.getMatte();
        if (imageData.getMaskingType() != PDFImageData::MaskingType::SoftMask || matte.empty() || !softMask.isValid())
        {
            return;
        }

        const size_t componentCount = colorSpace->getColorComponentCount();
        if (matte.size() != componentCount)
        {
            reporter->reportRenderErrorOnce(RenderErrorType::Warning, PDFTranslationContext::tr("Invalid matte color. Expected %1 color components, actual %2.").arg(componentCount).arg(matte.size()));
            return;
        }

        for (size_t i = 0; i < componentCount; ++i)
        {
            const std::pair<PDFColorComponent, PDFColorComponent> range = colorSpace->getColorComponentRange(i);
            m_components.push_back({ PDFColorComponent(matte[i]), range.first, range.second });
        }
        m_maskReader.emplace(softMask, &m_maskColorSpace);
    }

    bool isActive() const { return m_maskReader.has_value(); }

    /// Removes the matte color from the row of the image
    /// \param row Index of the row
    /// \param colors Values of the color components of the row
    void removeMatte(unsigned int row, std::vector<float>& colors) const
    {
        std::vector<float>& maskValues = s_rowMaskValues;
        m_maskReader->readRow(getMaskIndex(row, m_height, m_maskHeight), maskValues, nullptr);

        auto it = colors.begin();
        for (unsigned int i = 0; i < m_width; ++i)
        {
            const PDFColorComponent alpha = qBound(0.0f, maskValues[getMaskIndex(i, m_width, m_maskWidth)], 1.0f);
            for (const Component& component : m_components)
            {
                // c' = m + alpha * (c - m). When alpha is zero, then the pixel is not visible
                // and every color is good.
                const PDFColorComponent color = alpha > 0.0f ? component.matte + (*it - component.matte) / alpha : component.matte;
                *it++ = qBound(component.minimum, color, component.maximum);
            }
        }
    }

private:
    struct Component
    {
        PDFColorComponent matte = 0.0f;
        PDFColorComponent minimum = 0.0f;
        PDFColorComponent maximum = 1.0f;
    };

    /// The mask should have the same size as the image. If it hasn't, then the sample
    /// of the mask in the middle of the pixel of the image is used.
    static unsigned int getMaskIndex(unsigned int index, unsigned int size, unsigned int maskSize)
    {
        return size == maskSize ? index : static_cast<unsigned int>((2 * quint64(index) + 1) * maskSize / (2 * quint64(size)));
    }

    unsigned int m_width;
    unsigned int m_height;
    unsigned int m_maskWidth;
    unsigned int m_maskHeight;
    std::vector<Component> m_components;
    PDFDeviceGrayColorSpace m_maskColorSpace;
    std::optional<PDFImageRowReader> m_maskReader;
};

}   // namespace colorspaces

using namespace colorspaces;

PDFColorComponentMatrix_3x3 getInverseMatrix(const PDFColorComponentMatrix_3x3& matrix)
{
    const PDFColorComponent a_11 = matrix.getValue(0, 0);
    const PDFColorComponent a_12 = matrix.getValue(0, 1);
    const PDFColorComponent a_13 = matrix.getValue(0, 2);
    const PDFColorComponent a_21 = matrix.getValue(1, 0);
    const PDFColorComponent a_22 = matrix.getValue(1, 1);
    const PDFColorComponent a_23 = matrix.getValue(1, 2);
    const PDFColorComponent a_31 = matrix.getValue(2, 0);
    const PDFColorComponent a_32 = matrix.getValue(2, 1);
    const PDFColorComponent a_33 = matrix.getValue(2, 2);

    const PDFColorComponent determinant = -a_13* a_22 * a_31 + a_12 * a_23 * a_31 + a_13 * a_21 * a_32 - a_11 * a_23 * a_32 - a_12 * a_21 * a_33 + a_11 * a_22 * a_33;
    const PDFColorComponent coefficient = !qIsNull(determinant) ? 1.0 / determinant : 0.0;

    PDFColorComponentMatrix_3x3 inversedMatrix { a_22 * a_33 - a_23 * a_32, a_13 * a_32 - a_12 * a_33, a_12 * a_23 - a_13 * a_22,
                                                 a_23 * a_31 - a_21 * a_33, a_11 * a_33 - a_13 * a_31, a_13 * a_21 - a_11 * a_23,
                                                 a_21 * a_32 - a_22 * a_31, a_12 * a_31 - a_11 * a_32, a_11 * a_22 - a_12 * a_21 };
    inversedMatrix.multiplyByFactor(coefficient);
    return inversedMatrix;
}

PDFColor PDFDeviceGrayColorSpace::getDefaultColorOriginal() const
{
    return PDFColor(0.0f);
}

QColor PDFDeviceGrayColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_ASSERT(cms);
    Q_ASSERT(color.size() == getColorComponentCount());

    PDFColorComponent component = clip01(color[0]);

    // If color management system handles the color transformation, then use it,
    // otherwise fall back to the generic case.
    QColor cmsColor = cms->getColorFromDeviceGray(color, intent, reporter);
    if (cmsColor.isValid())
    {
        return cmsColor;
    }

    QColor result(QColor::Rgb);
    result.setRgbF(component, component, component, 1.0);
    return result;
}

size_t PDFDeviceGrayColorSpace::getColorComponentCount() const
{
    return 1;
}

void PDFDeviceGrayColorSpace::fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const
{
    if (!cms->fillRGBBufferFromDeviceGray(colors, intent, outputBuffer, reporter))
    {
        PDFAbstractColorSpace::fillRGBBuffer(colors, outputBuffer, intent, cms, reporter);
    }
}

PDFColor PDFDeviceRGBColorSpace::getDefaultColorOriginal() const
{
    return PDFColor(0.0f, 0.0f, 0.0f);
}

QColor PDFDeviceRGBColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_ASSERT(color.size() == getColorComponentCount());

    PDFColorComponent r = clip01(color[0]);
    PDFColorComponent g = clip01(color[1]);
    PDFColorComponent b = clip01(color[2]);

    PDFColor clippedColor(r, g, b);
    QColor cmsColor = cms->getColorFromDeviceRGB(clippedColor, intent, reporter);
    if (cmsColor.isValid())
    {
        return cmsColor;
    }

    QColor result(QColor::Rgb);
    result.setRgbF(r, g, b, 1.0);
    return result;
}

size_t PDFDeviceRGBColorSpace::getColorComponentCount() const
{
    return 3;
}

void PDFDeviceRGBColorSpace::fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const
{
    if (!cms->fillRGBBufferFromDeviceRGB(colors, intent, outputBuffer, reporter))
    {
        PDFAbstractColorSpace::fillRGBBuffer(colors, outputBuffer, intent, cms, reporter);
    }
}

PDFColorComponent PDFDeviceColorConversion::getGrayFromRGB(const PDFColor3& rgb)
{
    return 0.3f * clip01(rgb[0]) + 0.59f * clip01(rgb[1]) + 0.11f * clip01(rgb[2]);
}

PDFDeviceColorConversion::CMYK PDFDeviceColorConversion::getCMYKFromGray(PDFColorComponent gray)
{
    return { 0.0f, 0.0f, 0.0f, 1.0f - clip01(gray) };
}

PDFColorComponent PDFDeviceColorConversion::getGrayFromCMYK(const CMYK& cmyk)
{
    return 1.0f - qMin(1.0f, 0.3f * clip01(cmyk[0]) + 0.59f * clip01(cmyk[1]) + 0.11f * clip01(cmyk[2]) + clip01(cmyk[3]));
}

PDFDeviceColorConversion::CMYK PDFDeviceColorConversion::getCMYKFromRGB(const PDFColor3& rgb)
{
    const PDFColorComponent c = 1.0f - clip01(rgb[0]);
    const PDFColorComponent m = 1.0f - clip01(rgb[1]);
    const PDFColorComponent y = 1.0f - clip01(rgb[2]);
    const PDFColorComponent k = qMin(c, qMin(m, y));
    return { c - k, m - k, y - k, k };
}

PDFColor3 PDFDeviceColorConversion::getRGBFromCMYK(const CMYK& cmyk)
{
    const PDFColorComponent k = clip01(cmyk[3]);
    return { 1.0f - qMin(1.0f, clip01(cmyk[0]) + k), 1.0f - qMin(1.0f, clip01(cmyk[1]) + k), 1.0f - qMin(1.0f, clip01(cmyk[2]) + k) };
}

QColor PDFDeviceColorConversion::getColorFromCMYK(const CMYK& cmyk, const PDFCMS* cms, RenderingIntent intent)
{
    if (cms)
    {
        PDFRenderErrorReporterDummy reporter;
        return PDFDeviceCMYKColorSpace().getColor(PDFColor(cmyk[0], cmyk[1], cmyk[2], cmyk[3]), cms, intent, &reporter);
    }

    const PDFColor3 rgb = getRGBFromCMYK(cmyk);
    return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
}

QColor PDFDeviceColorConversion::getRGBColor(const QColor& color)
{
    if (color.spec() != QColor::Cmyk)
    {
        return color.toRgb();
    }

    QColor result = getColorFromCMYK({ color.cyanF(), color.magentaF(), color.yellowF(), color.blackF() });
    result.setAlphaF(color.alphaF());
    return result;
}

QImage PDFDeviceColorConversion::getRGBImage(const QImage& image)
{
    if (image.format() != QImage::Format_CMYK8888)
    {
        return image;
    }

    QImage result(image.size(), QImage::Format_RGB32);
    if (result.isNull())
    {
        return result;
    }

    for (int y = 0; y < image.height(); ++y)
    {
        const uchar* source = image.constScanLine(y);
        QRgb* target = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 0; x < image.width(); ++x, source += 4)
        {
            const int k = source[3];
            target[x] = qRgb(255 - qMin(255, source[0] + k), 255 - qMin(255, source[1] + k), 255 - qMin(255, source[2] + k));
        }
    }

    result.setDevicePixelRatio(image.devicePixelRatio());
    result.setDotsPerMeterX(image.dotsPerMeterX());
    result.setDotsPerMeterY(image.dotsPerMeterY());
    return result;
}

PDFColor PDFDeviceCMYKColorSpace::getDefaultColorOriginal() const
{
    return PDFColor(0.0f, 0.0f, 0.0f, 1.0f);
}

QColor PDFDeviceCMYKColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_ASSERT(color.size() == getColorComponentCount());

    PDFColorComponent c = clip01(color[0]);
    PDFColorComponent m = clip01(color[1]);
    PDFColorComponent y = clip01(color[2]);
    PDFColorComponent k = clip01(color[3]);

    PDFColor clippedColor(c, m, y, k);
    QColor cmsColor = cms->getColorFromDeviceCMYK(clippedColor, intent, reporter);
    if (cmsColor.isValid())
    {
        return cmsColor;
    }

    return fromRGB01(PDFDeviceColorConversion::getRGBFromCMYK({ c, m, y, k }));
}

size_t PDFDeviceCMYKColorSpace::getColorComponentCount() const
{
    return 4;
}

void PDFDeviceCMYKColorSpace::fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const
{
    if (!cms->fillRGBBufferFromDeviceCMYK(colors, intent, outputBuffer, reporter))
    {
        PDFAbstractColorSpace::fillRGBBuffer(colors, outputBuffer, intent, cms, reporter);
    }
}

bool PDFAbstractColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    return getColorSpace() == other->getColorSpace();
}

bool PDFAbstractColorSpace::isBlendColorSpace() const
{
    switch (getColorSpace())
    {
        case pdf::PDFAbstractColorSpace::ColorSpace::DeviceGray:
        case pdf::PDFAbstractColorSpace::ColorSpace::DeviceRGB:
        case pdf::PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
        case pdf::PDFAbstractColorSpace::ColorSpace::CalGray:
        case pdf::PDFAbstractColorSpace::ColorSpace::CalRGB:
            return true;

        case pdf::PDFAbstractColorSpace::ColorSpace::ICCBased:
            return !static_cast<const PDFICCBasedColorSpace*>(this)->isLab();

        default:
            return false;
    }
}

QColor PDFAbstractColorSpace::getDefaultColor(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    return getColor(getDefaultColorOriginal(), cms, intent, reporter);
}

std::pair<PDFColorComponent, PDFColorComponent> PDFAbstractColorSpace::getColorComponentRange(size_t componentIndex) const
{
    Q_UNUSED(componentIndex);
    return std::make_pair(0.0f, 1.0f);
}

std::vector<PDFReal> PDFAbstractColorSpace::getDefaultDecode(unsigned int bitsPerComponent) const
{
    Q_UNUSED(bitsPerComponent);

    std::vector<PDFReal> decode;
    const size_t componentCount = getColorComponentCount();
    decode.reserve(2 * componentCount);
    for (size_t i = 0; i < componentCount; ++i)
    {
        const std::pair<PDFColorComponent, PDFColorComponent> range = getColorComponentRange(i);
        decode.push_back(range.first);
        decode.push_back(range.second);
    }
    return decode;
}

bool PDFAbstractColorSpace::isDefaultDecode01() const
{
    const std::vector<PDFReal> decode = getDefaultDecode(8);
    for (size_t i = 0; i < decode.size(); ++i)
    {
        if (decode[i] != PDFReal(i % 2))
        {
            return false;
        }
    }
    return true;
}

QImage PDFAbstractColorSpace::getImage(const PDFImageData& imageData,
                                       const PDFImageData& softMask,
                                       const PDFCMS* cms,
                                       RenderingIntent intent,
                                       PDFRenderErrorReporter* reporter,
                                       const PDFOperationControl* operationControl) const
{
    if (!imageData.isValid())
    {
        return QImage();
    }

    const PDFImageMatteRemover matteRemover(imageData, softMask, this, reporter);
    auto convertRow = [&](unsigned int row, std::vector<float>& colors, unsigned char* outputBuffer)
    {
        if (matteRemover.isActive())
        {
            matteRemover.removeMatte(row, colors);
        }
        fillRGBBuffer(colors, outputBuffer, intent, cms, reporter);
    };

    return createImageFromRows(imageData, softMask, convertRow, operationControl);
}

QImage PDFAbstractColorSpace::createImageFromRows(const PDFImageData& imageData,
                                                  const PDFImageData& softMask,
                                                  const ImageRowConverter& converter,
                                                  const PDFOperationControl* operationControl) const
{
    const PDFImageRowReader rowReader(imageData, this);
    auto readRow = [&rowReader, &converter](unsigned int row, unsigned char* outputBuffer, unsigned char* alphaValues)
    {
        std::vector<float>& colors = s_rowInputColors;
        rowReader.readRow(row, colors, alphaValues);
        converter(row, colors, outputBuffer);
    };

    return createImageFromRowReader(imageData, softMask, readRow, operationControl);
}

QImage PDFAbstractColorSpace::createImageFromRowReader(const PDFImageData& imageData,
                                                       const PDFImageData& softMask,
                                                       const ImageRowReader& reader,
                                                       const PDFOperationControl* operationControl)
{
    const PDFImageData::MaskingType maskingType = imageData.getMaskingType();
    const bool isColorKeyMasking = maskingType == PDFImageData::MaskingType::ColorKeyMasking;
    const bool isSoftMasking = maskingType == PDFImageData::MaskingType::SoftMask;

    if (maskingType != PDFImageData::MaskingType::None && !isColorKeyMasking && !isSoftMasking)
    {
        throw PDFRendererException(RenderErrorType::NotImplemented, PDFTranslationContext::tr("Image masking not implemented!"));
    }

    const bool hasAlpha = isColorKeyMasking || isSoftMasking;
    QImage image(imageData.getWidth(), imageData.getHeight(), hasAlpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    PDFAbstractColorSpace::checkImageAllocated(image);
    image.fill(isColorKeyMasking ? QColor(Qt::transparent) : QColor(Qt::white));

    const std::vector<PDFInteger>& colorKeyMask = imageData.getColorKeyMask();
    const size_t colorKeyMaskSize = 2 * size_t(imageData.getComponents());
    if (isColorKeyMasking && colorKeyMask.size() != colorKeyMaskSize)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid number of color components in color key mask. Expected %1, provided %2.").arg(colorKeyMaskSize).arg(colorKeyMask.size()));
    }

    QImage alphaMask;
    if (isSoftMasking)
    {
        alphaMask = createAlphaMask(softMask);
    }

    const unsigned int imageWidth = imageData.getWidth();
    const unsigned int imageHeight = imageData.getHeight();

    QMutex exceptionMutex;
    std::optional<PDFException> exception;

    auto transformPixelLine = [&](unsigned int i)
    {
        // Is operation being canceled?
        if (PDFOperationControl::isOperationCanceled(operationControl))
        {
            return;
        }

        try
        {
            unsigned char* outputLine = image.scanLine(i);
            if (!hasAlpha)
            {
                reader(i, outputLine, nullptr);
                return;
            }

            std::vector<unsigned char>& outputColors = s_rowOutputColors;
            std::vector<unsigned char>& alphaValues = s_rowAlphaValues;
            outputColors.resize(size_t(imageWidth) * 3);
            alphaValues.resize(imageWidth);

            reader(i, outputColors.data(), isColorKeyMasking ? alphaValues.data() : nullptr);

            const unsigned char* transformedLine = outputColors.data();
            for (unsigned int j = 0; j < imageWidth; ++j)
            {
                *outputLine++ = *transformedLine++;
                *outputLine++ = *transformedLine++;
                *outputLine++ = *transformedLine++;
                *outputLine++ = isColorKeyMasking ? alphaValues[j] : 255;
            }
        }
        catch (const PDFException& lineException)
        {
            QMutexLocker lock(&exceptionMutex);
            if (!exception)
            {
                exception = lineException;
            }
        }
    };

    auto range = PDFIntegerRange<unsigned int>(0, imageHeight);
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, range.begin(), range.end(), transformPixelLine);

    if (exception)
    {
        throw *exception;
    }

    if (isSoftMasking)
    {
        const QSize targetSize = getLargerSizeByArea(alphaMask.size(), image.size());

        if (image.size() != targetSize)
        {
            image = image.scaled(targetSize);
        }

        if (alphaMask.size() != targetSize)
        {
            alphaMask = alphaMask.scaled(targetSize);
        }

        // QImage::setAlphaChannel is not used: Qt 6.11 doesn't multiply the colors by
        // the alpha, if the image is a result of the scaling above.
        Q_ASSERT(image.format() == QImage::Format_RGBA8888);
        for (int i = 0, rowCount = targetSize.height(); i < rowCount; ++i)
        {
            const unsigned char* alphaLine = alphaMask.constScanLine(i);
            unsigned char* outputLine = image.scanLine(i);
            for (int j = 0, columnCount = targetSize.width(); j < columnCount; ++j)
            {
                outputLine[4 * j + 3] = alphaLine[j];
            }
        }
        image.convertTo(QImage::Format_RGBA8888_Premultiplied);
    }

    return image;
}

void PDFAbstractColorSpace::fillRGBBuffer(const std::vector<float>& colors,
                                          unsigned char* outputBuffer,
                                          RenderingIntent intent,
                                          const PDFCMS* cms,
                                          PDFRenderErrorReporter* reporter) const
{
    // Generic solution
    size_t colorComponentCount = getColorComponentCount();
    size_t pixels = colors.size() / colorComponentCount;

    auto it = colors.cbegin();
    for (size_t i = 0; i < pixels; ++i)
    {
        PDFColor color;
        color.resize(colorComponentCount);
        for (size_t j = 0; j < colorComponentCount; ++j)
        {
            color[j] = *it++;
        }
        QColor transformedColor = getColor(color, cms, intent, reporter);
        QRgb rgb = transformedColor.rgb();

        *outputBuffer++ = qRed(rgb);
        *outputBuffer++ = qGreen(rgb);
        *outputBuffer++ = qBlue(rgb);
    }
}

QColor PDFAbstractColorSpace::getCheckedColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    if (getColorComponentCount() != color.size())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid number of color components. Expected number is %1, actual number is %2.").arg(static_cast<int>(getColorComponentCount())).arg(static_cast<int>(color.size())));
    }

    return getColor(color, cms, intent, reporter);
}

void PDFAbstractColorSpace::checkImageAllocated(const QImage& image)
{
    // Out of memory is a report of an undecodable image, never a write into a null image
    if (image.isNull())
    {
        throw PDFException(PDFTranslationContext::tr("There is not enough memory to decode the image."));
    }
}

QImage PDFAbstractColorSpace::createAlphaMask(const PDFImageData& softMask)
{
    if (softMask.getMaskingType() != PDFImageData::MaskingType::None)
    {
        throw PDFException(PDFTranslationContext::tr("Soft mask can't have masking."));
    }

    if (softMask.getWidth() < 1 || softMask.getHeight() < 1)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid size of soft mask."));
    }

    QImage image(softMask.getWidth(), softMask.getHeight(), QImage::Format_Alpha8);
    PDFAbstractColorSpace::checkImageAllocated(image);

    unsigned int componentCount = softMask.getComponents();
    if (componentCount != 1)
    {
        throw PDFException(PDFTranslationContext::tr("Soft mask should have only 1 color component (alpha) instead of %1.").arg(componentCount));
    }

    const std::vector<PDFReal>& decode = softMask.getDecode();
    if (!decode.empty() && decode.size() != componentCount * 2)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid size of the decode array. Expected %1, actual %2.").arg(componentCount * 2).arg(decode.size()));
    }

    if (softMask.getBitsPerComponent() == 8)
    {
        // A row of the mask is read by its width (one byte per sample) from getRow, which gives
        // stride bytes of it
        if (softMask.getStride() < softMask.getWidth())
        {
            throw PDFException(PDFTranslationContext::tr("Invalid stride of soft mask (%1 bytes, the width is %2).").arg(softMask.getStride()).arg(softMask.getWidth()));
        }

        if (decode.empty())
        {
            for (unsigned int i = 0, rowCount = softMask.getHeight(); i < rowCount; ++i)
            {
                const unsigned char* inputLine = softMask.getRow(i);
                unsigned char* outputLine = image.scanLine(i);
                std::copy(inputLine, inputLine + softMask.getWidth(), outputLine);
            }

            return image;
        }

        std::array<unsigned char, 256> decodeTable = { };
        for (size_t i = 0; i < decodeTable.size(); ++i)
        {
            PDFReal alpha = interpolate(i, 0.0, 255.0, decode[0], decode[1]);
            alpha = qBound(0.0, alpha, 1.0);
            decodeTable[i] = static_cast<unsigned char>(qRound(alpha * 255.0));
        }

        for (unsigned int i = 0, rowCount = softMask.getHeight(); i < rowCount; ++i)
        {
            const unsigned char* inputLine = softMask.getRow(i);
            unsigned char* outputLine = image.scanLine(i);

            for (unsigned int j = 0, columnCount = softMask.getWidth(); j < columnCount; ++j)
            {
                *outputLine++ = decodeTable[*inputLine++];
            }
        }

        return image;
    }

    PDFBitReader reader(&softMask.getData(), softMask.getBitsPerComponent());

    const double max = reader.max();
    const double coefficient = 1.0 / max;
    for (unsigned int i = 0, rowCount = softMask.getHeight(); i < rowCount; ++i)
    {
        reader.seek(i * softMask.getStride());
        unsigned char* outputLine = image.scanLine(i);

        for (unsigned int j = 0; j < softMask.getWidth(); ++j)
        {
            PDFReal alpha = 0.0;

            PDFReal value = reader.read();

            // Interpolate value, if it is not empty
            if (!decode.empty())
            {
                alpha = interpolate(value, 0.0, max, decode[0], decode[1]);
            }
            else
            {
                alpha = value * coefficient;
            }

            alpha = qBound(0.0, alpha, 1.0);
            uint8_t alphaCoded = static_cast<uint8_t>(qRound(alpha * 255.0));
            *outputLine++ = alphaCoded;
        }
    }

    return image;
}

PDFColorSpacePointer PDFAbstractColorSpace::createColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                             const PDFDocument* document,
                                                             const PDFICCProfileCache* iccProfileCache,
                                                             const PDFObject& colorSpace)
{
    std::set<QByteArray> usedNames;
    return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, colorSpace, COLOR_SPACE_MAX_LEVEL_OF_RECURSION, usedNames);
}

PDFColorSpacePointer PDFAbstractColorSpace::createDeviceColorSpaceByName(const PDFDictionary* colorSpaceDictionary,
                                                                         const PDFDocument* document,
                                                                         const PDFICCProfileCache* iccProfileCache,
                                                                         const QByteArray& name)
{
    std::set<QByteArray> usedNames;
    return createDeviceColorSpaceByNameImpl(colorSpaceDictionary, document, iccProfileCache, name, COLOR_SPACE_MAX_LEVEL_OF_RECURSION, usedNames);
}

PDFColor PDFAbstractColorSpace::convertToColor(const std::vector<PDFReal>& components)
{
    if (components.size() > PDFColor::MAXIMUM_SIZE)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid number of color components. A color has at most %1 components, actual number is %2.").arg(PDFColor::MAXIMUM_SIZE).arg(components.size()));
    }

    PDFColor result;

    for (PDFReal component : components)
    {
        result.push_back(component);
    }

    return result;
}

bool PDFAbstractColorSpace::isColorEqual(const PDFColor& color1, const PDFColor& color2, PDFReal tolerance)
{
    const size_t size = color1.size();
    if (size != color2.size())
    {
        return false;
    }

    for (size_t i = 0; i < size; ++i)
    {
        if (std::fabs(color1[i] - color2[i]) > tolerance)
        {
            return false;
        }
    }

    return true;
}

PDFColor PDFAbstractColorSpace::mixColors(const PDFColor& color1, const PDFColor& color2, PDFReal ratio)
{
    const size_t size = color1.size();
    Q_ASSERT(size == color2.size());

    PDFColor result;
    result.resize(size);
    for (size_t i = 0; i < size; ++i)
    {
        result[i] = color1[i] * (1.0 - ratio) + color2[i] * ratio;
    }

    return result;
}

bool PDFAbstractColorSpace::transform(const PDFAbstractColorSpace* source,
                                      const PDFAbstractColorSpace* target,
                                      const PDFCMS* cms,
                                      RenderingIntent intent,
                                      const PDFColorBuffer input,
                                      PDFColorBuffer output,
                                      PDFRenderErrorReporter* reporter,
                                      BlackPointCompensationMode blackPointCompensation)
{
    Q_ASSERT(source);
    Q_ASSERT(target);
    Q_ASSERT(cms);
    Q_ASSERT(target->isBlendColorSpace());
    Q_ASSERT(input.size() % source->getColorComponentCount() == 0);

    const std::size_t sourceColors = input.size() / source->getColorComponentCount();
    const std::size_t targetColors = output.size() / target->getColorComponentCount();

    if (sourceColors != targetColors)
    {
        // This is bad input values. Function should not be called with these parameters.
        // Assert and return false. We do not want crash.
        Q_ASSERT(false);
        return false;
    }

    const std::size_t sourceColorsRemainder = input.size() % source->getColorComponentCount();
    const std::size_t targetColorsRemainder = output.size() % target->getColorComponentCount();

    if (sourceColorsRemainder > 0 || targetColorsRemainder > 0)
    {
        // Input/output buffer size is incorrect
        Q_ASSERT(false);
        return false;
    }

    if (source->equals(target))
    {
        // Just copy input buffer to output buffer
        Q_ASSERT(input.size() == output.size());
        std::copy(input.begin(), input.end(), output.begin());
        return true;
    }

    // We will use following algorithm to transform colors:
    //    1. Determine source color space type for cms,
    //       and adjust colors to this color space type
    //    2. Prepare work output buffer of target size (can have
    //       different size than real output buffer)
    //    3. Transform colors using CMS
    //    4. Transform output color buffer to target color buffer

    PDFCMS::ColorSpaceTransformParams params;
    std::vector<PDFColorComponent> transformedInputColorsVector;
    std::vector<PDFColorComponent> transformedOutputColorsVector;
    PDFColorBuffer transformedInput = input;
    PDFColorBuffer transformedOutput = output;
    params.intent = intent;
    params.blackPointCompensation = blackPointCompensation;

    switch (source->getColorSpace())
    {
        case ColorSpace::DeviceGray:
            params.sourceType = PDFCMS::ColorSpaceType::DeviceGray;
            break;

        case ColorSpace::DeviceRGB:
            params.sourceType = PDFCMS::ColorSpaceType::DeviceRGB;
            break;

        case ColorSpace::DeviceCMYK:
            params.sourceType = PDFCMS::ColorSpaceType::DeviceCMYK;
            break;

        case ColorSpace::CalGray:
        case ColorSpace::CalRGB:
        case ColorSpace::Lab:
        {
            const PDFXYZColorSpace* xyzColorSpace = static_cast<const PDFXYZColorSpace*>(source);
            params.sourceType = PDFCMS::ColorSpaceType::XYZ;
            params.sourceWhitePoint = xyzColorSpace->getWhitePoint();

            const size_t colorComponentCount = xyzColorSpace->getColorComponentCount();
            transformedInputColorsVector.reserve(sourceColors * 3);
            for (size_t i = 0; i < sourceColors; ++i)
            {
                const PDFColor3 XYZ = xyzColorSpace->getXYZ(input.cbegin() + i * colorComponentCount);
                transformedInputColorsVector.insert(transformedInputColorsVector.end(), XYZ.cbegin(), XYZ.cend());
            }

            transformedInput = PDFColorBuffer(transformedInputColorsVector.data(), transformedInputColorsVector.size());
            break;
        }

        case ColorSpace::ICCBased:
        {
            const PDFICCBasedColorSpace* iccBasedColorSpace = static_cast<const PDFICCBasedColorSpace*>(source);

            params.sourceType = PDFCMS::ColorSpaceType::ICC;
            params.sourceIccId = iccBasedColorSpace->getIccProfileDataChecksum();
            params.sourceIccData = iccBasedColorSpace->getIccProfileData();

            size_t colorComponentCount = iccBasedColorSpace->getColorComponentCount();
            const PDFICCBasedColorSpace::Ranges& ranges = iccBasedColorSpace->getRange();

            transformedInputColorsVector.resize(input.size(), 0.0f);
            auto outputIt = transformedInputColorsVector.begin();
            for (auto inputIt = input.cbegin(); inputIt != input.cend();)
            {
                for (size_t i = 0; i < colorComponentCount; ++i)
                {
                    const size_t imin = 2 * i + 0;
                    const size_t imax = 2 * i + 1;
                    *outputIt++ = qBound(ranges[imin], *inputIt++, ranges[imax]);
                }
            }

            transformedInput = PDFColorBuffer(transformedInputColorsVector.data(), transformedInputColorsVector.size());
            break;
        }

        case ColorSpace::Indexed:
        {
            const PDFIndexedColorSpace* indexedColorSpace = static_cast<const PDFIndexedColorSpace*>(source);

            PDFColorSpacePointer baseColorSpace = indexedColorSpace->getBaseColorSpace();
            std::vector<PDFColorComponent> transformedToBaseColorSpaceInput = indexedColorSpace->transformColorsToBaseColorSpace(input);
            PDFColorBuffer transformedInputBuffer(transformedToBaseColorSpaceInput.data(), transformedToBaseColorSpaceInput.size());
            return transform(baseColorSpace.data(), target, cms, intent, transformedInputBuffer, output, reporter, blackPointCompensation);
        }

        case ColorSpace::Separation:
        {
            const PDFSeparationColorSpace* separationColorSpace = static_cast<const PDFSeparationColorSpace*>(source);

            if (separationColorSpace->isAll())
            {
                // The alternate color space is ignored, the tint is applied to the colorants of the target
                auto outputIt = output.begin();
                for (const PDFColorComponent tint : input)
                {
                    const std::vector<PDFColorComponent> color = PDFSeparationColorSpace::getAllColorantsColor(tint, target);
                    outputIt = std::copy(color.cbegin(), color.cend(), outputIt);
                }
                return true;
            }

            PDFColorSpacePointer alternateColorSpace = separationColorSpace->getAlternateColorSpace();
            std::vector<PDFColorComponent> transformedToBaseColorSpaceInput = separationColorSpace->transformColorsToBaseColorSpace(input);
            PDFColorBuffer transformedInputBuffer(transformedToBaseColorSpaceInput.data(), transformedToBaseColorSpaceInput.size());
            return transform(alternateColorSpace.data(), target, cms, intent, transformedInputBuffer, output, reporter, blackPointCompensation);
        }

        case ColorSpace::DeviceN:
        {
            const PDFDeviceNColorSpace* separationColorSpace = static_cast<const PDFDeviceNColorSpace*>(source);

            PDFColorSpacePointer alternateColorSpace = separationColorSpace->getAlternateColorSpace();
            std::vector<PDFColorComponent> transformedToBaseColorSpaceInput = separationColorSpace->transformColorsToBaseColorSpace(input);
            PDFColorBuffer transformedInputBuffer(transformedToBaseColorSpaceInput.data(), transformedToBaseColorSpaceInput.size());
            return transform(alternateColorSpace.data(), target, cms, intent, transformedInputBuffer, output, reporter, blackPointCompensation);
        }

        case ColorSpace::Pattern:
            return false;

        default:
            Q_ASSERT(false);
            return false;
    }

    switch (target->getColorSpace())
    {
        case ColorSpace::DeviceGray:
            // Output buffer size is the same as target type
            params.targetType = PDFCMS::ColorSpaceType::DeviceGray;
            break;

        case ColorSpace::DeviceRGB:
            // Output buffer size is the same as target type
            params.targetType = PDFCMS::ColorSpaceType::DeviceRGB;
            break;

        case ColorSpace::DeviceCMYK:
            // Output buffer size is the same as target type
            params.targetType = PDFCMS::ColorSpaceType::DeviceCMYK;
            break;

        case pdf::PDFAbstractColorSpace::ColorSpace::CalGray:
        {
            params.targetType = PDFCMS::ColorSpaceType::XYZ;
            params.targetWhitePoint = static_cast<const PDFCalGrayColorSpace*>(target)->getWhitePoint();
            transformedOutputColorsVector.resize(output.size() * 3, 0.0f);
            transformedOutput = PDFColorBuffer(transformedOutputColorsVector.data(), transformedOutputColorsVector.size());
            break;
        }

        case pdf::PDFAbstractColorSpace::ColorSpace::CalRGB:
        {
            // Output buffer size is the same as target type
            params.targetType = PDFCMS::ColorSpaceType::XYZ;
            params.targetWhitePoint = static_cast<const PDFCalRGBColorSpace*>(target)->getWhitePoint();
            transformedOutputColorsVector.resize(output.size(), 0.0f);
            transformedOutput = PDFColorBuffer(transformedOutputColorsVector.data(), transformedOutputColorsVector.size());
            break;
        }

        case pdf::PDFAbstractColorSpace::ColorSpace::ICCBased:
        {
            const PDFICCBasedColorSpace* iccBasedColorSpace = static_cast<const PDFICCBasedColorSpace*>(target);

            params.targetType = PDFCMS::ColorSpaceType::ICC;
            params.targetIccId = iccBasedColorSpace->getIccProfileDataChecksum();
            params.targetIccData = iccBasedColorSpace->getIccProfileData();
            break;
        }

        default:
            Q_ASSERT(false);
            return false;
    }

    params.input = transformedInput;
    params.output = transformedOutput;

    auto transformDeviceColorsFallback = [](PDFCMS::ColorSpaceType sourceType,
                                            PDFCMS::ColorSpaceType targetType,
                                            const PDFColorBuffer sourceBuffer,
                                            PDFColorBuffer targetBuffer) -> bool
    {
        auto getColorChannelCount = [](PDFCMS::ColorSpaceType type) -> size_t
        {
            switch (type)
            {
                case PDFCMS::ColorSpaceType::DeviceGray:
                    return 1;

                case PDFCMS::ColorSpaceType::DeviceRGB:
                    return 3;

                case PDFCMS::ColorSpaceType::DeviceCMYK:
                    return 4;

                default:
                    return 0;
            }
        };

        const size_t sourceColorChannelCount = getColorChannelCount(sourceType);
        const size_t targetColorChannelCount = getColorChannelCount(targetType);

        if (sourceColorChannelCount == 0 || targetColorChannelCount == 0)
        {
            return false;
        }

        if (sourceBuffer.size() % sourceColorChannelCount != 0 ||
            targetBuffer.size() % targetColorChannelCount != 0 ||
            sourceBuffer.size() / sourceColorChannelCount != targetBuffer.size() / targetColorChannelCount)
        {
            return false;
        }

        // Counts of the channels identify the color spaces here: 1 is gray, 3 is RGB, 4 is CMYK (ISO 32000-2, 10.4.2). They
        // are different, the same color spaces don't need a transformation.
        auto convertColor = [sourceColorChannelCount, targetColorChannelCount](const PDFColorComponent* sourceColor, PDFColorComponent* targetColor)
        {
            using Conversion = PDFDeviceColorConversion;

            const bool isTargetGray = targetColorChannelCount == 1;
            const bool isTargetRGB = targetColorChannelCount == 3;
            switch (sourceColorChannelCount)
            {
                case 1:
                {
                    if (isTargetRGB)
                    {
                        std::fill(targetColor, targetColor + targetColorChannelCount, clip01(sourceColor[0]));
                    }
                    else
                    {
                        const Conversion::CMYK cmyk = Conversion::getCMYKFromGray(sourceColor[0]);
                        std::copy(cmyk.cbegin(), cmyk.cend(), targetColor);
                    }
                    break;
                }

                case 3:
                {
                    const PDFColor3 rgb = { sourceColor[0], sourceColor[1], sourceColor[2] };
                    if (isTargetGray)
                    {
                        targetColor[0] = Conversion::getGrayFromRGB(rgb);
                    }
                    else
                    {
                        const Conversion::CMYK cmyk = Conversion::getCMYKFromRGB(rgb);
                        std::copy(cmyk.cbegin(), cmyk.cend(), targetColor);
                    }
                    break;
                }

                default:
                {
                    const Conversion::CMYK cmyk = { sourceColor[0], sourceColor[1], sourceColor[2], sourceColor[3] };
                    if (isTargetGray)
                    {
                        targetColor[0] = Conversion::getGrayFromCMYK(cmyk);
                    }
                    else
                    {
                        const PDFColor3 rgb = Conversion::getRGBFromCMYK(cmyk);
                        std::copy(rgb.cbegin(), rgb.cend(), targetColor);
                    }
                    break;
                }
            }
        };

        const size_t colorCount = sourceBuffer.size() / sourceColorChannelCount;
        const PDFColorComponent* sourceData = sourceBuffer.cbegin();
        PDFColorComponent* targetData = targetBuffer.begin();

        for (size_t i = 0; i < colorCount; ++i)
        {
            convertColor(sourceData + i * sourceColorChannelCount, targetData + i * targetColorChannelCount);
        }

        return true;
    };

    const bool cmsTransformResult = cms->transformColorSpace(params);
    if (!cmsTransformResult)
    {
        if (!transformDeviceColorsFallback(params.sourceType, params.targetType, transformedInput, transformedOutput))
        {
            if (reporter)
            {
                reporter->reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Transformation between color spaces failed."));
            }
            return false;
        }

        if (reporter)
        {
            reporter->reportRenderErrorOnce(RenderErrorType::Warning, PDFTranslationContext::tr("CMS transformation between color spaces failed. Simplified fallback conversion was used."));
        }
    }

    switch (target->getColorSpace())
    {
        case pdf::PDFAbstractColorSpace::ColorSpace::CalGray:
        {
            const PDFCalGrayColorSpace* calGrayColorSpace = static_cast<const PDFCalGrayColorSpace*>(target);
            const PDFColorComponent gamma = 1.0 / calGrayColorSpace->getGamma();

            auto outputIt = output.begin();
            for (auto transformedOutputIt = transformedOutput.cbegin(); transformedOutputIt != transformedOutput.cend(); transformedOutputIt = std::next(transformedOutputIt, 3))
            {
                // Gray of the color space is Y of the color (Y of the white point is 1)
                const PDFColorComponent Y = *std::next(transformedOutputIt, 1);
                const PDFColorComponent grayWithGamma = std::pow(clip01(Y), gamma);
                Q_ASSERT(outputIt != output.cend());
                *outputIt++ = grayWithGamma;
            }
            Q_ASSERT(outputIt == output.cend());
            break;
        }

        case pdf::PDFAbstractColorSpace::ColorSpace::CalRGB:
        {
            const PDFCalRGBColorSpace* calRGBColorSpace = static_cast<const PDFCalRGBColorSpace*>(target);
            const PDFColor3 gammaForward = calRGBColorSpace->getGamma();
            const PDFColorComponentMatrix_3x3 matrixForward = calRGBColorSpace->getMatrix();
            const PDFColor3 gammaInverse = PDFColor3{ 1.0f / gammaForward[0], 1.0f / gammaForward[1], 1.0f / gammaForward[2] };
            const PDFColorComponentMatrix_3x3 matrixInverse = getInverseMatrix(matrixForward);

            auto outputIt = output.begin();
            for (auto transformedOutputIt = transformedOutput.cbegin(); transformedOutputIt != transformedOutput.cend(); transformedOutputIt = std::next(transformedOutputIt, 3))
            {
                PDFColor3 XYZ = { };
                XYZ[0] = *transformedOutputIt;
                XYZ[1] = *std::next(transformedOutputIt, 1);
                XYZ[2] = *std::next(transformedOutputIt, 2);

                const PDFColor3 RGB = matrixInverse * XYZ;
                const PDFColor3 RGBwithGamma = colorPowerByFactors(clip01(RGB), gammaInverse);

                Q_ASSERT(outputIt != output.end());
                *outputIt++ = RGBwithGamma[0];
                Q_ASSERT(outputIt != output.end());
                *outputIt++ = RGBwithGamma[1];
                Q_ASSERT(outputIt != output.end());
                *outputIt++ = RGBwithGamma[2];
            }
            Q_ASSERT(outputIt == output.cend());
            break;
        }

        default:
            break;
    }

    return true;
}

QSize PDFAbstractColorSpace::getLargerSizeByArea(QSize s1, QSize s2)
{
    int area1 = s1.width() * s1.height();
    int area2 = s2.width() * s2.height();

    if (area1 > area2)
    {
        return s1;
    }
    else
    {
        return s2;
    }
}

PDFColorSpacePointer PDFAbstractColorSpace::createColorSpaceImpl(const PDFDictionary* colorSpaceDictionary,
                                                                 const PDFDocument* document,
                                                                 const PDFICCProfileCache* iccProfileCache,
                                                                 const PDFObject& colorSpace,
                                                                 int recursion,
                                                                 std::set<QByteArray>& usedNames)
{
    if (--recursion <= 0)
    {
        throw PDFException(PDFTranslationContext::tr("Can't load color space, because color space structure is too complex."));
    }

    if (colorSpace.isName())
    {
        return createDeviceColorSpaceByNameImpl(colorSpaceDictionary, document, iccProfileCache, colorSpace.getString(), recursion, usedNames);
    }
    else if (colorSpace.isArray())
    {
        // First value of the array should be identification name, second value dictionary with parameters
        const PDFArray* array = colorSpace.getArray();
        size_t count = array->getCount();

        if (count > 0)
        {
            // Name of the color space
            const PDFObject& colorSpaceIdentifier = document->getObject(array->getItem(0));
            if (colorSpaceIdentifier.isName())
            {
                QByteArray name = colorSpaceIdentifier.getString();

                const PDFDictionary* dictionary = nullptr;
                const PDFObject* streamObject = nullptr;
                if (count > 1)
                {
                    const PDFObject& colorSpaceSettings = document->getObject(array->getItem(1));
                    if (colorSpaceSettings.isDictionary())
                    {
                        dictionary = colorSpaceSettings.getDictionary();
                    }
                    if (colorSpaceSettings.isStream())
                    {
                        streamObject = &colorSpaceSettings;
                    }
                }

                if (name == COLOR_SPACE_NAME_PATTERN)
                {
                    PDFColorSpacePointer uncoloredPatternColorSpace;
                    if (count == 2)
                    {
                        uncoloredPatternColorSpace = createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(array->getItem(1)), recursion, usedNames);
                    }

                    return PDFColorSpacePointer(new PDFPatternColorSpace(std::make_shared<PDFInvalidPattern>(), qMove(uncoloredPatternColorSpace), PDFColor()));
                }

                if (dictionary)
                {
                    if (name == COLOR_SPACE_NAME_CAL_GRAY)
                    {
                        return PDFCalGrayColorSpace::createCalGrayColorSpace(document, dictionary);
                    }
                    else if (name == COLOR_SPACE_NAME_CAL_RGB)
                    {
                        return PDFCalRGBColorSpace::createCalRGBColorSpace(document, dictionary);
                    }
                    else if (name == COLOR_SPACE_NAME_LAB)
                    {
                        return PDFLabColorSpace::createLabColorSpace(document, dictionary);
                    }
                }

                if (streamObject && name == COLOR_SPACE_NAME_ICCBASED)
                {
                    return PDFICCBasedColorSpace::createICCBasedColorSpace(colorSpaceDictionary, document, iccProfileCache, *streamObject, recursion, usedNames);
                }

                if (name == COLOR_SPACE_NAME_INDEXED && count == 4)
                {
                    return PDFIndexedColorSpace::createIndexedColorSpace(colorSpaceDictionary, document, iccProfileCache, array, recursion, usedNames);
                }

                if (name == COLOR_SPACE_NAME_SEPARATION && count == 4)
                {
                    return PDFSeparationColorSpace::createSeparationColorSpace(colorSpaceDictionary, document, iccProfileCache, array, recursion, usedNames);
                }

                if (name == COLOR_SPACE_NAME_DEVICE_N && count >= 4)
                {
                    return PDFDeviceNColorSpace::createDeviceNColorSpace(colorSpaceDictionary, document, iccProfileCache, array, recursion, usedNames);
                }

                // Try to just load by standard way - we can have "standard" color space stored in array
                return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, colorSpaceIdentifier, recursion, usedNames);
            }
        }
    }

    throw PDFException(PDFTranslationContext::tr("Invalid color space."));
}

PDFColorSpacePointer PDFAbstractColorSpace::createDeviceColorSpaceByNameImpl(const PDFDictionary* colorSpaceDictionary,
                                                                             const PDFDocument* document,
                                                                             const PDFICCProfileCache* iccProfileCache,
                                                                             const QByteArray& name,
                                                                             int recursion,
                                                                             std::set<QByteArray>& usedNames)
{
    if (--recursion <= 0)
    {
        throw PDFException(PDFTranslationContext::tr("Can't load color space, because color space structure is too complex."));
    }

    // Jakub Melka: This flag is set  when we are already parsing the name. This can occur
    // for example by this way: we have DefaultRGB, which is ICC profile. In this ICC profile,
    // we create alternate alternate RGB color space also from DefaultRGB name. But in this time,
    // we must use generic RGB color space, not DefaultRGB from color space dictionary, because
    // it will be cyclical dependency.
    // An abbreviation (of an inline image) is the same space as the full name.
    const QByteArray fullName = name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_GRAY ? QByteArray(COLOR_SPACE_NAME_DEVICE_GRAY) :
                                name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_RGB ? QByteArray(COLOR_SPACE_NAME_DEVICE_RGB) :
                                name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_CMYK || name == COLOR_SPACE_NAME_ABBREVIATION_CAL_CMYK ? QByteArray(COLOR_SPACE_NAME_DEVICE_CMYK) : name;
    bool isNameAlreadyProcessed = usedNames.count(fullName);
    usedNames.insert(fullName);

    if (name == COLOR_SPACE_NAME_PATTERN)
    {
        return PDFColorSpacePointer(new PDFPatternColorSpace(std::make_shared<PDFInvalidPattern>(), nullptr, PDFColor()));
    }

    if (name == COLOR_SPACE_NAME_DEVICE_GRAY || name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_GRAY)
    {
        if (colorSpaceDictionary && colorSpaceDictionary->hasKey(COLOR_SPACE_NAME_DEFAULT_GRAY) && !isNameAlreadyProcessed)
        {
            return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(colorSpaceDictionary->get(COLOR_SPACE_NAME_DEFAULT_GRAY)), recursion, usedNames);
        }
        else
        {
            return PDFColorSpacePointer(new PDFDeviceGrayColorSpace());
        }
    }
    else if (name == COLOR_SPACE_NAME_DEVICE_RGB || name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_RGB)
    {
        if (colorSpaceDictionary && colorSpaceDictionary->hasKey(COLOR_SPACE_NAME_DEFAULT_RGB) && !isNameAlreadyProcessed)
        {
            return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(colorSpaceDictionary->get(COLOR_SPACE_NAME_DEFAULT_RGB)), recursion, usedNames);
        }
        else
        {
            return PDFColorSpacePointer(new PDFDeviceRGBColorSpace());
        }
    }
    else if (name == COLOR_SPACE_NAME_DEVICE_CMYK || name == COLOR_SPACE_NAME_ABBREVIATION_DEVICE_CMYK || name == COLOR_SPACE_NAME_ABBREVIATION_CAL_CMYK)
    {
        if (colorSpaceDictionary && colorSpaceDictionary->hasKey(COLOR_SPACE_NAME_DEFAULT_CMYK) && !isNameAlreadyProcessed)
        {
            return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(colorSpaceDictionary->get(COLOR_SPACE_NAME_DEFAULT_CMYK)), recursion, usedNames);
        }
        else
        {
            return PDFColorSpacePointer(new PDFDeviceCMYKColorSpace());
        }
    }
    else if (colorSpaceDictionary && colorSpaceDictionary->hasKey(name))
    {
        return createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(colorSpaceDictionary->get(name)), recursion, usedNames);
    }

    throw PDFException(PDFTranslationContext::tr("Invalid color space."));
}

/// Conversion matrix from XYZ space to RGB space. Values are taken from this article:
/// https://en.wikipedia.org/wiki/SRGB#The_sRGB_transfer_function_.28.22gamma.22.29
static constexpr const PDFColorComponentMatrix<3, 3> matrixXYZtoRGB(
     3.2406f, -1.5372f, -0.4986f,
    -0.9689f,  1.8758f,  0.0415f,
     0.0557f, -0.2040f,  1.0570f
);

void PDFAbstractColorSpace::readRanges(const PDFDocument* document, const PDFDictionary* dictionary, PDFColorComponent* ranges, size_t count)
{
    // What is not read stays NaN: an array of another size, an item that is not a number
    std::vector<PDFColorComponent> values(count, std::numeric_limits<PDFColorComponent>::quiet_NaN());
    PDFDocumentDataLoaderDecorator loader(document);
    loader.readNumberArrayFromDictionary(dictionary, COLOR_COMPONENT_RANGE, values.begin(), values.end());
    for (size_t i = 0; i + 1 < count; i += 2)
    {
        if (!std::isfinite(values[i]) || !std::isfinite(values[i + 1]) || values[i] > values[i + 1])
        {
            return;
        }
    }
    std::copy(values.cbegin(), values.cend(), ranges);
}

PDFColor3 PDFAbstractColorSpace::convertXYZtoRGB(const PDFColor3& xyzColor)
{
    return matrixXYZtoRGB * xyzColor;
}

PDFColor PDFXYZColorSpace::getDefaultColorOriginal() const
{
    PDFColor color;
    const size_t componentCount = getColorComponentCount();
    for (size_t i = 0; i < componentCount; ++i)
    {
        color.push_back(0.0f);
    }
    return color;
}

bool PDFXYZColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (!PDFAbstractColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFXYZColorSpace*>(other));
    const PDFXYZColorSpace* typedOther = static_cast<const PDFXYZColorSpace*>(other);
    return m_whitePoint == typedOther->getWhitePoint();
}

PDFXYZColorSpace::PDFXYZColorSpace(PDFColor3 whitePoint) :
    m_whitePoint(whitePoint)
{
    constexpr PDFColor3 whitePointD65 = { 0.9505f, 1.0000f, 1.0890f };
    const PDFColorComponentMatrix_3x3 adaptation = PDFChromaticAdaptationXYZ::createWhitepointChromaticAdaptation(whitePointD65, m_whitePoint, PDFCMSSettings::ColorAdaptationXYZ::Bradford);
    const PDFColor3 white = convertXYZtoRGB(whitePointD65);
    for (size_t column = 0; column < 3; ++column)
    {
        const PDFColor3 rgb = convertXYZtoRGB({ adaptation.getValue(0, column), adaptation.getValue(1, column), adaptation.getValue(2, column) });
        for (size_t row = 0; row < 3; ++row)
        {
            // The white has the values, which are rounded, so they are not exactly one
            m_matrixXYZtoRGB.setValue(row, column, rgb[row] / white[row]);
        }
    }
}

PDFColor3 PDFXYZColorSpace::readWhitePoint(const PDFDocument* document, const PDFDictionary* dictionary)
{
    // Standard D65 white point
    constexpr PDFColor3 defaultWhitePoint = { 0.9505f, 1.0000f, 1.0890f };
    PDFColor3 whitePoint = defaultWhitePoint;

    PDFDocumentDataLoaderDecorator loader(document);
    loader.readNumberArrayFromDictionary(dictionary, CAL_WHITE_POINT, whitePoint.begin(), whitePoint.end());

    const bool isValid = std::all_of(whitePoint.cbegin(), whitePoint.cend(), [](PDFColorComponent value) { return std::isfinite(value) && value > 0.0f; });
    return isValid ? whitePoint : defaultWhitePoint;
}

QColor PDFXYZColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_ASSERT(color.size() == getColorComponentCount());

    std::array<PDFColorComponent, 3> components = { };
    for (size_t i = 0, count = qMin(color.size(), components.size()); i < count; ++i)
    {
        components[i] = color[i];
    }

    const PDFColor3 XYZ = getXYZ(components.data());
    QColor cmsColor = cms->getColorFromXYZ(m_whitePoint, XYZ, intent, reporter);
    if (cmsColor.isValid())
    {
        return cmsColor;
    }

    // Generic solution: the matrix gives linear values of the sRGB color space. The colors
    // of the output are sRGB, so they need its transfer function (IEC 61966-2-1).
    PDFColor3 rgb = clip01(m_matrixXYZtoRGB * XYZ);
    for (PDFColorComponent& component : rgb)
    {
        component = component <= 0.0031308f ? 12.92f * component : 1.055f * std::pow(component, 1.0f / 2.4f) - 0.055f;
    }
    return fromRGB01(rgb);
}

void PDFXYZColorSpace::fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const
{
    const size_t colorComponentCount = getColorComponentCount();
    const size_t pixelCount = colors.size() / colorComponentCount;

    std::vector<float> xyzColors;
    xyzColors.reserve(pixelCount * 3);
    for (size_t i = 0; i < pixelCount; ++i)
    {
        const PDFColor3 XYZ = getXYZ(colors.data() + i * colorComponentCount);
        xyzColors.insert(xyzColors.end(), XYZ.cbegin(), XYZ.cend());
    }

    if (!cms->fillRGBBufferFromXYZ(m_whitePoint, xyzColors, intent, outputBuffer, reporter))
    {
        PDFAbstractColorSpace::fillRGBBuffer(colors, outputBuffer, intent, cms, reporter);
    }
}

PDFCalGrayColorSpace::PDFCalGrayColorSpace(PDFColor3 whitePoint, PDFColor3 blackPoint, PDFColorComponent gamma) :
    PDFXYZColorSpace(whitePoint),
    m_blackPoint(blackPoint),
    m_gamma(gamma)
{

}

bool PDFCalGrayColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFXYZColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFCalGrayColorSpace*>(other));
    const PDFCalGrayColorSpace* typedOther = static_cast<const PDFCalGrayColorSpace*>(other);
    return m_blackPoint == typedOther->getBlackPoint() && m_gamma == typedOther->getGamma();
}

PDFColor3 PDFCalGrayColorSpace::getXYZ(const PDFColorComponent* color) const
{
    return colorMultiplyByFactor(m_whitePoint, std::pow(clip01(color[0]), m_gamma));
}

size_t PDFCalGrayColorSpace::getColorComponentCount() const
{
    return 1;
}

PDFColorSpacePointer PDFCalGrayColorSpace::createCalGrayColorSpace(const PDFDocument* document, const PDFDictionary* dictionary)
{
    const PDFColor3 whitePoint = readWhitePoint(document, dictionary);
    PDFColor3 blackPoint = { 0, 0, 0 };
    PDFColorComponent gamma = 1.0f;

    PDFDocumentDataLoaderDecorator loader(document);
    loader.readNumberArrayFromDictionary(dictionary, CAL_BLACK_POINT, blackPoint.begin(), blackPoint.end());
    gamma = loader.readNumberFromDictionary(dictionary, CAL_GAMMA, gamma);

    return PDFColorSpacePointer(new PDFCalGrayColorSpace(whitePoint, blackPoint, gamma));
}

PDFCalRGBColorSpace::PDFCalRGBColorSpace(PDFColor3 whitePoint, PDFColor3 blackPoint, PDFColor3 gamma, PDFColorComponentMatrix_3x3 matrix) :
    PDFXYZColorSpace(whitePoint),
    m_blackPoint(blackPoint),
    m_gamma(gamma),
    m_matrix(matrix)
{

}

bool PDFCalRGBColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFXYZColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFCalRGBColorSpace*>(other));
    const PDFCalRGBColorSpace* typedOther = static_cast<const PDFCalRGBColorSpace*>(other);
    return m_blackPoint == typedOther->getBlackPoint() && m_gamma == typedOther->getGamma() && m_matrix == typedOther->getMatrix();
}

PDFColor3 PDFCalRGBColorSpace::getXYZ(const PDFColorComponent* color) const
{
    const PDFColor3 ABC = clip01(PDFColor3{ color[0], color[1], color[2] });
    return m_matrix * colorPowerByFactors(ABC, m_gamma);
}

size_t PDFCalRGBColorSpace::getColorComponentCount() const
{
    return 3;
}

PDFColorSpacePointer PDFCalRGBColorSpace::createCalRGBColorSpace(const PDFDocument* document, const PDFDictionary* dictionary)
{
    const PDFColor3 whitePoint = readWhitePoint(document, dictionary);
    PDFColor3 blackPoint = { 0, 0, 0 };
    PDFColor3 gamma = { 1.0f, 1.0f, 1.0f };
    PDFColorComponentMatrix_3x3 matrix( 1, 0, 0,
                                        0, 1, 0,
                                        0, 0, 1 );

    PDFDocumentDataLoaderDecorator loader(document);
    loader.readNumberArrayFromDictionary(dictionary, CAL_BLACK_POINT, blackPoint.begin(), blackPoint.end());
    loader.readNumberArrayFromDictionary(dictionary, CAL_GAMMA, gamma.begin(), gamma.end());
    loader.readNumberArrayFromDictionary(dictionary, CAL_MATRIX, matrix.begin(), matrix.end());

    matrix.transpose();

    return PDFColorSpacePointer(new PDFCalRGBColorSpace(whitePoint, blackPoint, gamma, matrix));
}

PDFColor3 PDFCalRGBColorSpace::getBlackPoint() const
{
    return m_blackPoint;
}

PDFColor3 PDFCalRGBColorSpace::getGamma() const
{
    return m_gamma;
}

const PDFColorComponentMatrix_3x3& PDFCalRGBColorSpace::getMatrix() const
{
    return m_matrix;
}

PDFLabColorSpace::PDFLabColorSpace(PDFColor3 whitePoint,
                                   PDFColor3 blackPoint,
                                   PDFColorComponent aMin,
                                   PDFColorComponent aMax,
                                   PDFColorComponent bMin,
                                   PDFColorComponent bMax) :
    PDFXYZColorSpace(whitePoint),
    m_blackPoint(blackPoint),
    m_aMin(aMin),
    m_aMax(aMax),
    m_bMin(bMin),
    m_bMax(bMax)
{

}

bool PDFLabColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFXYZColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFLabColorSpace*>(other));
    const PDFLabColorSpace* typedOther = static_cast<const PDFLabColorSpace*>(other);
    return m_blackPoint == typedOther->getBlackPoint() &&
           m_aMin == typedOther->getAMin() && m_aMax == typedOther->getAMax() &&
           m_bMin == typedOther->getBMin() && m_bMax == typedOther->getBMax();
}

PDFColor3 PDFLabColorSpace::getXYZ(const PDFColorComponent* color) const
{
    const PDFColorComponent LStar = qBound<PDFColorComponent>(0.0f, color[0], 100.0f);
    const PDFColorComponent aStar = qBound<PDFColorComponent>(m_aMin, color[1], m_aMax);
    const PDFColorComponent bStar = qBound<PDFColorComponent>(m_bMin, color[2], m_bMax);

    const PDFColorComponent param1 = (LStar + 16.0f) / 116.0f;
    const PDFColorComponent param2 = aStar / 500.0f;
    const PDFColorComponent param3 = bStar / 200.0f;

    auto g = [](PDFColorComponent x) -> PDFColorComponent
    {
        if (x >= 6.0f / 29.0f)
        {
            return x * x * x;
        }
        else
        {
            return (108.0f / 841.0f) * (x - 4.0f / 29.0f);
        }
    };

    return colorMultiplyByFactors(m_whitePoint, PDFColor3{ g(param1 + param2), g(param1), g(param1 - param3) });
}

std::pair<PDFColorComponent, PDFColorComponent> PDFLabColorSpace::getColorComponentRange(size_t componentIndex) const
{
    switch (componentIndex)
    {
        case 0:
            return std::make_pair(0.0f, 100.0f);

        case 1:
            return std::make_pair(m_aMin, m_aMax);

        default:
            return std::make_pair(m_bMin, m_bMax);
    }
}

size_t PDFLabColorSpace::getColorComponentCount() const
{
    return 3;
}

PDFColorSpacePointer PDFLabColorSpace::createLabColorSpace(const PDFDocument* document, const PDFDictionary* dictionary)
{
    const PDFColor3 whitePoint = readWhitePoint(document, dictionary);
    PDFColor3 blackPoint = { 0, 0, 0 };
    std::array<PDFColorComponent, 4> minMax = { -100.0f, 100.0f, -100.0f, 100.0f };

    PDFDocumentDataLoaderDecorator loader(document);
    loader.readNumberArrayFromDictionary(dictionary, CAL_BLACK_POINT, blackPoint.begin(), blackPoint.end());
    readRanges(document, dictionary, minMax.data(), minMax.size());

    return PDFColorSpacePointer(new PDFLabColorSpace(whitePoint, blackPoint, minMax[0], minMax[1], minMax[2], minMax[3]));
}

PDFColorComponent PDFLabColorSpace::getAMin() const
{
    return m_aMin;
}

PDFColorComponent PDFLabColorSpace::getAMax() const
{
    return m_aMax;
}

PDFColorComponent PDFLabColorSpace::getBMin() const
{
    return m_bMin;
}

PDFColorComponent PDFLabColorSpace::getBMax() const
{
    return m_bMax;
}

PDFColor3 PDFLabColorSpace::getBlackPoint() const
{
    return m_blackPoint;
}

PDFICCBasedColorSpace::PDFICCBasedColorSpace(PDFColorSpacePointer alternateColorSpace, Ranges range, QByteArray iccProfileData, PDFObjectReference metadata) :
    m_alternateColorSpace(getUsableAlternateColorSpace(qMove(alternateColorSpace), range, iccProfileData)),
    m_range(range),
    m_iccProfileData(qMove(iccProfileData)),
    m_metadata(metadata)
{
    // Compute checksum
    m_iccProfileDataChecksum = QCryptographicHash::hash(m_iccProfileData, QCryptographicHash::Md5);
}

PDFICCBasedColorSpace::PDFICCBasedColorSpace(PDFColorSpacePointer alternateColorSpace, Ranges range, QByteArray iccProfileData, QByteArray iccProfileDataChecksum, PDFObjectReference metadata) :
    m_alternateColorSpace(getUsableAlternateColorSpace(qMove(alternateColorSpace), range, iccProfileData)),
    m_range(range),
    m_iccProfileData(qMove(iccProfileData)),
    m_iccProfileDataChecksum(qMove(iccProfileDataChecksum)),
    m_metadata(metadata)
{

}

PDFICCBasedColorSpace::Ranges PDFICCBasedColorSpace::getProfileRanges(const QByteArray& iccProfileData, size_t componentCount)
{
    static_assert(std::tuple_size_v<Ranges> == 8, "Fix initialization below!");
    return isLabProfile(iccProfileData, componentCount) ? Ranges{ 0.0f, 100.0f, -128.0f, 127.0f, -128.0f, 127.0f, 0.0f, 1.0f } : Ranges{ 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f };
}

bool PDFICCBasedColorSpace::isProfileKnown() const
{
    // The header has 128 bytes, the signature of the format is in the bytes 36 to 39 and that of the data color space in the bytes 16 to 19
    if (m_iccProfileData.size() < 128 || QByteArrayView(m_iccProfileData).sliced(36, 4) != QByteArrayView("acsp"))
    {
        return false;
    }
    const QByteArrayView space = QByteArrayView(m_iccProfileData).sliced(16, 4);
    switch (getColorComponentCount())
    {
        case 1:
            return space == QByteArrayView("GRAY");
        case 3:
            return space == QByteArrayView("RGB ") || space == QByteArrayView("Lab ") || space == QByteArrayView("XYZ ");
        case 4:
            return space == QByteArrayView("CMYK");
        default:
            return false;
    }
}

bool PDFICCBasedColorSpace::isLabProfile(const QByteArray& iccProfileData, size_t componentCount)
{
    // The signature of the data color space is in the bytes 16 to 19 of the header of a profile
    return componentCount == 3 && iccProfileData.size() >= 20 && QByteArrayView(iccProfileData).sliced(16, 4) == QByteArrayView("Lab ");
}

PDFColorSpacePointer PDFICCBasedColorSpace::getUsableAlternateColorSpace(PDFColorSpacePointer alternateColorSpace, const Ranges& range, const QByteArray& iccProfileData)
{
    if (alternateColorSpace->getColorSpace() == ColorSpace::Lab || !isLabProfile(iccProfileData, alternateColorSpace->getColorComponentCount()))
    {
        return alternateColorSpace;
    }
    return PDFColorSpacePointer(new PDFLabColorSpace({ 0.9642f, 1.0f, 0.8249f }, { 0.0f, 0.0f, 0.0f }, range[2], range[3], range[4], range[5]));
}

PDFColor PDFICCBasedColorSpace::getDefaultColorOriginal() const
{
    PDFColor color;
    const size_t componentCount = getColorComponentCount();
    for (size_t i = 0; i < componentCount; ++i)
    {
        color.push_back(0.0f);
    }
    return color;
}

QColor PDFICCBasedColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_ASSERT(color.size() == getColorComponentCount());

    size_t colorComponentCount = getColorComponentCount();

    // Clip color values by range
    PDFColor clippedColor = color;
    for (size_t i = 0; i < colorComponentCount; ++i)
    {
        const size_t imin = 2 * i + 0;
        const size_t imax = 2 * i + 1;
        clippedColor[i] = qBound(m_range[imin], clippedColor[i], m_range[imax]);
    }

    QColor cmsColor = cms->getColorFromICC(clippedColor, intent, m_iccProfileDataChecksum, m_iccProfileData, reporter);
    if (cmsColor.isValid())
    {
        return cmsColor;
    }

    return m_alternateColorSpace->getColor(clippedColor, cms, intent, reporter);
}

size_t PDFICCBasedColorSpace::getColorComponentCount() const
{
    return m_alternateColorSpace->getColorComponentCount();
}

std::pair<PDFColorComponent, PDFColorComponent> PDFICCBasedColorSpace::getColorComponentRange(size_t componentIndex) const
{
    Q_ASSERT(componentIndex < MAX_COLOR_COMPONENTS);
    return std::make_pair(m_range[2 * componentIndex], m_range[2 * componentIndex + 1]);
}

void PDFICCBasedColorSpace::fillRGBBuffer(const std::vector<float>& colors, unsigned char* outputBuffer, RenderingIntent intent, const PDFCMS* cms, PDFRenderErrorReporter* reporter) const
{
    size_t colorComponentCount = getColorComponentCount();
    std::vector<float> clippedColors(colors.size(), 0.0f);
    for (size_t i = 0, colorCount = colors.size(); i < colorCount; ++i)
    {
        const size_t componentIndex = i % colorComponentCount;
        const size_t imin = 2 * componentIndex + 0;
        const size_t imax = 2 * componentIndex + 1;
        clippedColors[i] = qBound(m_range[imin], colors[i], m_range[imax]);
    }

    if (!cms->fillRGBBufferFromICC(clippedColors, intent, outputBuffer, m_iccProfileDataChecksum, m_iccProfileData, reporter))
    {
        // Try to fill buffer from alternate color space
        m_alternateColorSpace->fillRGBBuffer(clippedColors, outputBuffer, intent, cms, reporter);
    }
}

bool PDFICCBasedColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFAbstractColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFICCBasedColorSpace*>(other));
    const PDFICCBasedColorSpace* typedOther = static_cast<const PDFICCBasedColorSpace*>(other);

    if (getColorComponentCount() != typedOther->getColorComponentCount())
    {
        return false;
    }

    // The colors are given by the profile, whatever the alternate space is (8.6.5.5). It is often another object also for the same profile: a
    // device space remapped by a default color space (8.6.5.6), or not. Only without a profile that can be used the alternate space matters.
    if (!isProfileKnown() && !m_alternateColorSpace->equals(typedOther->getAlternateColorSpace()))
    {
        return false;
    }

    return m_range == typedOther->getRange() && m_iccProfileDataChecksum == typedOther->getIccProfileDataChecksum();
}

PDFColorSpacePointer PDFICCBasedColorSpace::createICCBasedColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                                     const PDFDocument* document,
                                                                     const PDFICCProfileCache* iccProfileCache,
                                                                     const PDFObject& streamObject,
                                                                     int recursion,
                                                                     std::set<QByteArray>& usedNames)
{
    if (!streamObject.isStream())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid color space."));
    }

    // First, try to load alternate color space, if it is present
    const PDFDictionary* dictionary = streamObject.getStream()->getDictionary();
    PDFDecodedICCProfile profile = iccProfileCache ? iccProfileCache->getProfile(document, streamObject) : PDFICCProfileCache::decodeProfile(document, streamObject);

    PDFDocumentDataLoaderDecorator loader(document);
    PDFColorSpacePointer alternateColorSpace;
    if (dictionary->hasKey(ICCBASED_ALTERNATE))
    {
        alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(dictionary->get(ICCBASED_ALTERNATE)), recursion, usedNames);
    }
    else
    {
        // Determine color space from parameter N, which determines number of components
        const PDFInteger N = loader.readIntegerFromDictionary(dictionary, ICCBASED_N, 0);

        switch (N)
        {
            case 1:
            {
                alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, PDFObject::createName(COLOR_SPACE_NAME_DEVICE_GRAY), recursion, usedNames);
                break;
            }

            case 3:
            {
                alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, PDFObject::createName(COLOR_SPACE_NAME_DEVICE_RGB), recursion, usedNames);
                break;
            }

            case 4:
            {
                alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, PDFObject::createName(COLOR_SPACE_NAME_DEVICE_CMYK), recursion, usedNames);
                break;
            }

            default:
            {
                throw PDFException(PDFTranslationContext::tr("Can't determine alternate color space for ICC based profile. Number of components is %1.").arg(N));
                break;
            }
        }
    }

    if (!alternateColorSpace)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine alternate color space for ICC based profile."));
    }

    const size_t components = alternateColorSpace->getColorComponentCount();
    Ranges ranges = getProfileRanges(profile.data, components);
    const size_t rangeSize = 2 * components;

    if (rangeSize > ranges.size())
    {
        throw PDFException(PDFTranslationContext::tr("Too much color components for ICC based profile."));
    }

    readRanges(document, dictionary, ranges.data(), rangeSize);

    return PDFColorSpacePointer(new PDFICCBasedColorSpace(qMove(alternateColorSpace), ranges, qMove(profile.data), qMove(profile.checksum), loader.readReferenceFromDictionary(dictionary, "Metadata")));
}

const PDFICCBasedColorSpace::Ranges& PDFICCBasedColorSpace::getRange() const
{
    return m_range;
}

const QByteArray& PDFICCBasedColorSpace::getIccProfileData() const
{
    return m_iccProfileData;
}

const QByteArray& PDFICCBasedColorSpace::getIccProfileDataChecksum() const
{
    return m_iccProfileDataChecksum;
}

const PDFAbstractColorSpace* PDFICCBasedColorSpace::getAlternateColorSpace() const
{
    return m_alternateColorSpace.data();
}

PDFIndexedColorSpace::PDFIndexedColorSpace(PDFColorSpacePointer baseColorSpace, QByteArray&& colors, int maxValue) :
    m_baseColorSpace(qMove(baseColorSpace)),
    m_colors(qMove(colors)),
    m_maxValue(maxValue)
{

}

bool PDFIndexedColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFAbstractColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFIndexedColorSpace*>(other));
    const PDFIndexedColorSpace* typedOther = static_cast<const PDFIndexedColorSpace*>(other);

    const PDFAbstractColorSpace* baseColorSpace = typedOther->getBaseColorSpace().data();

    if (static_cast<bool>(m_baseColorSpace.data()) != static_cast<bool>(baseColorSpace))
    {
        return false;
    }

    if (m_baseColorSpace && baseColorSpace && !m_baseColorSpace->equals(baseColorSpace))
    {
        return false;
    }

    return m_colors == typedOther->getColors() && m_maxValue == typedOther->getMaxValue();
}

PDFColor PDFIndexedColorSpace::getDefaultColorOriginal() const
{
    return PDFColor(0.0f);
}

QColor PDFIndexedColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    // Indexed color space value must have exactly one component!
    Q_ASSERT(color.size() == 1);

    PDFColorComponent index = color[0];
    PDFColor decodedColor;
    for (PDFColorComponent component : transformColorsToBaseColorSpace(PDFColorBuffer(&index, 1)))
    {
        decodedColor.push_back(component);
    }

    return m_baseColorSpace->getColor(decodedColor, cms, intent, reporter);
}

std::pair<PDFColorComponent, PDFColorComponent> PDFIndexedColorSpace::getColorComponentRange(size_t componentIndex) const
{
    Q_UNUSED(componentIndex);
    return std::make_pair(PDFColorComponent(MIN_VALUE), PDFColorComponent(m_maxValue));
}

std::vector<PDFReal> PDFIndexedColorSpace::getDefaultDecode(unsigned int bitsPerComponent) const
{
    // Samples are the indices (not scaled)
    return { 0.0, std::exp2(PDFReal(bitsPerComponent)) - 1.0 };
}

int PDFIndexedColorSpace::getColorIndex(PDFColorComponent value) const
{
    return qRound(qBound(PDFColorComponent(MIN_VALUE), value, PDFColorComponent(m_maxValue)));
}

size_t PDFIndexedColorSpace::getColorComponentCount() const
{
    return 1;
}

QImage PDFIndexedColorSpace::getImage(const PDFImageData& imageData,
                                      const PDFImageData& softMask,
                                      const PDFCMS* cms,
                                      RenderingIntent intent,
                                      PDFRenderErrorReporter* reporter,
                                      const PDFOperationControl* operationControl) const
{
    if (!imageData.isValid())
    {
        return QImage();
    }

    const PDFImageMatteRemover matteRemover(imageData, softMask, m_baseColorSpace.data(), reporter);
    if (matteRemover.isActive())
    {
        // Colors of the color table are preblended with the matte color (ISO 32000-2, 11.6.5.2), so the
        // color of a pixel depends also on the mask, and it isn't a color of a palette
        auto convertRow = [&](unsigned int row, std::vector<float>& colors, unsigned char* outputBuffer)
        {
            std::vector<PDFColorComponent> baseColors = transformColorsToBaseColorSpace(PDFColorBuffer(colors.data(), colors.size()));
            matteRemover.removeMatte(row, baseColors);
            m_baseColorSpace->fillRGBBuffer(baseColors, outputBuffer, intent, cms, reporter);
        };

        return createImageFromRows(imageData, softMask, convertRow, operationControl);
    }

    std::vector<std::array<unsigned char, 3>> palette(m_maxValue + 1);
    for (int i = 0; i <= m_maxValue; ++i)
    {
        const QRgb rgb = getColor(PDFColor(PDFColorComponent(i)), cms, intent, reporter).rgb();
        palette[i] = { static_cast<unsigned char>(qRed(rgb)), static_cast<unsigned char>(qGreen(rgb)), static_cast<unsigned char>(qBlue(rgb)) };
    }

    const PDFImageRowReader rowReader(imageData, this);
    constexpr unsigned int MAXIMUM_TABLE_BITS = 8;
    if (imageData.getBitsPerComponent() > MAXIMUM_TABLE_BITS)
    {
        auto convertRow = [&](unsigned int row, std::vector<float>& colors, unsigned char* outputBuffer)
        {
            Q_UNUSED(row);

            for (float index : colors)
            {
                const std::array<unsigned char, 3>& rgb = palette[getColorIndex(index)];
                outputBuffer = std::copy(rgb.cbegin(), rgb.cend(), outputBuffer);
            }
        };

        return createImageFromRows(imageData, softMask, convertRow, operationControl);
    }

    // Colors of all possible samples, so the samples don't have to be decoded one by one
    std::vector<std::array<unsigned char, 3>> sampleColors;
    std::vector<unsigned char> sampleAlphaValues;
    const std::vector<PDFInteger>& colorKeyMask = imageData.getColorKeyMask();
    for (unsigned int sample = 0; sample < (1u << imageData.getBitsPerComponent()); ++sample)
    {
        const bool isMasked = colorKeyMask.size() == 2 && PDFInteger(sample) >= colorKeyMask[0] && PDFInteger(sample) <= colorKeyMask[1];
        sampleColors.push_back(palette[getColorIndex(rowReader.decodeIndex(sample))]);
        sampleAlphaValues.push_back(isMasked ? 0x00 : 0xFF);
    }

    auto readRow = [&](unsigned int row, unsigned char* outputBuffer, unsigned char* alphaValues)
    {
        PDFBitReader reader(&imageData.getData(), imageData.getBitsPerComponent());
        reader.seek(row * imageData.getStride());

        const unsigned char* samples = imageData.getBitsPerComponent() == MAXIMUM_TABLE_BITS ? imageData.getRow(row) : nullptr;
        for (unsigned int i = 0, width = imageData.getWidth(); i < width; ++i)
        {
            const size_t sample = samples ? samples[i] : size_t(reader.read());
            const std::array<unsigned char, 3>& rgb = sampleColors[sample];
            *outputBuffer++ = rgb[0];
            *outputBuffer++ = rgb[1];
            *outputBuffer++ = rgb[2];
            if (alphaValues)
            {
                alphaValues[i] = sampleAlphaValues[sample];
            }
        }
    };

    return createImageFromRowReader(imageData, softMask, readRow, operationControl);
}

PDFColorSpacePointer PDFIndexedColorSpace::createIndexedColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                                   const PDFDocument* document,
                                                                   const PDFICCProfileCache* iccProfileCache,
                                                                   const PDFArray* array,
                                                                   int recursion,
                                                                   std::set<QByteArray>& usedNames)
{
    Q_ASSERT(array->getCount() == 4);

    // Read base color space
    PDFColorSpacePointer baseColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(array->getItem(1)), recursion, usedNames);

    if (!baseColorSpace)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine base color space for indexed color space."));
    }

    // Read maximum value
    PDFDocumentDataLoaderDecorator loader(document);
    const int maxValue = qBound<int>(MIN_VALUE, loader.readInteger(array->getItem(2), 0), MAX_VALUE);

    // Read stream/byte string with corresponding color values
    QByteArray colors;
    const PDFObject& colorDataObject = document->getObject(array->getItem(3));

    if (colorDataObject.isString())
    {
        colors = colorDataObject.getString();
    }
    else if (colorDataObject.isStream())
    {
        colors = document->getDecodedStream(colorDataObject.getStream());
    }

    // Check, if we have enough colors
    const int colorCount = maxValue - MIN_VALUE + 1;
    const int componentCount = static_cast<int>(baseColorSpace->getColorComponentCount());
    const int byteCount = colorCount * componentCount;
    if (byteCount > colors.size())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid colors for indexed color space. Color space has %1 colors, %2 color components and must have %3 size. Provided size is %4.").arg(colorCount).arg(componentCount).arg(byteCount).arg(colors.size()));
    }

    return PDFColorSpacePointer(new PDFIndexedColorSpace(qMove(baseColorSpace), qMove(colors), maxValue));
}

PDFColorSpacePointer PDFIndexedColorSpace::getBaseColorSpace() const
{
    return m_baseColorSpace;
}

std::vector<PDFColorComponent> PDFIndexedColorSpace::transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const
{
    const std::size_t colorComponentCount = m_baseColorSpace->getColorComponentCount();
    std::vector<PDFColorComponent> result(buffer.size() * colorComponentCount, 0.0f);

    // A byte of the color table is scaled to the range of the color component
    std::vector<std::pair<PDFColorComponent, PDFColorComponent>> ranges;
    ranges.reserve(colorComponentCount);
    for (std::size_t i = 0; i < colorComponentCount; ++i)
    {
        ranges.push_back(m_baseColorSpace->getColorComponentRange(i));
    }

    auto outputIt = result.begin();
    for (PDFColorComponent input : buffer)
    {
        const int colorIndex = getColorIndex(input);
        const int byteOffset = int(colorIndex * colorComponentCount);

        // We must point into the array. Check first and last component.
        Q_ASSERT(byteOffset + colorComponentCount - 1 < static_cast<size_t>(m_colors.size()));

        const char* bytePointer = m_colors.constData() + byteOffset;

        for (std::size_t i = 0; i < colorComponentCount; ++i)
        {
            const unsigned char value = *bytePointer++;
            const PDFColorComponent component = ranges[i].first + (ranges[i].second - ranges[i].first) * (static_cast<PDFColorComponent>(value) / 255.0f);
            Q_ASSERT(outputIt != result.cend());
            *outputIt++ = component;
        }
    }
    Q_ASSERT(outputIt == result.cend());

    return result;
}

int PDFIndexedColorSpace::getMaxValue() const
{
    return m_maxValue;
}

const QByteArray& PDFIndexedColorSpace::getColors() const
{
    return m_colors;
}

PDFSeparationColorSpace::PDFSeparationColorSpace(QByteArray&& colorName, PDFColorSpacePointer alternateColorSpace, PDFFunctionPtr tintTransform) :
    m_colorName(qMove(colorName)),
    m_alternateColorSpace(qMove(alternateColorSpace)),
    m_tintTransform(qMove(tintTransform)),
    m_isNone(m_colorName == "None"),
    m_isAll(m_colorName == "All")
{

}

bool PDFSeparationColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFAbstractColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFSeparationColorSpace*>(other));
    const PDFSeparationColorSpace* typedOther = static_cast<const PDFSeparationColorSpace*>(other);

    const PDFAbstractColorSpace* alternateColorSpace = typedOther->getAlternateColorSpace().data();

    if (static_cast<bool>(m_alternateColorSpace.data()) != static_cast<bool>(alternateColorSpace))
    {
        return false;
    }

    if (m_alternateColorSpace && alternateColorSpace && !m_alternateColorSpace->equals(alternateColorSpace))
    {
        return false;
    }

    return m_colorName == typedOther->getColorName() && PDFFunction::isEqual(m_tintTransform, typedOther->getTintTransform());
}

PDFColor PDFSeparationColorSpace::getDefaultColorOriginal() const
{
    return PDFColor(1.0f);
}

QColor PDFSeparationColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    // Separation color space value must have exactly one component!
    Q_ASSERT(color.size() == 1);

    // According to the PDF 2.0 specification, separation color space, with colorant name "None"
    // should not produce any visible output.
    if (m_isNone)
    {
        return Qt::transparent;
    }

    // Input value
    double tint = color.back();

    // Jakub Melka: According to the PDF 2.0 specification, separation color space, with colorant name "All"
    // should apply tint value to all output colorants, alternate color space and tint function should
    // be ignored, and because QColor is aditive, we must invert the tint value.
    if (m_isAll)
    {
        const double inversedTint = qBound(0.0, 1.0 - tint, 1.0);
        return QColor::fromRgbF(inversedTint, inversedTint, inversedTint);
    }

    // Output values
    std::vector<double> outputColor;
    outputColor.resize(m_alternateColorSpace->getColorComponentCount(), 0.0);
    PDFFunction::FunctionResult result = m_tintTransform->apply(&tint, &tint + 1, outputColor.data(), outputColor.data() + outputColor.size());

    if (result)
    {
        PDFColor inputColor;
        std::for_each(outputColor.cbegin(), outputColor.cend(), [&inputColor](double value) { inputColor.push_back(static_cast<float>(value)); });
        return m_alternateColorSpace->getColor(inputColor, cms, intent, reporter);
    }
    else
    {
        // Return invalid color
        return QColor();
    }
}

size_t PDFSeparationColorSpace::getColorComponentCount() const
{
    return 1;
}

std::vector<PDFColorComponent> PDFSeparationColorSpace::transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const
{
    const std::size_t colorComponentCount = m_alternateColorSpace->getColorComponentCount();
    std::vector<PDFColorComponent> result(buffer.size() * colorComponentCount, 0.0f);

    std::vector<double> outputColor;
    outputColor.resize(colorComponentCount, 0.0);

    auto outputIt = result.begin();
    for (PDFColorComponent input : buffer)
    {
        // Input value
        double tint = input;

        Q_ASSERT(outputIt + (colorComponentCount - 1) != result.cend());

        if (m_isAll)
        {
            const std::vector<PDFColorComponent> allColorants = getAllColorantsColor(input, m_alternateColorSpace.data());
            std::copy(allColorants.cbegin(), allColorants.cend(), outputIt);
        }
        else
        {
            m_tintTransform->apply(&tint, &tint + 1, outputColor.data(), outputColor.data() + outputColor.size());
            std::copy(outputColor.cbegin(), outputColor.cend(), outputIt);
        }

        outputIt = std::next(outputIt, colorComponentCount);
    }
    Q_ASSERT(outputIt == result.cend());

    return result;
}

std::vector<PDFColorComponent> PDFSeparationColorSpace::getAllColorantsColor(PDFColorComponent tint, const PDFAbstractColorSpace* colorSpace)
{
    constexpr size_t CMYK_COMPONENT_COUNT = 4;

    const PDFColorComponent clippedTint = clip01(tint);
    const size_t componentCount = colorSpace->getColorComponentCount();
    if (componentCount == CMYK_COMPONENT_COUNT)
    {
        // DeviceCMYK, or its ICC profile
        return std::vector<PDFColorComponent>(componentCount, clippedTint);
    }

    if (colorSpace->getColorSpace() == ColorSpace::Lab)
    {
        // Neutral color, only the lightness changes
        return { 100.0f * (1.0f - clippedTint), 0.0f, 0.0f };
    }

    return std::vector<PDFColorComponent>(componentCount, 1.0f - clippedTint);
}

PDFColorSpacePointer PDFSeparationColorSpace::createSeparationColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                                         const PDFDocument* document,
                                                                         const PDFICCProfileCache* iccProfileCache,
                                                                         const PDFArray* array,
                                                                         int recursion,
                                                                         std::set<QByteArray>& usedNames)
{
    Q_ASSERT(array->getCount() == 4);

    // Read color name
    const PDFObject& colorNameObject = document->getObject(array->getItem(1));
    if (!colorNameObject.isName())
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine color name for separation color space."));
    }
    QByteArray colorName = colorNameObject.getString();

    // Read alternate color space
    PDFColorSpacePointer alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(array->getItem(2)), recursion, usedNames);
    if (!alternateColorSpace)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine alternate color space for separation color space."));
    }

    PDFFunctionPtr tintTransform = PDFFunction::createFunction(document, array->getItem(3));
    if (!tintTransform)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine tint transform for separation color space."));
    }

    return PDFColorSpacePointer(new PDFSeparationColorSpace(qMove(colorName), qMove(alternateColorSpace), qMove(tintTransform)));
}

PDFColorSpacePointer PDFSeparationColorSpace::getAlternateColorSpace() const
{
    return m_alternateColorSpace;
}

const QByteArray& PDFSeparationColorSpace::getColorName() const
{
    return m_colorName;
}

const unsigned char* PDFImageData::getRow(unsigned int rowIndex) const
{
    const unsigned char* data = reinterpret_cast<const unsigned char*>(m_data.constData());

    // The producers give stride x height bytes (PDFImage::createImage checks it); a row, whose
    // stride bytes are not all in the data, is refused in every build (one comparison)
    const qsizetype rowOffset = qsizetype(rowIndex) * qsizetype(m_stride);
    if (rowOffset + qsizetype(m_stride) > m_data.size())
    {
        throw PDFException(PDFTranslationContext::tr("Row %1 of the image is out of its data.").arg(rowIndex));
    }

    return data + rowOffset;
}

bool PDFPatternColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    // Compare pointers
    return this == other;
}

QColor PDFPatternColorSpace::getDefaultColor(const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(cms);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);

    return QColor(Qt::transparent);
}

PDFColor PDFPatternColorSpace::getDefaultColorOriginal() const
{
    return PDFColor();
}

QColor PDFPatternColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{
    Q_UNUSED(color);
    Q_UNUSED(cms);
    Q_UNUSED(intent);
    Q_UNUSED(reporter);

    throw PDFException(PDFTranslationContext::tr("Pattern doesn't have defined uniform color."));
}

size_t PDFPatternColorSpace::getColorComponentCount() const
{
    return 0;
}

PDFDeviceNColorSpace::PDFDeviceNColorSpace(PDFDeviceNColorSpace::Type type,
                                           PDFDeviceNColorSpace::Colorants&& colorants,
                                           PDFColorSpacePointer alternateColorSpace,
                                           PDFColorSpacePointer processColorSpace,
                                           PDFFunctionPtr tintTransform,
                                           std::vector<QByteArray>&& colorantsPrintingOrder,
                                           std::vector<QByteArray> processColorSpaceComponents) :
    m_type(type),
    m_colorants(qMove(colorants)),
    m_alternateColorSpace(qMove(alternateColorSpace)),
    m_processColorSpace(qMove(processColorSpace)),
    m_tintTransform(qMove(tintTransform)),
    m_colorantsPrintingOrder(qMove(colorantsPrintingOrder)),
    m_processColorSpaceComponents(qMove(processColorSpaceComponents)),
    m_isNone(false)
{
    m_isNone = std::all_of(m_colorants.cbegin(), m_colorants.cend(), [](const auto& colorant) { return colorant.name == "None"; });
}

bool PDFDeviceNColorSpace::equals(const PDFAbstractColorSpace* other) const
{
    if (this == other)
    {
        return true;
    }
    if (!PDFAbstractColorSpace::equals(other))
    {
        return false;
    }

    Q_ASSERT(dynamic_cast<const PDFDeviceNColorSpace*>(other));
    const PDFDeviceNColorSpace* typedOther = static_cast<const PDFDeviceNColorSpace*>(other);

    const PDFAbstractColorSpace* alternateColorSpace = typedOther->getAlternateColorSpace().data();

    if (static_cast<bool>(m_alternateColorSpace.data()) != static_cast<bool>(alternateColorSpace))
    {
        return false;
    }

    if (m_alternateColorSpace && alternateColorSpace && !m_alternateColorSpace->equals(alternateColorSpace))
    {
        return false;
    }

    const Colorants& colorants = typedOther->getColorants();

    if (m_colorants.size() != colorants.size())
    {
        return false;
    }

    for (size_t i = 0; i < m_colorants.size(); ++i)
    {
        if (m_colorants[i].name != colorants[i].name)
        {
            return false;
        }
    }

    // The attributes (/Colorants, /Process, /MixingHints) are not used for a conversion of a color
    return PDFFunction::isEqual(m_tintTransform, typedOther->getTintTransform());
}

PDFColor PDFDeviceNColorSpace::getDefaultColorOriginal() const
{
    PDFColor color;
    color.resize(getColorComponentCount());

    // Jakub Melka: According to the PDF 2.0 specification, each channel should
    // be initially set to 1.0.
    for (size_t i = 0, colorComponentCount = color.size(); i < colorComponentCount; ++i)
    {
        color[i] = 1.0;
    }

    return color;
}

QColor PDFDeviceNColorSpace::getColor(const PDFColor& color, const PDFCMS* cms, RenderingIntent intent, PDFRenderErrorReporter* reporter) const
{

    // According to the PDF 2.0 specification, DeviceN color space, with all colorant name "None"
    // should not produce any visible output.
    if (m_isNone)
    {
        return Qt::transparent;
    }

    // Input values
    std::vector<double> inputColor(color.size(), 0.0);
    for (size_t i = 0, count = inputColor.size(); i < count; ++i)
    {
        inputColor[i] = color[i];
    }

    // Output values
    std::vector<double> outputColor;
    outputColor.resize(m_alternateColorSpace->getColorComponentCount(), 0.0);
    PDFFunction::FunctionResult result = m_tintTransform->apply(inputColor.data(), inputColor.data() + inputColor.size(), outputColor.data(), outputColor.data() + outputColor.size());

    if (result)
    {
        PDFColor inputColor2;
        std::for_each(outputColor.cbegin(), outputColor.cend(), [&inputColor2](double value) { inputColor2.push_back(static_cast<float>(value)); });
        return m_alternateColorSpace->getColor(inputColor2, cms, intent, reporter);
    }
    else
    {
        // Return invalid color
        return QColor();
    }
}

size_t PDFDeviceNColorSpace::getColorComponentCount() const
{
    return m_colorants.size();
}

std::vector<PDFColorComponent> PDFDeviceNColorSpace::transformColorsToBaseColorSpace(const PDFColorBuffer buffer) const
{
    std::vector<PDFColorComponent> result;

    const std::size_t colorantCount = getColorComponentCount();
    if (colorantCount > 0)
    {
        const std::size_t inputColorCount = buffer.size() / colorantCount;
        const std::size_t alternateColorSpaceComponentCount = m_alternateColorSpace->getColorComponentCount();
        result.resize(inputColorCount * alternateColorSpaceComponentCount, 0.0f);

        std::vector<double> inputColor(colorantCount, 0.0);
        std::vector<double> outputColor(alternateColorSpaceComponentCount, 0.0);

        auto outputIt = result.begin();
        for (auto it = buffer.begin(); it != buffer.end(); it = std::next(it, colorantCount))
        {
            std::copy(it, it + colorantCount, inputColor.begin());
            m_tintTransform->apply(inputColor.data(), inputColor.data() + inputColor.size(), outputColor.data(), outputColor.data() + outputColor.size());
            std::copy(outputColor.cbegin(), outputColor.cend(), outputIt);
            outputIt = std::next(outputIt, alternateColorSpaceComponentCount);
        }
        Q_ASSERT(outputIt == result.cend());
    }

    return result;
}

PDFColorSpacePointer PDFDeviceNColorSpace::createDeviceNColorSpace(const PDFDictionary* colorSpaceDictionary,
                                                                   const PDFDocument* document,
                                                                   const PDFICCProfileCache* iccProfileCache,
                                                                   const PDFArray* array,
                                                                   int recursion,
                                                                   std::set<QByteArray>& usedNames)
{
    Q_ASSERT(array->getCount() >= 4);

    PDFDocumentDataLoaderDecorator loader(document);
    std::vector<QByteArray> colorantNames = loader.readNameArray(array->getItem(1));

    if (colorantNames.empty())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid colorants for DeviceN color space."));
    }

    // Every other color space has at most four components, so no color space has more than PDFColor::MAXIMUM_SIZE of them
    // (also a common limit of implementations, ISO 32000-2, Annex C)
    if (colorantNames.size() > PDFColor::MAXIMUM_SIZE)
    {
        throw PDFException(PDFTranslationContext::tr("DeviceN color space has too many colorants (%1), at most %2 are supported.").arg(colorantNames.size()).arg(PDFColor::MAXIMUM_SIZE));
    }

    std::vector<ColorantInfo> colorants;
    colorants.resize(colorantNames.size());
    for (size_t i = 0; i < colorantNames.size(); ++i)
    {
        colorants[i].name = qMove(colorantNames[i]);
    }

    // Read alternate color space
    PDFColorSpacePointer alternateColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(array->getItem(2)), recursion, usedNames);
    if (!alternateColorSpace)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine alternate color space for DeviceN color space."));
    }

    PDFFunctionPtr tintTransform = PDFFunction::createFunction(document, array->getItem(3));
    if (!tintTransform)
    {
        throw PDFException(PDFTranslationContext::tr("Can't determine tint transform for DeviceN color space."));
    }

    Type type = Type::DeviceN;
    std::vector<QByteArray> colorantsPrintingOrder;
    PDFColorSpacePointer processColorSpace;
    std::vector<QByteArray> processColorSpaceComponents;

    // Now, check, if we have attributes, and if yes, then read them
    if (array->getCount() == 5)
    {
        const PDFObject& object = document->getObject(array->getItem(4));
        if (object.isDictionary())
        {
            const PDFDictionary* attributesDictionary = object.getDictionary();
            QByteArray subtype = loader.readNameFromDictionary(attributesDictionary, "Subtype");
            if (subtype == "NChannel")
            {
                type = Type::NChannel;
            }

            const PDFObject& colorantsObject = document->getObject(attributesDictionary->get("Colorants"));
            if (colorantsObject.isDictionary())
            {
                const PDFDictionary* colorantsDictionary = colorantsObject.getDictionary();

                // Separation color spaces for each colorant
                for (ColorantInfo& colorantInfo : colorants)
                {
                    if (colorantsDictionary->hasKey(colorantInfo.name))
                    {
                        colorantInfo.separationColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, document->getObject(colorantsDictionary->get(colorantInfo.name)), recursion, usedNames);
                    }
                }
            }

            const PDFObject& mixingHints = document->getObject(attributesDictionary->get("MixingHints"));
            if (mixingHints.isDictionary())
            {
                const PDFDictionary* mixingHintsDictionary = mixingHints.getDictionary();

                // Printing order
                colorantsPrintingOrder = loader.readNameArray(mixingHintsDictionary->get("PrintingOrder"));

                // Solidities
                const PDFObject& solidityObject = document->getObject(mixingHintsDictionary->get("Solidites"));
                if (solidityObject.isDictionary())
                {
                    const PDFDictionary* solidityDictionary = solidityObject.getDictionary();
                    const PDFReal defaultSolidity = loader.readNumberFromDictionary(solidityDictionary, "Default", 0.0);
                    for (ColorantInfo& colorantInfo : colorants)
                    {
                        colorantInfo.solidity = loader.readNumberFromDictionary(solidityDictionary, colorantInfo.name, defaultSolidity);
                    }
                }

                // Dot gain
                const PDFObject& dotGainObject = document->getObject(mixingHintsDictionary->get("DotGain"));
                if (dotGainObject.isDictionary())
                {
                    const PDFDictionary* dotGainDictionary = dotGainObject.getDictionary();
                    for (ColorantInfo& colorantInfo : colorants)
                    {
                        const PDFObject& dotGainFunctionObject = document->getObject(dotGainDictionary->get(colorantInfo.name));
                        if (!dotGainFunctionObject.isNull())
                        {
                            colorantInfo.dotGain = PDFFunction::createFunction(document, dotGainFunctionObject);
                        }
                    }
                }
            }

            // Process
            const PDFObject& processObject = document->getObject(attributesDictionary->get("Process"));
            if (processObject.isDictionary())
            {
                const PDFDictionary* processDictionary = processObject.getDictionary();
                const PDFObject& processColorSpaceObject = document->getObject(processDictionary->get("ColorSpace"));
                if (!processColorSpaceObject.isNull())
                {
                    processColorSpace = PDFAbstractColorSpace::createColorSpaceImpl(colorSpaceDictionary, document, iccProfileCache, processColorSpaceObject, recursion, usedNames);
                    processColorSpaceComponents = loader.readNameArrayFromDictionary(processDictionary, "Components");
                }
            }
        }
    }

    return PDFColorSpacePointer(new PDFDeviceNColorSpace(type, qMove(colorants), qMove(alternateColorSpace), qMove(processColorSpace), qMove(tintTransform), qMove(colorantsPrintingOrder), qMove(processColorSpaceComponents)));
}

}   // namespace pdf
