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

// Edit Content, stage E3: the sources of new images. The contract is the head of pdfcontentimages.h.

#include "pdfcontentimages.h"

#include "pdfcontenteditsession.h"
#include "pdfimagepagefactory.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPixelFormat>
#include <QTextStream>
#include <QXmlStreamReader>

#include <cmath>
#include <cstring>
#include <limits>

namespace pdf
{

/// What the walk of the boxes of a JPEG 2000 file found (pdfcontentimages.h, item 4)
class PDFContentImageFactoryJp2Info
{
public:
    bool isJp2 = false;             ///< The data begin with the signature box of JP2
    bool isCodestream = false;      ///< The data are a raw codestream (FF 4F FF 51)
    bool isPassThrough = false;     ///< The file can be written unchanged with /JPXDecode
    int width = 0;                  ///< Of the ihdr box
    int height = 0;
    QPointF resolution;             ///< Of the box resd, else resc (dots per inch; 0: none)
};

/// Helpers of the sources of the images
class PDFContentImageFactoryHelper
{
public:
    PDFContentImageFactoryHelper() = delete;

    /// The bytes read of the start of the data to tell an SVG (isSvg)
    static constexpr qsizetype SVG_DETECTION_LENGTH = 4096;

    /// The bytes searched for the signature of a PDF ("%PDF-" in the first 1024 bytes, ISO 32000-2, 7.5.2)
    static constexpr qsizetype PDF_DETECTION_LENGTH = 1024;

    static quint32 readBigEndian32(const QByteArray& data, qint64 offset)
    {
        return (quint32(uchar(data[offset])) << 24) | (quint32(uchar(data[offset + 1])) << 16) | (quint32(uchar(data[offset + 2])) << 8) | quint32(uchar(data[offset + 3]));
    }

    static quint16 readBigEndian16(const QByteArray& data, qint64 offset)
    {
        return quint16((quint32(uchar(data[offset])) << 8) | quint32(uchar(data[offset + 1])));
    }

    /// The data are a PDF file
    static bool isPdf(const QByteArray& data)
    {
        return data.left(PDF_DETECTION_LENGTH).contains("%PDF-");
    }

    /// The detector of the image plugin of Qt (qsvgdocument.cpp, hasSvgHeader), word by word: the text of the bytes
    /// (QTextStream: the encoding of a byte order mark, else UTF-8), trimmed, begins with "<svg" or "<!DOCTYPE svg", or
    /// begins with "<?xml" or "<!--" and contains one of the two anywhere
    static bool hasSvgHeader(const QByteArray& head)
    {
        QTextStream stream(head);
        const QString text = stream.readAll();
        const QStringView trimmed = QStringView(text).trimmed();
        if (trimmed.startsWith(QLatin1String("<svg")) || trimmed.startsWith(QLatin1String("<!DOCTYPE svg")))
        {
            return true;
        }
        return (trimmed.startsWith(QLatin1String("<?xml")) || trimmed.startsWith(QLatin1String("<!--"))) &&
               (trimmed.contains(QLatin1String("<!DOCTYPE svg")) || trimmed.contains(QLatin1String("<svg")));
    }

    /// The resolution box resc or resd of JPEG 2000 (ISO/IEC 15444-1, I.5.3.7.1, I.5.3.7.2): VR_N, VR_D, HR_N, HR_D
    /// (2 bytes each), VR_E, HR_E (signed bytes); grid points per meter = N / D x 10^E, as dots per inch (x 0.0254).
    /// \returns (horizontal, vertical) dots per inch; (0, 0) for a box, which does not fit or divides by 0
    static QPointF readJp2Resolution(const QByteArray& data, qint64 contentBegin, qint64 contentEnd)
    {
        if (contentEnd - contentBegin < 10)
        {
            return QPointF();
        }
        const double verticalDenominator = readBigEndian16(data, contentBegin + 2);
        const double horizontalDenominator = readBigEndian16(data, contentBegin + 6);
        if (verticalDenominator == 0.0 || horizontalDenominator == 0.0)
        {
            return QPointF();
        }
        const double vertical = readBigEndian16(data, contentBegin) / verticalDenominator * std::pow(10.0, double(qint8(data[contentBegin + 8])));
        const double horizontal = readBigEndian16(data, contentBegin + 4) / horizontalDenominator * std::pow(10.0, double(qint8(data[contentBegin + 9])));
        return QPointF(horizontal * 0.0254, vertical * 0.0254);
    }

