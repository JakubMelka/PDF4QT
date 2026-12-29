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

// Edit Content, stage E3, the core: the source of a placed image (pdfcontentimages.*), the reading
// of an SVG file into paths (pdfcontentpaintdevice.*), the commands of the images (pdfcontentcommands_images.*). The
// rows are those of the heads of the three headers; every expected value is worked out by hand in the comment of its
// row from the input of the row and from ISO 32000-2. Every image and SVG is made by the test in memory; the only
// files are the temporary ones of the rows, which prove that a file is read once and that an SVG never reads one.

#include <QtTest>

#include "contenttestdocuments.h"
#include "svgtestsamples.h"

#include "pdfcontentcommands.h"
#include "pdfcontentcommands_images.h"
#include "pdfcontenteditsession.h"
#include "pdfcontentimages.h"
#include "pdfcontentjson.h"
#include "pdfcontentpaintdevice.h"
#include "pdfcontentstreamwriter.h"
#include "pdfdocument.h"
#include "pdfimagedatareader.h"
#include "pdfimagepagefactory.h"
#include "pdfstreamfilters.h"

#include <QBuffer>
#include <QColorSpace>
#include <QDeadlineTimer>
#include <QFontDatabase>
#include <QImageWriter>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace pdf;
using namespace pdftest;

using Documents = ContentTestDocuments;
using Key = PDFContentContainerKey;

/// The images, files and documents of the rows (static functions only)
class ContentImagesTestData
{
public:
    ContentImagesTestData() = delete;

    /// The bytes of a picture coded by QImageWriter
    static QByteArray encode(const QImage& image, const char* format, int quality = -1, QImageIOHandler::Transformations transformation = QImageIOHandler::TransformationNone)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QBuffer::WriteOnly);
        QImageWriter writer(&buffer, format);
        if (quality >= 0)
        {
            writer.setQuality(quality);
        }
        writer.setTransformation(transformation);
        writer.write(image);
        return data;
    }

    /// A picture of a size filled by its pixel coordinates (an opaque RGB)
    static QImage createRgbImage(int width, int height)
    {
        QImage image(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                image.setPixel(x, y, qRgb(x * 20 % 256, y * 30 % 256, 128));
            }
        }
        return image;
    }

    /// CRC-32 of PNG (ISO 3309, the polynomial 0xEDB88320), for the hand-written chunks
    static quint32 crc32(const QByteArray& data)
    {
        quint32 crc = 0xFFFFFFFFu;
        for (const char byte : data)
        {
            crc ^= quint32(uchar(byte));
            for (int bit = 0; bit < 8; ++bit)
            {
                crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
            }
        }
        return crc ^ 0xFFFFFFFFu;
    }

    static QByteArray bigEndian32(quint32 value)
    {
        QByteArray result(4, char(0));
        result[0] = char((value >> 24) & 0xFF);
        result[1] = char((value >> 16) & 0xFF);
        result[2] = char((value >> 8) & 0xFF);
        result[3] = char(value & 0xFF);
        return result;
    }

    static QByteArray bigEndian16(quint16 value)
    {
        QByteArray result(2, char(0));
        result[0] = char((value >> 8) & 0xFF);
        result[1] = char(value & 0xFF);
        return result;
    }

    /// A chunk of PNG: the length, the type, the data, the CRC of the type and the data (PNG 5.3)
    static QByteArray createPngChunk(const QByteArray& type, const QByteArray& data)
    {
        const QByteArray chunk = type + data;
        return bigEndian32(quint32(data.size())) + chunk + bigEndian32(crc32(chunk));
    }

    /// A PNG of the signature, the IHDR chunk (PNG 11.2.2: width, height, bit depth 8, color type 2, no interlace), an
    /// IDAT of four bytes, which are no pixels of that size, and IEND - a header, which cannot be decoded
    static QByteArray createPngHeader(quint32 width, quint32 height)
    {
        return QByteArray("\x89PNG\r\n\x1A\n", 8) + createPngChunk("IHDR", bigEndian32(width) + bigEndian32(height) + QByteArray("\x08\x02\x00\x00\x00", 5)) +
               createPngChunk("IDAT", QByteArray("\x78\x9C\x03\x00", 4)) + createPngChunk("IEND", QByteArray());
    }

    /// The JPEG with an EXIF segment APP1 of one IFD entry right behind SOI: the tag Orientation (0x0112), SHORT, the
    /// value \p orientation (EXIF 2.32, 4.6.4; TIFF of the big endian order "MM")
    static QByteArray insertExifOrientation(const QByteArray& jpeg, quint16 orientation)
    {
        const QByteArray tiff = QByteArray("MM\x00\x2A\x00\x00\x00\x08", 8) + bigEndian16(1) + bigEndian16(0x0112) + bigEndian16(3) + bigEndian32(1) +
                                bigEndian16(orientation) + bigEndian16(0) + bigEndian32(0);
        const QByteArray content = QByteArray("Exif\x00\x00", 6) + tiff;
        return jpeg.left(2) + QByteArray("\xFF\xE1", 2) + bigEndian16(quint16(content.size() + 2)) + content + jpeg.mid(2);
    }

    /// The PNG without its chunk of a type (the pHYs of QImageWriter: a PNG, which gives no resolution)
    static QByteArray removePngChunk(QByteArray png, const QByteArray& type)
    {
        const qsizetype position = png.indexOf(type);
        if (position >= 4)
        {
            const quint32 length = (quint32(uchar(png[position - 4])) << 24) | (quint32(uchar(png[position - 3])) << 16) |
                                   (quint32(uchar(png[position - 2])) << 8) | quint32(uchar(png[position - 1]));
            png.remove(position - 4, qsizetype(length) + 12);
        }
        return png;
    }

    /// A box of a JPEG 2000 file (ISO/IEC 15444-1, I.4)
    static QByteArray createBox(const char* type, const QByteArray& content)
    {
        return bigEndian32(quint32(8 + content.size())) + QByteArray(type, 4) + content;
    }

    /// The JP2 signature box (I.5.1)
    static QByteArray jp2Signature() { return QByteArray("\x00\x00\x00\x0C\x6A\x50\x20\x20\x0D\x0A\x87\x0A", 12); }

    /// The file type box: brand "jp2 ", minor version 0, the compatibility list "jp2 " (I.5.2)
    static QByteArray jp2FileType() { return createBox("ftyp", QByteArray("jp2 ") + bigEndian32(0) + QByteArray("jp2 ")); }

    /// An image header box: HEIGHT, WIDTH, NC 3, BPC 7 (8 bits), C 7, UnkC 0, IPR 0 (I.5.3.1)
    static QByteArray jp2ImageHeader(quint32 width, quint32 height)
    {
        return createBox("ihdr", bigEndian32(height) + bigEndian32(width) + bigEndian16(3) + QByteArray("\x07\x07\x00\x00", 4));
    }

    /// The enumerated color space box colr: METH 1, PREC 0, APPROX 0, EnumCS (I.5.3.3; 16 = sRGB)
    static QByteArray jp2Color(quint32 space = 16) { return createBox("colr", QByteArray("\x01\x00\x00", 3) + bigEndian32(space)); }

    /// The start of a codestream (ISO/IEC 15444-1, A.5.1): SOC, SIZ with Lsiz 38 + 3 x Csiz, Rsiz 0, Xsiz, Ysiz, the
    /// offsets 0, one tile of the image, Csiz components of Ssiz \p depth (7: 8 bits) without subsampling
    static QByteArray jp2Codestream(quint32 width, quint32 height, quint16 components = 3, char depth = 7)
    {
        QByteArray siz = QByteArray("\xFF\x4F\xFF\x51", 4) + bigEndian16(quint16(38 + 3 * components)) + bigEndian16(0) + bigEndian32(width) + bigEndian32(height) +
                         bigEndian32(0) + bigEndian32(0) + bigEndian32(width) + bigEndian32(height) + bigEndian32(0) + bigEndian32(0) + bigEndian16(components);
        for (quint16 i = 0; i < components; ++i)
        {
            siz += QByteArray(1, depth) + QByteArray("\x01\x01", 2);
        }
        return siz;
    }

    /// A minimal JP2 file: signature, file type, header (ihdr, colr sRGB and \p extraHeader boxes), a codestream box
    /// with the markers SOC and SIZ only (the bytes are written unchanged, nobody decodes them in the rows)
    static QByteArray createJp2(quint32 width, quint32 height, const QByteArray& extraHeader = QByteArray())
    {
        return jp2Signature() + jp2FileType() + createBox("jp2h", jp2ImageHeader(width, height) + jp2Color() + extraHeader) + createBox("jp2c", jp2Codestream(width, height));
    }

    /// The resolution box res with resd or resc of the same resolution in both directions: N / D x 10^E grid points a
    /// meter (I.5.3.7)
    static QByteArray jp2Resolution(const char* type, quint16 numerator, quint16 denominator, qint8 exponent)
    {
        const QByteArray content = bigEndian16(numerator) + bigEndian16(denominator) + bigEndian16(numerator) + bigEndian16(denominator) + QByteArray(1, char(exponent)) + QByteArray(1, char(exponent));
        return createBox(type, content);
    }

    /// A temporary file of the bytes
    static QString writeFile(const QTemporaryDir& directory, const QString& name, const QByteArray& data)
    {
        const QString path = directory.filePath(name);
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
        {
            file.write(data);
        }
        return path;
    }

    /// A stream of an image XObject of the document (the samples as they are, no filter unless the entries name one)
    static PDFObject addImageObject(PDFDocumentBuilder* builder, Documents::DictionaryEntries entries, QByteArray data)
    {
        Documents::DictionaryEntries all = { { "Type", PDFObject::createName("XObject") }, { "Subtype", PDFObject::createName("Image") } };
        all.insert(all.end(), entries.begin(), entries.end());
        return Documents::addStreamObject(builder, std::move(all), std::move(data));
    }

    /// The samples 0 ... 15 of a 4 x 4 gray image, rows from the top
    static QByteArray grayRamp()
    {
        QByteArray data;
        for (int i = 0; i < 16; ++i)
        {
            data.append(char(i));
        }
        return data;
    }

    /// A page "q 200 0 0 100 50 60 cm /Im1 Do Q" drawing the image of the entries as /Im1
    static PDFDocument createImageDocument(Documents::DictionaryEntries entries, QByteArray data, QByteArray content = QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"))
    {
        return Documents::createDocument(content, [&entries, &data](PDFDocumentBuilder* builder)
        {
            PDFObject image = addImageObject(builder, entries, data);
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", std::move(image) } }));
            return resources;
        });
    }

    /// The entries of a 4 x 4 gray image of 8 bits
    static Documents::DictionaryEntries grayEntries(int width = 4, int height = 4)
    {
        return { { "Width", PDFObject::createInteger(width) }, { "Height", PDFObject::createInteger(height) },
                 { "BitsPerComponent", PDFObject::createInteger(8) }, { "ColorSpace", PDFObject::createName("DeviceGray") } };
    }

    /// The SVG of a row: the root element with the namespaces and the content
    static QByteArray svgDocument(const QByteArray& attributes, const QByteArray& content)
    {
        return "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" " + attributes + ">" + content + "</svg>";
    }

    /// An SVG of \p levels levels of groups, each using the group below it ten times; the lowest is a rectangle of
    /// \p fill: the rectangle is used 10^levels times (Qt computes the bounds of the whole target at every use it
    /// reaches). The steps of the check pass (contract 4, item 2) are computed by hand at the row svgUseBomb.
    static QByteArray svgUseBomb(int levels, const QByteArray& fill, const QByteArray& idAttribute = QByteArray("id"))
    {
        QByteArray content = "<defs><rect " + idAttribute + "=\"l0\" width=\"1\" height=\"1\" fill=\"" + fill + "\"/>";
        for (int level = 1; level <= levels; ++level)
        {
            content += "<g " + idAttribute + "=\"l" + QByteArray::number(level) + "\">";
            for (int i = 0; i < 10; ++i)
            {
                content += "<use xlink:href=\"#l" + QByteArray::number(level - 1) + "\"/>";
            }
            content += "</g>";
        }
        content += "</defs><use xlink:href=\"#l" + QByteArray::number(levels) + "\"/>";
        return svgDocument("width=\"10\" height=\"10\"", content);
    }

    /// An SVG of a chain of \p singleLevels groups, each using the one below it once, above a group of \p count uses
    /// of a rectangle; the root uses the top of the chain. The uses of the rectangle are drawn by Qt at the level
    /// singleLevels + 1 (that many uses around them), each after singleLevels + (its index - 1) nested uses counted.
    static QByteArray svgUseChain(int singleLevels, int count)
    {
        QByteArray content = "<defs><rect id=\"l0\" width=\"1\" height=\"1\" fill=\"#ff0000\"/><g id=\"l1\">";
        for (int i = 0; i < count; ++i)
        {
            content += "<use xlink:href=\"#l0\"/>";
        }
        content += "</g>";
        for (int level = 2; level <= singleLevels + 1; ++level)
        {
            content += "<g id=\"l" + QByteArray::number(level) + "\"><use xlink:href=\"#l" + QByteArray::number(level - 1) + "\"/></g>";
        }
        content += "</defs><use xlink:href=\"#l" + QByteArray::number(singleLevels + 1) + "\"/>";
        return svgDocument("width=\"10\" height=\"10\"", content);
    }

    /// The font with the field fsType of its table OS/2 (the OpenType specification: the uint16 at the offset 8) set
    /// to 0x0002, Restricted License embedding - a font, which forbids embedding; the checksum of the table corrected
    static QByteArray restrictFont(QByteArray font)
    {
        const auto read32 = [&font](qsizetype offset)
        {
            return (quint32(uchar(font[offset])) << 24) | (quint32(uchar(font[offset + 1])) << 16) | (quint32(uchar(font[offset + 2])) << 8) | quint32(uchar(font[offset + 3]));
        };
        const int tableCount = (int(uchar(font[4])) << 8) | int(uchar(font[5]));
        for (int i = 0; i < tableCount; ++i)
        {
            const qsizetype record = 12 + 16 * i;
            if (font.mid(record, 4) != "OS/2")
            {
                continue;
            }
            const qsizetype offset = qsizetype(read32(record + 8));
            const qsizetype length = qsizetype(read32(record + 12));
            font[offset + 8] = char(0x00);
            font[offset + 9] = char(0x02);
            quint32 sum = 0;
            for (qsizetype position = 0; position < length; position += 4)
            {
                quint32 word = 0;
                for (qsizetype j = 0; j < 4; ++j)
                {
                    word = (word << 8) | (position + j < length ? quint32(uchar(font[offset + position + j])) : 0u);
                }
                sum += word;
            }
            font.replace(record + 4, 4, bigEndian32(sum));
        }
        return font;
    }

    /// A 2 x 1 picture: red, blue (opaque)
    static QImage twoPixels()
    {
        QImage image(2, 1, QImage::Format_RGB32);
        image.setPixel(0, 0, qRgb(255, 0, 0));
        image.setPixel(1, 0, qRgb(0, 0, 255));
        return image;
    }

    /// The image XObject of a resource name of the first page of a written document
    static PDFObject getWrittenImage(const PDFDocument* document, const QByteArray& name)
    {
        const PDFObject& resources = document->getObject(document->getCatalog()->getPage(0)->getResources());
        const PDFObject& xobjects = document->getObject(resources.getDictionary()->get("XObject"));
        return document->getObject(xobjects.getDictionary()->get(name.constData()));
    }

    /// The document of the replacement: /Im1 a 1 x 1 gray image with /OC, /Metadata, /StructParent 5, /Intent
    /// /Perceptual, /Interpolate true and /Alternates
    static PDFDocument createReplaceDocument()
    {
        return Documents::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), [](PDFDocumentBuilder* builder)
        {
            PDFObject layer = Documents::addObject(builder, Documents::createDictionaryObject({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Layer") } }));
            PDFObject metadata = Documents::addStreamObject(builder, { { "Type", PDFObject::createName("Metadata") }, { "Subtype", PDFObject::createName("XML") } }, QByteArray("<x/>"));
            PDFObject alternate = addImageObject(builder, grayEntries(1, 1), QByteArray("\x10", 1));
            Documents::DictionaryEntries entries = grayEntries(1, 1);
            entries.push_back({ "OC", layer });
            entries.push_back({ "Metadata", metadata });
            entries.push_back({ "StructParent", PDFObject::createInteger(5) });
            entries.push_back({ "Intent", PDFObject::createName("Perceptual") });
            entries.push_back({ "Interpolate", PDFObject::createBool(true) });
            entries.push_back({ "Alternates", Documents::createArrayObject({ Documents::createDictionaryObject({ { "Image", alternate } }) }) });
            PDFObject image = addImageObject(builder, entries, QByteArray("\x80", 1));
            PDFDictionaryBuilder resources;
            resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", image } }));
            return resources;
        });
    }
};

/// A session over a document of a row, with the written content of its page
class ContentImagesFixture : public ContentSessionFixture
{
public:
    explicit ContentImagesFixture(const PDFDocument& document) :
        ContentSessionFixture(document)
    {
        m_key = loadPage(0);
    }

    const Key& key() const { return m_key; }

    PDFContentContainerPointer container() const { return m_session->getContainer(m_key); }

    PDFContentNodeReference root() const { return PDFContentNodeReference{ m_key, container()->getRoot()->getId() }; }

    /// The node of a kind (the index among the nodes of the kind in the order of the content)
    PDFContentNodeReference node(PDFContentNodeKind kind, size_t index = 0) const
    {
        const std::vector<PDFContentNodeReference> nodes = Documents::findNodeReferences(container(), kind);
        return index < nodes.size() ? nodes[index] : PDFContentNodeReference();
    }

    /// The written content of the page as tokens (Documents::tokens)
    QByteArray written() const
    {
        const PDFContentStreamWriteResult result = PDFContentStreamWriter::write(*container());
        if (!result.isSuccess())
        {
            QByteArray text("<error>");
            for (const PDFContentWriteError& error : result.errors)
            {
                text += ' ' + error.text.toUtf8();
            }
            return text;
        }
        return Documents::tokens(result.content);
    }

    /// The resources of the written page
    PDFContentResources resources() const { return PDFContentStreamWriter::write(*container()).resources; }

    /// The image XObject of a resource name of the written page as the session sees it (a new object too)
    PDFObject image(const QByteArray& name) const
    {
        return m_session->getObject(resources().getObject(PDFContentResourceCategory::XObject, name));
    }

    /// The decoded samples of a stream (the filters of the document, the predictor too)
    QByteArray decoded(const PDFObject& stream) const
    {
        return stream.isStream() ? m_session->getDocument()->getDecodedStream(stream.getStream()) : QByteArray();
    }

    const PDFDocument* document() const { return m_session->getDocument(); }

private:
    Key m_key;
};

/// The paint engine of the reference of the text rows: every painted path in the units of the device (the transform
/// of the painter applied); a text item is filled by the DEFAULT QPaintEngine::drawTextItem - the outline of Qt's own
/// glyphs at Qt's own positions (QFontEngine::addOutlineToPath), painted as a path
class ContentImagesReferenceEngine : public QPaintEngine
{
public:
    ContentImagesReferenceEngine() : QPaintEngine(QPaintEngine::AllFeatures) { }

    virtual bool begin(QPaintDevice*) override { return true; }
    virtual bool end() override { return true; }
    virtual Type type() const override { return User; }

    virtual void updateState(const QPaintEngineState& newState) override
    {
        if (newState.state().testFlag(QPaintEngine::DirtyTransform))
        {
            m_transform = newState.transform();
        }
    }

    virtual void drawPath(const QPainterPath& path) override { paths.push_back(m_transform.map(path)); }
    virtual void drawPixmap(const QRectF&, const QPixmap&, const QRectF&) override { }
    virtual void drawTextItem(const QPointF& point, const QTextItem& textItem) override { QPaintEngine::drawTextItem(point, textItem); }

    std::vector<QPainterPath> paths;

private:
    QTransform m_transform;
};

/// The paint device of the reference: as the device of the library (the render target of 1000 units, 96 dots per inch)
class ContentImagesReferenceDevice : public QPaintDevice
{
public:
    explicit ContentImagesReferenceDevice(const QSize& size) : m_size(size) { }

    virtual QPaintEngine* paintEngine() const override { return &m_engine; }

    ContentImagesReferenceEngine* engine() const { return &m_engine; }

protected:
    virtual int metric(PaintDeviceMetric metric) const override
    {
        switch (metric)
        {
            case QPaintDevice::PdmWidth:
                return m_size.width();
            case QPaintDevice::PdmHeight:
                return m_size.height();
            case QPaintDevice::PdmWidthMM:
                return int(std::ceil(m_size.width() * 25.4 / 96.0));
            case QPaintDevice::PdmHeightMM:
                return int(std::ceil(m_size.height() * 25.4 / 96.0));
            case QPaintDevice::PdmNumColors:
                return std::numeric_limits<int>::max();
            case QPaintDevice::PdmDepth:
                return 32;
            case QPaintDevice::PdmDpiX:
            case QPaintDevice::PdmDpiY:
            case QPaintDevice::PdmPhysicalDpiX:
            case QPaintDevice::PdmPhysicalDpiY:
                return 96;
            case QPaintDevice::PdmDevicePixelRatio:
                return 1;
            case QPaintDevice::PdmDevicePixelRatioScaled:
                return int(QPaintDevice::devicePixelRatioFScale());
            case QPaintDevice::PdmDevicePixelRatioF_EncodedA:
            case QPaintDevice::PdmDevicePixelRatioF_EncodedB:
                return QPaintDevice::encodeMetricF(metric, 1.0);
            default:
                return 0;
        }
    }

private:
    QSize m_size;
    mutable ContentImagesReferenceEngine m_engine;
};

/// A run of a text of the reference: its characters, the size of its font, small capitals asked
struct ContentImagesTextRun
{
    QString text;
    qreal size = 40.0;
    bool isSmallCaps = false;
};

class ContentImagesTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void placeholderReferences();

    // pdfcontentimages.h, contract 3 (source)
    void jpegDataUnchanged();
    void jpegAdobeCmyk();
    void jpegOrientation();
    void pngAlphaToSoftMask();
    void iccProfile();
    void jp2PassThrough();
    void jp2HostileBoxes();
    void jp2Packaging();
    void jp2ResolutionBox();
    void limits();
    void refusedFormats();
    void svgDetectedAsQtDoes();
    void sizeByResolution();
    void readFileOnce();
    void addToSessionReferences();

    // pdfcontentpaintdevice.h, contract 4
    void svgRectangle();
    void svgStroke();
    void svgOpacity();
    void svgEvenOdd();
    void svgTextToPaths();
    void svgExternalImageLeftOut();
    void svgStylesheetLeftOut();
    void svgDataImageDropped();
    void svgForPainterKeepsPictures();
    void svgForPainterReadsNoFile();
    void svgForPainterBounds();
    void imageReaderReadsNoFile();
    void imageReaderRaster();
    void svgGzipRefused();
    void svgUseBomb();
    void svgHostileWork();
    void svgStyleResolved();
    void svgPaintedInWorker();
    void svgUseAllowed();
    void svgHugeViewBox();
    void svgLimits();
    void svgNotSvg();
    void svgReferenceChains();
    void svgWorkOfTheWalks();
    void svgStyleWork();
    void svgGeometryRewritten();
    void svgTextBounds();
    void svgTextOutlineAsQt();
    void svgTextWithoutOutlines();
    void svgValuesBounded();
    void svgNestedUsesDrawnWhole();
    void svgTextStrokeLeftOut();
    void svgInvisiblePolygonLeftOut();

    // pdfcontentcommands_images.h, contract 3 (commands)
    void addImageWritten();
    void addImageUnderMatrix();
    void addImageInterpolate();
    void addImageNeverReadsFile();
    void addImageSoftMask();
    void addVectorPicture();
    void replaceKeepsFrameAndKeys();
    void replaceDropsExternalData();
    void replaceWithOrientation();
    void replaceOverOrientedImage();
    void replaceDropsDescriptions();
    void cropDiscardInlineIgnoredKeys();
    void replaceInlineImage();
    void cropDiscardInlineImage();
    void cropNonDestructive();
    void cropUnderOverride();
    void cropAgainAndRemove();
    void cropDiscardFlate();
    void cropDiscardRoundsOutward();
    void cropDiscardJpeg();
    void cropDiscardSoftMask();
    void setInterpolate();
    void everyCommandUndoRedo();
    void everyCommandJson();

    // pdfimagepagefactory.h (the functions added for the editor)
    void factoryObjectsWithoutBuilder();
};

