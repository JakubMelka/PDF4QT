// pdfimagescaling.cpp | Pdf4QtLibCore/sources/pdfimagescaling.cpp | rev 1.8.0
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

#include "pdfimagescaling.h"

#include <QtMath>
#include <QPaintDevice>

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <QColorSpace>

#ifdef PDF4QT_IMAGE_PROCESSING
#include "qimage_resize.h"
#endif

#include "pdfdbgheap.h"

namespace pdf
{

/// Unpack monochromatic samples, measure ink and interpolate colors.
class PDFImageScalingHelper
{
public:
    PDFImageScalingHelper() = delete;
    PDFImageScalingHelper(const PDFImageScalingHelper&) = delete;
    PDFImageScalingHelper& operator=(const PDFImageScalingHelper&) = delete;

    /// Returns the table, which unpacks a byte of a monochromatic image of the given bit
    /// order into the indicators of the given ink sample value
    /// \param isMostSignificantBitFirst Is the format Format_Mono (and not Format_MonoLSB)?
    /// \param inkSample Sample value, which is considered to be the ink
    static const std::array<std::array<uint8_t, 8>, 256>& getBitTable(bool isMostSignificantBitFirst, int inkSample);

    /// Unpacks a single row of a monochromatic image into the ink indicators (0 or 255)
    /// \param scanLine Scan line of the source image
    /// \param width Width of the image in pixels
    /// \param table Unpacking table \sa getBitTable
    /// \param output Output buffer of the size of the width
    static void unpackMonochromeRow(const uchar* scanLine,
                                    int width,
                                    const std::array<std::array<uint8_t, 8>, 256>& table,
                                    uint8_t* output);

    /// Counts the samples of the value one in a monochromatic image. The padding bits at the
    /// end of the rows are masked out, so they are not counted.
    /// \param image Monochromatic image
    /// \param isMostSignificantBitFirst Is the format Format_Mono (and not Format_MonoLSB)?
    static qint64 countSetSamples(const QImage& image, bool isMostSignificantBitFirst);

    /// Counts the opaque pixels of a stencil mask and returns the color of the first of them
    /// in \p opaqueColor (which is left intact, when the mask is fully transparent).
    /// \param image Stencil mask
    /// \param opaqueColor Color of the opaque pixels
    static qint64 countOpaquePixels(const QImage& image, QRgb& opaqueColor);

    /// Returns true, if the color is a neutral (gray) one
    /// \param color Color
    static bool isNeutralColor(QRgb color);

    /// Interpolates between the two channel values using the given factor from the range
    /// <0, 1>. The result is always a valid channel value, so it needs no clamping.
    /// \param from Channel value of the factor zero
    /// \param to Channel value of the factor one
    /// \param factor Interpolation factor
    static int interpolateChannel(int from, int to, double factor);