    /// The marker SIZ at the start of a codestream box (ISO/IEC 15444-1, A.5.1): SOC FF4F, SIZ FF51, Lsiz, Rsiz, Xsiz,
    /// Ysiz, XOsiz, YOsiz, XTsiz, YTsiz, XTOsiz, YTOsiz (4 bytes each from Xsiz), Csiz, then Ssiz, XRsiz, YRsiz of each
    /// component. It agrees with the image header box: the reference grid minus its offset is /Width x /Height (7.4.9:
    /// "Width and Height shall match ... the JPEG2000 data"), Csiz is NC, and with a bit depth in ihdr each Ssiz is it.
    static bool isCodestreamConsistent(const QByteArray& data, qint64 contentBegin, qint64 contentEnd, qint64 width, qint64 height, int components, int bitsPerComponent)
    {
        const qint64 length = contentEnd - contentBegin;
        if (length < 42 || readBigEndian16(data, contentBegin) != 0xFF4F || readBigEndian16(data, contentBegin + 2) != 0xFF51)
        {
            return false;
        }
        const qint64 segmentLength = readBigEndian16(data, contentBegin + 4);
        const qint64 componentCount = readBigEndian16(data, contentBegin + 40);
        if (segmentLength < 41 || 4 + segmentLength > length || componentCount != components || 38 + 3 * componentCount != segmentLength)
        {
            return false;
        }

        const qint64 gridWidth = qint64(readBigEndian32(data, contentBegin + 8)) - qint64(readBigEndian32(data, contentBegin + 16));
        const qint64 gridHeight = qint64(readBigEndian32(data, contentBegin + 12)) - qint64(readBigEndian32(data, contentBegin + 20));
        if (gridWidth != width || gridHeight != height)
        {
            return false;
        }

        // Ssiz: the bit depth - 1 in the low 7 bits, the sign in the high bit (A.5.1), as the BPC of ihdr
        for (qint64 i = 0; i < componentCount; ++i)
        {
            if (int(uchar(data[contentBegin + 42 + 3 * i])) != bitsPerComponent)
            {
                return false;
            }
        }
        return true;
    }

    /// One box of a JPEG 2000 file (ISO/IEC 15444-1, I.4) inside of [position, limit): its type, the start of its
    /// content and its end. A length 0 is "to the limit", a length 1 is a 64-bit length behind the type. The length is
    /// checked against the rest of the data before the box is entered.
    /// \returns false for a box, which does not fit (shorter than its header, longer than the rest)
    static bool readBox(const QByteArray& data, qint64 position, qint64 limit, QByteArray* type, qint64* contentBegin, qint64* boxEnd)
    {
        if (limit - position < 8)
        {
            return false;
        }

        quint64 length = readBigEndian32(data, position);
        *type = data.mid(position + 4, 4);
        qint64 headerLength = 8;
        if (length == 1)
        {
            if (limit - position < 16)
            {
                return false;
            }
            length = (quint64(readBigEndian32(data, position + 8)) << 32) | quint64(readBigEndian32(data, position + 12));
            headerLength = 16;
        }
        else if (length == 0)
        {
            length = quint64(limit - position);
        }

        // Compared without a conversion to a signed number: a 64-bit length of 2^63 is longer than any rest
        if (length < quint64(headerLength) || length > quint64(limit - position))
        {
            return false;
        }

        *contentBegin = position + headerLength;
        *boxEnd = position + qint64(length);
        return true;
    }