void ContentImagesTest::placeholderReferences()
{
    // pdfcontentimages.h, contract 3: the image of a source names its soft mask and its ICC profile by two fixed
    // references, which addToSession replaces by the references of the session. Both are references of new objects
    // (the generation PDFContentEditSession::NEW_OBJECT_GENERATION), so no object of a document can be meant by
    // them, they differ, and they are the same on every call.
    const PDFObjectReference softMask = PDFContentImageFactory::getSoftMaskPlaceholder();
    const PDFObjectReference iccProfile = PDFContentImageFactory::getIccProfilePlaceholder();

    QVERIFY(softMask.isValid());
    QVERIFY(iccProfile.isValid());
    QVERIFY(softMask != iccProfile);
    QCOMPARE(softMask.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QCOMPARE(iccProfile.generation, PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY(PDFContentImageFactory::getSoftMaskPlaceholder() == softMask);
    QVERIFY(PDFContentImageFactory::getIccProfilePlaceholder() == iccProfile);
}

void ContentImagesTest::jpegDataUnchanged()
{
    // Contract 3, item 3: a JPEG is /DCTDecode with the bytes of the file unchanged as the stream data (ISO 32000-2,
    // 7.4.8), /Width and /Height of its frame, 8 bits, the device space of its components, no /SMask, no /Decode
    const QByteArray rgb = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(8, 6), "jpeg", 90);
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(rgb, QStringLiteral("photo.jpg"), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Jpeg);
    QCOMPARE(source->getFileName(), QStringLiteral("photo.jpg"));

    const PDFStream* stream = source->getImage().getStream();
    QVERIFY(stream);
    QCOMPARE(*stream->getContent(), rgb);
    const PDFDictionary* dictionary = stream->getDictionary();
    QCOMPARE(dictionary->get("Type").getString(), QByteArray("XObject"));
    QCOMPARE(dictionary->get("Subtype").getString(), QByteArray("Image"));
    QCOMPARE(dictionary->get("Filter").getString(), QByteArray("DCTDecode"));
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(8));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(6));
    QCOMPARE(dictionary->get("BitsPerComponent").getInteger(), PDFInteger(8));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceRGB"));
    QCOMPARE(dictionary->get("Length").getInteger(), PDFInteger(rgb.size()));
    QVERIFY(dictionary->get("SMask").isNull());
    QVERIFY(dictionary->get("Decode").isNull());
    QVERIFY(source->getSoftMask().isNull());
    QCOMPARE(source->getPixels(), QSize(8, 6));
    QVERIFY(source->getOrientationMatrix().isIdentity());

    // A gray JPEG: one component, /DeviceGray
    const QByteArray gray = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(5, 3).convertToFormat(QImage::Format_Grayscale8), "jpeg", 90);
    const PDFContentImageSourcePointer graySource = PDFContentImageFactory::read(gray, QString(), &errorText);
    QVERIFY2(graySource, qPrintable(errorText));
    QCOMPARE(*graySource->getImage().getStream()->getContent(), gray);
    QCOMPARE(graySource->getImage().getStream()->getDictionary()->get("ColorSpace").getString(), QByteArray("DeviceGray"));
}

void ContentImagesTest::jpegAdobeCmyk()
{
    // Contract 3, item 3: a JPEG of four components with the Adobe marker APP14 (libjpeg writes it for every CMYK
    // file) stores the CMYK samples inverted: /Decode [1 0 1 0 1 0 1 0] (Adobe technical note 5116), /DeviceCMYK
    QImage cmyk(4, 4, QImage::Format_CMYK8888);
    // The samples are set directly: QImage::fill(QColor) paints with a QPainter, which cannot paint on this format,
    // and would leave them uninitialized
    std::fill_n(cmyk.bits(), cmyk.sizeInBytes(), uchar(0x40));
    const QByteArray data = ContentImagesTestData::encode(cmyk, "jpeg", 90);
    QVERIFY(!data.isEmpty());
    QVERIFY2(data.contains("Adobe"), "The JPEG of four components has the marker APP14 Adobe");

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(data, QString(), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Jpeg);
    const PDFDictionary* dictionary = source->getImage().getStream()->getDictionary();
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceCMYK"));
    const PDFObject& decode = dictionary->get("Decode");
    QVERIFY(decode.isArray());
    QCOMPARE(decode.getArray()->getCount(), size_t(8));
    for (size_t i = 0; i < 8; ++i)
    {
        QCOMPARE(decode.getArray()->getItem(i).getInteger(), PDFInteger(i % 2 == 0 ? 1 : 0));
    }
}

void ContentImagesTest::jpegOrientation()
{
    // Contract 3, items 3 and 5: an EXIF orientation 6 (the stored picture is shown turned by 90 degrees clockwise).
    // The JPEG is written unchanged: /Width and /Height are the stored 4 x 2, getPixels the shown 2 x 4. The matrix of
    // the orientation maps the stored unit square to the shown one: a point (x, y) of the image space (the origin at
    // the lower left corner) is the point (x, 1 - y) from the top left corner, which the turn moves to (y, x)
    // (rotated90 of QImage: (u, v) -> (1 - v, u)), that is (y, 1 - x) in the image space: the matrix [0 -1 1 0 0 1]
    // (x' = 0 x + 1 y + 0, y' = -1 x + 0 y + 1).
    const QByteArray data = ContentImagesTestData::insertExifOrientation(ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(4, 2), "jpeg", 90), 6);
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(data, QString(), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Jpeg);
    QCOMPARE(source->getImage().getStream()->getDictionary()->get("Width").getInteger(), PDFInteger(4));
    QCOMPARE(source->getImage().getStream()->getDictionary()->get("Height").getInteger(), PDFInteger(2));
    QCOMPARE(source->getPixels(), QSize(2, 4));
    QCOMPARE(source->getOrientationMatrix(), QTransform(0.0, -1.0, 1.0, 0.0, 0.0, 1.0));

    // The size of the shown image at 72 dpi (no JFIF density written: QImageWriter writes 96 dpi of a QImage, so the
    // size is the shown pixels by that resolution): 2 x 4 pixels at 96 dpi = 1.5 x 3 points
    QVERIFY(std::abs(source->getSize().width() - PDFImagePageFactory::getBoundedSize(QSizeF(1.5, 3.0)).width()) < 1e-6);
}

void ContentImagesTest::pngAlphaToSoftMask()
{
    // Contract 3, item 3: the alpha channel of a picture with a pixel, which is not opaque, is the soft mask (ISO
    // 32000-2, 11.6.5.3): an image /DeviceGray of 8 bits with the alphas, rows from the top - 255, 128 / 0, 255 = the
    // samples FF 80 00 FF. The colors are not premultiplied (no /Matte): green at the alpha 128 stays 00 FF 00, blue
    // at the alpha 0 stays 00 00 FF (premultiplied they would be 00 80 00 and 00 00 00).
    QImage picture(2, 2, QImage::Format_ARGB32);
    picture.setPixel(0, 0, qRgba(255, 0, 0, 255));
    picture.setPixel(1, 0, qRgba(0, 255, 0, 128));
    picture.setPixel(0, 1, qRgba(0, 0, 255, 0));
    picture.setPixel(1, 1, qRgba(255, 255, 255, 255));

    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    for (const bool isFile : { false, true })
    {
        QString errorText;
        const PDFContentImageSourcePointer source = isFile ? PDFContentImageFactory::read(ContentImagesTestData::encode(picture, "png"), QString(), &errorText)
                                                           : PDFContentImageFactory::create(picture, &errorText);
        QVERIFY2(source, qPrintable(errorText));
        QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Flate);

        const PDFObject& mask = source->getSoftMask();
        QVERIFY(mask.isStream());
        const PDFDictionary* maskDictionary = mask.getStream()->getDictionary();
        QCOMPARE(maskDictionary->get("Subtype").getString(), QByteArray("Image"));
        QCOMPARE(maskDictionary->get("ColorSpace").getString(), QByteArray("DeviceGray"));
        QCOMPARE(maskDictionary->get("BitsPerComponent").getInteger(), PDFInteger(8));
        QCOMPARE(maskDictionary->get("Width").getInteger(), PDFInteger(2));
        QCOMPARE(maskDictionary->get("Height").getInteger(), PDFInteger(2));
        QVERIFY(maskDictionary->get("SMask").isNull());
        QVERIFY(maskDictionary->get("Matte").isNull());
        QCOMPARE(fixture.decoded(mask), QByteArray("\xFF\x80\x00\xFF", 4));

        const QByteArray colors = fixture.decoded(source->getImage());
        QCOMPARE(colors, QByteArray("\xFF\x00\x00" "\x00\xFF\x00" "\x00\x00\xFF" "\xFF\xFF\xFF", 12));
        QCOMPARE(source->getImage().getStream()->getDictionary()->get("SMask").getReference(), PDFContentImageFactory::getSoftMaskPlaceholder());
    }

    // An opaque picture has no soft mask
    QString errorText;
    const PDFContentImageSourcePointer opaque = PDFContentImageFactory::create(ContentImagesTestData::createRgbImage(2, 2), &errorText);
    QVERIFY(opaque);
    QVERIFY(opaque->getSoftMask().isNull());
    QVERIFY(opaque->getImage().getStream()->getDictionary()->get("SMask").isNull());
}

void ContentImagesTest::iccProfile()
{
    // Contract 3, item 3: an ICC profile of the picture with the number of the components of the samples is the color
    // space [/ICCBased profile] (8.6.5.5), the profile stream has /N 3; the image names it by the placeholder
    QImage rgb = ContentImagesTestData::createRgbImage(3, 3);
    rgb.setColorSpace(QColorSpace(QColorSpace::SRgb));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(rgb, &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QVERIFY(source->getIccProfile().isStream());
    QCOMPARE(source->getIccProfile().getStream()->getDictionary()->get("N").getInteger(), PDFInteger(3));
    const PDFObject& colorSpace = source->getImage().getStream()->getDictionary()->get("ColorSpace");
    QVERIFY(colorSpace.isArray());
    QCOMPARE(colorSpace.getArray()->getCount(), size_t(2));
    QCOMPARE(colorSpace.getArray()->getItem(0).getString(), QByteArray("ICCBased"));
    QCOMPARE(colorSpace.getArray()->getItem(1).getReference(), PDFContentImageFactory::getIccProfilePlaceholder());

    // A gray picture with an RGB profile: the profile does not describe one component - /DeviceGray, no profile
    QImage gray = ContentImagesTestData::createRgbImage(3, 3).convertToFormat(QImage::Format_Grayscale8);
    gray.setColorSpace(QColorSpace(QColorSpace::SRgb));
    const PDFContentImageSourcePointer graySource = PDFContentImageFactory::create(gray, &errorText);
    QVERIFY2(graySource, qPrintable(errorText));
    QVERIFY(graySource->getIccProfile().isNull());
    QCOMPARE(graySource->getImage().getStream()->getDictionary()->get("ColorSpace").getString(), QByteArray("DeviceGray"));
}

void ContentImagesTest::jp2PassThrough()
{
    // Contract 3, item 4: a minimal JP2 (signature, ftyp, jp2h with ihdr 3 x 2, jp2c) is written unchanged with
    // /JPXDecode, /Width 3, /Height 2 of ihdr, without /ColorSpace and /BitsPerComponent (8.9.5.1: JPEG 2000 gives them)
    const QByteArray data = ContentImagesTestData::createJp2(3, 2);
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(data, QString(), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Jpeg2000);
    const PDFStream* stream = source->getImage().getStream();
    QCOMPARE(*stream->getContent(), data);
    QCOMPARE(stream->getDictionary()->get("Filter").getString(), QByteArray("JPXDecode"));
    QCOMPARE(stream->getDictionary()->get("Width").getInteger(), PDFInteger(3));
    QCOMPARE(stream->getDictionary()->get("Height").getInteger(), PDFInteger(2));
    QVERIFY(stream->getDictionary()->get("ColorSpace").isNull());
    QVERIFY(stream->getDictionary()->get("BitsPerComponent").isNull());
    QCOMPARE(source->getPixels(), QSize(3, 2));

    // A channel definition with an opacity channel (cdef: N 1, Cn 0, Typ 1, Asoc 0; I.5.3.6) would need /SMaskInData:
    // not passed through (and refused, when the installation cannot decode it); a palette (pclr) neither
    const QByteArray opacity = ContentImagesTestData::createBox("cdef", ContentImagesTestData::bigEndian16(1) + ContentImagesTestData::bigEndian16(0) +
                                                                         ContentImagesTestData::bigEndian16(1) + ContentImagesTestData::bigEndian16(0));
    for (const QByteArray& extra : { opacity, ContentImagesTestData::createBox("pclr", QByteArray(8, char(1))) })
    {
        const PDFContentImageSourcePointer refused = PDFContentImageFactory::read(ContentImagesTestData::createJp2(3, 2, extra), QString(), &errorText);
        QVERIFY(!refused || refused->getCoding() != PDFContentImageSource::Coding::Jpeg2000);
    }
}

void ContentImagesTest::jp2HostileBoxes()
{
    // Contract 3, item 4: the walk checks the length of a box against the rest of the data before it enters it, a box
    // of a length 2 (shorter than its header of 8 bytes) is an error, the boxes are at most MAXIMUM_JP2_BOXES, a 64-bit
    // length of 2^63 is longer than any rest. Each file is refused or not passed through; ASan proves no read behind
    // the data.
    using Data = ContentImagesTestData;
    const QByteArray header = Data::createBox("jp2h", Data::jp2ImageHeader(3, 2));
    const QByteArray codestream = Data::createBox("jp2c", QByteArray("\xFF\x4F\xFF\x51", 4));

    QByteArray longBox = Data::jp2Signature() + Data::jp2FileType() + Data::bigEndian32(1000) + QByteArray("jp2h") + Data::jp2ImageHeader(3, 2);
    QByteArray shortBox = Data::jp2Signature() + Data::jp2FileType() + Data::bigEndian32(2) + QByteArray("jp2h") + header + codestream;
    QByteArray manyBoxes = Data::jp2Signature() + Data::jp2FileType() + header;
    for (int i = 0; i < 10000; ++i)
    {
        manyBoxes += Data::createBox("free", QByteArray());
    }
    manyBoxes += codestream;
    QByteArray hugeLength = Data::jp2Signature() + Data::jp2FileType() + header + Data::bigEndian32(1) + QByteArray("jp2c") +
                            Data::bigEndian32(0x80000000u) + Data::bigEndian32(0) + QByteArray("\xFF\x4F\xFF\x51", 4);
    QByteArray truncatedHeader = Data::jp2Signature() + Data::jp2FileType() + Data::createBox("jp2h", Data::createBox("ihdr", QByteArray(6, char(0)))) + codestream;

    for (const QByteArray& data : { longBox, shortBox, manyBoxes, hugeLength, truncatedHeader })
    {
        QString errorText;
        const PDFContentImageSourcePointer source = PDFContentImageFactory::read(data, QString(), &errorText);
        QVERIFY(!source || source->getCoding() != PDFContentImageSource::Coding::Jpeg2000);
    }

    // A codestream box of the length 0 (to the end of the file, I.4 - common in real files) is accepted
    const QByteArray goodHeader = Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::jp2Color());
    const QByteArray toTheEnd = Data::jp2Signature() + Data::jp2FileType() + goodHeader + Data::bigEndian32(0) + QByteArray("jp2c") + Data::jp2Codestream(3, 2);
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(toTheEnd, QString(), &errorText);
    QVERIFY2(source && source->getCoding() == PDFContentImageSource::Coding::Jpeg2000, qPrintable(errorText));

    // MAXIMUM_JP2_BOXES (256) boxes are walked, one more is refused: the signature, ftyp, jp2h, ihdr, colr, jp2c are 6,
    // with 250 free boxes 256, with 251 257
    for (const int freeBoxes : { 250, 251 })
    {
        QByteArray boxes = Data::jp2Signature() + Data::jp2FileType() + goodHeader;
        for (int i = 0; i < freeBoxes; ++i)
        {
            boxes += Data::createBox("free", QByteArray());
        }
        boxes += Data::createBox("jp2c", Data::jp2Codestream(3, 2));
        const PDFContentImageSourcePointer counted = PDFContentImageFactory::read(boxes, QString(), &errorText);
        QCOMPARE(counted && counted->getCoding() == PDFContentImageSource::Coding::Jpeg2000, freeBoxes == 250);
    }

    // A box of jp2h, which runs over the end of jp2h but not over the end of the file: refused (its length is checked
    // against the rest of jp2h)
    const QByteArray overrun = Data::jp2Signature() + Data::jp2FileType() + Data::bigEndian32(8 + 22) + QByteArray("jp2h") + Data::bigEndian32(40) + QByteArray("ihdr") +
                               QByteArray(14, char(1)) + Data::createBox("jp2c", Data::jp2Codestream(3, 2));
    const PDFContentImageSourcePointer overrunSource = PDFContentImageFactory::read(overrun, QString(), &errorText);
    QVERIFY(!overrunSource || overrunSource->getCoding() != PDFContentImageSource::Coding::Jpeg2000);
}

void ContentImagesTest::jp2Packaging()
{
    // Contract 3, item 4, ISO 32000-2 7.4.9: a JP2 file is written unchanged only when its packaging agrees with what
    // is written. The minimal file of the rows passes; each change of one box makes it NOT pass through (it is then
    // decoded by Qt, when the installation can, else refused with the text of item 4):
    //   ftyp without "jp2 " in its compatibility list (I.5.2: a JPX file a JP2 reader cannot read); no colr box; colr
    //   greyscale (17) for 3 components; sYCC, CIEJab, an ICC profile (below); colr of the method 3 (an any-ICC of
    //   JPX); ihdr of 2 components (no color space
    //   of PDF), of varying depths (BPC 0xFF), of the compression type 1; SIZ of another width (7.4.9: "Width and Height
    //   shall match"), of 1 component, of another depth (Ssiz 15: 16 bits); two codestreams; a fragment table; the
    //   codestream before the header (I.5.4).
    using Data = ContentImagesTestData;
    const auto header = [](quint16 components, char depth, char compression)
    {
        return Data::createBox("ihdr", Data::bigEndian32(2) + Data::bigEndian32(3) + Data::bigEndian16(components) + QByteArray(1, depth) + QByteArray(1, compression) + QByteArray(2, char(0)));
    };
    const QByteArray signature = Data::jp2Signature();
    const QByteArray fileType = Data::jp2FileType();
    const QByteArray goodHeader = Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::jp2Color());
    const QByteArray codestream = Data::createBox("jp2c", Data::jp2Codestream(3, 2));

    QString errorText;
    const PDFContentImageSourcePointer good = PDFContentImageFactory::read(signature + fileType + goodHeader + codestream, QString(), &errorText);
    QVERIFY2(good && good->getCoding() == PDFContentImageSource::Coding::Jpeg2000, qPrintable(errorText));

    const std::vector<QByteArray> changed = {
        signature + Data::createBox("ftyp", QByteArray("jpx ") + Data::bigEndian32(0) + QByteArray("jpx ")) + goodHeader + codestream,
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2)) + codestream,
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::jp2Color(17)) + codestream,
        // sYCC (18), CIEJab (19) and an ICC profile alone (METH 2: METH, PREC, APPROX and the bytes of a profile) are
        // allowed by 7.4.9, but the decoder of this program draws only sRGB, greyscale and CMYK (pdfimage.cpp: OpenJPEG
        // reports sYCC as sYCC and the other two as an unknown color space) - a file it cannot draw is not passed
        // through
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::jp2Color(18)) + codestream,
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::jp2Color(19)) + codestream,
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::createBox("colr", QByteArray("\x02\x00\x00", 3) + QByteArray(128, char(1)))) + codestream,
        signature + fileType + Data::createBox("jp2h", Data::jp2ImageHeader(3, 2) + Data::createBox("colr", QByteArray("\x03\x00\x00\x00\x00\x00\x00", 7))) + codestream,
        signature + fileType + Data::createBox("jp2h", header(2, 7, 7) + Data::jp2Color()) + Data::createBox("jp2c", Data::jp2Codestream(3, 2, 2)),
        signature + fileType + Data::createBox("jp2h", header(3, '\xFF', 7) + Data::jp2Color()) + codestream,
        signature + fileType + Data::createBox("jp2h", header(3, 7, 1) + Data::jp2Color()) + codestream,
        signature + fileType + goodHeader + Data::createBox("jp2c", Data::jp2Codestream(4, 2)),
        signature + fileType + goodHeader + Data::createBox("jp2c", Data::jp2Codestream(3, 2, 1)),
        signature + fileType + goodHeader + Data::createBox("jp2c", Data::jp2Codestream(3, 2, 3, 15)),
        signature + fileType + goodHeader + codestream + codestream,
        signature + fileType + goodHeader + Data::createBox("ftbl", QByteArray(8, char(0))) + codestream,
        signature + fileType + codestream + goodHeader,
    };
    for (size_t i = 0; i < changed.size(); ++i)
    {
        errorText.clear();
        const PDFContentImageSourcePointer source = PDFContentImageFactory::read(changed[i], QString(), &errorText);
        QVERIFY2(!source || source->getCoding() != PDFContentImageSource::Coding::Jpeg2000, qPrintable(QString::number(i)));
        if (!source)
        {
            QCOMPARE(errorText, QStringLiteral("The JPEG 2000 file cannot be placed as it is, and this installation cannot decode it."));
        }
    }
}

void ContentImagesTest::jp2ResolutionBox()
{
    // Contract 3, item 5: a JP2 passed through is sized by its resolution box (I.5.3.7), resd before resc, as the other
    // formats. 300 x 150 pixels; resd 1 / 1 x 10^4 grid points a meter = 254 dpi: 300 / 254 x 72 = 85.039 x 42.520
    // points; resc alone of 5 / 1 x 10^3 = 5000 a meter = 127 dpi: 170.079 x 85.039; both: resd; 1 a meter (0.0254
    // dpi, out of 72 ... 2400): 72 dpi, 300 x 150 points
    using Data = ContentImagesTestData;
    const auto file = [](const QByteArray& resolution)
    {
        return Data::jp2Signature() + Data::jp2FileType() + Data::createBox("jp2h", Data::jp2ImageHeader(300, 150) + Data::jp2Color() + resolution) +
               Data::createBox("jp2c", Data::jp2Codestream(300, 150));
    };
    const QByteArray display = Data::jp2Resolution("resd", 1, 1, 4);
    const QByteArray capture = Data::jp2Resolution("resc", 5, 1, 3);
    const struct
    {
        QByteArray resolution;
        QSizeF size;
    } cases[] = { { Data::createBox("res ", display), QSizeF(300.0 / 254.0 * 72.0, 150.0 / 254.0 * 72.0) },
                  { Data::createBox("res ", capture), QSizeF(300.0 / 127.0 * 72.0, 150.0 / 127.0 * 72.0) },
                  { Data::createBox("res ", capture + display), QSizeF(300.0 / 254.0 * 72.0, 150.0 / 254.0 * 72.0) },
                  { Data::createBox("res ", Data::jp2Resolution("resd", 1, 1, 0)), QSizeF(300.0, 150.0) } };
    for (const auto& item : cases)
    {
        QString errorText;
        const PDFContentImageSourcePointer source = PDFContentImageFactory::read(file(item.resolution), QString(), &errorText);
        QVERIFY2(source && source->getCoding() == PDFContentImageSource::Coding::Jpeg2000, qPrintable(errorText));
        QVERIFY2(std::abs(source->getSize().width() - item.size.width()) < 1e-3 && std::abs(source->getSize().height() - item.size.height()) < 1e-3,
                 qPrintable(QStringLiteral("%1 x %2").arg(source->getSize().width()).arg(source->getSize().height())));
    }
}

void ContentImagesTest::limits()
{
    // Contract 3, item 2: readFileData refuses a file larger than its limit without reading it and reads a file of the
    // limit; a PNG header of 70 000 x 70 000 pixels (4.9e9 > MAXIMUM_PIXEL_COUNT = 2^26) is refused before anything is
    // decoded (it has no pixel data: a decoding would fail with another text); a JP2 of the same ihdr is not passed
    // through. MAXIMUM_FILE_SIZE itself has no row (no test allocates gigabytes): it is the same comparison of the size
    // of the open file before a read, with another number.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString eleven = ContentImagesTestData::writeFile(directory, QStringLiteral("eleven.bin"), QByteArray(11, 'a'));
    const QString ten = ContentImagesTestData::writeFile(directory, QStringLiteral("ten.bin"), QByteArray(10, 'b'));

    QString errorText;
    QVERIFY(PDFContentImageFactory::readFileData(eleven, 10, &errorText).isNull());
    QVERIFY(!errorText.isEmpty());
    errorText.clear();
    QCOMPARE(PDFContentImageFactory::readFileData(ten, 10, &errorText), QByteArray(10, 'b'));
    QVERIFY(errorText.isEmpty());
    QVERIFY(PDFContentImageFactory::readFileData(directory.filePath(QStringLiteral("missing.png")), 10, &errorText).isNull());

    const QByteArray png = ContentImagesTestData::createPngHeader(70000, 70000);
    QVERIFY(!PDFContentImageFactory::read(png, QString(), &errorText));
    QVERIFY2(errorText.contains(QStringLiteral("70000")), qPrintable(errorText));

    const PDFContentImageSourcePointer jp2 = PDFContentImageFactory::read(ContentImagesTestData::createJp2(70000, 70000), QString(), &errorText);
    QVERIFY(!jp2 || jp2->getCoding() != PDFContentImageSource::Coding::Jpeg2000);

    // A decoded picture has the same pixel limit (createFrame); a null picture is refused
    QVERIFY(!PDFContentImageFactory::create(QImage(), &errorText));
}