    /// Returns true, if the paint device shows the drawing in its pixels. Printers, pictures
    /// and the devices of an unknown type (a pdf writer, an svg generator) store the drawing
    /// into a document instead.
    /// \param paintDevice Paint device
    static bool isRasterPaintDevice(const QPaintDevice* paintDevice);

};

/// Creates the table, which unpacks a single byte of a monochromatic image into eight ink
/// indicators. The function is immediate and it is deliberately kept outside of
/// \p PDFImageScalingHelper - it is evaluated by the compiler only, and a member function
/// would still be emitted into the binary (and reported as an uncovered one) by some of
/// the compilers.
/// \param isMostSignificantBitFirst Is the format Format_Mono (and not Format_MonoLSB)?
/// \param inkSample Sample value, which is considered to be the ink
static consteval std::array<std::array<uint8_t, 8>, 256> createImageScalingBitTable(bool isMostSignificantBitFirst, int inkSample)
{
    std::array<std::array<uint8_t, 8>, 256> table = { };

    for (int byteValue = 0; byteValue < 256; ++byteValue)
    {
        for (int bit = 0; bit < 8; ++bit)
        {
            const int shift = isMostSignificantBitFirst ? (7 - bit) : bit;
            const int sample = (byteValue >> shift) & 1;
            table[size_t(byteValue)][size_t(bit)] = (sample == inkSample) ? uint8_t(255) : uint8_t(0);
        }
    }

    return table;
}

const std::array<std::array<uint8_t, 8>, 256>& PDFImageScalingHelper::getBitTable(bool isMostSignificantBitFirst, int inkSample)
{
    // The tables are built by the compiler, so they need no initialization at the run time
    static constexpr std::array<std::array<uint8_t, 8>, 256> tableMsbInk0 = createImageScalingBitTable(true, 0);
    static constexpr std::array<std::array<uint8_t, 8>, 256> tableMsbInk1 = createImageScalingBitTable(true, 1);
    static constexpr std::array<std::array<uint8_t, 8>, 256> tableLsbInk0 = createImageScalingBitTable(false, 0);
    static constexpr std::array<std::array<uint8_t, 8>, 256> tableLsbInk1 = createImageScalingBitTable(false, 1);

    if (isMostSignificantBitFirst)
    {
        return (inkSample == 0) ? tableMsbInk0 : tableMsbInk1;
    }

    return (inkSample == 0) ? tableLsbInk0 : tableLsbInk1;
}

void PDFImageScalingHelper::unpackMonochromeRow(const uchar* scanLine,
                                                int width,
                                                const std::array<std::array<uint8_t, 8>, 256>& table,
                                                uint8_t* output)
{
    const int fullByteCount = width / 8;
    const int remainingBitCount = width % 8;

    for (int i = 0; i < fullByteCount; ++i)
    {
        std::memcpy(output + ptrdiff_t(i) * 8, table[scanLine[i]].data(), 8);
    }

    if (remainingBitCount > 0)
    {
        std::memcpy(output + ptrdiff_t(fullByteCount) * 8, table[scanLine[fullByteCount]].data(), size_t(remainingBitCount));
    }
}

qint64 PDFImageScalingHelper::countSetSamples(const QImage& image, bool isMostSignificantBitFirst)
{
    const int width = image.width();
    const int height = image.height();
    const int fullByteCount = width / 8;
    const int remainingBitCount = width % 8;

    uchar mask = 0;
    if (remainingBitCount > 0)
    {
        const int value = isMostSignificantBitFirst ? (0xFF << (8 - remainingBitCount)) : (0xFF >> (8 - remainingBitCount));
        mask = static_cast<uchar>(value & 0xFF);
    }

    qint64 count = 0;

    for (int y = 0; y < height; ++y)
    {
        const uchar* scanLine = image.constScanLine(y);

        for (int i = 0; i < fullByteCount; ++i)
        {
            count += std::popcount(static_cast<unsigned char>(scanLine[i]));
        }

        if (remainingBitCount > 0)
        {
            count += std::popcount(static_cast<unsigned char>(scanLine[fullByteCount] & mask));
        }
    }

    return count;
}

qint64 PDFImageScalingHelper::countOpaquePixels(const QImage& image, QRgb& opaqueColor)
{
    qint64 count = 0;
    bool hasOpaqueColor = false;

    for (int y = 0; y < image.height(); ++y)
    {
        const QRgb* scanLine = reinterpret_cast<const QRgb*>(image.constScanLine(y));

        for (int x = 0; x < image.width(); ++x)
        {
            if (qAlpha(scanLine[x]) == 255)
            {
                ++count;

                if (!hasOpaqueColor)
                {
                    opaqueColor = scanLine[x];
                    hasOpaqueColor = true;
                }
            }
        }
    }

    return count;
}

bool PDFImageScalingHelper::isNeutralColor(QRgb color)
{
    return qRed(color) == qGreen(color) && qGreen(color) == qBlue(color);
}

int PDFImageScalingHelper::interpolateChannel(int from, int to, double factor)
{
    Q_ASSERT(factor >= 0.0 && factor <= 1.0);

    const int result = qRound(double(from) + (double(to) - double(from)) * factor);
    Q_ASSERT(result >= 0 && result <= 255);

    return result;
}

bool PDFImageScalingHelper::isRasterPaintDevice(const QPaintDevice* paintDevice)
{
    if (!paintDevice)
    {
        return false;
    }

    switch (paintDevice->devType())
    {
        case QInternal::Widget:
        case QInternal::Pixmap:
        case QInternal::Image:
        case QInternal::Pbuffer:
        case QInternal::FramebufferObject:
        case QInternal::CustomRaster:
        case QInternal::PaintBuffer:
        case QInternal::OpenGL:
            return true;

        default:
            break;
    }

    return false;
}

PDFImageScaling::ImageType PDFImageScaling::getImageType(const QImage& image)
{
    if (image.isNull())
    {
        return ImageType::Generic;
    }

    switch (image.format())
    {
        case QImage::Format_Mono:
        case QImage::Format_MonoLSB:
        {
            const QList<QRgb> colorTable = image.colorTable();

            if (colorTable.size() != 2 ||
                colorTable[0] == colorTable[1] ||
                qAlpha(colorTable[0]) != 255 ||
                qAlpha(colorTable[1]) != 255)
            {
                return ImageType::Generic;
            }

            return ImageType::Monochrome;
        }

        case QImage::Format_ARGB32:
        case QImage::Format_ARGB32_Premultiplied:
        {
            // Jakub Melka: a stencil mask (an image with the entry ImageMask in its
            // dictionary) is decoded into the alpha channel and then it is colorized by the
            // current filling color, so it never becomes a monochromatic image. It is still
            // a bitonal image - the coverage is carried by the binary alpha channel instead
            // of by the samples. Detect it by the fact, that each pixel is either fully
            // transparent, or it has one and the same opaque color.
            bool hasOpaquePixel = false;
            bool hasTransparentPixel = false;
            QRgb opaqueColor = 0;

            for (int y = 0; y < image.height(); ++y)
            {
                const QRgb* scanLine = reinterpret_cast<const QRgb*>(image.constScanLine(y));

                for (int x = 0; x < image.width(); ++x)
                {
                    const QRgb pixel = scanLine[x];
                    const int alpha = qAlpha(pixel);

                    if (alpha == 0)
                    {
                        hasTransparentPixel = true;
                        continue;
                    }

                    if (alpha != 255)
                    {
                        return ImageType::Generic;
                    }

                    if (!hasOpaquePixel)
                    {
                        hasOpaquePixel = true;
                        opaqueColor = pixel;
                    }
                    else if (pixel != opaqueColor)
                    {
                        return ImageType::Generic;
                    }
                }
            }

            return (hasOpaquePixel && hasTransparentPixel) ? ImageType::StencilMask : ImageType::Generic;
        }

        default:
            break;
    }

    return ImageType::Generic;
}

bool PDFImageScaling::isDownscalingEnabled(const QPaintDevice* paintDevice, ImageType imageType, bool isSmoothImagesEnabled)
{
    Q_UNUSED(imageType);
    Q_UNUSED(isSmoothImagesEnabled);
    return PDFImageScalingHelper::isRasterPaintDevice(paintDevice);
}

static QSize mappedImageSize(QSize imageSize, const QTransform& deviceTransform)
{
    if (imageSize.isEmpty() || !deviceTransform.isAffine())
    {
        return QSize();
    }

    // Vectors, to which the unit vectors of the image are mapped by the device transform
    const qreal mappedWidth = std::hypot(deviceTransform.m11(), deviceTransform.m12());
    const qreal mappedHeight = std::hypot(deviceTransform.m21(), deviceTransform.m22());

    if (!(mappedWidth > 0.0) || !(mappedHeight > 0.0) ||
        mappedWidth > std::numeric_limits<int>::max() || mappedHeight > std::numeric_limits<int>::max())
    {
        return QSize();
    }

    // Pre-filter only when the mapped image is a rectangle, i.e.
    // the mapped vectors are orthogonal. Test it by their dot product, relatively to their
    // lengths - a matrix, which is a product of several matrices, is never exactly
    // orthogonal. Mirrored transformations are accepted, only skewed ones are rejected.
    const qreal dotProduct = deviceTransform.m11() * deviceTransform.m21() + deviceTransform.m12() * deviceTransform.m22();
    if (std::abs(dotProduct) > PDFImageScaling::ORTHOGONALITY_TOLERANCE * mappedWidth * mappedHeight)
    {
        return QSize();
    }

    return QSize(qMax(1, int(mappedWidth)), qMax(1, int(mappedHeight)));
}

QSize PDFImageScaling::getDownscaledSize(QSize imageSize, const QTransform& deviceTransform)
{
    const QSize size = mappedImageSize(imageSize, deviceTransform);
    if (size.isEmpty() || qint64(size.width()) * size.height() >= qint64(imageSize.width()) * imageSize.height())
    {
        return {};
    }
    return size.boundedTo(imageSize);
}

QSize PDFImageScaling::getRasterSize(QSize imageSize, const QTransform& deviceTransform, const QPaintDevice* device)
{
    if (!PDFImageScalingHelper::isRasterPaintDevice(device))
    {
        return {};
    }

    const QSize size = mappedImageSize(imageSize, deviceTransform);
    // At extreme zoom the visible clip can be a tiny fraction of a page. Avoid
    // allocating an entire enlarged bitmap for it. The painter filters the clip.
    constexpr qint64 maxPixels = 16 * 1024 * 1024;
    constexpr int maxAxis = 32768;
    if (size == imageSize || size.width() > maxAxis || size.height() > maxAxis ||
        qint64(size.width()) * size.height() > maxPixels)
    {
        return {};
    }
    return size;
}

QImage PDFImageScaling::resize(const QImage& image, QSize targetSize, Filter filter)
{
    if (image.isNull() || targetSize.isEmpty())
    {
        return {};
    }
    if (image.size() == targetSize)
    {
        return image;
    }

    QImage source = image;
    const bool alphaOnly = image.format() == QImage::Format_Alpha8;
    if (alphaOnly)
    {
        // Expose the single channel without converting opacity to RGB or detaching the source.
        source = QImage(image.constBits(), image.width(), image.height(), image.bytesPerLine(), QImage::Format_Grayscale8);
    }
    else if (image.format() == QImage::Format_Indexed8 || image.depth() == 1 ||
             image.format() == QImage::Format_RGBX8888 || image.format() == QImage::Format_BGR888 ||
             image.format() == QImage::Format_RGB16)
    {
        // Filter color values, never palette indices or individual packed bits.
        source = image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    }
    if (source.isNull())
    {
        return {};
    }

    QImage result;
#ifdef PDF4QT_IMAGE_PROCESSING
    const auto view = ImageProcessing::imageView<true>(source);
    if (view.data && view.bytesPerChannel == 1 && ImageProcessing::detectedSimdLevel())
    {
        ImageProcessing::ResizeKernel kernel = ImageProcessing::ResizeKernel::Auto;
        switch (filter)
        {
            case Filter::Auto: break;
            case Filter::CatmullRom: kernel = ImageProcessing::ResizeKernel::CatmullRom; break;
            case Filter::Lanczos3: kernel = ImageProcessing::ResizeKernel::Lanczos3; break;
            case Filter::Area: kernel = ImageProcessing::ResizeKernel::Area; break;
        }
        result = QImage(targetSize, ImageProcessing::premultipliedFormat(source.format()));
        if (result.isNull())
        {
            return {};
        }
        try
        {
            // The PDF rasterizer already schedules workers. Use the serial callback default.
            if (!ImageProcessing::resize(result, source, {}, {}, kernel))
            {
                result = {};
            }
        }
        catch (const std::bad_alloc&)
        {
            return {};
        }
        catch (const std::length_error&)
        {
            return {};
        }
    }
#else
    Q_UNUSED(filter);
#endif
    if (result.isNull() && source.format() == QImage::Format_Grayscale8)
    {
        // Qt rounds each 8-bit pass down. Keep fractional mask coverage through
        // both passes when the CPU does not have a supported SIMD kernel.
        result = source.convertToFormat(QImage::Format_Grayscale16)
                       .scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                       .convertToFormat(QImage::Format_Grayscale8);
        if (result.isNull())
        {
            return {};
        }
    }
    if (result.isNull())
    {
        // Keep high-precision samples intact, and support CPUs without a SIMD kernel.
        result = source.scaled(targetSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    if (result.isNull())
    {
        return {};
    }
    if (alphaOnly && !result.reinterpretAsFormat(QImage::Format_Alpha8))
    {
        return {};
    }
    result.setDevicePixelRatio(image.devicePixelRatio());
    result.setDotsPerMeterX(image.dotsPerMeterX());
    result.setDotsPerMeterY(image.dotsPerMeterY());
    result.setColorSpace(image.colorSpace());
    return result;
}

QImage PDFImageScaling::scaleDown(const QImage& image, QSize targetSize, ImageType imageType)
{
    if (image.isNull() || targetSize.isEmpty())
    {
        return QImage();
    }

    if (isBitonal(imageType) && targetSize.width() <= image.width() && targetSize.height() <= image.height())
    {
        QImage scaledImage = scaleDownBitonal(image, targetSize, imageType);
        if (!scaledImage.isNull())
        {
            return scaledImage;
        }
    }

    return resize(image, targetSize);
}

QImage PDFImageScaling::scaleDownBitonal(const QImage& image,
                                         QSize targetSize,
                                         ImageType imageType,
                                         PDFReal inkGamma)
{
    const int sourceWidth = image.width();
    const int sourceHeight = image.height();
    const int targetWidth = targetSize.width();
    const int targetHeight = targetSize.height();

    if (targetWidth <= 0 || targetHeight <= 0 || targetWidth > sourceWidth || targetHeight > sourceHeight)
    {
        return QImage();
    }

    // Jakub Melka: verify only the properties, which are cheap to verify. Scanning all the
    // pixels again (as getImageType does for the stencil masks) would double the cost of the
    // scaling; the type of the image is determined once, when the image is created.
    const bool isMonochrome = (imageType == ImageType::Monochrome);
    const bool isMostSignificantBitFirst = (image.format() == QImage::Format_Mono);

    QRgb inkColor = qRgb(0, 0, 0);
    QRgb paperColor = qRgb(255, 255, 255);
    int inkSample = 1;
    qint64 inkSampleCount = 0;

    if (isMonochrome)
    {
        const QList<QRgb> colorTable = image.colorTable();

        if ((!isMostSignificantBitFirst && image.format() != QImage::Format_MonoLSB) ||
            colorTable.size() != 2 ||
            colorTable[0] == colorTable[1] ||
            qAlpha(colorTable[0]) != 255 ||
            qAlpha(colorTable[1]) != 255)
        {
            return QImage();
        }

        const qint64 setSampleCount = PDFImageScalingHelper::countSetSamples(image, isMostSignificantBitFirst);
        const qint64 totalSampleCount = qint64(sourceWidth) * qint64(sourceHeight);

        // Jakub Melka: the ink is the minority sample value, not the darker color of the
        // color table. The inverted colors mode inverts the samples of the image and it
        // leaves the color table intact, so in the dark mode the glyphs are drawn by the
        // lighter color; treating the darker color as the ink would erode them.
        inkSample = (2 * setSampleCount <= totalSampleCount) ? 1 : 0;
        inkSampleCount = (inkSample == 1) ? setSampleCount : totalSampleCount - setSampleCount;
        inkColor = colorTable[inkSample];
        paperColor = colorTable[1 - inkSample];
    }
    else if (imageType != ImageType::StencilMask ||
             (image.format() != QImage::Format_ARGB32 && image.format() != QImage::Format_ARGB32_Premultiplied))
    {
        return QImage();
    }
    else
    {
        // The ink of a stencil mask is always its opaque part
        inkSampleCount = PDFImageScalingHelper::countOpaquePixels(image, inkColor);
    }

    const double scaleX = double(sourceWidth) / double(targetWidth);
    const double scaleY = double(sourceHeight) / double(targetHeight);
    const double shrinkFactor = qMax(scaleX, scaleY);
    const double inkFraction = double(inkSampleCount) / (double(sourceWidth) * double(sourceHeight));

    // Apply the stem darkening curve only to an ink on a paper, and only to an image, which
    // is actually being shrunk - at the shrink factor 1.0 the curve is an identity and it
    // reaches its full strength at the shrink factor 2.0.
    double gamma = 1.0;
    if (inkFraction <= MAXIMUM_INK_FRACTION_FOR_DARKENING)
    {
        gamma = 1.0 - (1.0 - inkGamma) * qBound(0.0, shrinkFactor - 1.0, 1.0);
    }

    const bool isGrayscaleOutput = isMonochrome &&
                                   PDFImageScalingHelper::isNeutralColor(inkColor) &&
                                   PDFImageScalingHelper::isNeutralColor(paperColor);
    const QImage::Format outputFormat = isMonochrome ? (isGrayscaleOutput ? QImage::Format_Grayscale8 : QImage::Format_RGB32)
                                                     : QImage::Format_ARGB32_Premultiplied;

    QImage result(targetSize, outputFormat);
    if (result.isNull())
    {
        // The image cannot be allocated
        return QImage();
    }

    // Lookup table of the coverage transfer curve, which converts the ink coverage of a
    // destination pixel to its color
    std::array<uint8_t, COVERAGE_LUT_SIZE> grayscaleLookupTable = { };
    std::array<QRgb, COVERAGE_LUT_SIZE> colorLookupTable = { };

    for (int i = 0; i < COVERAGE_LUT_SIZE; ++i)
    {
        const double coverage = double(i) / double(COVERAGE_LUT_SIZE - 1);
        const double transferredCoverage = (gamma != 1.0) ? std::pow(coverage, gamma) : coverage;

        if (isGrayscaleOutput)
        {
            grayscaleLookupTable[size_t(i)] = static_cast<uint8_t>(PDFImageScalingHelper::interpolateChannel(qRed(paperColor), qRed(inkColor), transferredCoverage));
        }
        else if (isMonochrome)
        {
            colorLookupTable[size_t(i)] = qRgb(PDFImageScalingHelper::interpolateChannel(qRed(paperColor), qRed(inkColor), transferredCoverage),
                                               PDFImageScalingHelper::interpolateChannel(qGreen(paperColor), qGreen(inkColor), transferredCoverage),
                                               PDFImageScalingHelper::interpolateChannel(qBlue(paperColor), qBlue(inkColor), transferredCoverage));
        }
        else
        {
            // The output of a stencil mask is premultiplied, so all of the channels are
            // multiplied by the coverage
            colorLookupTable[size_t(i)] = qRgba(PDFImageScalingHelper::interpolateChannel(0, qRed(inkColor), transferredCoverage),
                                                PDFImageScalingHelper::interpolateChannel(0, qGreen(inkColor), transferredCoverage),
                                                PDFImageScalingHelper::interpolateChannel(0, qBlue(inkColor), transferredCoverage),
                                                PDFImageScalingHelper::interpolateChannel(0, 255, transferredCoverage));
        }
    }

    // The library consumes unpacked samples. Area filtering the ink channel
    // preserves fractional stroke coverage independently of palette polarity.
    QImage ink(image.size(), QImage::Format_Grayscale8);
    if (ink.isNull())
    {
        return {};
    }
    const auto& bitTable = PDFImageScalingHelper::getBitTable(isMostSignificantBitFirst, inkSample);
    for (int row = 0; row < sourceHeight; ++row)
    {
        uchar* samples = ink.scanLine(row);
        if (isMonochrome)
        {
            PDFImageScalingHelper::unpackMonochromeRow(image.constScanLine(row), sourceWidth, bitTable, samples);
        }
        else
        {
            const QRgb* pixels = reinterpret_cast<const QRgb*>(image.constScanLine(row));
            for (int x = 0; x < sourceWidth; ++x)
            {
                samples[x] = qAlpha(pixels[x]);
            }
        }
    }

    const QImage coverage = resize(ink, targetSize, Filter::Area);
    if (coverage.isNull())
    {
        return {};
    }
    for (int targetRow = 0; targetRow < targetHeight; ++targetRow)
    {
        const uchar* indices = coverage.constScanLine(targetRow);
        uchar* outputScanLine = result.scanLine(targetRow);
        QRgb* outputColorScanLine = reinterpret_cast<QRgb*>(outputScanLine);
        for (int targetColumn = 0; targetColumn < targetWidth; ++targetColumn)
        {
            const int index = indices[targetColumn];
            if (isGrayscaleOutput)
            {
                outputScanLine[targetColumn] = grayscaleLookupTable[size_t(index)];
            }
            else
            {
                outputColorScanLine[targetColumn] = colorLookupTable[size_t(index)];
            }
        }
    }

    result.setDevicePixelRatio(image.devicePixelRatio());
    result.setDotsPerMeterX(image.dotsPerMeterX());
    result.setDotsPerMeterY(image.dotsPerMeterY());
    return result;
}

void PDFScaledImageCache::beginDrawingPass()
{
    if (m_passDepth++ == 0)
    {
        ++m_currentPassId;
    }
}

void PDFScaledImageCache::endDrawingPass()
{
    Q_ASSERT(m_passDepth > 0);

    if (--m_passDepth > 0)
    {
        return;
    }

    for (auto it = m_entries.begin(); it != m_entries.end();)
    {
        if (m_currentPassId - it->second.lastUsedPassId > MAXIMUM_PASS_AGE)
        {
            m_memoryConsumptionEstimate -= it->second.memoryConsumption;
            it = m_entries.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

QImage PDFScaledImageCache::getScaledImage(const QImage& image, QSize targetSize, PDFImageScaling::ImageType imageType)
{
    const bool isCacheable = m_passDepth > 0 &&
                             qint64(image.width()) * qint64(image.height()) >= qint64(MINIMUM_SOURCE_PIXELS);

    if (!isCacheable)
    {
        return PDFImageScaling::scaleDown(image, targetSize, imageType);
    }

    Key key;
    key.imageCacheKey = image.cacheKey();
    key.width = targetSize.width();
    key.height = targetSize.height();

    auto it = m_entries.find(key);
    if (it != m_entries.cend())
    {
        it->second.lastUsedPassId = m_currentPassId;
        return it->second.image;
    }

    QImage scaledImage = PDFImageScaling::scaleDown(image, targetSize, imageType);
    // A zoomed page can contain several large pictures. Bound their combined
    // cache cost while retaining the existing pass-based eviction policy.
    constexpr qint64 maxCacheBytes = 128 * 1024 * 1024;
    if (scaledImage.isNull() || scaledImage.sizeInBytes() > maxCacheBytes - m_memoryConsumptionEstimate)
    {
        return scaledImage;
    }

    Entry entry;
    entry.image = scaledImage;
    entry.lastUsedPassId = m_currentPassId;
    entry.memoryConsumption = scaledImage.sizeInBytes();

    m_memoryConsumptionEstimate += entry.memoryConsumption;
    m_entries[key] = std::move(entry);

    return scaledImage;
}

void PDFScaledImageCache::clear()
{
    m_entries.clear();
    m_memoryConsumptionEstimate = 0;
}

}   // namespace pdf