    /// The walk of the boxes of a JP2 file: the boxes of the top level and of jp2h, at most MAXIMUM_JP2_BOXES of them
    /// together, without recursion (the boxes of a box of jp2h are not entered)
    static PDFContentImageFactoryJp2Info readJp2(const QByteArray& data)
    {
        PDFContentImageFactoryJp2Info info;

        if (data.size() >= 4 && uchar(data[0]) == 0xFF && uchar(data[1]) == 0x4F && uchar(data[2]) == 0xFF && uchar(data[3]) == 0x51)
        {
            info.isCodestream = true;
            return info;
        }

        static const uchar signature[12] = { 0x00, 0x00, 0x00, 0x0C, 0x6A, 0x50, 0x20, 0x20, 0x0D, 0x0A, 0x87, 0x0A };
        if (data.size() < 12 || std::memcmp(data.constData(), signature, sizeof(signature)) != 0)
        {
            return info;
        }
        info.isJp2 = true;

        int boxCount = 1;
        bool hasFileType = false;
        bool hasImageHeader = false;
        bool hasColor = false;
        int codestreamCount = 0;
        bool isCodestreamValid = false;
        bool isRefused = false;
        qint64 width = 0;
        qint64 height = 0;
        int components = 0;
        int bitsPerComponent = 0;
        QPointF captureResolution;
        QPointF displayResolution;

        const qint64 end = data.size();
        qint64 position = 12;
        while (position < end && !isRefused)
        {
            QByteArray type;
            qint64 contentBegin = 0;
            qint64 boxEnd = 0;
            if (++boxCount > PDFContentImageFactory::MAXIMUM_JP2_BOXES || !readBox(data, position, end, &type, &contentBegin, &boxEnd))
            {
                isRefused = true;
                break;
            }

            // The second box is the file type box (ISO/IEC 15444-1, I.5.2)
            if (boxCount == 2 && type != "ftyp")
            {
                isRefused = true;
                break;
            }

            if (type == "ftyp")
            {
                // BR, MinV (4 bytes each), the compatibility list CL of 4-byte entries: a JP2 file has "jp2 " there
                // (I.5.2); a JPX file, which a JP2 reader cannot read, has not
                const qint64 contentLength = boxEnd - contentBegin;
                if (contentLength < 8 || (contentLength - 8) % 4 != 0)
                {
                    isRefused = true;
                    break;
                }
                for (qint64 entry = contentBegin + 8; entry < boxEnd; entry += 4)
                {
                    hasFileType = hasFileType || data.mid(entry, 4) == "jp2 ";
                }
            }
            else if (type == "jp2c")
            {
                // One codestream, after the header (I.5.4): its marker SIZ agrees with ihdr (7.4.9)
                isCodestreamValid = ++codestreamCount == 1 && hasImageHeader &&
                                    isCodestreamConsistent(data, contentBegin, boxEnd, width, height, components, bitsPerComponent);
            }
            else if (type == "ftbl")
            {
                // A fragment table: the codestream lies in other places or files (JPX, ISO/IEC 15444-2, M.11.3)
                isRefused = true;
                break;
            }
            else if (type == "jp2h")
            {
                // The boxes of the header (I.5.3), one level
                qint64 headerPosition = contentBegin;
                while (headerPosition < boxEnd && !isRefused)
                {
                    QByteArray headerType;
                    qint64 headerContent = 0;
                    qint64 headerEnd = 0;
                    if (++boxCount > PDFContentImageFactory::MAXIMUM_JP2_BOXES || !readBox(data, headerPosition, boxEnd, &headerType, &headerContent, &headerEnd))
                    {
                        isRefused = true;
                        break;
                    }

                    const qint64 contentLength = headerEnd - headerContent;
                    if (headerType == "ihdr")
                    {
                        // HEIGHT, WIDTH (4 bytes each), NC, BPC, C, UnkC, IPR: 14 bytes (I.5.3.1)
                        if (contentLength < 14 || hasImageHeader)
                        {
                            isRefused = true;
                            break;
                        }
                        hasImageHeader = true;
                        height = readBigEndian32(data, headerContent);
                        width = readBigEndian32(data, headerContent + 4);
                        components = readBigEndian16(data, headerContent + 8);
                        bitsPerComponent = uchar(data[headerContent + 10]);

                        // The components of a color space of PDF (7.4.9: 1, 3 or 4 ordinary channels), one bit depth
                        // for all of them (not 0xFF: varying depths of a bpcc box) of 1 ... 38 bits, the compression
                        // type 7 (I.5.3.1)
                        const int bits = (bitsPerComponent & 0x7F) + 1;
                        if ((components != 1 && components != 3 && components != 4) || bitsPerComponent == 0xFF || bits > 38 || uchar(data[headerContent + 11]) != 7)
                        {
                            isRefused = true;
                            break;
                        }
                    }
                    else if (headerType == "colr")
                    {
                        // METH, PREC, APPROX, then the enumerated color space (METH 1) or a restricted ICC profile
                        // (METH 2) (I.5.3.3); the first one counts (a JP2 reader ignores the others). 7.4.9 allows the
                        // baseline color spaces of JPX, CIEJab (19), CMYK (12) and ICC profiles - but the file is written
                        // unchanged only when THIS program draws it: PDFImage decodes /JPXDecode without /ColorSpace by
                        // the color space OpenJPEG reports, and that is only sRGB (enumerated 16), greyscale (17) or
                        // CMYK (12) (pdfimage.cpp; OpenJPEG sets the color space of the image from the enumerated
                        // color space of METH 1 only - sYCC 18 stays sYCC, which PDFImage does not convert, CIEJab and an
                        // ICC profile of METH 2 alone are an unknown color space: "Unknown color space for JPEG 2000
                        // image."). Each with its components; any other file takes the way of a file, which is not
                        // passed through (decoded, when the installation can, else refused).
                        if (!hasColor && contentLength >= 3)
                        {
                            const int method = uchar(data[headerContent]);
                            if (method == 1 && contentLength >= 7)
                            {
                                const quint32 space = readBigEndian32(data, headerContent + 3);
                                hasColor = (space == 16 && components == 3) || (space == 17 && components == 1) || (space == 12 && components == 4);
                            }
                            if (!hasColor)
                            {
                                isRefused = true;
                                break;
                            }
                        }
                    }
                    else if (headerType == "res ")
                    {
                        // The resolution superbox (I.5.3.7): resc and resd inside, one more level, the same count
                        qint64 resolutionPosition = headerContent;
                        while (resolutionPosition < headerEnd && !isRefused)
                        {
                            QByteArray resolutionType;
                            qint64 resolutionContent = 0;
                            qint64 resolutionEnd = 0;
                            if (++boxCount > PDFContentImageFactory::MAXIMUM_JP2_BOXES || !readBox(data, resolutionPosition, headerEnd, &resolutionType, &resolutionContent, &resolutionEnd))
                            {
                                isRefused = true;
                                break;
                            }
                            if (resolutionType == "resc")
                            {
                                captureResolution = readJp2Resolution(data, resolutionContent, resolutionEnd);
                            }
                            else if (resolutionType == "resd")
                            {
                                displayResolution = readJp2Resolution(data, resolutionContent, resolutionEnd);
                            }
                            resolutionPosition = resolutionEnd;
                        }
                    }
                    else if (headerType == "pclr")
                    {
                        // A palette: the samples are indices, /JPXDecode would need the colors of the palette applied
                        isRefused = true;
                        break;
                    }
                    else if (headerType == "cdef")
                    {
                        // N, then N x (Cn, Typ, Asoc), 2 bytes each (I.5.3.6); Typ 1 or 2 is an opacity channel
                        if (contentLength < 2)
                        {
                            isRefused = true;
                            break;
                        }
                        const qint64 count = readBigEndian16(data, headerContent);
                        if (2 + 6 * count > contentLength)
                        {
                            isRefused = true;
                            break;
                        }
                        for (qint64 i = 0; i < count; ++i)
                        {
                            const quint16 channelType = readBigEndian16(data, headerContent + 2 + 6 * i + 2);
                            if (channelType == 1 || channelType == 2)
                            {
                                isRefused = true;
                                break;
                            }
                        }
                    }

                    headerPosition = headerEnd;
                }
            }

            position = boxEnd;
        }

        // The sides fit an int and their product the pixel limit (both below 2^31: the product fits 64 bits)
        const bool isSizeValid = width >= 1 && height >= 1 && width <= std::numeric_limits<int>::max() && height <= std::numeric_limits<int>::max() &&
                                 width * height <= PDFImagePageFactory::MAXIMUM_PIXEL_COUNT;
        info.isPassThrough = !isRefused && hasFileType && hasImageHeader && hasColor && codestreamCount == 1 && isCodestreamValid && isSizeValid;
        if (info.isPassThrough)
        {
            // The resolution for the display, else the one of the capture (I.5.3.7); used as of the other formats
            info.resolution = displayResolution.isNull() ? captureResolution : displayResolution;
            info.width = int(width);
            info.height = int(height);
        }
        return info;
    }