void ContentImagesTest::refusedFormats()
{
    // Contract 3, item 6: an SVG (PDFContentPaintDevice places it), a PDF, a text, an empty file: no source, a text
    const QByteArray svg("<?xml version=\"1.0\"?><svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\"/>");
    QVERIFY(PDFContentImageFactory::isSvg(svg));
    QVERIFY(PDFContentImageFactory::isSvg(QByteArray("\x1F\x8B\x08\x00", 4)));
    QVERIFY(!PDFContentImageFactory::isSvg(QByteArray("<html><svg/></html>")));

    for (const QByteArray& data : { svg, QByteArray("%PDF-1.7\n1 0 obj\n<<>>\nendobj\n"), QByteArray("hello, this is text"), QByteArray() })
    {
        QString errorText;
        QVERIFY(!PDFContentImageFactory::read(data, QString(), &errorText));
        QVERIFY(!errorText.isEmpty());
    }
}

void ContentImagesTest::svgDetectedAsQtDoes()
{
    // Contract 3, item 6 and isSvg: every data, which the SVG image plugin of Qt renders without the check pass
    // (qsvgdocument.cpp, hasSvgHeader: the trimmed text of the first 4096 bytes begins with "<svg" or "<!DOCTYPE svg",
    // or begins with "<?xml" / "<!--" and contains one of them), is an SVG for the editor: read refuses it BEFORE
    // QImageReader opens it, and readSvg places it through the check pass. The first file has its root tag behind
    // byte 4096 (a padded attribute: the first element is not complete in 4096 bytes) and an image naming a picture the
    // row has written - Qt's plugin would read that file into the picture; here it is never read: the image is left
    // out of the bytes Qt gets. The second begins with a DOCTYPE and a comment of 5000 characters; the third with a
    // comment; the fourth is the 5 bytes "<svg " (the plugin of Qt needs 8 bytes, the detector of the editor not).
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = ContentImagesTestData::writeFile(directory, QStringLiteral("x.png"), ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 2), "png"));
    const QByteArray content = "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/><image width=\"5\" height=\"5\" href=\"" + picturePath.toUtf8() + "\"/></svg>";
    const QByteArray padded = "<?xml version=\"1.0\"?><svg xmlns=\"http://www.w3.org/2000/svg\" pad=\"" + QByteArray(5000, 'A') + "\" width=\"10\" height=\"10\">" + content;
    const QByteArray doctype = "<!DOCTYPE svg><!--" + QByteArray(5000, 'c') + "--><svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">" + content;
    const QByteArray comment = "<!-- drawing --><svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">" + content;
    for (const QByteArray& data : { padded, doctype, comment, QByteArray("<svg ") })
    {
        QVERIFY2(PDFContentImageFactory::isSvg(data), data.left(40).constData());
    }

    for (const QByteArray& data : { padded, doctype, comment })
    {
        QString errorText;
        QVERIFY(!PDFContentImageFactory::read(data, QString(), &errorText));
        QCOMPARE(errorText, QStringLiteral("An SVG file is placed as paths, not as an image."));

        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data);
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QVERIFY(!check.data.contains("image") && !check.data.contains("x.png"));
        QCOMPARE(check.leftPictures, 1);
        const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->paths.size(), size_t(1));
        QCOMPARE(picture->droppedPictures, 1);
    }
}

void ContentImagesTest::sizeByResolution()
{
    // Contract 3, item 5: the size is the pixels / the resolution of the file x 72. A PNG of 300 x 150 pixels at 5906
    // pixels a meter (pHYs, PNG 11.3.5.3: 5906 x 0.0254 = 150.01 dpi) is 300 / 150.01 x 72 = 143.99 x 72.00 points
    // (144 x 72 within 0.02); without a resolution (no pHYs) it is 72 dpi - one pixel one point: 300 x 150. A decoded
    // picture has no resolution of a file: 300 x 150 too.
    QImage image = ContentImagesTestData::createRgbImage(300, 150);
    image.setDotsPerMeterX(5906);
    image.setDotsPerMeterY(5906);
    const QByteArray withResolution = ContentImagesTestData::encode(image, "png");
    QVERIFY(withResolution.contains("pHYs"));

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(withResolution, QString(), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QVERIFY2(std::abs(source->getSize().width() - 144.0) < 0.02, qPrintable(QString::number(source->getSize().width())));
    QVERIFY2(std::abs(source->getSize().height() - 72.0) < 0.02, qPrintable(QString::number(source->getSize().height())));

    const QByteArray withoutResolution = ContentImagesTestData::removePngChunk(withResolution, "pHYs");
    QVERIFY(!withoutResolution.contains("pHYs"));
    const PDFContentImageSourcePointer plain = PDFContentImageFactory::read(withoutResolution, QString(), &errorText);
    QVERIFY2(plain, qPrintable(errorText));
    QCOMPARE(plain->getSize(), QSizeF(300.0, 150.0));

    const PDFContentImageSourcePointer picture = PDFContentImageFactory::create(image, &errorText);
    QVERIFY(picture);
    QCOMPARE(picture->getSize(), QSizeF(300.0, 150.0));
}

void ContentImagesTest::readFileOnce()
{
    // Contract 3, item 1: readFile opens the file once; the source holds the coded data, so a deleted file changes
    // nothing - the source still gives its objects
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray png = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(4, 4), "png");
    const QString path = ContentImagesTestData::writeFile(directory, QStringLiteral("picture.png"), png);

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::readFile(path, &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getFileName(), QStringLiteral("picture.png"));
    QVERIFY(QFile::remove(path));

    QVERIFY(source->getImage().isStream());
    QCOMPARE(source->getImage().getStream()->getDictionary()->get("Width").getInteger(), PDFInteger(4));

    // An SVG file is refused by readFile too
    const QString svgPath = ContentImagesTestData::writeFile(directory, QStringLiteral("picture.svg"), QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\"/>"));
    QVERIFY(!PDFContentImageFactory::readFile(svgPath, &errorText));
}

void ContentImagesTest::addToSessionReferences()
{
    // Contract 3, item 3: addToSession adds the profile, the mask and the image in this order as new objects of the
    // session; the image names the two by their provisional references, never by a placeholder; /Interpolate true
    QImage picture(2, 1, QImage::Format_ARGB32);
    picture.setPixel(0, 0, qRgba(255, 0, 0, 255));
    picture.setPixel(1, 0, qRgba(0, 0, 255, 64));
    picture.setColorSpace(QColorSpace(QColorSpace::SRgb));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(picture, &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QVERIFY(source->getSoftMask().isStream());
    QVERIFY(source->getIccProfile().isStream());

    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    const PDFObjectReference image = PDFContentImageFactory::addToSession(fixture.session(), *source, true);
    QVERIFY(image.isValid());

    const PDFObject imageObject = fixture.session()->getNewObject(image);
    QVERIFY(imageObject.isStream());
    const PDFDictionary* dictionary = imageObject.getStream()->getDictionary();
    // The provisional references are numbered from 1 by the session, so the profile has the number of the placeholder
    // of the mask and the mask the number of the placeholder of the profile (1 and 2 of the same generation): the
    // replacement must be one simultaneous one - each reference names the object of its own kind
    const PDFObjectReference mask = dictionary->get("SMask").getReference();
    const PDFObjectReference profile = dictionary->get("ColorSpace").getArray()->getItem(1).getReference();
    QVERIFY(mask != profile);
    QVERIFY(fixture.session()->getNewObject(mask).isStream());
    QCOMPARE(fixture.session()->getNewObject(mask).getStream()->getDictionary()->get("ColorSpace").getString(), QByteArray("DeviceGray"));
    QVERIFY(fixture.session()->getNewObject(profile).isStream());
    QCOMPARE(fixture.session()->getNewObject(profile).getStream()->getDictionary()->get("N").getInteger(), PDFInteger(3));
    QVERIFY(profile.objectNumber < mask.objectNumber && mask.objectNumber < image.objectNumber);
    QVERIFY(dictionary->get("Interpolate").isBool() && dictionary->get("Interpolate").getBool());

    // Twice: two sets of objects
    const PDFObjectReference second = PDFContentImageFactory::addToSession(fixture.session(), *source, false);
    QVERIFY(second.isValid() && second != image);
    QVERIFY(fixture.session()->getNewObject(second).getStream()->getDictionary()->get("Interpolate").isNull());
}

void ContentImagesTest::svgRectangle()
{
    // Contract 4, items 4 and 5: 96 x 48 pixels of CSS (96 a inch) = 72 x 36 points. The rectangle 48 x 24 pixels at
    // the origin (top left, y down) is 36 x 18 points; in the space of the picture (y up: y' = 36 - y) it covers
    // (0, 18) - (36, 36): the top half. Fill (1, 0, 0), no stroke.
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"96\" height=\"48\"", "<rect x=\"0\" y=\"0\" width=\"48\" height=\"24\" fill=\"#ff0000\"/>"), QStringLiteral("a.svg"), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->size, QSizeF(72.0, 36.0));
    QCOMPARE(picture->fileName, QStringLiteral("a.svg"));
    QCOMPARE(picture->paths.size(), size_t(1));

    const PDFContentVectorPath& path = picture->paths.front();
    const QRectF box = path.path.getBoundingBox();
    QVERIFY2(std::abs(box.left() - 0.0) < 1e-6 && std::abs(box.right() - 36.0) < 1e-6, qPrintable(QStringLiteral("%1 %2").arg(box.left()).arg(box.right())));
    QVERIFY2(std::abs(box.top() - 18.0) < 1e-6 && std::abs(box.bottom() - 36.0) < 1e-6, qPrintable(QStringLiteral("%1 %2").arg(box.top()).arg(box.bottom())));
    QVERIFY(path.fillColor.has_value());
    QCOMPARE(*path.fillColor, QColor(255, 0, 0));
    QVERIFY(!path.strokeColor.has_value());
    QCOMPARE(path.fillOpacity, 1.0);
}

void ContentImagesTest::svgStroke()
{
    // Contract 4, item 5: a line with stroke-width 4 and stroke-dasharray "8 4" in a picture 96 px wide = 72 pt (the
    // scale 0.75): the width 3, the dash [6 3] (Qt gives the dash in units of the width: [2 1] x 3)
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"96\" height=\"48\"",
        "<line x1=\"0\" y1=\"24\" x2=\"96\" y2=\"24\" stroke=\"#0000ff\" stroke-width=\"4\" stroke-dasharray=\"8 4\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    const PDFContentVectorPath& path = picture->paths.front();
    QVERIFY(path.strokeColor.has_value());
    QCOMPARE(*path.strokeColor, QColor(0, 0, 255));
    QVERIFY(!path.fillColor.has_value());
    QVERIFY2(std::abs(path.lineWidth - 3.0) < 1e-6, qPrintable(QString::number(path.lineWidth)));
    QCOMPARE(path.dash.getDashArray().size(), size_t(2));
    QVERIFY(std::abs(path.dash.getDashArray()[0] - 6.0) < 1e-6);
    QVERIFY(std::abs(path.dash.getDashArray()[1] - 3.0) < 1e-6);
}

void ContentImagesTest::svgOpacity()
{
    // Contract 4, item 5: fill-opacity 0.5 is the alpha of the color of the brush: fillOpacity 0.5 (the 16 bits of the
    // alpha of QColor: within 1e-3)
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", "<rect width=\"10\" height=\"10\" fill=\"#00ff00\" fill-opacity=\"0.5\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QVERIFY2(std::abs(picture->paths.front().fillOpacity - 0.5) < 1e-3, qPrintable(QString::number(picture->paths.front().fillOpacity)));
}

void ContentImagesTest::svgEvenOdd()
{
    // Contract 4, item 5: fill-rule evenodd is the fill rule of the path
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"",
        "<path d=\"M0 0 L10 0 L10 10 L0 10 Z M2 2 L8 2 L8 8 L2 8 Z\" fill=\"#000000\" fill-rule=\"evenodd\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QVERIFY(picture->paths.front().isFillEvenOdd);
}

void ContentImagesTest::svgTextToPaths()
{
    // Contract 4, item 6: a text is drawn as the outlines of its glyphs: at least one path, nothing else (the result
    // holds paths only), no picture dropped
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"200\" height=\"50\"",
        "<text x=\"10\" y=\"40\" font-family=\"Arial\" font-size=\"30\" fill=\"#000000\">AB</text>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QVERIFY(!picture->paths.empty());
    QCOMPARE(picture->droppedPictures, 0);
    for (const PDFContentVectorPath& path : picture->paths)
    {
        QVERIFY(!path.path.isEmpty());
        QVERIFY(path.fillColor.has_value());
    }
}

void ContentImagesTest::svgExternalImageLeftOut()
{
    // Contract 4, (a), (h) and item 2: the check pass writes the bytes Qt gets and leaves EVERY image out - an address,
    // a data URL, a broken data URL - counted as a dropped picture, so Qt never reads a file and never decodes a picture.
    // (Before the review R16 an external reference refused the whole file and a data URL was decoded twice and kept by
    // Qt; the pictures are dropped by the device anyway, so leaving them out loses nothing that would be placed.) The
    // first reference names a real picture the row has written: the bytes Qt gets hold neither the element nor the
    // address, so the picture of that file never appears. The UNC path and the http address come last: they are left
    // out and never reach anything (no row touches the network or a host).
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = ContentImagesTestData::writeFile(directory, QStringLiteral("x.png"), ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 2), "png"));
    const QByteArray rectangle("<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>");
    const QByteArray nestedSvg = "data:image/svg+xml;base64," + ContentImagesTestData::svgDocument("width=\"5\" height=\"5\"", "<rect width=\"5\" height=\"5\"/>").toBase64();

    const std::vector<QByteArray> references = { QDir::toNativeSeparators(picturePath).toUtf8(), picturePath.toUtf8(), QByteArray("x.png"),
                                                 QByteArray("data:,x.png"), "DATA:image/png;base64," + ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 2), "png").toBase64(),
                                                 nestedSvg, QByteArray(), QByteArray("\\\\nonexistent.invalid\\share\\x.png"), QByteArray("http://example.invalid/x.png") };
    for (const QByteArray& reference : references)
    {
        for (const char* attribute : { "xlink:href", "href" })
        {
            const QByteArray image = "<image x=\"0\" y=\"0\" width=\"5\" height=\"5\" " + QByteArray(attribute) + "=\"" + reference + "\"/>";
            const QByteArray data = ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", rectangle + image);
            const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data);
            QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
            QVERIFY2(!check.data.contains("<image") && (reference.isEmpty() || !check.data.contains(reference)), reference.constData());
            QCOMPARE(check.leftPictures, 1);

            QString errorText;
            const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
            QVERIFY2(picture, qPrintable(errorText));
            QCOMPARE(picture->paths.size(), size_t(1));
            QCOMPARE(picture->droppedPictures, 1);
        }
    }
}

void ContentImagesTest::svgStylesheetLeftOut()
{
    // Contract 4, (b) and item 2: the processing instruction xml-stylesheet makes Qt open its file - the check pass
    // writes no processing instruction (before R16 the file was refused): the rectangle is placed, the instruction is
    // one left out effect
    const QByteArray data = "<?xml version=\"1.0\"?><?xml-stylesheet type=\"text/css\" href=\"style.css\"?>" +
                            ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>");
    const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data);
    QVERIFY(!check.data.contains("xml-stylesheet") && !check.data.contains("style.css"));
    QCOMPARE(check.leftEffects, 1);

    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(picture->droppedEffects, 1);
}

void ContentImagesTest::svgDataImageDropped()
{
    // Contract 4, item 5: an image of a data URL of a picture is inside of the bytes - accepted; Qt draws it as a
    // picture, which the device drops and counts; the rectangle around it is a path
    const QByteArray png = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 2), "png");
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"",
        "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/><image x=\"5\" y=\"5\" width=\"5\" height=\"5\" xlink:href=\"data:image/png;base64," + png.toBase64() + "\"/>"),
        QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedPictures, 1);
    QCOMPARE(picture->paths.size(), size_t(1));
}

void ContentImagesTest::svgForPainterKeepsPictures()
{
    // An SVG drawn with a painter (Sign by Hand, an image page) keeps what is inside of its own bytes: the picture of a
    // data URL, every stop of a gradient, the stroke of a text. The same bytes read into paths lose them as before.
    using S = pdftest::SvgTestSamples;
    const QByteArray data = ContentImagesTestData::svgDocument("width=\"100\" height=\"40\" viewBox=\"0 0 100 40\"",
        "<defs><linearGradient id=\"g\" x1=\"0\" y1=\"0\" x2=\"1\" y2=\"0\"><stop offset=\"0\" stop-color=\"#ff0000\"/><stop offset=\"1\" stop-color=\"#0000ff\"/></linearGradient></defs>"
        "<rect width=\"100\" height=\"20\" fill=\"url(#g)\"/>"
        "<image x=\"0\" y=\"20\" width=\"50\" height=\"20\" xlink:href=\"" + S::dataUrl("image/png", S::png(S::plain(QColor(0, 200, 0)))) + "\"/>"
        "<image x=\"50\" y=\"20\" width=\"25\" height=\"20\" opacity=\"0\" href=\"" + S::dataUrl("image/jpeg", ContentImagesTestData::encode(S::plain(Qt::black), "jpeg")) + "\"/>"
        "<text x=\"80\" y=\"35\" font-size=\"8\" stroke=\"#123456\">a</text>");

    const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data, PDFContentSvgPurpose::Picture);
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QCOMPARE(check.leftPictures, 0);
    QCOMPARE(check.leftEffects, 0);
    QCOMPARE(check.leftTextStrokes, 0);
    QVERIFY(check.data.contains("stroke=\"#123456\""));

    if (!QImageReader::supportedImageFormats().contains("svg"))
    {
        QSKIP("The image formats of Qt have no SVG plugin in this build.");
    }
    PDFImageDataReader dataReader(data);
    const QImage image = dataReader.getReader().read();
    QCOMPARE(image.size(), QSize(100, 40));
    // The gradient goes from red to blue: near its ends the color of the end has nearly all of the 255 steps
    QVERIFY2(image.pixelColor(1, 10).red() > 240 && image.pixelColor(1, 10).blue() < 15, qPrintable(image.pixelColor(1, 10).name()));
    QVERIFY2(image.pixelColor(98, 10).blue() > 240 && image.pixelColor(98, 10).red() < 15, qPrintable(image.pixelColor(98, 10).name()));
    // The picture is green, the one of the opacity 0 is not seen
    QCOMPARE(image.pixelColor(25, 30), QColor(0, 200, 0));
    QCOMPARE(image.pixelColor(60, 30).alpha(), 0);

    const PDFContentSvgCheckResult paths = PDFContentPaintDevice::checkSvg(data);
    QVERIFY(!paths.data.isEmpty());
    QCOMPARE(paths.leftPictures, 2);
    QCOMPARE(paths.leftTextStrokes, 1);
    QCOMPARE(paths.data.count("<stop"), 1);
    QVERIFY(!paths.data.contains("<image"));
}

void ContentImagesTest::svgForPainterReadsNoFile()
{
    // Whatever the address of an image is, the painter gets only pictures, which were decoded from the bytes of the
    // SVG: no file and no SVG inside of the SVG. The network addresses are only text for the check, which opens nothing.
    using S = pdftest::SvgTestSamples;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = S::writeSecretPicture(directory.path());
    QVERIFY(!picturePath.isEmpty());

    const std::vector<QByteArray> references = { picturePath.toUtf8(), QDir::toNativeSeparators(picturePath).toUtf8(), QUrl::fromLocalFile(picturePath).toEncoded(),
                                                 S::dataUrl("image/svg+xml", S::getPictureSvg(picturePath)), S::dataUrl("image/png", S::getPictureSvg(picturePath)),
                                                 QByteArray("\\\\nonexistent.invalid\\share\\x.png"), QByteArray("http://example.invalid/x.png") };
    for (const QByteArray& reference : references)
    {
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(S::svg(S::image(reference)), PDFContentSvgPurpose::Picture);
        QVERIFY2(!check.data.isEmpty(), reference.constData());
        QVERIFY2(!check.data.contains("<image"), reference.constData());
        QCOMPARE(check.leftPictures, 1);
    }

    // Bytes nobody can decode: Qt would open a file with the text of the address. Nothing is drawn and nothing is lost.
    for (const QByteArray& reference : { QByteArray("data:image/png;base64,AAAA"), QByteArray("data:,x.png"), QByteArray() })
    {
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(S::svg(S::image(reference)), PDFContentSvgPurpose::Picture);
        QVERIFY2(!check.data.isEmpty() && !check.data.contains("<image"), reference.constData());
        QCOMPARE(check.leftPictures, 0);
    }

    // A style sheet of a file is not named in the written bytes, the bounds are those of the paths
    const PDFContentSvgCheckResult styled = PDFContentPaintDevice::checkSvg(S::getStyledSvg(QStringLiteral("a.css")), PDFContentSvgPurpose::Picture);
    QVERIFY(!styled.data.isEmpty() && !styled.data.contains("a.css"));
    QCOMPARE(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgUseBomb(10, "#000000"), PDFContentSvgPurpose::Picture).errorText, QStringLiteral("The SVG file is too complex."));
}

void ContentImagesTest::svgForPainterBounds()
{
    // A picture is weighed by its pixels at every draw: 1024 x 1024 pixels are 131 072 steps (8 pixels a step), so 200
    // uses of it (26 million steps) are over MAXIMUM_DRAWINGS (20 million) and 100 uses (13 million) below
    using S = pdftest::SvgTestSamples;
    QImage bitmap(1024, 1024, QImage::Format_Mono);
    bitmap.fill(0);
    const QByteArray picture = S::dataUrl("image/png", S::png(bitmap));
    for (const auto& [count, isAccepted] : { std::pair(100, true), std::pair(200, false) })
    {
        QByteArray content = "<defs><image id=\"i\" width=\"5\" height=\"5\" href=\"" + picture + "\"/></defs>";
        for (int i = 0; i < count; ++i)
        {
            content += "<use xlink:href=\"#i\"/>";
        }
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(S::svg(content), PDFContentSvgPurpose::Picture);
        QCOMPARE(!check.data.isEmpty(), isAccepted);
        QCOMPARE(check.errorText, isAccepted ? QString() : QStringLiteral("The SVG file is too complex."));
    }

    // Stops: the first MAXIMUM_GRADIENT_STOPS, each further one is an effect left out
    QByteArray gradient = "<linearGradient id=\"g\">";
    for (int i = 0; i < PDFContentPaintDevice::MAXIMUM_GRADIENT_STOPS + 3; ++i)
    {
        gradient += "<stop offset=\"0.5\"/>";
    }
    const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(S::svg(gradient + "</linearGradient>"), PDFContentSvgPurpose::Picture);
    QCOMPARE(check.data.count("<stop"), PDFContentPaintDevice::MAXIMUM_GRADIENT_STOPS);
    QCOMPARE(check.leftEffects, 3);
}

void ContentImagesTest::imageReaderReadsNoFile()
{
    // The reader of foreign pictures: an SVG is drawn from the bytes of the check (the green half), the file it names
    // is not read - also when the bytes are given as "svg" and their start does not look like one (the comment is
    // longer than the part a detector looks at)
    using S = pdftest::SvgTestSamples;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString picturePath = S::writeSecretPicture(directory.path());
    const QString stylePath = S::writeSecretStyle(directory.path());
    QVERIFY(!picturePath.isEmpty() && !stylePath.isEmpty());
    if (!QImageReader::supportedImageFormats().contains("svg"))
    {
        QSKIP("The image formats of Qt have no SVG plugin in this build.");
    }

    const QByteArray hidden = S::svg(S::image(picturePath.toUtf8()), "<?xml version=\"1.0\"?><!--" + QByteArray(5000, 'a') + "-->");
    QVERIFY(!PDFContentImageFactory::isSvg(hidden));
    const std::vector<std::pair<QByteArray, QByteArray>> samples = { { S::getPictureSvg(picturePath), QByteArray() }, { S::getPictureSvg(picturePath), "svg" },
                                                                    { S::getStyledSvg(stylePath), QByteArray() }, { hidden, "svg" }, { hidden, "SVG" } };
    for (const auto& [data, format] : samples)
    {
        PDFImageDataReader dataReader(data, format);
        QVERIFY2(dataReader.getErrorText().isEmpty(), qPrintable(dataReader.getErrorText()));
        QCOMPARE(dataReader.getReader().size(), QSize(40, 20));
        const QImage image = dataReader.getReader().read();
        QVERIFY(S::countOwnPixels(image) >= 400);
        QCOMPARE(S::countSecretPixels(image), 0);
    }

    // The image pages of the core, the same way
    const PDFImagePageFactory::ImageInfo info = PDFImagePageFactory::readInfo(S::getPictureSvg(picturePath), QByteArray());
    QCOMPARE(info.frameCount, 1);
    QCOMPARE(info.size, QSize(40, 20));
    QString errorText;
    const std::optional<PDFImagePageFactory::Frame> frame = PDFImagePageFactory::readFrame(S::getPictureSvg(picturePath), info.format, 0, 0.0, &errorText);
    QVERIFY2(frame, qPrintable(errorText));
    QVERIFY(S::countOwnPixels(frame->image) >= 400);
    QCOMPARE(S::countSecretPixels(frame->image), 0);

    // A refused SVG says why
    const QByteArray compressed("\x1F\x8B\x08\x00\x00\x00\x00\x00\x00\x03", 10);
    PDFImageDataReader dataReader(compressed);
    QVERIFY(!dataReader.getReader().canRead());
    QCOMPARE(dataReader.getErrorText(), QStringLiteral("A compressed SVG file cannot be placed. Unpack it and choose the .svg file."));
    QVERIFY(PDFImagePageFactory::readInfo(compressed, QByteArray()).error.contains(dataReader.getErrorText()));
}