    /// The image XObject of a JP2 file written unchanged (7.4.9; 8.9.5.1: no /ColorSpace and no /BitsPerComponent,
    /// the JPEG 2000 data give them)
    static PDFObject createJp2Image(const QByteArray& data, int width, int height)
    {
        PDFDictionaryBuilder dictionary;
        dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
        dictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(width));
        dictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(height));
        dictionary.addEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("JPXDecode"));
        dictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        QByteArray content = data;
        return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content)));
    }

    /// A resolution of a file, which is used: finite and within the range of the image pages, else the default of
    /// the editor (pdfcontentimages.h, item 5)
    static double getResolution(double resolution)
    {
        if (!std::isfinite(resolution) || resolution < PDFImagePageFactory::MINIMUM_RESOLUTION || resolution > PDFImagePageFactory::MAXIMUM_RESOLUTION)
        {
            return PDFContentImageFactory::DEFAULT_RESOLUTION;
        }
        return resolution;
    }

    /// The size of an image of the pixels at the resolutions, in points, within the limits of a page side
    static QSizeF getSize(QSize pixels, QPointF resolution)
    {
        const double width = double(pixels.width()) / getResolution(resolution.x()) * 72.0;
        const double height = double(pixels.height()) / getResolution(resolution.y()) * 72.0;
        return PDFImagePageFactory::getBoundedSize(QSizeF(width, height));
    }

    /// The reference of a placeholder replaced (both at once: a reference of the session may have the number of the
    /// other placeholder - the session numbers its new objects from 1 with the same generation)
    static PDFObject replacePlaceholder(const PDFObject& item, PDFObjectReference softMask, PDFObjectReference iccProfile)
    {
        if (!item.isReference())
        {
            return item;
        }
        if (item.getReference() == PDFContentImageFactory::getSoftMaskPlaceholder())
        {
            return PDFObject::createReference(softMask);
        }
        if (item.getReference() == PDFContentImageFactory::getIccProfilePlaceholder())
        {
            return PDFObject::createReference(iccProfile);
        }
        return item;
    }

    /// A value of the image with its placeholders replaced (a reference, or a reference of an array)
    static PDFObject replacePlaceholders(const PDFObject& value, PDFObjectReference softMask, PDFObjectReference iccProfile)
    {
        if (value.isArray())
        {
            const PDFArray* array = value.getArray();
            PDFArrayBuilder builder;
            for (size_t i = 0; i < array->getCount(); ++i)
            {
                builder.appendItem(replacePlaceholder(array->getItem(i), softMask, iccProfile));
            }
            return PDFObject::createArray(std::move(builder));
        }
        return replacePlaceholder(value, softMask, iccProfile);
    }

    /// The image of a source with its placeholders replaced by the references of the session and /Interpolate set
    static PDFObject createSessionImage(const PDFObject& image, PDFObjectReference softMask, PDFObjectReference iccProfile, bool isInterpolated)
    {
        const PDFStream* stream = image.getStream();
        PDFDictionaryBuilder dictionary(*stream->getDictionary());
        for (size_t i = 0; i < dictionary.getCount(); ++i)
        {
            PDFObject value = replacePlaceholders(dictionary.getValue(i), softMask, iccProfile);
            dictionary.setEntry(dictionary.getKey(i), std::move(value));
        }

        if (isInterpolated)
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("Interpolate"), PDFObject::createBool(true));
        }

        QByteArray content = *stream->getContent();
        return PDFObject::createStream(PDFStream(std::move(dictionary), std::move(content)));
    }

    /// A decoded picture without premultiplied colors (11.6.5.3: the soft mask is no /Matte, the colors stay as they are)
    static QImage getStraightImage(const QImage& image)
    {
        if (image.pixelFormat().premultiplied() != QPixelFormat::Premultiplied)
        {
            return image;
        }
        return image.convertToFormat(image.depth() > 32 ? QImage::Format_RGBA64 : QImage::Format_ARGB32);
    }
};