void ContentImagesTest::imageReaderRaster()
{
    using S = pdftest::SvgTestSamples;
    using Status = PDFImageDataReader::RasterStatus;
    const QByteArray png = S::png(S::plain(Qt::red));
    QImage image;
    QByteArray format;
    qint64 pixels = 5;
    QCOMPARE(PDFImageDataReader::readRaster(png, { "jpeg", "png" }, 64, &image, &format, &pixels), Status::Read);
    QCOMPARE(image.size(), QSize(8, 8));
    QCOMPARE(image.pixelColor(0, 0), QColor(Qt::red));
    QCOMPARE(format, QByteArray("png"));
    QCOMPARE(pixels, qint64(5 + 64));

    // Every raster format, a format out of the list, one pixel less than the picture has, no picture, an SVG
    QCOMPARE(PDFImageDataReader::readRaster(png, { }, 64, &image), Status::Read);
    QCOMPARE(PDFImageDataReader::readRaster(png, { "jpeg" }, 64, &image), Status::NotAllowed);
    QVERIFY(image.isNull());
    QCOMPARE(PDFImageDataReader::readRaster(png, { }, 63, &image), Status::NotAllowed);
    QVERIFY(image.isNull());
    QCOMPARE(PDFImageDataReader::readRaster(QByteArray("no picture"), { }, 64, &image), Status::Damaged);
    QCOMPARE(PDFImageDataReader::readRaster(png.first(40), { }, 64, &image), Status::Damaged);
    QCOMPARE(PDFImageDataReader::readRaster(S::svg(QByteArray()), { }, 10000, &image), Status::NotAllowed);
    QVERIFY(image.isNull());
}

void ContentImagesTest::svgGzipRefused()
{
    // Contract 4, (c) and item 1: data beginning with the gzip magic 1F 8B are refused by their first two bytes (Qt
    // would inflate them up to 2 GiB). The text says what to do (R16: "what, then what to do").
    QString errorText;
    QVERIFY(!PDFContentPaintDevice::readSvg(QByteArray("\x1F\x8B\x08\x00\x00\x00\x00\x00\x00\x03", 10) + QByteArray(100, 'x'), QString(), &errorText));
    QCOMPARE(errorText, QStringLiteral("A compressed SVG file cannot be placed. Unpack it and choose the .svg file."));
}

void ContentImagesTest::svgUseBomb()
{
    // Contract 4, (d) and item 2: a use costs Qt the bounds AND the draw of its target, a group of ten uses ten times
    // that. The steps by hand: the rectangle draws D0 = 1 + 17 = 18 and bounds B0 = 4 x 18 = 72; a level of ten uses
    // B(k) = 4 + 10 x (4 + B(k-1)) = 44 + 10 B(k-1), D(k) = 1 + 10 x (1 + B(k-1) + D(k-1)):
    //   B1 = 764, D1 = 911; B2 = 7684, D2 = 16 761; B3 = 76 884, D3 = 244 461; B4 = 768 884, D4 = 3 213 461;
    //   B5 = 7 688 884, D5 = 39 823 461; B6 = 76 888 884, D6 = 475 123 461.
    // The use of six levels alone is 1 + B6 + D6 = 552 012 346 steps > MAXIMUM_DRAWINGS (2 x 10^7): refused by the
    // check pass as too complex (the check pass is asked first: with the target of a use not followed Qt would
    // compute the bounds of the nested targets for many seconds, and the device would find nothing to place - another
    // text). The use of three levels is 1 + B3 + D3 = 321 346 steps, far below the bound: such a file is read, every
    // one of its 10^3 rectangles drawn. (Qt has a bound of its own in the draw - QSvgUse::drawCommand draws no more
    // nested uses after 256 + 2 x the level of them below the third level - but none in the bounds it computes for
    // every use it reaches; three levels stay below it.) Ten levels must end at once; a cycle of uses is refused.
    QElapsedTimer timer;
    timer.start();
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");

    QString errorText;
    const PDFContentSvgCheckResult sixLevels = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgUseBomb(6, "none"));
    QVERIFY(sixLevels.data.isEmpty());
    QCOMPARE(sixLevels.errorText, tooComplex);
    QVERIFY(!PDFContentPaintDevice::readSvg(ContentImagesTestData::svgUseBomb(6, "none"), QString(), &errorText));
    QCOMPARE(errorText, tooComplex);

    // Three levels: 1000 drawings of the rectangle, each a path of the picture
    const PDFContentVectorPicturePointer threeLevels = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgUseBomb(3, "#ff0000"), QString(), &errorText);
    QVERIFY2(threeLevels, qPrintable(errorText));
    QCOMPARE(threeLevels->paths.size(), size_t(1000));

    QVERIFY(!PDFContentPaintDevice::readSvg(ContentImagesTestData::svgUseBomb(10, "#ff0000"), QString(), &errorText));
    QCOMPARE(errorText, tooComplex);

    const QByteArray cycle = ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"",
        "<g id=\"a\"><use xlink:href=\"#b\"/></g><g id=\"b\"><use xlink:href=\"#a\"/></g><rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>");
    QVERIFY(!PDFContentPaintDevice::readSvg(cycle, QString(), &errorText));
    QCOMPARE(errorText, tooComplex);

    const QByteArray selfUse = ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", "<g id=\"a\"><rect width=\"5\" height=\"5\"/><use xlink:href=\"#a\"/></g>");
    QVERIFY(!PDFContentPaintDevice::readSvg(selfUse, QString(), &errorText));
    QCOMPARE(errorText, tooComplex);

    // (i): Qt names a node by id, else by xml:id (someId) - the same bomb of xml:id is refused by the check pass alone
    // (asked first: an accepted bomb would make Qt draw 10^9 rectangles)
    const PDFContentSvgCheckResult xmlIdBomb = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgUseBomb(9, "#ff0000", "xml:id"));
    QVERIFY(xmlIdBomb.data.isEmpty());
    QCOMPARE(xmlIdBomb.errorText, tooComplex);

    const qint64 limit = qint64(20000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble()));
    QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
}

void ContentImagesTest::svgHostileWork()
{
    // Contract 4, (f), (h), (i) and item 2: nothing reaches QSvgRenderer that the check pass has not weighed. Each file
    // multiplies the work of Qt; each is refused or reduced by the check pass (asked first: a reduced file gives no
    // multiplier to Qt, a refused one nothing) and then read to its end within the time limit of the row.
    QElapsedTimer timer;
    timer.start();
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");
    QString errorText;

    // A marker bomb: a marker of 1000 rectangles at every vertex of a polyline of 10 000 points (10^7 drawings in Qt,
    // by an attribute and by a rule): the marker and both properties left out - three effects; the polylines placed
    QByteArray marker = "<defs><marker id=\"m\"><g>";
    for (int i = 0; i < 1000; ++i)
    {
        marker += "<rect width=\"1\" height=\"1\" fill=\"#ff0000\"/>";
    }
    marker += "</g></marker></defs>";
    QByteArray points;
    for (int i = 0; i < 10000; ++i)
    {
        points += QByteArray::number(i % 100) + "," + QByteArray::number(i / 100) + " ";
    }
    const QByteArray markerBomb = ContentImagesTestData::svgDocument("width=\"100\" height=\"100\"", "<style>polyline.k{marker-end:url(#m)}</style>" + marker +
                                                                     "<polyline fill=\"none\" stroke=\"#000000\" marker-mid=\"url(#m)\" points=\"" + points + "\"/>" +
                                                                     "<polyline class=\"k\" fill=\"none\" stroke=\"#000000\" points=\"0,0 10,10\"/>");
    PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(markerBomb);
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY(!check.data.contains("marker"));
    QCOMPARE(check.leftEffects, 3);
    PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(markerBomb, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(2));

    // A pattern-fill bomb: 2000 rectangles of 7000 units filled by a pattern (each one a new QImage of the pattern in
    // Qt): the pattern left out, the fill names nothing (no brush), the strokes placed
    QByteArray patternBomb = "<defs><pattern id=\"p\" width=\"10\" height=\"10\" patternUnits=\"userSpaceOnUse\"><rect width=\"5\" height=\"5\" fill=\"#ff0000\"/></pattern></defs>";
    for (int i = 0; i < 2000; ++i)
    {
        patternBomb += "<rect width=\"7000\" height=\"7000\" fill=\"url(#p)\" stroke=\"#000000\"/>";
    }
    patternBomb = ContentImagesTestData::svgDocument("viewBox=\"0 0 1000 1000\"", patternBomb);
    check = PDFContentPaintDevice::checkSvg(patternBomb);
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY(!check.data.contains("pattern"));
    QCOMPARE(check.leftEffects, 1);
    picture = PDFContentPaintDevice::readSvg(patternBomb, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(2000));
    QVERIFY(!picture->paths.front().fillColor.has_value());

    // An opacity-group bomb: groups of two children with the opacity 0.5 - by the attribute, by the attribute style,
    // by a rule of a class - each a buffer of the bounds of a rectangle of 7000 units (7700^2 x 4 = 237 MB) in Qt. The
    // check pass moves the group opacity to the leaves: no group of the written bytes has an opacity, each of the 600
    // leaves has the opacity 0.5, 300 moved group opacities are effects
    QByteArray opacityBomb = "<style>g.o{opacity:0.5}</style>";
    const QByteArray children = "<rect width=\"7000\" height=\"7000\" fill=\"#ff0000\"/><rect width=\"1\" height=\"1\" fill=\"#00ff00\"/>";
    for (int i = 0; i < 100; ++i)
    {
        opacityBomb += "<g opacity=\"0.5\">" + children + "</g><g style=\"opacity:0.5\">" + children + "</g><g class=\"o\">" + children + "</g>";
    }
    opacityBomb = ContentImagesTestData::svgDocument("viewBox=\"0 0 1000 1000\"", opacityBomb);
    check = PDFContentPaintDevice::checkSvg(opacityBomb);
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY(!check.data.contains("<g opacity") && !check.data.contains("style=") && !check.data.contains("<style"));
    QCOMPARE(check.data.count("opacity=\"0.5\""), qsizetype(600));
    QCOMPARE(check.leftEffects, 300);
    picture = PDFContentPaintDevice::readSvg(opacityBomb, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(600));
    QCOMPARE(picture->droppedPictures, 0);
    QVERIFY(std::abs(picture->paths.front().fillOpacity - 0.5) < 1e-3);

    // A text bomb: a text of 5000 characters used 300 times (1.5 x 10^6 characters laid out and outlined by Qt): the
    // characters are weighed - refused
    QByteArray textBomb = "<defs><text id=\"t\" x=\"0\" y=\"10\">" + QByteArray(5000, 'A') + "</text></defs>";
    for (int i = 0; i < 300; ++i)
    {
        textBomb += "<use xlink:href=\"#t\"/>";
    }
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"100\" height=\"100\"", textBomb));
    QVERIFY(check.data.isEmpty());
    QCOMPARE(check.errorText, tooComplex);

    // 48 large embedded pictures: data URLs of PNG headers of 8000 x 8000 pixels (256 MB each, which Qt would decode
    // and keep): left out, never decoded - 48 dropped pictures, the rectangle placed
    const QByteArray largePicture = "<image width=\"10\" height=\"10\" xlink:href=\"data:image/png;base64," + ContentImagesTestData::createPngHeader(8000, 8000).toBase64() + "\"/>";
    QByteArray pictures = "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>";
    for (int i = 0; i < 48; ++i)
    {
        pictures += largePicture;
    }
    pictures = ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", pictures);
    check = PDFContentPaintDevice::checkSvg(pictures);
    QVERIFY(!check.data.contains("data:"));
    QCOMPARE(check.leftPictures, 48);
    picture = PDFContentPaintDevice::readSvg(pictures, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedPictures, 48);
    QCOMPARE(picture->paths.size(), size_t(1));

    // An entity bomb: an internal entity of 4000 characters referenced 10 000 times (4 x 10^7 characters >
    // MAXIMUM_ENTITY_CHARACTERS) in an element, which is left out anyway (the reader expands it before the element is
    // known): refused at the declaration, before a reference is expanded
    QByteArray references;
    for (int i = 0; i < 10000; ++i)
    {
        references += "&a;";
    }
    const QByteArray entityBomb = "<?xml version=\"1.0\"?><!DOCTYPE svg [<!ENTITY a \"" + QByteArray(4000, 'A') + "\">]>" +
                                  ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", "<desc>" + references + "</desc><rect width=\"5\" height=\"5\"/>");
    check = PDFContentPaintDevice::checkSvg(entityBomb);
    QVERIFY(check.data.isEmpty());
    QCOMPARE(check.errorText, tooComplex);

    // A style sheet bomb: 5000 rules of one class, 5000 elements of the class (2.5 x 10^7 rules looked at >
    // MAXIMUM_STYLE_WORK): refused
    QByteArray rules = "<style>";
    QByteArray elements;
    for (int i = 0; i < 5000; ++i)
    {
        rules += ".c{fill:#ff0000}";
        elements += "<rect class=\"c\" width=\"1\" height=\"1\"/>";
    }
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"10\" height=\"10\"", rules + "</style>" + elements));
    QVERIFY(check.data.isEmpty());
    QCOMPARE(check.errorText, tooComplex);

    const qint64 limit = qint64(20000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble()));
    QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
}

void ContentImagesTest::svgStyleResolved()
{
    // Contract 4, item 2: the check pass resolves the style sheets as Qt does and writes the result as attributes. The
    // rule of the identifier wins over the rule of the class although it comes first (the specificity 0x100 > 0x10,
    // QCss::Selector::specificity), the attribute style over every rule, a compound selector ".a.b" matches an
    // element of both classes in any order, a rule with a combinator ("g rect") and one with a pseudo class are left
    // out (two effects; the rectangle in the group keeps the default fill, black). The group opacity 0.5 is moved to
    // its leaves: a leaf of fill-opacity 0.5 is painted with 0.25, its neighbor with 0.5 (one effect).
    const QByteArray data = ContentImagesTestData::svgDocument("width=\"100\" height=\"20\"",
        "<style>#big{fill:#00ff00} .red{fill:#ff0000} .a.b{fill:#00ffff} g rect{fill:#ff00ff} rect:hover{fill:#000080}</style>"
        "<rect id=\"big\" class=\"red\" x=\"0\" width=\"10\" height=\"10\"/>"
        "<rect class=\"red\" x=\"20\" width=\"10\" height=\"10\" style=\"fill:#ffff00\"/>"
        "<rect class=\"b a\" x=\"40\" width=\"10\" height=\"10\"/>"
        "<g><rect x=\"60\" width=\"10\" height=\"10\"/></g>"
        "<g opacity=\"0.5\"><rect x=\"80\" width=\"10\" height=\"10\" fill=\"#0000ff\" fill-opacity=\"0.5\"/><rect x=\"90\" width=\"10\" height=\"10\" fill=\"#0000ff\"/></g>");
    const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(data);
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY(!check.data.contains("<style") && !check.data.contains("class=") && !check.data.contains("style="));
    QCOMPARE(check.leftEffects, 3);

    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(6));
    const QColor expected[6] = { QColor(0, 255, 0), QColor(255, 255, 0), QColor(0, 255, 255), QColor(0, 0, 0), QColor(0, 0, 255), QColor(0, 0, 255) };
    const double opacities[6] = { 1.0, 1.0, 1.0, 1.0, 0.25, 0.5 };
    for (size_t i = 0; i < 6; ++i)
    {
        QVERIFY2(picture->paths[i].fillColor.has_value(), qPrintable(QString::number(i)));
        QCOMPARE(*picture->paths[i].fillColor, expected[i]);
        QVERIFY2(std::abs(picture->paths[i].fillOpacity - opacities[i]) < 1e-3, qPrintable(QStringLiteral("%1: %2").arg(i).arg(picture->paths[i].fillOpacity)));
    }
    QCOMPARE(picture->droppedEffects, 3);
}

void ContentImagesTest::svgPaintedInWorker()
{
    // Contract 4, "Thread": readSvg in a thread, which is not the GUI thread (QSvgRenderer, QPainter on the device,
    // the fonts of the text), gives the paths it gives in the GUI thread
    const QByteArray data = ContentImagesTestData::svgDocument("width=\"200\" height=\"50\"",
        "<rect width=\"20\" height=\"10\" fill=\"#ff0000\"/><text x=\"10\" y=\"40\" font-family=\"Arial\" font-size=\"30\" fill=\"#000000\">AB</text>");
    QString errorText;
    const PDFContentVectorPicturePointer here = PDFContentPaintDevice::readSvg(data, QString(), &errorText);
    QVERIFY2(here, qPrintable(errorText));

    PDFContentVectorPicturePointer there;
    QString threadErrorText;
    std::unique_ptr<QThread> thread(QThread::create([&data, &there, &threadErrorText]() { there = PDFContentPaintDevice::readSvg(data, QString(), &threadErrorText); }));
    thread->start();
    QVERIFY(thread->wait(QDeadlineTimer(qint64(30000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble())))));
    QVERIFY2(there, qPrintable(threadErrorText));
    QCOMPARE(there->paths.size(), here->paths.size());
    QVERIFY(here->paths.size() >= 2);
    for (size_t i = 0; i < here->paths.size(); ++i)
    {
        const QRectF left = here->paths[i].path.getBoundingBox();
        const QRectF right = there->paths[i].path.getBoundingBox();
        QVERIFY(std::abs(left.left() - right.left()) < 1e-9 && std::abs(left.top() - right.top()) < 1e-9 && std::abs(left.width() - right.width()) < 1e-9 &&
                std::abs(left.height() - right.height()) < 1e-9);
        QCOMPARE(here->paths[i].fillColor, there->paths[i].fillColor);
    }
}

void ContentImagesTest::svgUseAllowed()
{
    // Contract 4, (d): one symbol used three times is three paths
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"60\" height=\"10\"",
        "<defs><symbol id=\"s\"><rect width=\"10\" height=\"10\" fill=\"#ff0000\"/></symbol></defs>"
        "<use xlink:href=\"#s\" x=\"0\"/><use xlink:href=\"#s\" x=\"20\"/><use xlink:href=\"#s\" x=\"40\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(3));
}

void ContentImagesTest::svgHugeViewBox()
{
    // Contract 4, item 4: a viewBox of 1e9 x 1e9 pixels is 7.5e8 points, scaled into the limit of a page side: 14 400
    // x 14 400. The rectangle of a tenth of it is 1440 x 1440 points at the top left corner: (0, 12 960) - (1440, 14 400)
    // in the space of the picture, every coordinate finite.
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 1e9 1e9\"", "<rect width=\"1e8\" height=\"1e8\" fill=\"#ff0000\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->size, QSizeF(14400.0, 14400.0));
    QCOMPARE(picture->paths.size(), size_t(1));
    const QRectF box = picture->paths.front().path.getBoundingBox();
    QVERIFY(std::isfinite(box.left()) && std::isfinite(box.top()) && std::isfinite(box.right()) && std::isfinite(box.bottom()));
    QVERIFY2(std::abs(box.left()) < 1e-3 && std::abs(box.right() - 1440.0) < 1e-3, qPrintable(QStringLiteral("%1 %2").arg(box.left()).arg(box.right())));
    QVERIFY2(std::abs(box.top() - 12960.0) < 1e-3 && std::abs(box.bottom() - 14400.0) < 1e-3, qPrintable(QStringLiteral("%1 %2").arg(box.top()).arg(box.bottom())));

    // A width over the int Qt converts it to is refused by the check pass
    QVERIFY(!PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"1e12\" height=\"10\"", "<rect width=\"5\" height=\"5\"/>"), QString(), &errorText));

    // The bound is applied to the number Qt reads: Qt takes the longest beginning of the value, which is a number
    // (QSvgUtils::toDouble) - "1e30.5" is 1e30 for it and "1e12 " 1e12, whatever follows; only the check pass is asked
    for (const char* width : { "1e30.5", "1e12 x", "+1e8e", " 10000001in" })
    {
        QVERIFY2(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"" + QByteArray(width) + "\" height=\"10\"", "<rect width=\"5\" height=\"5\"/>")).data.isEmpty(), width);
        QVERIFY2(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("height=\"" + QByteArray(width) + "\" width=\"10\"", "<rect width=\"5\" height=\"5\"/>")).data.isEmpty(), width);
    }
}