PDFContentImageSource::PDFContentImageSource() = default;

PDFContentImageSource::~PDFContentImageSource() = default;

PDFObjectReference PDFContentImageFactory::getSoftMaskPlaceholder()
{
    return PDFObjectReference(1, PDFContentEditSession::NEW_OBJECT_GENERATION);
}

PDFObjectReference PDFContentImageFactory::getIccProfilePlaceholder()
{
    return PDFObjectReference(2, PDFContentEditSession::NEW_OBJECT_GENERATION);
}

bool PDFContentImageFactory::isSvg(const QByteArray& data)
{
    // An svgz file: the gzip magic (RFC 1952); PDFContentPaintDevice refuses it with its own text
    if (data.size() >= 2 && uchar(data[0]) == 0x1F && uchar(data[1]) == 0x8B)
    {
        return true;
    }

    // At least as wide as the image plugin of Qt, which renders an SVG without the check pass (qsvgiohandler.cpp,
    // canRead -> QSvgDocument::isLikelySvg -> hasSvgHeader of qsvgdocument.cpp, repeated here word by word): the text
    // of the first 4096 bytes (QTextStream: the encoding of a byte order mark, else UTF-8), trimmed, begins with "<svg"
    // or "<!DOCTYPE svg", or begins with "<?xml" or "<!--" and contains one of the two anywhere
    const QByteArray head = data.left(PDFContentImageFactoryHelper::SVG_DETECTION_LENGTH);
    if (PDFContentImageFactoryHelper::hasSvgHeader(head))
    {
        return true;
    }

    // And whatever image plugin claims the bytes as svg (QImageReader::imageFormat only looks at the start of the bytes;
    // the plugin of Qt 6.11.2 decides by the same text as hasSvgHeader - a second line for another version of Qt)
    QByteArray bytes = head;
    QBuffer buffer(&bytes);
    buffer.open(QBuffer::ReadOnly);
    if (QImageReader::imageFormat(&buffer).startsWith("svg"))
    {
        return true;
    }

    // The first element of the XML; no entity is resolved (QXmlStreamReader reads no external entity)
    QXmlStreamReader reader(head);
    reader.setNamespaceProcessing(false);
    while (!reader.atEnd())
    {
        const QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement)
        {
            return reader.qualifiedName() == QLatin1String("svg");
        }
        if (token == QXmlStreamReader::Invalid)
        {
            return false;
        }
    }
    return false;
}

PDFContentImageSourcePointer PDFContentImageFactory::read(const QByteArray& data, const QString& fileName, QString* errorText)
{
    using Helper = PDFContentImageFactoryHelper;

    QString dummy;
    QString& error = errorText ? *errorText : dummy;

    // The limits of the bytes before anything is decoded (item 2), then what the bytes are (item 6)
    if (data.isEmpty())
    {
        error = tr("The image file is empty.");
        return nullptr;
    }
    if (data.size() > MAXIMUM_FILE_SIZE)
    {
        error = tr("The image file is larger than %1 MB.").arg(MAXIMUM_FILE_SIZE / (1024 * 1024));
        return nullptr;
    }
    if (isSvg(data))
    {
        error = tr("An SVG file is placed as paths, not as an image.");
        return nullptr;
    }
    if (Helper::isPdf(data))
    {
        error = tr("A PDF file cannot be placed as an image.");
        return nullptr;
    }

    std::shared_ptr<PDFContentImageSource> source = std::make_shared<PDFContentImageSource>();
    source->m_fileName = fileName;

    // JPEG 2000 unchanged (item 4)
    const PDFContentImageFactoryJp2Info jp2 = Helper::readJp2(data);
    if (jp2.isPassThrough)
    {
        source->m_image = Helper::createJp2Image(data, jp2.width, jp2.height);
        source->m_coding = PDFContentImageSource::Coding::Jpeg2000;
        source->m_pixels = QSize(jp2.width, jp2.height);
        source->m_size = Helper::getSize(source->m_pixels, jp2.resolution);
        return source;
    }

    // The header: the format and the size within the pixel limit, before the decoding (PDFImagePageFactory::readInfo)
    const PDFImagePageFactory::ImageInfo info = PDFImagePageFactory::readInfo(data, QByteArray());
    if (info.frameCount <= 0)
    {
        if (jp2.isJp2 || jp2.isCodestream)
        {
            error = tr("The JPEG 2000 file cannot be placed as it is, and this installation cannot decode it.");
        }
        else
        {
            error = tr("The file is not an image, which can be placed. %1").arg(info.error);
        }
        return nullptr;
    }

    // The first frame (an animation, a multi-page TIFF: only the first one)
    QString frameError;
    std::optional<PDFImagePageFactory::Frame> frame = PDFImagePageFactory::readFrame(data, info.format, 0, 0.0, &frameError);
    if (!frame)
    {
        error = frameError;
        return nullptr;
    }

    // The orientation of EXIF of the file (the resolution of the shown axes, the matrix of a JPEG written unchanged)
    QByteArray bytes = data;
    QBuffer buffer(&bytes);
    buffer.open(QBuffer::ReadOnly);
    QImageReader reader(&buffer, info.format);
    const QImageIOHandler::Transformations transformation = reader.transformation();
    const QPointF resolution = PDFImagePageFactory::getFileResolution(data, info.format, frame->image, transformation);

    const PDFImagePageFactory::ImageObjects objects = PDFImagePageFactory::createImageObjects(*frame, getSoftMaskPlaceholder(), getIccProfilePlaceholder());
    if (objects.image.isNull())
    {
        error = tr("The image is empty.");
        return nullptr;
    }

    source->m_image = objects.image;
    source->m_softMask = objects.softMask;
    source->m_iccProfile = objects.iccProfile;
    source->m_pixels = frame->size;
    source->m_size = Helper::getSize(frame->size, resolution);
    if (!frame->jpegData.isEmpty())
    {
        source->m_coding = PDFContentImageSource::Coding::Jpeg;
        source->m_orientationMatrix = PDFImagePageFactory::getOrientationMatrix(frame->transformation);
    }
    return source;
}