void ContentImagesTest::svgLimits()
{
    // Contract 4, item 5: MAXIMUM_PATHS + 1 rectangles - the device stops at the limit and the file is refused, never a
    // part of the drawing (about 4 MB of text); more than MAXIMUM_SIZE bytes - refused by the length alone (16 MiB +
    // 1 zero bytes)
    QByteArray content;
    content.reserve(qsizetype(PDFContentPaintDevice::MAXIMUM_PATHS + 1) * 48);
    for (size_t i = 0; i <= PDFContentPaintDevice::MAXIMUM_PATHS; ++i)
    {
        content += "<rect x=\"" + QByteArray::number(qulonglong(i % 100)) + "\" width=\"1\" height=\"1\" fill=\"#f00\"/>";
    }
    QString errorText;
    QVERIFY(!PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"100\" height=\"100\"", content), QString(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The SVG file is too complex."));

    QVERIFY(!PDFContentPaintDevice::readSvg(QByteArray(PDFContentPaintDevice::MAXIMUM_SIZE + 1, char(0)), QString(), &errorText));
    QVERIFY2(errorText.contains(QStringLiteral("16 MB")), qPrintable(errorText));

    // Item 2: every written element is a node Qt keeps for the whole render - at most MAXIMUM_WRITTEN_ELEMENTS
    // (250 000): the root and 249 999 empty groups are written (their steps are below MAXIMUM_DRAWINGS: 50 a group -
    // 1 of the draw, 1 of detectCycles, 48 of the parse), one group more is refused by the check pass alone
    QCOMPARE(PDFContentPaintDevice::MAXIMUM_WRITTEN_ELEMENTS, size_t(250000));
    QByteArray groups;
    groups.reserve(250000 * 4);
    for (int i = 0; i < 249999; ++i)
    {
        groups += "<g/>";
    }
    QCOMPARE(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", groups)).data.count("<g/>"), qsizetype(249999));
    const PDFContentSvgCheckResult tooMany = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", groups + "<g/>"));
    QVERIFY(tooMany.data.isEmpty());
    QCOMPARE(tooMany.errorText, QStringLiteral("The SVG file is too complex."));
}

void ContentImagesTest::svgReferenceChains()
{
    // Contract 4, item 2: Qt follows a reference by recursion, so the check pass bounds the longest path of nested
    // nodes with the targets of the uses followed (MAXIMUM_NESTING = 32, the nodes Qt draws at most) and the chain of
    // the references of gradients (MAXIMUM_GRADIENT_CHAIN = 16). Every refusal is of the check pass alone (asked
    // first: an accepted chain of 20 000 links would overflow the stack of Qt).
    QElapsedTimer timer;
    timer.start();
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");

    // A chain of uses: a0 is a rectangle, a(k) uses a(k - 1), the document uses a(n). The path of nodes: the root, the
    // use of the document, n uses, the rectangle = n + 3 nodes: 29 links are 32 nodes (placed: one red rectangle),
    // 30 links 33 (refused)
    const auto useChain = [](int links, const QByteArray& container)
    {
        QByteArray content = "<" + container + " id=\"c\"><rect id=\"a0\" width=\"5\" height=\"5\" fill=\"#ff0000\"/>";
        for (int i = 1; i <= links; ++i)
        {
            content += "<use id=\"a" + QByteArray::number(i) + "\" xlink:href=\"#a" + QByteArray::number(i - 1) + "\"/>";
        }
        content += "</" + container + "><use xlink:href=\"#a" + QByteArray::number(links) + "\"/>";
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    for (const char* container : { "symbol", "defs" })
    {
        for (const int links : { 30, 20000 })
        {
            const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(useChain(links, container));
            QVERIFY2(check.data.isEmpty(), qPrintable(QStringLiteral("%1 %2").arg(QLatin1String(container)).arg(links)));
            QCOMPARE(check.errorText, tooComplex);
        }
    }
    QString errorText;
    PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(useChain(29, "defs"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(*picture->paths.front().fillColor, QColor(255, 0, 0));

    // Plain nesting: the root, n groups and a rectangle are n + 2 nodes - 30 groups placed, 31 refused
    const auto nested = [](int groups)
    {
        QByteArray content;
        for (int i = 0; i < groups; ++i)
        {
            content += "<g>";
        }
        content += "<rect width=\"5\" height=\"5\" fill=\"#0000ff\"/>";
        for (int i = 0; i < groups; ++i)
        {
            content += "</g>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(PDFContentPaintDevice::checkSvg(nested(31)).data.isEmpty());
    picture = PDFContentPaintDevice::readSvg(nested(30), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(*picture->paths.front().fillColor, QColor(0, 0, 255));

    // A chain of gradients, each referring to the next one, which comes after it (Qt resolves such a chain at the
    // first draw, by recursion); the last one has the stop. 16 references: the rectangle is painted by the color of
    // that stop; 17 and 20 000: refused
    const auto gradientChain = [](int links)
    {
        QByteArray content = "<defs>";
        for (int i = 0; i < links; ++i)
        {
            content += "<linearGradient id=\"g" + QByteArray::number(i) + "\" xlink:href=\"#g" + QByteArray::number(i + 1) + "\"/>";
        }
        content += "<linearGradient id=\"g" + QByteArray::number(links) + "\"><stop offset=\"0\" stop-color=\"#00ff00\"/></linearGradient></defs>"
                   "<rect width=\"5\" height=\"5\" fill=\"url(#g0)\"/>";
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    for (const int links : { 17, 20000 })
    {
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(gradientChain(links));
        QVERIFY2(check.data.isEmpty(), qPrintable(QString::number(links)));
        QCOMPARE(check.errorText, tooComplex);
    }
    picture = PDFContentPaintDevice::readSvg(gradientChain(16), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(*picture->paths.front().fillColor, QColor(0, 255, 0));

    const qint64 limit = qint64(20000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble()));
    QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
}

void ContentImagesTest::svgWorkOfTheWalks()
{
    // Contract 4, item 2: the steps of the walks of Qt, at the bound of MAXIMUM_DRAWINGS = 20 000 000 - only the check
    // pass is asked. A polygon of P points has P + 1 elements of its path (its points and the closing line); its own
    // draw weight is x = P + 2, its bounds weight STROKE_WEIGHT x = 4 x; another node weighs 1 and 4; every written
    // element costs PARSE_WEIGHT = 48 steps of the parse; the walk of detectCycles a quarter of the bounds of the root
    // + 1.
    const auto polygon = [](int points, const QByteArray& attributes)
    {
        QByteArray text = "<polygon " + attributes + " points=\"";
        for (int i = 0; i < points; ++i)
        {
            text += "1 1 ";
        }
        return text + "\"/>";
    };
    const auto isAccepted = [](const QByteArray& svg) { return !PDFContentPaintDevice::checkSvg(svg).data.isEmpty(); };
    QCOMPARE(PDFContentPaintDevice::MAXIMUM_DRAWINGS, quint64(20000000));
    QCOMPARE(PDFContentPaintDevice::STROKE_WEIGHT, quint64(4));
    QCOMPARE(PDFContentPaintDevice::PARSE_WEIGHT, quint64(48));

    // (1) A use: the polygon in defs, used 100 times by a document with a viewBox. A use: bounds 4 + 4 x, draw
    //     1 + 4 x + x; defs: bounds 4 + 4 x, draw 1 + (4 x) / 4 + 1; the root: draw 1 + (2 + x) + 100 (1 + 5 x), bounds
    //     4 + (4 + 4 x) + 100 (4 + 4 x). The steps: draw + bounds / 4 + 1 + 48 x 103 elements = 602 x + 5150:
    //     x = 33 214 (P = 33 212) gives 19 999 978, x = 33 215 gives 20 000 580.
    const auto uses = [&polygon](int points)
    {
        QByteArray content = "<defs>" + polygon(points, "id=\"p\"") + "</defs>";
        for (int i = 0; i < 100; ++i)
        {
            content += "<use xlink:href=\"#p\"/>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(isAccepted(uses(33212)));
    QVERIFY(!isAccepted(uses(33213)));

    // (2) A switch computes the bounds of its children at every draw: 15 switches, each holding a group, the innermost
    //     the polygon (32 nodes on the path). A switch around a group g: bounds 4 + bounds(g), draw 1 + bounds(g) +
    //     draw(g); the group adds 4 and 1. With the polygon inside: draw(switch 15) = 61 x + 930, the root: draw
    //     61 x + 931, bounds 124 + 4 x. The steps: 61 x + 931 + 31 + x + 1 + 48 x 32 = 62 x + 2499: x = 322 540
    //     (P = 322 538) gives 19 999 979, x = 322 541 gives 20 000 041.
    const auto switches = [&polygon](int points)
    {
        QByteArray content;
        for (int i = 0; i < 15; ++i)
        {
            content += "<switch><g>";
        }
        content += polygon(points, QByteArray());
        for (int i = 0; i < 15; ++i)
        {
            content += "</g></switch>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(isAccepted(switches(322538)));
    QVERIFY(!isAccepted(switches(322539)));

    // (3) A root, for which Qt has no viewBox, is weighed as a document, whose bounds Qt computes (QSvgDocument::
    //     viewBox, which keeps bounds only when they are not null: bounds, which stay null, are walked by the size of
    //     loadDocument, the size of defaultSize and mapSourceToTarget of the render): three more walks of the bounds.
    //     One polygon: draw 1 + x, bounds 4 + 4 x; the steps: 1 + x + (1 + x) + 1 + 48 x 2 + 3 (4 + 4 x) = 14 x + 111:
    //     x = 1 428 563 (P = 1 428 561) gives 19 999 993, x = 1 428 564 gives 20 000 007. A width or a height in
    //     percent makes each size walk twice (QSvgDocument::size: calculateSizeValue for both sides): five walks,
    //     22 x + 119 - x = 909 085 (P = 909 083) gives 19 999 989, x = 909 086 gives 20 000 011 (a viewBox of a
    //     height 0, which Qt takes for none, beside a width and a height of 50 %). With a viewBox the same polygon is
    //     2 x + 99. The pass takes a root for one with a viewBox, when
    //     the attribute is four numbers with a width and a height above 0 (three numbers, a height of 0: weighed as
    //     none), and - without the attribute - when it has a width and a height, of which neither is 0 (createSvgNode
    //     makes the viewBox of them); a root with one of them only, with a width of 0 or with no number has none.
    const QByteArray largePolygon = polygon(1428562, QByteArray());
    QVERIFY(isAccepted(ContentImagesTestData::svgDocument("width=\"10\"", polygon(1428561, QByteArray()))));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("width=\"10\"", largePolygon)));
    QVERIFY(isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 0\" width=\"50%\" height=\"50%\"", polygon(909083, QByteArray()))));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 0\" width=\"50%\" height=\"50%\"", polygon(909084, QByteArray()))));
    QVERIFY(isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", largePolygon)));
    QVERIFY(isAccepted(ContentImagesTestData::svgDocument("width=\"10\" height=\"5%\"", largePolygon)));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10\"", largePolygon)));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 0\"", largePolygon)));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("width=\"0\" height=\"10\"", largePolygon)));
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("width=\"10\" height=\"abc\"", largePolygon)));
    // A viewBox, which is not four numbers, beside a width and a height: weighed as none (the pass does not rely on
    // how Qt splits such a text)
    QVERIFY(!isAccepted(ContentImagesTestData::svgDocument("viewBox=\"0 0 10\" width=\"10\" height=\"10\"", largePolygon)));
}

void ContentImagesTest::svgStyleWork()
{
    // Contract 4, item 2: every step of the resolver of the style sheets is counted to MAXIMUM_STYLE_WORK (4 000 000)
    // before it is done, and the resolver reads the text of a style sheet once. Each file below made the resolver do
    // work it did not count; each is now read in a moment or refused in a moment.
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");
    const qint64 limit = qint64(2000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble()));
    const QByteArray rectangle = "<rect class=\"k\" width=\"5\" height=\"5\"/>";
    QElapsedTimer timer;

    // (1) 200 000 at-rules: each is left out (200 000 effects), none makes the resolver search to the end of the text
    {
        QByteArray style = "<style>";
        for (int i = 0; i < 200000; ++i)
        {
            style += "@a{}";
        }
        timer.start();
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", style + "</style>" + rectangle));
        QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QCOMPARE(check.leftEffects, 200000);
    }

    // (2) One rule with 200 000 declarations of names no property has, and fill at its end: only the fill is kept
    {
        QByteArray style = "<style>rect{";
        for (int i = 0; i < 200000; ++i)
        {
            style += "a" + QByteArray::number(i, 36) + ":1;";
        }
        style += "fill:#ff0000}</style>";
        timer.start();
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", style + rectangle));
        QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QVERIFY(check.data.contains("fill=\"#ff0000\""));
    }

    // (3) The class of an element 20 000 times and 20 000 rules of that class: the element has ONE class, so the
    //     style work is 20 000 words + 20 000 rules + 20 000 declarations - accepted, the last rule wins. (Each word
    //     taken as a class of its own would look at 4 x 10^8 rules: refused.)
    {
        QByteArray style = "<style>";
        for (int i = 0; i < 19999; ++i)
        {
            style += ".k{fill:#0000ff}";
        }
        style += ".k{fill:#00ff00}</style>";
        QByteArray classes;
        for (int i = 0; i < 20000; ++i)
        {
            classes += "k ";
        }
        timer.start();
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", style + "<rect class=\"" + classes + "\" width=\"5\" height=\"5\"/>"));
        QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QVERIFY(check.data.contains("fill=\"#00ff00\""));
    }

    // (4) An element of 50 000 classes and 60 000 rules ".c0.c49999": every rule is matched by two comparisons of
    //     numbers (the work: 50 000 + 60 000 + 60 000)
    {
        QByteArray style = "<style>";
        for (int i = 0; i < 60000; ++i)
        {
            style += ".c0.c49999{fill:#ff00ff}";
        }
        style += "</style>";
        QByteArray classes;
        for (int i = 0; i < 50000; ++i)
        {
            classes += "c" + QByteArray::number(i) + " ";
        }
        timer.start();
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", style + "<rect class=\"" + classes + "\" width=\"5\" height=\"5\"/>"));
        QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QVERIFY(check.data.contains("fill=\"#ff00ff\""));
    }

    // (5) The bounds themselves: a style sheet of more than MAXIMUM_STYLE_WORK characters; more than MAXIMUM_STYLE_RULES
    //     (65 536) selectors; 2001 rules looked at by 2000 elements (4 002 000 steps and their declarations) - refused;
    //     1000 rules and 1000 elements (1 000 000 rules looked at, 1 000 000 declarations, the text) - accepted
    {
        timer.start();
        QByteArray longStyle = "<style>";
        longStyle += QByteArray(int(PDFContentPaintDevice::MAXIMUM_STYLE_WORK) + 1, ' ');
        PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", longStyle + "</style>" + rectangle));
        QVERIFY(check.data.isEmpty());
        QCOMPARE(check.errorText, tooComplex);

        QByteArray manyRules = "<style>";
        for (int i = 0; i <= PDFContentPaintDevice::MAXIMUM_STYLE_RULES; ++i)
        {
            manyRules += ".z" + QByteArray::number(i) + ",";
        }
        manyRules += ".z{fill:#ff0000}</style>";
        check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", manyRules + rectangle));
        QVERIFY(check.data.isEmpty());
        QCOMPARE(check.errorText, tooComplex);

        const auto product = [&rectangle](int rules, int elements)
        {
            QByteArray content = "<style>";
            for (int i = 0; i < rules; ++i)
            {
                content += ".k{fill:#ff0000}";
            }
            content += "</style>";
            for (int i = 0; i < elements; ++i)
            {
                content += rectangle;
            }
            return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
        };
        check = PDFContentPaintDevice::checkSvg(product(2001, 2000));
        QVERIFY(check.data.isEmpty());
        QCOMPARE(check.errorText, tooComplex);
        check = PDFContentPaintDevice::checkSvg(product(1000, 1000));
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QVERIFY2(timer.elapsed() < 10 * limit, qPrintable(QString::number(timer.elapsed())));
    }
}

void ContentImagesTest::svgGeometryRewritten()
{
    // Contract 4, item 2: the numbers of the geometry are written again from the tokens of the check pass, so Qt reads
    // exactly the numbers the pass counted. The expected texts are the tokens of the input, each followed by one space
    // (path data) or separated by one space (a list).
    const auto written = [](const QByteArray& content)
    {
        return PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content));
    };

    // Path data: implicit repeats, numbers without a separator ("1-2", ".5.5"), the flags of an arc without one
    // ("015 5": the flags 0 and 1, then 5 and 5); the data end at the first error (X is no command)
    PDFContentSvgCheckResult check = written("<path d=\"M0 0 1-2-3-4L5,6.5.5 7a5 5 0 015 5zX9 9L1 1\"/>");
    QVERIFY2(check.data.contains("d=\"M 0 0 1 -2 -3 -4 L 5 6.5 .5 7 a 5 5 0 0 1 5 5 z \""), check.data.constData());
    // A command with a part of its numbers ends the data before it; data, which do not begin with a moveto, are empty
    check = written("<path d=\"M1 2L3 4 5\"/><path d=\"L1 2\"/>");
    QVERIFY2(check.data.contains("d=\"M 1 2 L 3 4 \"") && check.data.count(" d=") == 1, check.data.constData());

    // A list of points and a dash array (Qt reads "1-2" as two numbers and stops at a text)
    check = written("<polyline points=\"0,0 10-5.5.5 7 ,8 9px 1 1\" stroke=\"#000000\" stroke-dasharray=\"4,2 1-3x9\"/>");
    QVERIFY2(check.data.contains("points=\"0 0 10 -5.5 .5 7 8 9\""), check.data.constData());
    QVERIFY2(check.data.contains("stroke-dasharray=\"4 2 1 -3\""), check.data.constData());

    // A dash array of 65 numbers is left out, however it is written (".1.1.1" are numbers without a separator); 64 stay
    QByteArray dashes;
    for (int i = 0; i < 64; ++i)
    {
        dashes += ".1";
    }
    check = written("<line x2=\"5\" stroke=\"#000000\" stroke-dasharray=\"" + dashes + "\"/>");
    QVERIFY(check.data.contains("stroke-dasharray=\".1 .1 "));
    QCOMPARE(check.leftEffects, 0);
    check = written("<line x2=\"5\" stroke=\"#000000\" stroke-dasharray=\"" + dashes + ".1\"/>");
    QVERIFY(!check.data.contains("stroke-dasharray"));
    QCOMPARE(check.leftEffects, 1);
    // No number: a solid line, as Qt draws it
    check = written("<line x2=\"5\" stroke=\"#000000\" stroke-dasharray=\"abc\"/>");
    QVERIFY(check.data.contains("stroke-dasharray=\"none\""));

    // The width and the height of the root are written again as Qt reads them (QSvgUtils::parseLength: the unit is
    // chopped from the end of the trimmed value, the number is its beginning): "96abcpx" is 96 px, " 4.8e1 " is 48; a
    // value, which does not begin with a number of the check pass (here 70 digits: Qt would read them), is not
    // written - no width; preserveAspectRatio of the root, which Qt reads nowhere, is not written. The picture has the
    // size of the written numbers: 96 x 48 px = 72 x 36 pt.
    const QByteArray rootRectangle = "<rect width=\"48\" height=\"24\" fill=\"#ff0000\"/>";
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"96abcpx\" height=\" 4.8e1 \" preserveAspectRatio=\"none\"", rootRectangle));
    QVERIFY2(check.data.contains(" width=\"96px\" height=\"4.8e1\">"), check.data.constData());
    QVERIFY(!check.data.contains("preserveAspectRatio"));
    QString rootErrorText;
    const PDFContentVectorPicturePointer rootPicture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"96abcpx\" height=\" 4.8e1 \"", rootRectangle), QString(), &rootErrorText);
    QVERIFY2(rootPicture, qPrintable(rootErrorText));
    QCOMPARE(rootPicture->size, QSizeF(72.0, 36.0));
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"" + QByteArray(69, '0') + "1\" height=\"50%\"", rootRectangle));
    QVERIFY2(check.data.contains("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" height=\"50%\">"), check.data.left(300).constData());

    // A symbol always has a viewBox of four numbers: its own (the unit of a length dropped, as Qt drops it), else the
    // unit one without a size (Qt would ask the document for its bounds, at every such symbol)
    check = written("<symbol viewBox=\"0,0 24px 24\" width=\"48\" height=\"48\"/><symbol width=\"48\" height=\"48\"/><symbol viewBox=\"0 0 0 0\"/><symbol viewBox=\"1 2 3\"/>");
    QVERIFY2(check.data.contains("<symbol viewBox=\"0 0 24 24\" width=\"48\" height=\"48\"/>"), check.data.constData());
    QCOMPARE(check.data.count("<symbol viewBox=\"0 0 1 1\" overflow=\"visible\"/>"), 3);

    // 100 000 symbols without a viewBox in a document without one: read in a moment (each would have made Qt compute
    // the bounds of the whole document)
    QElapsedTimer timer;
    timer.start();
    QByteArray symbols = "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>";
    for (int i = 0; i < 100000; ++i)
    {
        symbols += "<symbol/>";
    }
    const QByteArray symbolDocument = ContentImagesTestData::svgDocument("width=\"\"", symbols);
    QCOMPARE(PDFContentPaintDevice::checkSvg(symbolDocument).data.count("<symbol viewBox=\"0 0 1 1\" overflow=\"visible\"/>"), 100000);
    QString errorText;
    PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(symbolDocument, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));

    // Only the first stop of a gradient is written (the device paints a gradient by it; Qt adds a stop by a search and
    // a copy of all the stops before it): 50 000 stops are one, the rectangle has the color of the first
    QByteArray stops = "<linearGradient id=\"g\"><stop offset=\"0\" stop-color=\"#0000ff\"/>";
    for (int i = 0; i < 50000; ++i)
    {
        stops += "<stop offset=\"1\" stop-color=\"#ff0000\"/>";
    }
    const QByteArray gradientDocument = ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", stops + "</linearGradient><rect width=\"5\" height=\"5\" fill=\"url(#g)\"/>");
    QCOMPARE(PDFContentPaintDevice::checkSvg(gradientDocument).data.count("<stop"), 1);
    picture = PDFContentPaintDevice::readSvg(gradientDocument, QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(*picture->paths.front().fillColor, QColor(0, 0, 255));
    QCOMPARE(picture->approximatedFills, 1);

    // The rewritten geometry draws what the file says: a path of two subpaths, relative commands and an arc
    picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"96\" height=\"96\"", "<path fill=\"#ff0000\" d=\"M0 0h48v48h-48zm48 48 48 0 0 48-48 0z\"/>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    // 96 px = 72 pt; two squares of 36 pt: the top left one and the bottom right one - the bounding box is the picture
    const QRectF box = picture->paths.front().path.getBoundingBox();
    QVERIFY2(std::abs(box.left()) < 1e-6 && std::abs(box.top()) < 1e-6 && std::abs(box.width() - 72.0) < 1e-6 && std::abs(box.height() - 72.0) < 1e-6,
             qPrintable(QStringLiteral("%1 %2 %3 %4").arg(box.left()).arg(box.top()).arg(box.width()).arg(box.height())));

    const qint64 limit = qint64(20000 * qMax(1.0, qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble()));
    QVERIFY2(timer.elapsed() < limit, qPrintable(QString::number(timer.elapsed())));
}

void ContentImagesTest::svgTextBounds()
{
    // Contract 4, items 2 and 6: the characters of all texts are bounded (MAXIMUM_TEXT_CHARACTERS = 20 000, the texts
    // of the target of a use counted at every use), a text and a tspan weigh TEXT_WEIGHT = 512 steps for their fonts
    // and CHARACTER_WEIGHT = 256 steps a character. Only the check pass is asked for the refusals.
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");
    const auto text = [](int characters) { return QByteArray("<text x=\"1\" y=\"8\" font-size=\"4\">") + QByteArray(characters, 'a') + "</text>"; };

    QVERIFY(!PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", text(20000))).data.isEmpty());
    PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", text(20001)));
    QVERIFY(check.data.isEmpty());
    QCOMPARE(check.errorText, tooComplex);

    // A text of 100 characters and 199 uses of it are 20 000 characters (Qt lays the text itself out too, for the
    // bounds of a document), 200 uses 20 100
    const auto used = [&text](int uses)
    {
        QByteArray content = "<defs><g id=\"t\">" + text(100) + "</g></defs>";
        for (int i = 0; i < uses; ++i)
        {
            content += "<use xlink:href=\"#t\"/>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(!PDFContentPaintDevice::checkSvg(used(199)).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(used(200)).data.isEmpty());

    // The fonts: a text without a character is 1 + 512 = 513 steps of the draw, 4 + 512 = 516 of the bounds (a
    // quarter, 129, for detectCycles) and 48 of the parse: 690 a text; the root 1 + 1 + 1 + 48 more. 28 985 texts are
    // 19 999 701 steps, 28 986 are 20 000 391
    const auto texts = [&text](int count)
    {
        QByteArray content;
        for (int i = 0; i < count; ++i)
        {
            content += text(0);
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(!PDFContentPaintDevice::checkSvg(texts(28985)).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(texts(28986)).data.isEmpty());

    // A line break of a textArea is a paragraph Qt lays out at every draw and at every computation of the bounds: it
    // is one character - counted (20 000 line breaks are placed nowhere, but accepted; 20 001 refused; 100 of them
    // used 199 times are 20 000, 200 times 20 100) and weighed by CHARACTER_WEIGHT in the draw and in the bounds.
    // The weight at the bound of MAXIMUM_DRAWINGS: a textArea of n line breaks in 15 nested switches, each holding a
    // group (the 32 nodes of svgWorkOfTheWalks (2)). The textArea: draw D = 1 + 512 + n (1 + 256) = 513 + 257 n,
    // bounds B = 4 + 512 + 256 n = 516 + 256 n. A switch around a group around c: bounds 8 + bounds(c), draw
    // 6 + bounds(c) + draw(c) - so the 15th: bounds 120 + B, draw 6 x 15 + 8 (0 + 1 + ... + 14) + 15 B + D =
    // 930 + 15 B + D. The root: draw 931 + 15 B + D, bounds 124 + B. The steps: draw + bounds / 4 + 1 +
    // 48 (32 + n) elements = 10 881 + 4209 n: n = 4749 gives 19 999 422, n = 4750 gives 20 003 631.
    const auto area = [](int breaks, const QByteArray& attributes)
    {
        QByteArray content = "<textArea " + attributes + ">";
        for (int i = 0; i < breaks; ++i)
        {
            content += "<tbreak/>";
        }
        return content + "</textArea>";
    };
    const auto nested = [](const QByteArray& content)
    {
        QByteArray result;
        for (int i = 0; i < 15; ++i)
        {
            result += "<switch><g>";
        }
        result += content;
        for (int i = 0; i < 15; ++i)
        {
            result += "</g></switch>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", result);
    };
    QVERIFY(!PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", area(20000, "width=\"5\""))).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", area(20001, "width=\"5\""))).data.isEmpty());
    const auto usedArea = [&area](int uses)
    {
        QByteArray content = "<defs>" + area(100, "id=\"t\"") + "</defs>";
        for (int i = 0; i < uses; ++i)
        {
            content += "<use xlink:href=\"#t\"/>";
        }
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", content);
    };
    QVERIFY(!PDFContentPaintDevice::checkSvg(usedArea(199)).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(usedArea(200)).data.isEmpty());
    QVERIFY(!PDFContentPaintDevice::checkSvg(nested(area(4749, "width=\"5\""))).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(nested(area(4750, "width=\"5\""))).data.isEmpty());

    // A character of a textArea weighs AREA_CHARACTER_WEIGHT = 512 (Qt breaks the text into the lines of its width),
    // also in a tspan of it. A textArea of c characters in one switch holding a group: D = 513 + 512 c, B = 516 +
    // 512 c; the switch: draw 6 + B + D; the root: draw 7 + B + D, bounds 12 + B; the steps: 7 + B + D +
    // (12 + B) / 4 + 1 + 48 x 4 = 1361 + 1152 c: c = 17 359 gives 19 998 929, c = 17 360 gives 20 000 081. The same
    // characters as a text (256 a character: 1361 + 576 c) are far below the bound.
    QCOMPARE(PDFContentPaintDevice::AREA_CHARACTER_WEIGHT, quint64(512));
    const auto wrapped = [](const QByteArray& element, int characters, bool isTspan)
    {
        const QByteArray text = isTspan ? "<tspan>" + QByteArray(characters, 'a') + "</tspan>" : QByteArray(characters, 'a');
        return ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", "<switch><g><" + element + " x=\"1\" y=\"8\">" + text + "</" + element + "></g></switch>");
    };
    QVERIFY(!PDFContentPaintDevice::checkSvg(wrapped("textArea", 17359, false)).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(wrapped("textArea", 17360, false)).data.isEmpty());
    QVERIFY(!PDFContentPaintDevice::checkSvg(wrapped("text", 17360, false)).data.isEmpty());
    // In a tspan: the tspan is one more element with TEXT_WEIGHT in the draw and in the bounds (D is 1 + 512 more, B
    // 512 more, the parse 48 more): 1361 + 513 + 512 + 512 / 4 + 48 + 1152 c = 2562 + 1152 c: c = 17 358 gives
    // 19 998 978, c = 17 359 gives 20 000 130
    QVERIFY(!PDFContentPaintDevice::checkSvg(wrapped("textArea", 17358, true)).data.isEmpty());
    QVERIFY(PDFContentPaintDevice::checkSvg(wrapped("textArea", 17359, true)).data.isEmpty());

    // A font-family of more than MAXIMUM_FONT_FAMILY_LENGTH (256) characters is left out (an effect): Qt looks every
    // name of the list up in the fonts of the system
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"", "<text font-family=\"" + QByteArray(257, 'f') + "\">a</text><text font-family=\"" + QByteArray(256, 'f') + "\">a</text>"));
    QCOMPARE(check.data.count("font-family="), 1);
    QCOMPARE(check.leftEffects, 1);

    // A text is still painted as the outlines of its glyphs, filled by its color, with a tspan of another color
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"200\" height=\"50\"",
        "<text x=\"10\" y=\"40\" font-size=\"30\" fill=\"#ff0000\">Ab<tspan fill=\"#0000ff\">cd</tspan></text>"), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QVERIFY(picture->paths.size() >= 2);
    QCOMPARE(*picture->paths.front().fillColor, QColor(255, 0, 0));
    QCOMPARE(*picture->paths.back().fillColor, QColor(0, 0, 255));
    for (const PDFContentVectorPath& path : picture->paths)
    {
        QVERIFY(!path.strokeColor.has_value());
        const QRectF box = path.path.getBoundingBox();
        // Inside of the picture (150 x 37.5 pt), above its base line region: the glyphs stand where the text is
        QVERIFY2(box.left() >= 0.0 && box.right() <= 150.0 && box.top() >= 0.0 && box.bottom() <= 37.5, qPrintable(QStringLiteral("%1 %2 %3 %4").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom())));
    }
}