PDFContentImageSourcePointer PDFContentImageFactory::readFile(const QString& filePath, QString* errorText)
{
    const QByteArray data = readFileData(filePath, MAXIMUM_FILE_SIZE, errorText);
    if (data.isNull())
    {
        return nullptr;
    }
    return read(data, QFileInfo(filePath).fileName(), errorText);
}

QByteArray PDFContentImageFactory::readFileData(const QString& filePath, qint64 maximumSize, QString* errorText)
{
    QString dummy;
    QString& error = errorText ? *errorText : dummy;

    const QString fileName = QFileInfo(filePath).fileName();
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        error = tr("The file %1 cannot be opened.").arg(fileName);
        return QByteArray();
    }

    // The size first: a larger file is refused without a byte read; a file, which grows meanwhile, is cut at the size
    const qint64 size = file.size();
    if (size > maximumSize)
    {
        error = maximumSize >= 1024 * 1024 ? tr("The file %1 is larger than %2 MB. Choose a smaller file.").arg(fileName).arg(maximumSize / (1024 * 1024))
                                           : tr("The file %1 is larger than %2 bytes. Choose a smaller file.").arg(fileName).arg(maximumSize);
        return QByteArray();
    }

    const QByteArray data = file.read(qMin(size, maximumSize));
    if (data.isEmpty())
    {
        error = tr("The file %1 is empty or cannot be read.").arg(fileName);
        return QByteArray();
    }
    return data;
}

PDFContentImageSourcePointer PDFContentImageFactory::create(const QImage& image, QString* errorText)
{
    using Helper = PDFContentImageFactoryHelper;

    QString dummy;
    QString& error = errorText ? *errorText : dummy;

    if (image.isNull())
    {
        error = tr("The picture is empty.");
        return nullptr;
    }

    // The pixel limit (createFrame), the colors not premultiplied (the alpha is the soft mask)
    const QImage picture = Helper::getStraightImage(image);
    QString frameError;
    std::optional<PDFImagePageFactory::Frame> frame = PDFImagePageFactory::createFrame(picture, 0.0, &frameError);
    if (!frame)
    {
        error = frameError;
        return nullptr;
    }

    const PDFImagePageFactory::ImageObjects objects = PDFImagePageFactory::createImageObjects(*frame, getSoftMaskPlaceholder(), getIccProfilePlaceholder());
    if (objects.image.isNull())
    {
        error = tr("The picture is empty.");
        return nullptr;
    }

    std::shared_ptr<PDFContentImageSource> source = std::make_shared<PDFContentImageSource>();
    source->m_image = objects.image;
    source->m_softMask = objects.softMask;
    source->m_iccProfile = objects.iccProfile;
    source->m_pixels = picture.size();
    source->m_size = Helper::getSize(source->m_pixels, QPointF());
    return source;
}

PDFObjectReference PDFContentImageFactory::addToSession(PDFContentEditSession* session, const PDFContentImageSource& source, bool isInterpolated)
{
    if (!session || !source.getImage().isStream())
    {
        return PDFObjectReference();
    }

    // The order of the objects: the profile, the mask, the image (item 3)
    const PDFObjectReference iccProfile = source.getIccProfile().isNull() ? PDFObjectReference() : session->addNewObject(source.getIccProfile());
    const PDFObjectReference softMask = source.getSoftMask().isNull() ? PDFObjectReference() : session->addNewObject(source.getSoftMask());
    return session->addNewObject(createImageObject(source, softMask, iccProfile, isInterpolated));
}

PDFObject PDFContentImageFactory::createImageObject(const PDFContentImageSource& source, PDFObjectReference softMask, PDFObjectReference iccProfile, bool isInterpolated)
{
    if (!source.getImage().isStream())
    {
        return PDFObject();
    }
    return PDFContentImageFactoryHelper::createSessionImage(source.getImage(), softMask, iccProfile, isInterpolated);
}

}   // namespace pdf