void ContentImagesTest::svgTextOutlineAsQt()
{
    // Contract 4, item 6: the engine of the device lays the characters of a text item out again, to take the outlines
    // glyph by glyph. The glyphs must stand where Qt draws them. The reference is Qt's own outline of the same items:
    // the layout QSvgText::draw_helper of Qt 6.11.2 makes of a text (one paragraph, its runs as formats with the pixel
    // size of the font and no hinting, wrapped nowhere, the line at -ascent, moved by half its width for text-anchor
    // middle, drawn by QTextLine::draw at x, y under the transform of the viewBox), drawn on a device of the test, whose
    // engine fills each item by the DEFAULT QPaintEngine::drawTextItem (QFontEngine::addOutlineToPath: Qt's glyphs at
    // Qt's positions). (The stroke of the text was this reference before; the check pass now gives no text a stroke,
    // so every text below has its stroke left out and counted once.) The points of the fill and of the reference are
    // the same, in the same order. The font is the Liberation Sans of the resources of the library, added to the fonts
    // of the application (the offscreen platform has no font of its own: its box glyphs are drawn differently by the
    // two ways). The texts: a plain one; font-variant: small-caps (the layout of Qt's SVG text does not apply it - a
    // second layout with the font of the item would: capitals of 0.7 of the size where Qt placed lower case letters);
    // a text anchored at its middle; a tspan of another size; and, when the font has the letters, a text written from
    // the right to the left alone and beside Latin. The size 300 x 100 is 225 x 75 points, the render target 1000 x
    // 333.33 units (10 / 3 a unit of the SVG); a point of the target is (0.225 x, 75 - 0.225 y) of the picture.
    QFile fontFile(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
    QVERIFY(fontFile.open(QFile::ReadOnly));
    const QByteArray fontData = fontFile.readAll();
    const int fontId = QFontDatabase::addApplicationFontFromData(fontData);
    QVERIFY(fontId >= 0);
    const auto removeFont = qScopeGuard([fontId]() { QFontDatabase::removeApplicationFont(fontId); });
    const QByteArray family = QFontDatabase::applicationFontFamilies(fontId).value(0).toUtf8();
    QVERIFY(!family.isEmpty());

    struct Case
    {
        QByteArray svg;
        std::vector<ContentImagesTextRun> runs;
        qreal x = 20.0;
        bool isMiddle = false;
    };
    const QByteArray attributes = " font-family=\"" + family + "\" font-size=\"40\" fill=\"#ff0000\" stroke=\"#0000ff\">";
    const QString hebrew = QString::fromUtf8("\xD7\x90\xD7\x91\xD7\x92");
    std::vector<Case> cases = {
        { "<text x=\"20\" y=\"60\"" + attributes + "Abc</text>", { { QStringLiteral("Abc"), 40.0, false } }, 20.0, false },
        { "<text x=\"20\" y=\"60\" font-variant=\"small-caps\"" + attributes + "abc</text>", { { QStringLiteral("abc"), 40.0, true } }, 20.0, false },
        { "<text x=\"20\" y=\"60\" font-variant=\"small-caps\"" + attributes + "Ab cD</text>", { { QStringLiteral("Ab cD"), 40.0, true } }, 20.0, false },
        { "<text x=\"150\" y=\"60\" text-anchor=\"middle\"" + attributes + "Ab cd</text>", { { QStringLiteral("Ab cd"), 40.0, false } }, 150.0, true },
        { "<text x=\"20\" y=\"60\"" + attributes + "Ab<tspan font-size=\"20\">cd</tspan>e</text>",
          { { QStringLiteral("Ab"), 40.0, false }, { QStringLiteral("cd"), 20.0, false }, { QStringLiteral("e"), 40.0, false } }, 20.0, false },
    };
    if (QRawFont(fontData, 40.0).supportsCharacter(QChar(0x05D0)))
    {
        // alef, bet, gimel (U+05D0 ... U+05D2)
        cases.push_back({ "<text x=\"20\" y=\"60\"" + attributes + "\xD7\x90\xD7\x91\xD7\x92</text>", { { hebrew, 40.0, false } }, 20.0, false });
        cases.push_back({ "<text x=\"20\" y=\"60\"" + attributes + "Ab \xD7\x90\xD7\x91\xD7\x92 cd</text>", { { QStringLiteral("Ab ") + hebrew + QStringLiteral(" cd"), 40.0, false } }, 20.0, false });
    }

    // Qt's outline of a case: the points of its paths in the space of the picture
    const auto reference = [&family](const Case& item)
    {
        ContentImagesReferenceDevice device(QSize(1000, 334));
        QPainter painter(&device);
        painter.scale(10.0 / 3.0, 10.0 / 3.0);
        QString paragraph;
        QList<QTextLayout::FormatRange> formats;
        for (const ContentImagesTextRun& run : item.runs)
        {
            QFont font = painter.font();
            font.setFamilies({ QString::fromUtf8(family) });
            font.setPointSizeF(run.size);
            if (run.isSmallCaps)
            {
                font.setCapitalization(QFont::SmallCaps);
            }
            font.setPixelSize(int(font.pointSizeF()));
            font.setHintingPreference(QFont::PreferNoHinting);
            QTextLayout::FormatRange range;
            range.start = int(paragraph.size());
            range.length = int(run.text.size());
            range.format.setFont(font);
            formats.append(range);
            paragraph += run.text;
        }
        QTextLayout layout(paragraph);
        QTextOption option = layout.textOption();
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.setFormats(formats);
        layout.beginLayout();
        while (layout.createLine().isValid())
        {
        }
        layout.endLayout();
        qreal y = 0.0;
        for (int i = 0; i < layout.lineCount(); ++i)
        {
            QTextLine line = layout.lineAt(i);
            const qreal x = item.isMiddle ? -0.5 * line.naturalTextWidth() : 0.0;
            if (i == 0)
            {
                y -= line.ascent();
            }
            line.setPosition(QPointF(x, y));
            y += 1.1 * line.height();
        }
        layout.draw(&painter, QPointF(item.x, 60.0));
        painter.end();

        std::vector<QPointF> points;
        for (const QPainterPath& path : device.engine()->paths)
        {
            for (int i = 0; i < path.elementCount(); ++i)
            {
                points.push_back(QPointF(path.elementAt(i).x * 0.225, 75.0 - path.elementAt(i).y * 0.225));
            }
        }
        return points;
    };

    for (const Case& item : cases)
    {
        const QString text = QString::fromUtf8(item.svg);
        QString errorText;
        const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"", item.svg), QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->droppedTexts, 0);
        QCOMPARE(picture->droppedTextStrokes, 1);

        std::vector<QPointF> filled;
        for (const PDFContentVectorPath& path : picture->paths)
        {
            QVERIFY2(path.fillColor.has_value() && !path.strokeColor.has_value(), qPrintable(text));
            for (const PDFContentPath::Segment& segment : path.path.getSegments())
            {
                const int pointCount = segment.type == PDFContentPath::SegmentType::CurveTo ? 3 : (segment.type == PDFContentPath::SegmentType::Close ? 0 : 1);
                for (int j = 0; j < pointCount; ++j)
                {
                    filled.push_back(segment.points[j]);
                }
            }
        }
        const std::vector<QPointF> expected = reference(item);
        QVERIFY2(filled.size() >= 4, qPrintable(text));
        QVERIFY2(filled.size() == expected.size(), qPrintable(QStringLiteral("%1: %2 points, %3 of Qt").arg(text).arg(filled.size()).arg(expected.size())));
        for (size_t i = 0; i < filled.size(); ++i)
        {
            // The same point within 0.001 points: the font engines give the outlines in single precision (the one of
            // DirectWrite adds the position of a glyph in float, the other way adds it in double: about 0.0001 units of
            // a render target of 1000) - a glyph of another place, size or shape differs by tenths of a point at least
            const QPointF difference = filled[i] - expected[i];
            QVERIFY2(std::abs(difference.x()) < 1e-3 && std::abs(difference.y()) < 1e-3,
                     qPrintable(QStringLiteral("%1: point %2: %3 %4 against %5 %6").arg(text).arg(i).arg(filled[i].x()).arg(filled[i].y()).arg(expected[i].x()).arg(expected[i].y())));
        }
    }
}

void ContentImagesTest::svgTextWithoutOutlines()
{
    // Contract 4, item 6: a font without outlines - the box glyphs of a platform, which has no font (the offscreen
    // platform of the tests), a raster font - gives the outline of a glyph only as a traced bitmap of the size of the
    // font squared (QRawFont::pathForGlyph: QFontEngine::addBitmapFontToPath). The device takes such glyphs up to
    // MAXIMUM_TRACED_FONT_SIZE = 1024 pixels of the font and MAXIMUM_TRACED_PIXELS = 10^8 pixels a picture; a text
    // beyond them is left out and counted, the rest of the picture is placed. The pixels of a text of n characters of
    // the font size s are n x s x s.
    if (!QRawFont::fromFont(QFont()).fontTable("head").isEmpty())
    {
        QSKIP("The platform has fonts with outlines: no glyph is traced.");
    }
    QCOMPARE(PDFContentPaintDevice::MAXIMUM_TRACED_FONT_SIZE, 1024.0);
    QCOMPARE(PDFContentPaintDevice::MAXIMUM_TRACED_PIXELS, 1.0e8);

    const auto read = [](const QByteArray& texts, QString* errorText)
    {
        return PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 100000 100000\"", "<rect width=\"500\" height=\"500\" fill=\"#ff0000\"/>" + texts), QString(), errorText);
    };
    const auto text = [](int size, int characters)
    {
        return "<text x=\"10\" y=\"50000\" font-size=\"" + QByteArray::number(size) + "\" fill=\"#0000ff\">" + QByteArray(characters, 'a') + "</text>";
    };
    const auto blueCount = [](const PDFContentVectorPicturePointer& picture)
    {
        return std::count_if(picture->paths.cbegin(), picture->paths.cend(), [](const PDFContentVectorPath& path) { return path.fillColor == QColor(0, 0, 255); });
    };

    // A font of 1024 pixels is taken (two glyphs: 2 x 1024^2 pixels), one of 1025 is not: the text is left out
    QString errorText;
    PDFContentVectorPicturePointer picture = read(text(1024, 2), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedTexts, 0);
    QCOMPARE(blueCount(picture), 1);
    picture = read(text(1025, 2), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedTexts, 1);
    QCOMPARE(blueCount(picture), 0);
    QCOMPARE(picture->paths.size(), size_t(1));

    // The pixels of a picture: 60 characters of the size 1000 are 6 x 10^7 pixels - the first text is taken, the
    // second one would make 1.2 x 10^8 and is left out; two texts of 50 characters are exactly 10^8: both taken
    picture = read(text(1000, 60) + text(1000, 60), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedTexts, 1);
    QCOMPARE(blueCount(picture), 1);
    picture = read(text(1000, 50) + text(1000, 50), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->droppedTexts, 0);
    QCOMPARE(blueCount(picture), 2);
}

void ContentImagesTest::svgValuesBounded()
{
    // Contract 4, item 2: a value the check pass copies has at most MAXIMUM_VALUE_LENGTH (4096) characters - a longer
    // one is left out and counted; the conditions of a child of a switch are written only there, and a child with a
    // condition of more than 1024 characters is never chosen (requiredFormats="x")
    const QByteArray longValue(4097, '1');
    PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"",
        "<rect x=\"" + longValue + "\" width=\"5\" height=\"5\" transform=\"scale(" + longValue + ")\" fill=\"#ff0000\"/>"
        "<use xlink:href=\"#" + longValue + "\"/><g id=\"" + longValue + "\"/>"));
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY(!check.data.contains(longValue.left(64)));
    QCOMPARE(check.leftEffects, 2);

    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10 10\"",
        "<g systemLanguage=\"en\"/><switch><rect systemLanguage=\"" + QByteArray(1025, 'e') + "\" requiredFeatures=\"a\" width=\"5\" height=\"5\"/>"
        "<rect requiredExtensions=\"b\" width=\"5\" height=\"5\"/></switch>"));
    QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
    QVERIFY2(check.data.contains("<g/><switch><rect width=\"5\" height=\"5\" requiredFormats=\"x\"/><rect width=\"5\" height=\"5\" requiredExtensions=\"b\"/></switch>"), check.data.constData());
    QCOMPARE(check.leftEffects, 1);

    // A viewBox of the root, which is not four numbers, is written as it is, when it is short (Qt reads it as it did)
    check = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 10\"", "<rect width=\"5\" height=\"5\"/>"));
    QVERIFY(check.data.contains("viewBox=\"0 0 10\""));
    QVERIFY(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("viewBox=\"" + longValue + "\"", "<rect width=\"5\" height=\"5\"/>")).data.isEmpty());
}

void ContentImagesTest::svgNotSvg()
{
    // Contract 4, item 2: an XML with another root, a text, an empty array, a broken XML: "cannot be read"
    for (const QByteArray& data : { QByteArray("<html><body/></html>"), QByteArray("just a text"), QByteArray(), QByteArray("<svg><rect></svg>") })
    {
        QString errorText;
        QVERIFY(!PDFContentPaintDevice::readSvg(data, QString(), &errorText));
        QCOMPARE(errorText, QStringLiteral("The SVG file cannot be read."));
    }
}

void ContentImagesTest::svgNestedUsesDrawnWhole()
{
    // Contract 4, (d) and item 2: Qt's own bound in the draw (QSvgUse::drawCommand, qsvggraphics.cpp 600 - 628): below
    // a use of the document (the level 0), a use of the level L - the uses being drawn around it - adds 1 to a count
    // when L > 0, and is NOT drawn when L > 3 and the count is above 256 + 2 L; the count starts again, when the use
    // of the level 0 ends. Such a picture would be placed in part: the check pass refuses it ("too complex").
    const QString tooComplex = QStringLiteral("The SVG file is too complex.");
    QString errorText;

    // Ten uses of each level (svgUseBomb): three levels never reach the level 4 - read, 1000 paths. Four levels have
    // uses of the rectangle at the level 4. By hand, the count before each: a use of the level 1, 2, 3 adds 1, each
    // level-3 block 11 (1 + 10), each level-2 block 111; the third block of the level 2 begins at 224, its fourth
    // level-3 block at 258: the uses of the rectangle at 258 ... 264 are drawn, the one at 265 > 264 is not - Qt draws
    // 100 + 100 + 37 = 237 of the 10 000 rectangles (the picture the device got before the check). Refused.
    const PDFContentVectorPicturePointer threeLevels = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgUseBomb(3, "#ff0000"), QString(), &errorText);
    QVERIFY2(threeLevels, qPrintable(errorText));
    QCOMPARE(threeLevels->paths.size(), size_t(1000));
    const PDFContentSvgCheckResult fourLevels = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgUseBomb(4, "#ff0000"));
    QVERIFY(fourLevels.data.isEmpty());
    QCOMPARE(fourLevels.errorText, tooComplex);

    // The largest structures Qt still draws whole: a chain of 3 single uses above n uses of the rectangle at the level
    // 4 - the j-th of them meets the count 3 + (j - 1); it is drawn while 3 + j - 1 <= 256 + 2 x 4 = 264, so j <= 262:
    // 262 uses are placed whole (262 paths), 263 refused. A chain of 4 above n uses at the level 5: 4 + j - 1 <= 266,
    // j <= 263: 263 placed, 264 refused. (The placed ones are drawn by Qt: each rectangle is a path.)
    for (const auto& [singleLevels, whole] : { std::pair<int, int>(3, 262), std::pair<int, int>(4, 263) })
    {
        const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgUseChain(singleLevels, whole), QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->paths.size(), size_t(whole));
        const PDFContentSvgCheckResult oneMore = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgUseChain(singleLevels, whole + 1));
        QVERIFY(oneMore.data.isEmpty());
        QCOMPARE(oneMore.errorText, tooComplex);
    }

    // The count starts again after each use of the level 0: two uses of the chain of 262 in the root are placed whole
    // (524 paths); a use, which names nothing, is not counted (Qt returns before its count): 300 of them beside the
    // 262 uses at the level 4 still read whole
    QByteArray twice = ContentImagesTestData::svgUseChain(3, 262);
    twice.replace("</svg>", "<use xlink:href=\"#l4\"/></svg>");
    const PDFContentVectorPicturePointer twicePicture = PDFContentPaintDevice::readSvg(twice, QString(), &errorText);
    QVERIFY2(twicePicture, qPrintable(errorText));
    QCOMPARE(twicePicture->paths.size(), size_t(524));
    QByteArray unresolved = ContentImagesTestData::svgUseChain(3, 262);
    QByteArray nothing;
    for (int i = 0; i < 300; ++i)
    {
        nothing += "<use xlink:href=\"#none\"/>";
    }
    unresolved.replace("<g id=\"l1\">", "<g id=\"l1\">" + nothing);
    const PDFContentVectorPicturePointer unresolvedPicture = PDFContentPaintDevice::readSvg(unresolved, QString(), &errorText);
    QVERIFY2(unresolvedPicture, qPrintable(errorText));
    QCOMPARE(unresolvedPicture->paths.size(), size_t(262));
}

void ContentImagesTest::svgTextStrokeLeftOut()
{
    // Contract 4, item 6: the check pass gives no text a stroke - Qt would build the outline of a stroked text itself
    // (QTextLine::draw), which the device sees as a path, so the permission of the font could not be asked for it. A
    // text gets stroke="none", a tspan no stroke; a text with a stroke (its own, of a tspan, of a group around it) is
    // counted once (leftTextStrokes, the notice of the tool). The font is the Liberation Sans of the resources of the
    // library: as it is (embedding permitted), and with fsType 0x0002 in its table OS/2 (Restricted License
    // embedding: the font forbids embedding).
    QFile fontFile(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
    QVERIFY(fontFile.open(QFile::ReadOnly));
    const QByteArray fontData = fontFile.readAll();
    const auto isBlue = [](const PDFContentVectorPath& path) { return path.strokeColor == QColor(0, 0, 255) || path.fillColor == QColor(0, 0, 255); };
    const QByteArray rectangle = "<rect x=\"200\" width=\"50\" height=\"50\" fill=\"#00ff00\"/>";
    QString errorText;

    {
        const int fontId = QFontDatabase::addApplicationFontFromData(fontData);
        QVERIFY(fontId >= 0);
        const auto removeFont = qScopeGuard([fontId]() { QFontDatabase::removeApplicationFont(fontId); });
        const QByteArray family = QFontDatabase::applicationFontFamilies(fontId).value(0).toUtf8();
        const QByteArray font = " font-family=\"" + family + "\" font-size=\"40\"";

        // (1) A stroked text of an ordinary font: its fill is recorded (red), no path has a stroke, one text counted;
        //     the written text has stroke="none" and nothing of the blue stroke
        const QByteArray own = ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<text x=\"20\" y=\"60\"" + font + " fill=\"#ff0000\" stroke=\"#0000ff\" stroke-width=\"3\">Abc</text>");
        const PDFContentSvgCheckResult check = PDFContentPaintDevice::checkSvg(own);
        QVERIFY2(!check.data.isEmpty(), qPrintable(check.errorText));
        QCOMPARE(check.leftTextStrokes, 1);
        QCOMPARE(check.leftEffects, 0);
        QVERIFY2(check.data.contains("stroke=\"none\"") && !check.data.contains("#0000ff") && !check.data.contains("stroke-width"), check.data.constData());
        PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(own, QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->droppedTextStrokes, 1);
        QVERIFY(!picture->paths.empty());
        for (const PDFContentVectorPath& path : picture->paths)
        {
            QCOMPARE(path.fillColor, std::optional<QColor>(QColor(255, 0, 0)));
            QVERIFY(!path.strokeColor.has_value());
        }

        // (2) The stroke of a group around a text and a rectangle: the rectangle keeps it, the text has none - one
        //     text counted; (3) a tspan with a stroke in a text with a stroke of its own: still one text; (4) a text
        //     with stroke="none" in such a group: none counted
        const QByteArray group = ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<g stroke=\"#0000ff\"><text x=\"20\" y=\"60\"" + font + " fill=\"#ff0000\">Abc</text>" + rectangle + "</g>");
        picture = PDFContentPaintDevice::readSvg(group, QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->droppedTextStrokes, 1);
        QCOMPARE(std::count_if(picture->paths.cbegin(), picture->paths.cend(), isBlue), 1);
        QCOMPARE(picture->paths.back().strokeColor, std::optional<QColor>(QColor(0, 0, 255)));
        QCOMPARE(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<text x=\"20\" y=\"60\"" + font + " stroke=\"#0000ff\">A<tspan stroke=\"#00ff00\">b</tspan>c</text>")).leftTextStrokes, 1);
        QCOMPARE(PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<g stroke=\"#0000ff\"><text x=\"20\" y=\"60\"" + font + " stroke=\"none\">Abc</text></g>")).leftTextStrokes, 0);
        const PDFContentSvgCheckResult tspan = PDFContentPaintDevice::checkSvg(ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<text x=\"20\" y=\"60\"" + font + ">A<tspan stroke=\"#00ff00\" stroke-width=\"2\">b</tspan>c</text>"));
        QCOMPARE(tspan.leftTextStrokes, 1);
        QVERIFY2(!tspan.data.contains("#00ff00") && !tspan.data.contains("stroke-width"), tspan.data.constData());
    }

    // (5) A stroked text of a font, which forbids embedding: nothing of it is recorded (the fill is left out by the
    //     engine, droppedTexts 1; the stroke never reaches Qt), the rectangle beside it is placed alone
    {
        const int fontId = QFontDatabase::addApplicationFontFromData(ContentImagesTestData::restrictFont(fontData));
        QVERIFY(fontId >= 0);
        const auto removeFont = qScopeGuard([fontId]() { QFontDatabase::removeApplicationFont(fontId); });
        const QByteArray family = QFontDatabase::applicationFontFamilies(fontId).value(0).toUtf8();
        const QByteArray restricted = ContentImagesTestData::svgDocument("width=\"300\" height=\"100\"",
            "<text x=\"20\" y=\"60\" font-family=\"" + family + "\" font-size=\"40\" fill=\"#ff0000\" stroke=\"#0000ff\">Abc</text>" + rectangle);
        const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(restricted, QString(), &errorText);
        QVERIFY2(picture, qPrintable(errorText));
        QCOMPARE(picture->droppedTexts, 1);
        QCOMPARE(picture->droppedTextStrokes, 1);
        QCOMPARE(picture->paths.size(), size_t(1));
        QCOMPARE(picture->paths.front().fillColor, std::optional<QColor>(QColor(0, 255, 0)));
        QVERIFY(!picture->paths.front().strokeColor.has_value());
    }
}

void ContentImagesTest::svgInvisiblePolygonLeftOut()
{
    // Contract 4, item 5: the device counts the points of a polygon before it builds its path - of a polygon, which is
    // painted. A polygon of MAXIMUM_SEGMENTS + 1 = 1 000 001 points with a fill of the opacity 0 and without a stroke
    // is left out (as record leaves out every path without a visible fill or stroke), so it does not use up the
    // segments: the square beside it is placed (one path). (Qt does not draw a polygon without a fill and without a
    // stroke at all - QSvgNode::fillThenStroke - but it draws one with an invisible fill: the painter opacity 0.) The
    // same polygon with a visible fill is over the bound: refused.
    QCOMPARE(PDFContentPaintDevice::MAXIMUM_SEGMENTS, size_t(1000000));
    QByteArray points;
    points.reserve(8 * 1000001);
    for (int i = 0; i < 1000001; ++i)
    {
        points += QByteArray::number(i % 100) + " " + QByteArray::number(i / 100 % 100) + " ";
    }
    const QByteArray square = "<rect width=\"5\" height=\"5\" fill=\"#ff0000\"/>";
    QString errorText;
    const PDFContentVectorPicturePointer picture = PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 100 100\"",
        "<polygon fill=\"#0000ff\" fill-opacity=\"0\" points=\"" + points + "\"/>" + square), QString(), &errorText);
    QVERIFY2(picture, qPrintable(errorText));
    QCOMPARE(picture->paths.size(), size_t(1));
    QCOMPARE(picture->paths.front().fillColor, std::optional<QColor>(QColor(255, 0, 0)));

    QVERIFY(!PDFContentPaintDevice::readSvg(ContentImagesTestData::svgDocument("viewBox=\"0 0 100 100\"",
        "<polygon fill=\"#0000ff\" points=\"" + points + "\"/>" + square), QString(), &errorText));
    QCOMPARE(errorText, QStringLiteral("The SVG file is too complex."));
}

void ContentImagesTest::addImageWritten()
{
    // Contract 3 (commands), AddImage: an empty page, a 2 x 1 RGB source placed by [200 0 0 100 50 60]: the root has no
    // matrix, so the override is the matrix itself - "q 200 0 0 100 50 60 cm /Im1 Do Q" (Im1: the first name of the
    // prefix Im of the empty resources). The resource /Im1 is an image with the keys of item 3: Type, Subtype, Width 2,
    // Height 1, 8 bits, /DeviceRGB, /FlateDecode, no /SMask, no /Interpolate. After the document writer the image
    // decodes to the two pixels FF 00 00, 00 00 FF.
    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
    QVERIFY(source);

    QVERIFY2(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(200, 0, 0, 100, 50, 60), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"));

    const PDFObject image = fixture.image("Im1");
    QVERIFY(image.isStream());
    const PDFDictionary* dictionary = image.getStream()->getDictionary();
    QCOMPARE(dictionary->get("Type").getString(), QByteArray("XObject"));
    QCOMPARE(dictionary->get("Subtype").getString(), QByteArray("Image"));
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(1));
    QCOMPARE(dictionary->get("BitsPerComponent").getInteger(), PDFInteger(8));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceRGB"));
    QCOMPARE(dictionary->get("Filter").getString(), QByteArray("FlateDecode"));
    QVERIFY(dictionary->get("SMask").isNull());
    QVERIFY(dictionary->get("Interpolate").isNull());

    // The node: an Image, the first added node, drawn in the unit square under the matrix: (50, 60) - (250, 160)
    const PDFContentNodeReference node = fixture.node(PDFContentNodeKind::Image);
    QVERIFY(node.isValid());
    QVERIFY(fixture.session()->getUndoStack()->canUndo());
    QCOMPARE(fixture.container()->getDrawnBoundingBox(node.node), QRectF(50, 60, 200, 100));

    PDFContentWriteResult result;
    const PDFDocumentPointer written = fixture.writePagePreview(&result);
    QVERIFY(written);
    const PDFObject writtenImage = ContentImagesTestData::getWrittenImage(written.data(), "Im1");
    QVERIFY(writtenImage.isStream());
    QCOMPARE(written->getDecodedStream(writtenImage.getStream()), QByteArray("\xFF\x00\x00\x00\x00\xFF", 6));
}

void ContentImagesTest::addImageUnderMatrix()
{
    // AddImage under a matrix of the place: the page begins "0.5 0 0 0.5 0 0 cm", so the override is matrix x CTM^-1 =
    // [200 0 0 100 50 60] x [2 0 0 2 0 0] = [400 0 0 200 100 120] (inside of the wrap the matrix is the given one)
    ContentImagesFixture fixture(Documents::createDocument(QByteArray("0.5 0 0 0.5 0 0 cm"), &Documents::createNoResources));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
    QVERIFY2(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(200, 0, 0, 100, 50, 60), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("0.5 0 0 0.5 0 0 cm q 400 0 0 200 100 120 cm /Im1 Do Q"));
    QCOMPARE(fixture.container()->getDrawnBoundingBox(fixture.node(PDFContentNodeKind::Image).node), QRectF(50, 60, 200, 100));

    // A matrix, which is not regular, is refused
    QVERIFY(!fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(0, 0, 0, 0, 1, 1), false), &errorText));
}

void ContentImagesTest::addImageInterpolate()
{
    // "Smooth when enlarged": /Interpolate true when asked, no key otherwise (false is the default of Table 87)
    for (const bool isInterpolated : { true, false })
    {
        ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
        QString errorText;
        const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
        QVERIFY(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(10, 0, 0, 10, 0, 0), isInterpolated), &errorText));
        const PDFObject interpolate = fixture.image("Im1").getStream()->getDictionary()->get("Interpolate");
        QCOMPARE(interpolate.isBool() && interpolate.getBool(), isInterpolated);
        QCOMPARE(interpolate.isNull(), !isInterpolated);
    }
}

void ContentImagesTest::addImageNeverReadsFile()
{
    // Contract 3, item 1: the file is read once; deleted before the command and before the document is written, the
    // written image still has the bytes of the JPEG (unchanged)
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray jpeg = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(6, 4), "jpeg", 85);
    const QString path = ContentImagesTestData::writeFile(directory, QStringLiteral("photo.jpg"), jpeg);

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::readFile(path, &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QVERIFY(QFile::remove(path));

    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    QVERIFY(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(60, 0, 0, 40, 0, 0), false), &errorText));
    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const PDFObject image = ContentImagesTestData::getWrittenImage(written.data(), "Im1");
    QVERIFY(image.isStream());
    QCOMPARE(*image.getStream()->getContent(), jpeg);
}

void ContentImagesTest::addImageSoftMask()
{
    // A source with alpha: the written image has /SMask, a reference to a stream object of the written document
    QImage picture(2, 1, QImage::Format_ARGB32);
    picture.setPixel(0, 0, qRgba(255, 0, 0, 255));
    picture.setPixel(1, 0, qRgba(0, 0, 255, 0));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(picture, &errorText);
    QVERIFY(source);

    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    QVERIFY(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, source, QTransform(20, 0, 0, 10, 0, 0), false), &errorText));
    const PDFDocumentPointer written = fixture.writePagePreview(nullptr);
    QVERIFY(written);
    const PDFObject image = ContentImagesTestData::getWrittenImage(written.data(), "Im1");
    const PDFObject& mask = image.getStream()->getDictionary()->get("SMask");
    QVERIFY(mask.isReference());
    QVERIFY(mask.getReference().generation != PDFContentEditSession::NEW_OBJECT_GENERATION);
    QVERIFY(written->getObject(mask).isStream());
    QCOMPARE(written->getDecodedStream(written->getObject(mask).getStream()), QByteArray("\xFF\x00", 2));
}

void ContentImagesTest::addVectorPicture()
{
    // AddImage of a vector picture: one new group (q ... Q) with a path node per path. The override of each path is
    // matrix x CTM^-1 = [2 0 0 2 10 20] (the root has no matrix); the properties of AddPath in the order of the stream
    // writer: the colors (stroke, fill), then w J j M d; the rectangle (0, 0, 10, 10) is "re", the line "m l".
    //   q
    //   q 2 0 0 2 10 20 cm 1 0 0 rg 1 w 0 J 0 j 10 M [] 0 d 0 0 10 10 re f Q
    //   q 2 0 0 2 10 20 cm 0 0 1 RG 2 w 0 J 0 j 10 M [] 0 d 0 0 m 10 0 l S Q
    //   Q
    std::shared_ptr<PDFContentVectorPicture> picture = std::make_shared<PDFContentVectorPicture>();
    PDFContentVectorPath fill;
    fill.path.addRectangle(QRectF(0, 0, 10, 10));
    fill.fillColor = QColor(255, 0, 0);
    PDFContentVectorPath stroke;
    stroke.path.moveTo(QPointF(0, 0));
    stroke.path.lineTo(QPointF(10, 0));
    stroke.strokeColor = QColor(0, 0, 255);
    stroke.lineWidth = 2.0;
    picture->paths = { fill, stroke };
    picture->size = QSizeF(10, 10);

    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    QString errorText;
    const PDFContentCommandPointer command = PDFContentImageCommands::createAddVectorPicture(fixture.root(), -1, picture, QTransform(2, 0, 0, 2, 10, 20));
    QVERIFY2(fixture.execute(command, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q q 2 0 0 2 10 20 cm 1 0 0 rg 1 w 0 J 0 j 10 M [ ] 0 d 0 0 10 10 re f Q q 2 0 0 2 10 20 cm 0 0 1 RG 2 w 0 J 0 j 10 M [ ] 0 d 0 0 m 10 0 l S Q Q"));

    // The group is the first added node; its drawn box is the union of the paths: (10, 20) - (30, 40)
    const PDFContentNodeReference group = fixture.node(PDFContentNodeKind::Group);
    QVERIFY(!command->getChange().addedNodes.empty());
    QVERIFY(command->getChange().addedNodes.front() == group);
    QCOMPARE(fixture.container()->getDrawnBoundingBox(group.node), QRectF(10, 20, 20, 20));

    // A picture without a path is refused
    std::shared_ptr<PDFContentVectorPicture> empty = std::make_shared<PDFContentVectorPicture>();
    QVERIFY(!fixture.execute(PDFContentImageCommands::createAddVectorPicture(fixture.root(), -1, empty, QTransform()), &errorText));
}

void ContentImagesTest::replaceKeepsFrameAndKeys()
{
    // ReplaceImage: the node keeps its place and its matrix - "q 200 0 0 100 50 60 cm /Im2 Do Q" (Im2: Im1 is taken);
    // the new image has the samples of the source (2 x 2, /DeviceRGB) and the keys of the old one, which the merge keeps
    // (/OC, /StructParent, /Intent); /Alternates is removed, /Interpolate is the argument (false: none); /Metadata of
    // the old image is NOT kept - it is the metadata of the old picture (14.3.2), which is no longer there (this row
    // asserted it kept until the contract of ReplaceImage was corrected; replaceDropsDescriptions has /AF too);
    // /Im1 stays in the resources (R-4)
    ContentImagesFixture fixture(ContentImagesTestData::createReplaceDocument());
    const PDFObject oldImage = fixture.image("Im1");
    QVERIFY(oldImage.isStream());

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::createRgbImage(2, 2), &errorText);
    QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(fixture.node(PDFContentNodeKind::Image), source, false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm /Im2 Do Q"));
    QVERIFY(fixture.image("Im1").isStream());

    const PDFObject newImage = fixture.image("Im2");
    QVERIFY(newImage.isStream());
    const PDFDictionary* dictionary = newImage.getStream()->getDictionary();
    const PDFDictionary* old = oldImage.getStream()->getDictionary();
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceRGB"));
    QCOMPARE(dictionary->get("OC").getReference(), old->get("OC").getReference());
    QVERIFY(old->hasKey("Metadata"));
    QVERIFY(!dictionary->hasKey("Metadata"));
    QCOMPARE(dictionary->get("StructParent").getInteger(), PDFInteger(5));
    QCOMPARE(dictionary->get("Intent").getString(), QByteArray("Perceptual"));
    QVERIFY(dictionary->get("Alternates").isNull());
    QVERIFY(dictionary->get("Interpolate").isNull());
    QCOMPARE(fixture.decoded(newImage), fixture.decoded(source->getImage()));

    // Refused: a vector picture cannot replace (no JSON path gives one), a node, which is no image
    ContentImagesFixture paths(Documents::createDocument(QByteArray("0 0 10 10 re f"), &Documents::createNoResources));
    QVERIFY(!paths.execute(PDFContentImageCommands::createReplaceImage(paths.node(PDFContentNodeKind::Path), source, false), &errorText));
}

void ContentImagesTest::replaceDropsExternalData()
{
    // ISO 32000-2, 7.3.8.2, Table 5: with /F the bytes between stream and endstream "shall be ignored" and the data are
    // read from the file through /FFilter and /FDecodeParms. An image with them, replaced or cropped with Discard, must
    // lose the three keys (they describe the OLD samples), or a conforming reader shows the old external picture; the
    // other kept keys stay (/Intent here). Discard decodes the bytes of the stream (the decoder of the library takes
    // /FFilter for them, when /Filter is missing - so the image of Discard has no /FFilter, its bytes are raw samples)
    Documents::DictionaryEntries entries = ContentImagesTestData::grayEntries();
    entries.push_back({ "F", PDFObject::createString("photo.jpg") });
    entries.push_back({ "FDecodeParms", Documents::createDictionaryObject({ { "ColorTransform", PDFObject::createInteger(0) } }) });
    entries.push_back({ "Intent", PDFObject::createName("Perceptual") });
    Documents::DictionaryEntries replacedEntries = entries;
    replacedEntries.push_back({ "FFilter", PDFObject::createName("DCTDecode") });

    ContentImagesFixture replaced(ContentImagesTestData::createImageDocument(replacedEntries, ContentImagesTestData::grayRamp()));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::createRgbImage(2, 2), &errorText);
    QVERIFY2(replaced.execute(PDFContentImageCommands::createReplaceImage(replaced.node(PDFContentNodeKind::Image), source, false), &errorText), qPrintable(errorText));
    const PDFDictionary* replacedDictionary = replaced.image("Im2").getStream()->getDictionary();

    ContentImagesFixture cropped(ContentImagesTestData::createImageDocument(entries, ContentImagesTestData::grayRamp()));
    QVERIFY2(cropped.execute(PDFContentImageCommands::createCropImage(cropped.node(PDFContentNodeKind::Image), QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    const PDFDictionary* croppedDictionary = cropped.image("Im2").getStream()->getDictionary();
    QCOMPARE(cropped.decoded(cropped.image("Im2")), QByteArray("\x05\x06\x09\x0A", 4));

    for (const PDFDictionary* dictionary : { replacedDictionary, croppedDictionary })
    {
        QVERIFY(dictionary->get("F").isNull());
        QVERIFY(dictionary->get("FFilter").isNull());
        QVERIFY(dictionary->get("FDecodeParms").isNull());
        QCOMPARE(dictionary->get("Intent").getString(), QByteArray("Perceptual"));
    }
}

void ContentImagesTest::replaceWithOrientation()
{
    // ReplaceImage of a JPEG of 2 x 1 stored pixels with the EXIF orientation 6 (shown turned by 90 degrees
    // clockwise: 1 x 2): the JPEG keeps its coding without EXIF and the orientation matrix O = [0 -1 1 0 0 1] of the unit square
    // (pdfcontentimages.h, item 5; the row jpegOrientation) is put in front of the matrix of the node, so the
    // picture stands upright in the same frame [200 0 0 100 50 60]. The corners of the unit square of the new image,
    // (u, v) -> (v, 1 - u) -> (50 + 200 v, 60 + 100 (1 - u)): (0, 0) -> (50, 160) - the lower left corner of the stored
    // picture is the upper left corner of the frame after the turn - (1, 0) -> (50, 60), (0, 1) -> (250, 160),
    // (1, 1) -> (250, 60)
    const QByteArray plainJpeg = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 1), "jpeg", 90);
    const QByteArray jpeg = ContentImagesTestData::insertExifOrientation(plainJpeg, 6);
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::read(jpeg, QString(), &errorText);
    QVERIFY2(source, qPrintable(errorText));
    QCOMPARE(source->getCoding(), PDFContentImageSource::Coding::Jpeg);

    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(1, 1), QByteArray("\x80", 1)));
    const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
    QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, source, false), &errorText), qPrintable(errorText));

    const PDFContentNodePointer node = fixture.container()->getNode(image.node);
    QVERIFY(node->getOverride());
    const QTransform matrix = node->getOverride()->transform * node->getState()->getCurrentTransformationMatrix();
    const std::pair<QPointF, QPointF> corners[4] = { { QPointF(0, 0), QPointF(50, 160) }, { QPointF(1, 0), QPointF(50, 60) },
                                                     { QPointF(0, 1), QPointF(250, 160) }, { QPointF(1, 1), QPointF(250, 60) } };
    for (const std::pair<QPointF, QPointF>& corner : corners)
    {
        const QPointF mapped = matrix.map(corner.first);
        QVERIFY2(std::abs(mapped.x() - corner.second.x()) < 1e-9 && std::abs(mapped.y() - corner.second.y()) < 1e-9,
                 qPrintable(QStringLiteral("%1 %2").arg(mapped.x()).arg(mapped.y())));
    }
    QCOMPARE(*fixture.image("Im2").getStream()->getContent(), plainJpeg);
}

void ContentImagesTest::replaceOverOrientedImage()
{
    // ReplaceImage puts the new image upright into the frame the old one is SEEN in: the orientation the node's
    // matrix already carries (of the image placed or put in before) is divided out, O_new x O_old^-1 x M.
    // O = [0 -1 1 0 0 1] is the orientation matrix of the EXIF orientation 6: (u, v) -> (v, 1 - u); O x O is the half
    // turn (u, v) -> (1 - u, 1 - v).
    const QByteArray jpeg = ContentImagesTestData::insertExifOrientation(ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(2, 1), "jpeg", 90), 6);
    QString errorText;
    const PDFContentImageSourcePointer photo = PDFContentImageFactory::read(jpeg, QString(), &errorText);
    QVERIFY2(photo, qPrintable(errorText));
    const PDFContentImageSourcePointer upright = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
    QVERIFY2(upright, qPrintable(errorText));

    const auto verifyCorners = [](const ContentImagesFixture& fixture, const PDFContentNodeReference& image, const std::array<QPointF, 4>& expected)
    {
        const PDFContentNodePointer node = fixture.container()->getNode(image.node);
        const QTransform matrix = (node->getOverride() ? node->getOverride()->transform : QTransform()) * node->getState()->getCurrentTransformationMatrix();
        const QPointF corners[4] = { QPointF(0, 0), QPointF(1, 0), QPointF(0, 1), QPointF(1, 1) };
        for (size_t i = 0; i < 4; ++i)
        {
            const QPointF mapped = matrix.map(corners[i]);
            if (std::abs(mapped.x() - expected[i].x()) > 1e-9 || std::abs(mapped.y() - expected[i].y()) > 1e-9)
            {
                qWarning("corner %d: %g %g", int(i), mapped.x(), mapped.y());
                return false;
            }
        }
        return true;
    };
    // The frame [200 0 0 100 50 60] with an upright picture: (u, v) -> (50 + 200 u, 60 + 100 v); with a picture of the
    // orientation 6: (u, v) -> (50 + 200 v, 60 + 100 (1 - u))
    const std::array<QPointF, 4> uprightCorners = { QPointF(50, 60), QPointF(250, 60), QPointF(50, 160), QPointF(250, 160) };
    const std::array<QPointF, 4> turnedCorners = { QPointF(50, 160), QPointF(50, 60), QPointF(250, 160), QPointF(250, 60) };

    // (1) An oriented photo over an image of the document, then a second oriented photo over it: both stand as the
    //     first one (O x O^-1 = the identity: the matrix does not change), not turned once more
    {
        ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(1, 1), QByteArray("\x80", 1)));
        const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
        QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, photo, false), &errorText), qPrintable(errorText));
        QVERIFY(verifyCorners(fixture, image, turnedCorners));
        QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, photo, false), &errorText), qPrintable(errorText));
        QVERIFY(verifyCorners(fixture, image, turnedCorners));

        // (2) An upright picture over the oriented photo: the orientation is taken out again
        QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, upright, false), &errorText), qPrintable(errorText));
        QVERIFY(verifyCorners(fixture, image, uprightCorners));
        // ... and a photo again
        QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, photo, false), &errorText), qPrintable(errorText));
        QVERIFY(verifyCorners(fixture, image, turnedCorners));
    }

    // (3) AddImage of the oriented photo (its matrix is O x the frame, as the tool Image gives it), then an upright
    //     picture over it: the picture fills the frame upright
    {
        ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
        QVERIFY2(fixture.execute(PDFContentImageCommands::createAddImage(fixture.root(), -1, photo, photo->getOrientationMatrix() * QTransform(200, 0, 0, 100, 50, 60), false), &errorText), qPrintable(errorText));
        const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
        QVERIFY(verifyCorners(fixture, image, turnedCorners));
        QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(image, upright, false), &errorText), qPrintable(errorText));
        QVERIFY(verifyCorners(fixture, image, uprightCorners));
    }
}

void ContentImagesTest::replaceDropsDescriptions()
{
    // ReplaceImage: /Metadata (14.3.2) and /AF (14.13) of the old image describe the old picture - the new image has
    // neither; /OC (the layer of the place) and /Intent stay
    Documents::DictionaryEntries entries = ContentImagesTestData::grayEntries(1, 1);
    entries.emplace_back("Metadata", PDFObject::createString("m"));
    entries.emplace_back("AF", PDFObject::createString("f"));
    entries.emplace_back("OC", PDFObject::createName("Layer"));
    entries.emplace_back("Intent", PDFObject::createName("Saturation"));
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(entries, QByteArray("\x80", 1)));
    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
    QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(fixture.node(PDFContentNodeKind::Image), source, false), &errorText), qPrintable(errorText));
    const PDFDictionary* dictionary = fixture.image("Im2").getStream()->getDictionary();
    QVERIFY(!dictionary->hasKey("Metadata"));
    QVERIFY(!dictionary->hasKey("AF"));
    QCOMPARE(dictionary->get("OC").getString(), QByteArray("Layer"));
    QCOMPARE(dictionary->get("Intent").getString(), QByteArray("Saturation"));
}

void ContentImagesTest::cropDiscardInlineIgnoredKeys()
{
    // ISO 32000-2, 8.9.7: "Entries other than those listed [in Table 91] shall be ignored" - an inline image with
    // /Mask, /OC, /Metadata, /Name, /SMaskInData is drawn without them, so the image object Discard makes of it has
    // none of them (and no /Length of the inline data: /L). Of Table 91 it has /Width 2, /Height 2 (the kept samples
    // 5, 6, 9, 10 of the 4 x 4 ramp, as in cropDiscardInlineImage), /ColorSpace /DeviceGray, /BitsPerComponent 8 and
    // /Intent.
    const QByteArray content = "q 200 0 0 100 50 60 cm\nBI /W 4 /H 4 /CS /G /BPC 8 /Intent /Saturation /Mask [0 10] /OC /Layer /Metadata (m) /Name /X /SMaskInData 1 /L 16 ID " +
                               ContentImagesTestData::grayRamp() + "\nEI\nQ";
    ContentImagesFixture fixture(Documents::createDocument(content, &Documents::createNoResources));
    const PDFContentNodeReference node = fixture.node(PDFContentNodeKind::Image);
    QVERIFY(node.isValid());
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(node, QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    const PDFObject image = fixture.image("Im1");
    const PDFDictionary* dictionary = image.getStream()->getDictionary();
    for (const char* key : { "Mask", "OC", "Metadata", "Name", "SMaskInData", "L" })
    {
        QVERIFY2(!dictionary->hasKey(key), key);
    }
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceGray"));
    QCOMPARE(dictionary->get("BitsPerComponent").getInteger(), PDFInteger(8));
    QCOMPARE(dictionary->get("Intent").getString(), QByteArray("Saturation"));
    QCOMPARE(fixture.decoded(image), QByteArray("\x05\x06\x09\x0A", 4));
}

void ContentImagesTest::replaceInlineImage()
{
    // An inline image is replaced the same way and becomes an image XObject "/Im1 Do"; of its dictionary /Intent is kept
    ContentImagesFixture fixture(Documents::createDocument(QByteArray("q 20 0 0 20 10 10 cm\nBI /W 1 /H 1 /CS /G /BPC 8 /Intent /Saturation ID x\nEI\nQ"), &Documents::createNoResources));
    const PDFContentNodeReference node = fixture.node(PDFContentNodeKind::Image);
    QVERIFY(node.isValid());
    QVERIFY(fixture.container()->getNode(node.node)->getData().isInlineImage);

    QString errorText;
    const PDFContentImageSourcePointer source = PDFContentImageFactory::create(ContentImagesTestData::twoPixels(), &errorText);
    QVERIFY2(fixture.execute(PDFContentImageCommands::createReplaceImage(node, source, true), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 20 0 0 20 10 10 cm /Im1 Do Q"));
    QVERIFY(!fixture.container()->getNode(node.node)->getData().isInlineImage);
    const PDFDictionary* dictionary = fixture.image("Im1").getStream()->getDictionary();
    QCOMPARE(dictionary->get("Intent").getString(), QByteArray("Saturation"));
    QVERIFY(dictionary->get("Interpolate").getBool());
}

void ContentImagesTest::cropDiscardInlineImage()
{
    // Discard the cropped pixels of an inline image (contract 3, CropImage): it becomes an image
    // XObject of the kept samples. "BI /W 4 /H 4 /CS /G /BPC 8 ID <the samples 0 ... 15> EI" (8.9.7, Tables 91, 92: the
    // abbreviations W, H, CS, G, BPC), the crop (0.25, 0.25) - (0.75, 0.75): the samples 5, 6, 9, 10 as /DeviceGray 8
    // bits, drawn by "/Im1 Do" in the rectangle [0.5 0 0 0.5 0.25 0.25] of the old unit square; the node is no inline
    // image afterwards. The same samples coded by the abbreviated filter /AHx (ASCIIHexDecode) give the same image.
    const QByteArray plain = "q 200 0 0 100 50 60 cm\nBI /W 4 /H 4 /CS /G /BPC 8 ID " + ContentImagesTestData::grayRamp() + "\nEI\nQ";
    const QByteArray hex = "q 200 0 0 100 50 60 cm\nBI /W 4 /H 4 /CS /G /BPC 8 /F /AHx ID " + ContentImagesTestData::grayRamp().toHex() + ">\nEI\nQ";
    for (const QByteArray& content : { plain, hex })
    {
        ContentImagesFixture fixture(Documents::createDocument(content, &Documents::createNoResources));
        const PDFContentNodeReference node = fixture.node(PDFContentNodeKind::Image);
        QVERIFY(node.isValid());
        QVERIFY(fixture.container()->getNode(node.node)->getData().isInlineImage);

        QString errorText;
        QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(node, QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
        QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0.5 0 0 0.5 0.25 0.25 cm /Im1 Do Q Q"));
        QVERIFY(!fixture.container()->getNode(node.node)->getData().isInlineImage);
        const PDFObject image = fixture.image("Im1");
        QVERIFY(image.isStream());
        QCOMPARE(image.getStream()->getDictionary()->get("Width").getInteger(), PDFInteger(2));
        QCOMPARE(image.getStream()->getDictionary()->get("ColorSpace").getString(), QByteArray("DeviceGray"));
        QCOMPARE(fixture.decoded(image), QByteArray("\x05\x06\x09\x0A", 4));
    }
}

void ContentImagesTest::cropNonDestructive()
{
    // CropImage: the image leaf has no override (the cm is of its group), so the crop (0.25, 0.5) - (0.75, 1) is the
    // clipping rectangle 0.25 0.5 0.5 0.5 in the space of the place, W (nonzero) n, the image moved into the new group:
    // "q 200 0 0 100 50 60 cm q 0.25 0.5 0.5 0.5 re W n /Im1 Do Q Q"; the image object is the same object
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
    const PDFObjectReference xobject = fixture.container()->getNode(image.node)->getData().xobject;

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0.25, 0.5, 0.5, 0.5), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0.25 0.5 0.5 0.5 re W n /Im1 Do Q Q"));
    QCOMPARE(fixture.container()->getNode(image.node)->getData().xobject, xobject);
    QVERIFY(PDFContentImageCommands::getCropGroup(*fixture.container(), image.node).isValid());
    QCOMPARE(PDFContentImageCommands::getCropRectangle(*fixture.container(), image.node), std::optional<QRectF>(QRectF(0.25, 0.5, 0.5, 0.5)));

    // The same crop again changes nothing; the whole square of an image without a crop neither
    const PDFContentCommandPointer same = PDFContentImageCommands::createCropImage(image, QRectF(0.25, 0.5, 0.5, 0.5), false);
    QVERIFY(!fixture.execute(same, &errorText));
    QVERIFY(same->isRefusedAsUnchanged());

    ContentImagesFixture whole(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentCommandPointer command = PDFContentImageCommands::createCropImage(whole.node(PDFContentNodeKind::Image), QRectF(0, 0, 1, 1), false);
    QVERIFY(!whole.execute(command, &errorText));
    QVERIFY(command->isRefusedAsUnchanged());
    QCOMPARE(PDFContentImageCommands::getCropRectangle(*whole.container(), whole.node(PDFContentNodeKind::Image).node), std::optional<QRectF>(QRectF(0, 0, 1, 1)));
}

void ContentImagesTest::cropUnderOverride()
{
    // The image moved by Transform first: its override M (drawn at M x CTM). The clip is the rectangle of the unit
    // square mapped by M, in the space of the place - the same region of the image; getCropRectangle maps it back.
    // A move of 20 pt to the right under the CTM [200 0 0 100 50 60] is M = CTM x T x CTM^-1 = [1 0 0 1 0.1 0] (20 / 200
    // of the image space): the crop (0.25, 0.5) - (0.75, 1) is the rectangle 0.35 0.5 0.5 0.5.
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
    QString errorText;
    QVERIFY(fixture.execute(PDFContentCommandFactory::createTransform({ image }, QTransform::fromTranslate(20, 0)), &errorText));
    const QTransform moved = fixture.container()->getNode(image.node)->getOverride()->transform;
    QVERIFY(moved.isAffine() && std::abs(moved.m11() - 1.0) < 1e-12 && std::abs(moved.m22() - 1.0) < 1e-12 && std::abs(moved.m12()) < 1e-12 &&
            std::abs(moved.m21()) < 1e-12 && std::abs(moved.dx() - 0.1) < 1e-12 && std::abs(moved.dy()) < 1e-12);

    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0.25, 0.5, 0.5, 0.5), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0.35 0.5 0.5 0.5 re W n q 1 0 0 1 0.1 0 cm /Im1 Do Q Q Q"));
    const std::optional<QRectF> back = PDFContentImageCommands::getCropRectangle(*fixture.container(), image.node);
    QVERIFY(back && std::abs(back->left() - 0.25) < 1e-9 && std::abs(back->width() - 0.5) < 1e-9);

    // M with a rotation (the image turned by 90 degrees about the origin of the page): the clip is a parallelogram of
    // five segments (m, three l, h), and still the crop group of the image
    ContentImagesFixture rotated(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentNodeReference rotatedImage = rotated.node(PDFContentNodeKind::Image);
    QVERIFY(rotated.execute(PDFContentCommandFactory::createTransform({ rotatedImage }, QTransform().rotate(90)), &errorText));
    QVERIFY2(rotated.execute(PDFContentImageCommands::createCropImage(rotatedImage, QRectF(0.25, 0.5, 0.5, 0.5), false), &errorText), qPrintable(errorText));
    const PDFContentNodeId group = PDFContentImageCommands::getCropGroup(*rotated.container(), rotatedImage.node);
    QVERIFY(group.isValid());
    const PDFContentNodePointer clip = rotated.container()->getNode(group)->getChildren().front();
    QCOMPARE(clip->getData().path.getSegments().size(), size_t(5));
    QVERIFY(!clip->getData().path.isRectangle());
    const std::optional<QRectF> rotatedBack = PDFContentImageCommands::getCropRectangle(*rotated.container(), rotatedImage.node);
    QVERIFY(rotatedBack && std::abs(rotatedBack->left() - 0.25) < 1e-9 && std::abs(rotatedBack->top() - 0.5) < 1e-9 && std::abs(rotatedBack->width() - 0.5) < 1e-9);
}

void ContentImagesTest::cropAgainAndRemove()
{
    // A second crop replaces the path of the clip; the whole square removes the group (the image stands at its place)
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
    QString errorText;
    QVERIFY(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0.25, 0.5, 0.5, 0.5), false), &errorText));
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0, 0, 0.5, 0.5), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0 0 0.5 0.5 re W n /Im1 Do Q Q"));
    QCOMPARE(fixture.getNodeIds(fixture.key(), PDFContentNodeKind::Group).size(), size_t(2));

    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0, 0, 1, 1), false), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"));
    QCOMPARE(fixture.getNodeIds(fixture.key(), PDFContentNodeKind::Group).size(), size_t(1));
    QVERIFY(!PDFContentImageCommands::getCropGroup(*fixture.container(), image.node).isValid());
}

void ContentImagesTest::cropDiscardFlate()
{
    // Discard the cropped pixels: a 4 x 4 gray image of the samples 0 ... 15 (rows from the top), the crop (0.25, 0.25)
    // - (0.75, 0.75): the columns 1 and 2, the rows from the top (1 - 0.75) x 4 = 1 ... (1 - 0.25) x 4 = 3 - the samples
    // 5, 6, 9, 10. The node draws the new image (Im2) in the rectangle [0.5 0 0 0.5 0.25 0.25] x M (M the identity); the
    // old image is untouched.
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    const PDFContentNodeReference image = fixture.node(PDFContentNodeKind::Image);
    const PDFObject oldImage = fixture.image("Im1");

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(image, QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0.5 0 0 0.5 0.25 0.25 cm /Im2 Do Q Q"));

    const PDFObject newImage = fixture.image("Im2");
    QVERIFY(newImage.isStream());
    const PDFDictionary* dictionary = newImage.getStream()->getDictionary();
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(2));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceGray"));
    QCOMPARE(dictionary->get("BitsPerComponent").getInteger(), PDFInteger(8));
    QCOMPARE(fixture.decoded(newImage), QByteArray("\x05\x06\x09\x0A", 4));
    QCOMPARE(fixture.decoded(fixture.image("Im1")), ContentImagesTestData::grayRamp());
    QVERIFY(oldImage.getStream()->getContent() == fixture.image("Im1").getStream()->getContent());

    // The same samples coded by /FlateDecode with 16 more bytes behind them: only the 16 declared samples are decoded
    // (the limited decoder stops there) - the same new image
    Documents::DictionaryEntries flateEntries = ContentImagesTestData::grayEntries();
    flateEntries.push_back({ "Filter", PDFObject::createName("FlateDecode") });
    ContentImagesFixture flate(ContentImagesTestData::createImageDocument(flateEntries, PDFFlateDecodeFilter::compress(ContentImagesTestData::grayRamp() + QByteArray(16, char(0x7F)))));
    QVERIFY2(flate.execute(PDFContentImageCommands::createCropImage(flate.node(PDFContentNodeKind::Image), QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    QCOMPARE(flate.decoded(flate.image("Im2")), QByteArray("\x05\x06\x09\x0A", 4));
}

void ContentImagesTest::cropDiscardRoundsOutward()
{
    // The rectangle (0.3, 0.3) - (0.7, 0.7) is rounded outward: columns floor(1.2) = 1 ... ceil(2.8) = 3, rows the same
    // - the same four samples 5, 6, 9, 10 and the same rectangle [0.5 0 0 0.5 0.25 0.25] of the kept samples
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(fixture.node(PDFContentNodeKind::Image), QRectF(0.3, 0.3, 0.4, 0.4), true), &errorText), qPrintable(errorText));
    QCOMPARE(fixture.decoded(fixture.image("Im2")), QByteArray("\x05\x06\x09\x0A", 4));
    QCOMPARE(fixture.written(), QByteArray("q 200 0 0 100 50 60 cm q 0.5 0 0 0.5 0.25 0.25 cm /Im2 Do Q Q"));

    // Bits: a 4 x 1 image of 1 bit (the bits 1010 in the first byte, 0xA0): the crop (0.25, 0) - (0.75, 1) keeps the
    // samples 1 and 2 - the bits 01, written at the start of the byte: 0x40
    ContentImagesFixture bits(ContentImagesTestData::createImageDocument({ { "Width", PDFObject::createInteger(4) }, { "Height", PDFObject::createInteger(1) },
                                                                          { "BitsPerComponent", PDFObject::createInteger(1) }, { "ColorSpace", PDFObject::createName("DeviceGray") } },
                                                                        QByteArray("\xA0", 1)));
    QVERIFY2(bits.execute(PDFContentImageCommands::createCropImage(bits.node(PDFContentNodeKind::Image), QRectF(0.25, 0.0, 0.5, 1.0), true), &errorText), qPrintable(errorText));
    QCOMPARE(bits.decoded(bits.image("Im2")), QByteArray("\x40", 1));
}

void ContentImagesTest::cropDiscardJpeg()
{
    // "A JPEG stays a JPEG": an 8 x 8 gray JPEG cropped to its lower left quarter is /DCTDecode of 4 x 4 samples, one
    // component (decoded by Qt: Grayscale8); a JPXDecode image is refused (the non-destructive crop stays possible)
    const QByteArray jpeg = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(8, 8).convertToFormat(QImage::Format_Grayscale8), "jpeg", 95);
    Documents::DictionaryEntries entries = ContentImagesTestData::grayEntries(8, 8);
    entries.push_back({ "Filter", PDFObject::createName("DCTDecode") });
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(entries, jpeg));
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(fixture.node(PDFContentNodeKind::Image), QRectF(0, 0, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    const PDFObject newImage = fixture.image("Im2");
    const PDFDictionary* dictionary = newImage.getStream()->getDictionary();
    QCOMPARE(dictionary->get("Filter").getString(), QByteArray("DCTDecode"));
    QCOMPARE(dictionary->get("Width").getInteger(), PDFInteger(4));
    QCOMPARE(dictionary->get("Height").getInteger(), PDFInteger(4));
    QCOMPARE(dictionary->get("ColorSpace").getString(), QByteArray("DeviceGray"));
    const QImage decoded = QImage::fromData(*newImage.getStream()->getContent(), "JPEG");
    QCOMPARE(decoded.size(), QSize(4, 4));
    QCOMPARE(decoded.format(), QImage::Format_Grayscale8);

    Documents::DictionaryEntries jpxEntries = ContentImagesTestData::grayEntries(4, 4);
    jpxEntries.push_back({ "Filter", PDFObject::createName("JPXDecode") });
    ContentImagesFixture jpx(ContentImagesTestData::createImageDocument(jpxEntries, ContentImagesTestData::createJp2(4, 4)));
    QVERIFY(!jpx.execute(PDFContentImageCommands::createCropImage(jpx.node(PDFContentNodeKind::Image), QRectF(0, 0, 0.5, 0.5), true), &errorText));
    QVERIFY(jpx.execute(PDFContentImageCommands::createCropImage(jpx.node(PDFContentNodeKind::Image), QRectF(0, 0, 0.5, 0.5), false), &errorText));
}

void ContentImagesTest::cropDiscardSoftMask()
{
    // The /SMask of the image (a 4 x 4 gray image of the samples 100 ... 115) is cropped to the same rectangle of its
    // own samples: 105, 106, 109, 110
    PDFDocument document = Documents::createDocument(QByteArray("q 200 0 0 100 50 60 cm /Im1 Do Q"), [](PDFDocumentBuilder* builder)
    {
        QByteArray maskData;
        for (int i = 0; i < 16; ++i)
        {
            maskData.append(char(100 + i));
        }
        PDFObject mask = ContentImagesTestData::addImageObject(builder, ContentImagesTestData::grayEntries(), maskData);
        Documents::DictionaryEntries entries = ContentImagesTestData::grayEntries();
        entries.push_back({ "SMask", mask });
        PDFObject image = ContentImagesTestData::addImageObject(builder, entries, ContentImagesTestData::grayRamp());
        PDFDictionaryBuilder resources;
        resources.addEntry(PDFInplaceOrMemoryString("XObject"), Documents::createDictionaryObject({ { "Im1", image } }));
        return resources;
    });
    ContentImagesFixture fixture(document);
    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createCropImage(fixture.node(PDFContentNodeKind::Image), QRectF(0.25, 0.25, 0.5, 0.5), true), &errorText), qPrintable(errorText));
    const PDFObject mask = fixture.session()->getObject(fixture.image("Im2").getStream()->getDictionary()->get("SMask"));
    QVERIFY(mask.isStream());
    QCOMPARE(mask.getStream()->getDictionary()->get("Width").getInteger(), PDFInteger(2));
    QCOMPARE(fixture.decoded(mask), QByteArray("\x69\x6A\x6D\x6E", 4));
}

void ContentImagesTest::setInterpolate()
{
    // SetImageProperties: /Interpolate of the image object, which every use shares - two uses of /Im1 read it; undo
    // removes it. Refused: an inline image, the same value again (unchanged).
    ContentImagesFixture fixture(ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp(),
                                                                            QByteArray("q 20 0 0 20 0 0 cm /Im1 Do Q q 20 0 0 20 50 0 cm /Im1 Do Q")));
    const PDFContentNodeReference first = fixture.node(PDFContentNodeKind::Image, 0);
    const PDFContentNodeReference second = fixture.node(PDFContentNodeKind::Image, 1);
    const PDFObjectReference reference = fixture.container()->getNode(first.node)->getData().xobject;
    QVERIFY(reference.isValid());
    QCOMPARE(fixture.container()->getNode(second.node)->getData().xobject, reference);

    QString errorText;
    QVERIFY2(fixture.execute(PDFContentImageCommands::createSetImageProperties(first, true), &errorText), qPrintable(errorText));
    const PDFObject image = fixture.session()->getObjectByReference(reference);
    QVERIFY(image.getStream()->getDictionary()->get("Interpolate").getBool());
    QCOMPARE(fixture.container()->getNode(second.node)->getData().xobject, reference);
    QCOMPARE(fixture.written(), QByteArray("q 20 0 0 20 0 0 cm /Im1 Do Q q 20 0 0 20 50 0 cm /Im1 Do Q"));

    const PDFContentCommandPointer again = PDFContentImageCommands::createSetImageProperties(second, true);
    QVERIFY(!fixture.execute(again, &errorText));
    QVERIFY(again->isRefusedAsUnchanged());

    fixture.session()->undo();
    QVERIFY(fixture.session()->getObjectByReference(reference).getStream()->getDictionary()->get("Interpolate").isNull());

    ContentImagesFixture inlineImage(Documents::createInlineImageDocument(Documents::InlineImageVariant::Plain));
    QVERIFY(!inlineImage.execute(PDFContentImageCommands::createSetImageProperties(inlineImage.node(PDFContentNodeKind::Image), true), &errorText));
    QCOMPARE(errorText, QStringLiteral("An inline image is too small to be smoothed; replace it first."));
}

/// The commands of the rows "every command", each with its document
class ContentImagesCommandCase
{
public:
    QString name;
    std::function<PDFDocument()> document;
    std::function<PDFContentCommandPointer(const ContentImagesFixture&)> command;

    /// The five commands (the image of add_image and replace_image is \p png)
    static std::vector<ContentImagesCommandCase> getCases(const QByteArray& png)
    {
        const auto imageDocument = []() { return ContentImagesTestData::createImageDocument(ContentImagesTestData::grayEntries(), ContentImagesTestData::grayRamp()); };
        const auto emptyDocument = []() { return Documents::createDocument(QByteArray("0 0 5 5 re f"), &Documents::createNoResources); };
        return {
            { QStringLiteral("add_image"), emptyDocument, [png](const ContentImagesFixture& fixture)
              { return PDFContentImageCommands::createAddImage(fixture.root(), -1, PDFContentImageFactory::read(png, QString(), nullptr), QTransform(30, 0, 0, 20, 5, 6), true); } },
            { QStringLiteral("replace_image"), imageDocument, [png](const ContentImagesFixture& fixture)
              { return PDFContentImageCommands::createReplaceImage(fixture.node(PDFContentNodeKind::Image), PDFContentImageFactory::read(png, QString(), nullptr), false); } },
            { QStringLiteral("crop_image"), imageDocument, [](const ContentImagesFixture& fixture)
              { return PDFContentImageCommands::createCropImage(fixture.node(PDFContentNodeKind::Image), QRectF(0.25, 0.5, 0.5, 0.5), false); } },
            { QStringLiteral("crop_image discard"), imageDocument, [](const ContentImagesFixture& fixture)
              { return PDFContentImageCommands::createCropImage(fixture.node(PDFContentNodeKind::Image), QRectF(0.25, 0.25, 0.5, 0.5), true); } },
            { QStringLiteral("set_image_properties"), imageDocument, [](const ContentImagesFixture& fixture)
              { return PDFContentImageCommands::createSetImageProperties(fixture.node(PDFContentNodeKind::Image), true); } },
        };
    }
};

void ContentImagesTest::everyCommandUndoRedo()
{
    // Every command: undo gives the content of before (and the object of SetImageProperties back), redo the content
    // of after - the same written bytes
    const QByteArray png = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(3, 2), "png");
    for (const ContentImagesCommandCase& item : ContentImagesCommandCase::getCases(png))
    {
        ContentImagesFixture fixture(item.document());
        const QByteArray before = fixture.written();
        QString errorText;
        QVERIFY2(fixture.execute(item.command(fixture), &errorText), qPrintable(item.name + ": " + errorText));
        const QByteArray after = fixture.written();
        const QByteArray afterInterpolate = fixture.image("Im1").isStream() ? QByteArray(fixture.image("Im1").getStream()->getDictionary()->get("Interpolate").isNull() ? "none" : "set") : QByteArray();

        QVERIFY(fixture.session()->undo().has_value());
        QCOMPARE(fixture.written(), before);
        QVERIFY(fixture.session()->redo().has_value());
        QCOMPARE(fixture.written(), after);
        const QByteArray redoInterpolate = fixture.image("Im1").isStream() ? QByteArray(fixture.image("Im1").getStream()->getDictionary()->get("Interpolate").isNull() ? "none" : "set") : QByteArray();
        QCOMPARE(redoInterpolate, afterInterpolate);
    }
}

void ContentImagesTest::everyCommandJson()
{
    // Every command as an operation of a script: its JSON read by the factory in a second session over the same
    // document (the image as the file 0 of the replay, PDFContentEditSession::setScriptFiles) gives the same content.
    // A command of the GUI writes "image": -1, which a replay refuses with the path of the field.
    const QByteArray png = ContentImagesTestData::encode(ContentImagesTestData::createRgbImage(3, 2), "png");
    for (const ContentImagesCommandCase& item : ContentImagesCommandCase::getCases(png))
    {
        ContentImagesFixture fixture(item.document());
        const PDFContentCommandPointer command = item.command(fixture);
        QString errorText;
        QVERIFY2(fixture.execute(command, &errorText), qPrintable(item.name + ": " + errorText));
        QJsonObject json = command->toJson();

        ContentImagesFixture replay(item.document());
        replay.session()->setScriptFiles({ png });
        if (json.contains(QLatin1String(PDFContentImageCommands::KEY_IMAGE)))
        {
            QCOMPARE(json.value(QLatin1String(PDFContentImageCommands::KEY_IMAGE)).toInt(), -1);
            std::vector<QString> errors;
            QVERIFY(!PDFContentCommandFactory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors));
            QVERIFY(!errors.empty() && errors.front().startsWith(QStringLiteral("operations.items[0].image")));
            json.insert(QLatin1String(PDFContentImageCommands::KEY_IMAGE), 0);
        }

        std::vector<QString> errors;
        const PDFContentCommandPointer replayed = PDFContentCommandFactory::fromJson(json, replay.session(), QStringLiteral("operations.items[0]"), &errors);
        QVERIFY2(replayed, qPrintable(item.name + ": " + (errors.empty() ? QString() : errors.front())));
        QCOMPARE(replayed->getType(), command->getType());
        QVERIFY2(replay.execute(replayed, &errorText), qPrintable(item.name + ": " + errorText));
        QCOMPARE(replay.written(), fixture.written());
    }

    // An SVG file of the replay is a vector picture: one group of paths
    ContentImagesFixture fixture(Documents::createDocument(QByteArray(), &Documents::createNoResources));
    fixture.session()->setScriptFiles({ ContentImagesTestData::svgDocument("width=\"96\" height=\"48\"", "<rect width=\"48\" height=\"24\" fill=\"#ff0000\"/>") });
    QJsonObject json;
    json.insert(QLatin1String(PDFContentJson::KEY_TYPE), QLatin1String(PDFContentCommandFactory::TYPE_ADD_IMAGE));
    json.insert(QLatin1String("parent"), PDFContentJson::writeNodeId(0, { fixture.container()->getRoot()->getId() }));
    json.insert(QLatin1String("image"), 0);
    json.insert(QLatin1String("matrix"), PDFContentJson::writeMatrix(QTransform()));
    std::vector<QString> errors;
    const PDFContentCommandPointer svg = PDFContentCommandFactory::fromJson(json, fixture.session(), QStringLiteral("operations.items[0]"), &errors);
    QVERIFY2(svg, qPrintable(errors.empty() ? QString() : errors.front()));
    QString errorText;
    QVERIFY2(fixture.execute(svg, &errorText), qPrintable(errorText));
    QCOMPARE(fixture.getNodeIds(fixture.key(), PDFContentNodeKind::Group).size(), size_t(1));
    QCOMPARE(fixture.getNodeIds(fixture.key(), PDFContentNodeKind::Path).size(), size_t(1));
}

void ContentImagesTest::factoryObjectsWithoutBuilder()
{
    // pdfimagepagefactory.h: createImageObjects makes the objects createImageXObject adds to a builder (the same
    // lines): the image of a picture with alpha names the mask and the profile by the references given; the same
    // frame through a builder gives a stream with the same data
    QImage picture(2, 2, QImage::Format_ARGB32);
    picture.fill(qRgba(10, 20, 30, 100));
    picture.setColorSpace(QColorSpace(QColorSpace::SRgb));
    QString errorText;
    const std::optional<PDFImagePageFactory::Frame> frame = PDFImagePageFactory::createFrame(picture, 0.0, &errorText);
    QVERIFY(frame);

    const PDFObjectReference mask(7, 0);
    const PDFObjectReference profile(8, 0);
    const PDFImagePageFactory::ImageObjects objects = PDFImagePageFactory::createImageObjects(*frame, mask, profile);
    QVERIFY(objects.image.isStream() && objects.softMask.isStream() && objects.iccProfile.isStream());
    QCOMPARE(objects.image.getStream()->getDictionary()->get("SMask").getReference(), mask);
    QCOMPARE(objects.image.getStream()->getDictionary()->get("ColorSpace").getArray()->getItem(1).getReference(), profile);

    PDFDocumentBuilder builder;
    const PDFObjectReference built = PDFImagePageFactory::createImageXObject(&builder, *frame);
    const PDFDocument document = builder.build();
    const PDFObject& builtImage = document.getObjectByReference(built);
    QCOMPARE(*builtImage.getStream()->getContent(), *objects.image.getStream()->getContent());
    QVERIFY(document.getObject(builtImage.getStream()->getDictionary()->get("SMask")).isStream());

    // An empty frame: no objects; the orientation without a turn is the identity
    QVERIFY(PDFImagePageFactory::createImageObjects(PDFImagePageFactory::Frame(), mask, profile).image.isNull());
    QVERIFY(PDFImagePageFactory::getOrientationMatrix(QImageIOHandler::TransformationNone).isIdentity());
    // The horizontal mirror: x' = 1 - x (the matrix [-1 0 0 1 1 0])
    QCOMPARE(PDFImagePageFactory::getOrientationMatrix(QImageIOHandler::TransformationMirror), QTransform(-1, 0, 0, 1, 1, 0));
}

QTEST_MAIN(ContentImagesTest)

#include "tst_contentimagestest.moc"
