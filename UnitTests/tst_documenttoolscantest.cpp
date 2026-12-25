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

// The core of Scan to PDF (GUI_overhaul/newapp_tools_scan.md 6.3 - 6.5): the data of a scanner, the coded page, the tool
// convert.scan: a new document and pages added to an open one. The coder is tested whole by UnitTestsScannedPages.

#include "mergetestpdf.h"

#include "pdfcatalog.h"
#include "pdfcertificatemanager.h"
#include "pdfdocmdppermissions.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentsigner.h"
#include "pdfdocumenttool_scan.h"
#include "pdfdocumentwriter.h"
#include "pdfform.h"
#include "pdfobjectutils.h"
#include "pdfoperationcontrol.h"
#include "pdfprogress.h"
#include "pdfsignaturehandler.h"
#include "testscannerbackend.h"

#include <QBuffer>
#include <QLocale>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <atomic>
#include <limits>
#include <random>

using Tool = pdf::PDFDocumentToolScan;
using mergetest::MergeTestPdf;
using mergetest::MergeTestRead;

class DocumentToolScanTest : public QObject
{
    Q_OBJECT

private slots:
    void rawDataInMemoryAndFile_data();
    void rawDataInMemoryAndFile();
    void rawDataLimit();
    void encodeColorPage_data();
    void encodeColorPage();
    void kindOfDestination();
    void newDocument();
    void codingsInDocument();
    void resolutionsOfAxes();
    void factsOfNewDocument();
    void addedToDocument();
    void addedToSignedDocument();
    void addedToCertifiedDocument();
    void progressAndStop();
    void withoutPages();
    void withoutFile();
};

/// Ends the run after \p count finished pages
class ScanToolProgress : public pdf::PDFProgressSink, public pdf::PDFOperationControl
{
public:
    explicit ScanToolProgress(int count) : m_count(count) { }

    virtual void start(size_t stepCount, pdf::ProgressStartupInfo) override { m_starts.push_back(stepCount); }
    virtual void step() override { ++m_steps; }
    virtual void finish() override { }
    virtual bool isOperationCanceled() const override { return m_steps >= m_count; }

    const std::vector<size_t>& getStarts() const { return m_starts; }
    int getSteps() const { return m_steps; }

private:
    int m_count = 0;
    std::atomic<int> m_steps = 0;
    std::vector<size_t> m_starts;
};

/// Pages and documents of the rows
class ScanToolHelper
{
public:
    ScanToolHelper() = delete;

    static constexpr int RESOLUTION = 75;

    /// The coded page of the fake scanner with \p pageNumber bars
    static pdf::PDFScannedPage createPage(const QString& folder, const QSize& size, int pageNumber, pdf::PDFScannedPageCoder::Quality quality = pdf::PDFScannedPageCoder::Quality::Standard)
    {
        return createPage(folder, TestScannerBackend::createPicture(size, pageNumber), quality);
    }

    static pdf::PDFScannedPage createPage(const QString& folder, QImage picture, pdf::PDFScannedPageCoder::Quality quality)
    {
        pdf::PDFScannedRawPage raw(folder);
        picture.setDotsPerMeterX(qRound(RESOLUTION / 0.0254));
        picture.setDotsPerMeterY(qRound(RESOLUTION / 0.0254));
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "BMP");
        raw.data.write(bytes.constData(), bytes.size());

        pdf::PDFScannedPageCoder::Settings settings;
        settings.quality = quality;
        settings.temporaryFolder = folder;
        QString error;
        return pdf::PDFScannedPageCoder::encode(raw, settings, &error);
    }

    /// A gray or black and white page of rows (Linux): the upper half is black, the rest white
    static pdf::PDFScannedPage createRowPage(const QString& folder, const QSize& size, bool isBitonal, double resolutionX, double resolutionY, pdf::PDFScannedPageCoder::Quality quality)
    {
        pdf::PDFScannedRawPage raw(folder);
        raw.format = pdf::PDFScannedRawPage::Format::Rows;
        raw.size = size;
        raw.bitsPerSample = isBitonal ? 1 : 8;
        raw.channels = 1;
        raw.isOneBlack = false;
        raw.bytesPerLine = isBitonal ? (size.width() + 7) / 8 : size.width();
        raw.resolutionX = resolutionX;
        raw.resolutionY = resolutionY;
        for (int y = 0; y < size.height(); ++y)
        {
            raw.data.write(QByteArray(raw.bytesPerLine, y < size.height() / 2 ? '\0' : '\xFF').constData(), raw.bytesPerLine);
        }
        pdf::PDFScannedPageCoder::Settings settings;
        settings.quality = quality;
        settings.temporaryFolder = folder;
        QString error;
        return pdf::PDFScannedPageCoder::encode(raw, settings, &error);
    }

    static QString getFact(const pdf::PDFDocumentToolResult& result, const QString& id)
    {
        for (const pdf::PDFDocumentToolFact& fact : result.facts)
        {
            if (fact.id == id)
            {
                return fact.value;
            }
        }
        return QString();
    }

    static pdf::PDFDocumentToolContext createContext(const pdf::PDFDocumentPointer& document, const QString& fileName)
    {
        return pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(document, QByteArray(), fileName, true));
    }

    static QVariantMap createParameters(const char* destination)
    {
        return { { QString::fromLatin1(Tool::PARAMETER_DESTINATION), QString::fromLatin1(destination) } };
    }

    static pdf::PDFDocumentPointer createDocument(int pageCount)
    {
        pdf::PDFDocumentBuilder builder;
        builder.createDocument();
        for (int i = 0; i < pageCount; ++i)
        {
            builder.appendPage(QRectF(0.0, 0.0, 200.0, 300.0 + i));
        }
        return pdf::PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }

    /// The dictionary of the only image of the page
    static const pdf::PDFDictionary* getImageDictionary(const pdf::PDFDocument* document, const pdf::PDFPage* page)
    {
        const pdf::PDFDictionary* resources = document->getDictionaryFromObject(page->getResources());
        const pdf::PDFDictionary* objects = resources ? document->getDictionaryFromObject(resources->get("XObject")) : nullptr;
        if (!objects || objects->getCount() != 1)
        {
            return nullptr;
        }
        const pdf::PDFObject& image = document->getObject(objects->getValue(0));
        return image.isStream() ? image.getStream()->getDictionary() : nullptr;
    }

    /// The bytes of the only image of the page as they are in the file
    static QByteArray getImageBytes(const pdf::PDFDocument* document, const pdf::PDFPage* page)
    {
        const pdf::PDFDictionary* resources = document->getDictionaryFromObject(page->getResources());
        const pdf::PDFDictionary* objects = resources ? document->getDictionaryFromObject(resources->get("XObject")) : nullptr;
        const pdf::PDFObject image = objects && objects->getCount() == 1 ? document->getObject(objects->getValue(0)) : pdf::PDFObject();
        return image.isStream() ? *image.getStream()->getContent() : QByteArray();
    }
};

using H = ScanToolHelper;

void DocumentToolScanTest::rawDataInMemoryAndFile_data()
{
    QTest::addColumn<qint64>("memoryLimit");
    QTest::newRow("memory") << qint64(1000);
    QTest::newRow("file from the first byte") << qint64(0);
    QTest::newRow("file in the middle") << qint64(6);
}

void DocumentToolScanTest::rawDataInMemoryAndFile()
{
    // A driver writes the header again at the end and leaves a gap: the same bytes in the memory and in the file
    QFETCH(qint64, memoryLimit);
    QTemporaryDir folder;
    {
        pdf::PDFScannedRawData data(folder.path(), memoryLimit);
        QVERIFY(data.write("abcd", 4));
        QVERIFY(data.write("efgh", 4));
        QVERIFY(data.seek(10));
        QVERIFY(data.write("kl", 2));
        QVERIFY(data.seek(1));
        QVERIFY(data.write("BC", 2));
        QCOMPARE(data.getPosition(), qint64(3));
        QCOMPARE(data.getSize(), qint64(12));
        QCOMPARE(data.isInFile(), memoryLimit < 12);
        QCOMPARE(data.readAll(), QByteArray("aBCdefgh\0\0kl", 12));
        QCOMPARE(data.getPosition(), qint64(3));

        char buffer[8] = { };
        QVERIFY(data.seek(9));
        QCOMPARE(data.read(buffer, 8), qint64(3));
        QCOMPARE(QByteArray(buffer, 3), QByteArray("\0kl", 3));
        QCOMPARE(data.read(buffer, 8), qint64(0));

        QVERIFY(data.setSize(2));
        QCOMPARE(data.readAll(), QByteArray("aB"));
        QVERIFY(data.setSize(4));
        QCOMPARE(data.readAll(), QByteArray("aB\0\0", 4));
        QVERIFY(!data.hasFailed());
    }
    QVERIFY(QDir(folder.path()).entryList(QDir::Files).isEmpty());
}

void DocumentToolScanTest::rawDataLimit()
{
    // The size comes from a driver: more than a page can have is refused before anything is stored, for good
    pdf::PDFScannedRawData data((QString()));
    QVERIFY(data.write("ab", 2));
    QVERIFY(!data.setSize(pdf::PDFScannedRawData::MAXIMUM_SIZE + 1));
    QVERIFY(data.hasFailed());
    QVERIFY(!data.getErrorMessage().isEmpty());
    QVERIFY(!data.write("c", 1));

    pdf::PDFScannedRawData other((QString()));
    QVERIFY(!other.seek(-1));
    QVERIFY(!other.seek(std::numeric_limits<qint64>::max()));
    QVERIFY(other.seek(pdf::PDFScannedRawData::MAXIMUM_SIZE));
    QVERIFY(!other.write("a", 1));
    QCOMPARE(other.getSize(), qint64(0));
}

void DocumentToolScanTest::encodeColorPage_data()
{
    QTest::addColumn<pdf::PDFScannedPageCoder::Quality>("quality");
    QTest::addColumn<int>("tolerance");
    QTest::newRow("standard") << pdf::PDFScannedPageCoder::Quality::Standard << 24;
    QTest::newRow("high") << pdf::PDFScannedPageCoder::Quality::High << 16;
    QTest::newRow("lossless") << pdf::PDFScannedPageCoder::Quality::Lossless << 0;
}

void DocumentToolScanTest::encodeColorPage()
{
    // The rows of a BMP come from the bottom: the red square must stay at the top left corner
    QFETCH(pdf::PDFScannedPageCoder::Quality, quality);
    QFETCH(int, tolerance);
    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::createPage(folder.path(), QSize(180, 240), 3, quality);
    QVERIFY(page.isValid());
    QCOMPARE(page.getPixelSize(), QSize(180, 240));
    QCOMPARE(page.getResolutionX(), 75.0);
    QCOMPARE(page.getResolutionY(), 75.0);
    QCOMPARE(page.getCoding(), quality == pdf::PDFScannedPageCoder::Quality::Lossless ? pdf::PDFScannedPage::Coding::Lossless : pdf::PDFScannedPage::Coding::Jpeg);

    // 180 x 240 pixels at 75 dpi in points
    QCOMPARE(page.getPageSize(), QSizeF(172.8, 230.4));

    QString error;
    const QImage image = page.createImage(QSize(), &error);
    QCOMPARE(image.size(), QSize(180, 240));
    const QImage expected = TestScannerBackend::createPicture(QSize(180, 240), 3);
    for (const QPoint& point : { QPoint(10, 10), QPoint(170, 10), QPoint(10, 230), QPoint(170, 230), QPoint(90, 60) })
    {
        const QColor color = image.pixelColor(point);
        const QColor expectedColor = expected.pixelColor(point);
        QVERIFY(qAbs(color.red() - expectedColor.red()) <= tolerance);
        QVERIFY(qAbs(color.green() - expectedColor.green()) <= tolerance);
        QVERIFY(qAbs(color.blue() - expectedColor.blue()) <= tolerance);
    }
    QCOMPARE(TestScannerBackend::getPageNumber(page.getThumbnail()), 3);
    QCOMPARE(page.createImage(QSize(500, 120), &error).size(), QSize(90, 120));
}

void DocumentToolScanTest::kindOfDestination()
{
    // The destination decides the kind of the result, the permission and what happens with the signatures (plan 6.5)
    const Tool tool;
    const QVariantMap newDocument = H::createParameters(Tool::DESTINATION_NEW_DOCUMENT);
    const QVariantMap added = H::createParameters(Tool::DESTINATION_ADD_TO_DOCUMENT);
    QCOMPARE(tool.getResultKind(newDocument), pdf::PDFDocumentToolResultKind::NewDocument);
    QCOMPARE(tool.getResultKind(added), pdf::PDFDocumentToolResultKind::ChangeDocument);
    QCOMPARE(tool.getPreselectedResult(newDocument), pdf::PDFDocumentToolPreselectedResult::NewTab);
    QCOMPARE(tool.getPreselectedResult(added), pdf::PDFDocumentToolPreselectedResult::Keep);
    QCOMPARE(tool.getSignatureImpact(newDocument), pdf::PDFDocumentToolSignatureImpact::None);
    QCOMPARE(tool.getSignatureImpact(added), pdf::PDFDocumentToolSignatureImpact::IncrementalSave);
    QVERIFY(!tool.isPageChange(newDocument));
    QVERIFY(tool.isPageChange(added));
    QVERIFY(tool.getRequiredPermissions(newDocument).empty());
    QCOMPARE(tool.getRequiredPermissions(added), std::vector<pdf::PDFSecurityHandler::Permission>{ pdf::PDFSecurityHandler::Permission::Assemble });
    QVERIFY(pdf::PDFDocumentToolParameters::isValid(tool.getParameters()));
}

void DocumentToolScanTest::newDocument()
{
    // Two pages, the second one turned: their order, their sizes by the resolution and the turn of the page (the paper
    // and its picture stay as they were scanned); the JPEG of the page is in the PDF byte by byte
    QTemporaryDir folder;
    const pdf::PDFScannedPage first = H::createPage(folder.path(), QSize(150, 300), 1);
    const pdf::PDFScannedPage second = H::createPage(folder.path(), QSize(75, 225), 2);
    const Tool tool({ Tool::Page{ first, pdf::PageRotation::None }, Tool::Page{ second, pdf::PageRotation::Rotate90 } });
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_NEW_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.documents.size(), size_t(1));
    QCOMPARE(result.documents.front().kind, pdf::PDFDocumentToolOutputDocument::Kind::New);
    QCOMPARE(result.documents.front().suggestedFileName, QStringLiteral("Scan.pdf"));

    pdf::PDFDocumentReader reader(nullptr, nullptr, true, false);
    const pdf::PDFDocument document = reader.readFromBuffer(result.documents.front().writtenData);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(144.0, 288.0));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), pdf::PageRotation::None);
    QCOMPARE(document.getCatalog()->getPage(1)->getMediaBox().size(), QSizeF(72.0, 216.0));
    QCOMPARE(document.getCatalog()->getPage(1)->getPageRotation(), pdf::PageRotation::Rotate90);
    QCOMPARE(document.getCatalog()->getPage(1)->getRotatedMediaBox().size(), QSizeF(216.0, 72.0));

    const pdf::PDFDictionary* image = H::getImageDictionary(&document, document.getCatalog()->getPage(0));
    QVERIFY(image);
    QCOMPARE(document.getObject(image->get("Filter")).getString(), QByteArray("DCTDecode"));
    QString error;
    const std::optional<pdf::PDFImagePageFactory::Frame> frame = first.createFrame(&error);
    QVERIFY(frame && !frame->jpegData.isEmpty());
    QCOMPARE(H::getImageBytes(&document, document.getCatalog()->getPage(0)), frame->jpegData);
}

void DocumentToolScanTest::codingsInDocument()
{
    // Every coding is in the PDF byte by byte as the coder has written it, and the dictionary says how to decode it
    using Quality = pdf::PDFScannedPageCoder::Quality;
    QTemporaryDir folder;
    // Four bands, each one made for one predictor of PNG (ISO/IEC 15948, 9.2): Sub, Up, Average, Paeth
    QImage picture(90, 120, QImage::Format_RGB888);
    std::mt19937 generator(1);
    for (int y = 0; y < picture.height(); ++y)
    {
        const int start = int(generator() % 200);
        for (int x = 0; x < picture.width(); ++x)
        {
            const int left = x > 0 ? qRed(picture.pixel(x - 1, y)) : start;
            const int up = y > 0 ? qRed(picture.pixel(x, y - 1)) : 0;
            int value = 0;
            switch (y / 30)
            {
                case 0:
                    value = start;
                    break;
                case 1:
                    value = y == 30 ? int(generator() % 256) : up;
                    break;
                case 2:
                    value = y == 60 ? int(generator() % 256) : (left + up) / 2 + int(generator() % 2);
                    break;
                default:
                    // Columns on the left, rows in the middle, a noise on the right (it needs the pixel above to the left too)
                    value = x < 45 ? (y == 90 ? int(generator() % 256) : up) : (x == 45 ? start : left);
                    value = x < 75 ? value : 124 + int(generator() % 9);
                    break;
            }
            picture.setPixel(x, y, qRgb(value, value, value));
        }
    }
    const pdf::PDFScannedPage color = H::createPage(folder.path(), picture, Quality::Lossless);
    const pdf::PDFScannedPage gray = H::createRowPage(folder.path(), QSize(37, 40), false, 75.0, 75.0, Quality::Lossless);
    const pdf::PDFScannedPage bitonal = H::createRowPage(folder.path(), QSize(37, 40), true, 75.0, 75.0, Quality::Standard);
    const Tool tool({ Tool::Page{ color }, Tool::Page{ gray }, Tool::Page{ bitonal } });
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_NEW_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const pdf::PDFDocument document = MergeTestPdf::readBytes(result.documents.front().writtenData);

    int index = 0;
    for (const pdf::PDFScannedPage& page : { color, gray, bitonal })
    {
        const pdf::PDFPage* documentPage = document.getCatalog()->getPage(size_t(index));
        const pdf::PDFDictionary* image = H::getImageDictionary(&document, documentPage);
        QVERIFY(image);
        const std::optional<pdf::PDFImagePageFactory::Frame> frame = page.createFrame(nullptr);
        QVERIFY(frame && !frame->codedImage.isNull());
        QCOMPARE(H::getImageBytes(&document, documentPage), *frame->codedImage.getStream()->getContent());
        QCOMPARE(MergeTestRead::integer(document, image->get("Width")), pdf::PDFInteger(page.getPixelSize().width()));
        QCOMPARE(MergeTestRead::integer(document, image->get("Height")), pdf::PDFInteger(page.getPixelSize().height()));
        QCOMPARE(MergeTestRead::integer(document, image->get("BitsPerComponent")), pdf::PDFInteger(index == 2 ? 1 : 8));
        QCOMPARE(MergeTestRead::name(document, image->get("ColorSpace")), index == 0 ? QByteArray("DeviceRGB") : QByteArray("DeviceGray"));
        QCOMPARE(MergeTestRead::name(document, image->get("Filter")), index == 2 ? QByteArray("JBIG2Decode") : QByteArray("FlateDecode"));
        QVERIFY(!image->hasKey("Decode"));
        ++index;
    }

    // The predictor of a row is its first byte (qUncompress wants the size in front of the data)
    const QByteArray compressed = H::getImageBytes(&document, document.getCatalog()->getPage(0));
    QByteArray expectedSize(4, '\0');
    qToBigEndian<quint32>(120 * 271, expectedSize.data());
    const QByteArray rows = qUncompress(expectedSize + compressed);
    QCOMPARE(rows.size(), qsizetype(120 * 271));
    for (int band = 0; band < 4; ++band)
    {
        QCOMPARE(int(rows[(band * 30 + 15) * 271]), band + 1);
    }

    // The filters of the PDF give the samples of the scanner
    const pdf::PDFDictionary* objects = document.getDictionaryFromObject(document.getDictionaryFromObject(document.getCatalog()->getPage(0)->getResources())->get("XObject"));
    const QByteArray samples = document.getDecodedStream(document.getObject(objects->getValue(0)).getStream());
    QCOMPARE(samples.size(), qsizetype(90 * 120 * 3));
    for (int y = 0; y < picture.height(); ++y)
    {
        QCOMPARE(samples.mid(y * 270, 270), QByteArray(reinterpret_cast<const char*>(picture.constScanLine(y)), 270));
    }
}

void DocumentToolScanTest::resolutionsOfAxes()
{
    // A fast scan: 200 dpi across, 100 dpi down; and resolutions out of the range of a foreign picture (72 to 2400 dpi)
    using Quality = pdf::PDFScannedPageCoder::Quality;
    QTemporaryDir folder;
    const Tool tool({ Tool::Page{ H::createRowPage(folder.path(), QSize(200, 200), false, 200.0, 100.0, Quality::Standard), pdf::PageRotation::Rotate270 },
                      Tool::Page{ H::createRowPage(folder.path(), QSize(50, 100), false, 50.0, 50.0, Quality::Standard) },
                      Tool::Page{ H::createRowPage(folder.path(), QSize(400, 800), true, 4800.0, 4800.0, Quality::Standard) } });
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_NEW_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const pdf::PDFDocument document = MergeTestPdf::readBytes(result.documents.front().writtenData);
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox().size(), QSizeF(72.0, 144.0));
    QCOMPARE(document.getCatalog()->getPage(0)->getPageRotation(), pdf::PageRotation::Rotate270);
    QCOMPARE(document.getCatalog()->getPage(1)->getMediaBox().size(), QSizeF(72.0, 144.0));
    QCOMPARE(document.getCatalog()->getPage(2)->getMediaBox().size(), QSizeF(6.0, 12.0));
    QCOMPARE(H::getFact(result, QStringLiteral("scannedAt")), QStringLiteral("Different settings"));
}

void DocumentToolScanTest::factsOfNewDocument()
{
    using Quality = pdf::PDFScannedPageCoder::Quality;
    QTemporaryDir folder;
    const pdf::PDFScannedPage color = H::createPage(folder.path(), QSize(90, 120), 1);
    const pdf::PDFScannedPage fast = H::createRowPage(folder.path(), QSize(200, 200), false, 200.0, 100.0, Quality::Standard);
    const pdf::PDFScannedPage bitonal = H::createRowPage(folder.path(), QSize(200, 200), true, 600.0, 600.0, Quality::Standard);
    const QVariantMap parameters = H::createParameters(Tool::DESTINATION_NEW_DOCUMENT);

    const pdf::PDFDocumentToolResult result = Tool({ Tool::Page{ color }, Tool::Page{ color } }).run(pdf::PDFDocumentToolContext(), parameters, nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(H::getFact(result, QStringLiteral("pages")), QLocale().toString(2));
    QCOMPARE(H::getFact(result, QStringLiteral("scannedAt")), QStringLiteral("75 dpi, color"));
    QVERIFY(!H::getFact(result, QStringLiteral("size")).isEmpty());
    QCOMPARE(result.data.value(QStringLiteral("scannedPageCount")).toInt(), 2);
    QCOMPARE(result.data.value(QStringLiteral("sizeAfter")).toInteger(), qint64(result.documents.front().writtenData.size()));

    QCOMPARE(H::getFact(Tool({ Tool::Page{ fast } }).run(pdf::PDFDocumentToolContext(), parameters, nullptr, nullptr), QStringLiteral("scannedAt")), QStringLiteral("200 × 100 dpi, grayscale"));
    QCOMPARE(H::getFact(Tool({ Tool::Page{ bitonal } }).run(pdf::PDFDocumentToolContext(), parameters, nullptr, nullptr), QStringLiteral("scannedAt")), QStringLiteral("600 dpi, black and white"));

    // The estimated size of the panel (the sum of the coded pages) is nearly the size of the file
    const qint64 estimate = 2 * color.getCodedSize();
    QVERIFY(result.documents.front().writtenData.size() > estimate);
    QVERIFY(result.documents.front().writtenData.size() < estimate + 4096);
}

void DocumentToolScanTest::addedToSignedDocument()
{
    // ISO 32000-2, 12.8: the pages are saved by an incremental update, so the byte range of the signature is unchanged
    // and the signature stays valid
    QTemporaryDir folder;
    pdf::PDFCertificateManager::NewCertificateInfo info;
    info.fileName = folder.filePath(QStringLiteral("scan-test.p12"));
    info.privateKeyPasword = QStringLiteral("test-password");
    info.certCommonName = QStringLiteral("Scan test");
    info.rsaKeyLength = 2048;
    pdf::PDFCertificateManager().createCertificate(info);
    QFile file(info.fileName);
    QVERIFY(file.open(QIODevice::ReadOnly));
    pdf::PDFCertificateEntry certificate;
    certificate.pkcs12 = file.readAll();
    file.close();

    const MergeTestPdf targetPdf = MergeTestPdf::createPages("T", 2);
    const pdf::PDFDocument unsignedDocument = targetPdf.read();
    pdf::PDFDocumentSigner::Parameters signing;
    signing.document = &unsignedDocument;
    signing.originalDocumentData = targetPdf.write();
    signing.signFunction = [&](const QByteArray& data, QByteArray& signature) { return pdf::PDFSignatureFactory::sign(certificate, info.privateKeyPasword, data, signature); };
    signing.createSignatureFieldFunction = [&](pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference signatureDictionary)
    {
        return builder.createSignatureField(QStringLiteral("Signature"), signatureDictionary, unsignedDocument.getCatalog()->getPage(0)->getPageReference());
    };
    QByteArray signedData;
    QCOMPARE(pdf::PDFDocumentSigner::sign(signing, signedData), pdf::PDFDocumentSigner::Result::OK);
    const pdf::PDFDocumentPointer target(new pdf::PDFDocument(MergeTestPdf::readBytes(signedData)));

    const Tool tool({ Tool::Page{ H::createPage(folder.path(), QSize(150, 300), 1), pdf::PageRotation::Rotate180 } });
    const pdf::PDFDocumentToolResult result = tool.run(H::createContext(target, QStringLiteral("Signed.pdf")), H::createParameters(Tool::DESTINATION_ADD_TO_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.data.value(QStringLiteral("signatureImpact")).toString(), QStringLiteral("incremental-save"));
    QCOMPARE(result.data.value(QStringLiteral("signatureCount")).toInt(), 1);

    QBuffer buffer;
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    const pdf::PDFOperationResult written = pdf::PDFDocumentWriter(nullptr).writeIncrementalUpdate(&buffer, signedData, result.documents.front().document.data());
    QVERIFY2(written, qPrintable(written.getErrorMessage()));
    QVERIFY(buffer.data().startsWith(signedData));
    const pdf::PDFDocument document = MergeTestPdf::readBytes(buffer.data());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(3));
    QCOMPARE(document.getCatalog()->getPage(2)->getPageRotation(), pdf::PageRotation::Rotate180);
    const pdf::PDFForm form = pdf::PDFForm::parse(&document, document.getCatalog()->getFormObject());
    pdf::PDFSignatureHandler::Parameters verification;
    verification.useSystemCertificateStore = false;
    const std::vector<pdf::PDFSignatureVerificationResult> results = pdf::PDFSignatureHandler::verifySignatures(form, buffer.data(), verification);
    QCOMPARE(results.size(), size_t(1));
    QVERIFY2(results.front().isSignatureValid(), qPrintable(results.front().getErrors().join('\n')));
}

void DocumentToolScanTest::addedToCertifiedDocument()
{
    // ISO 32000-2, 12.8.2.2, Table 257: no level of a certification allows new pages, so the result is a copy without it
    // and says so
    MergeTestPdf targetPdf = MergeTestPdf::createPages("T", 1, "/AcroForm << /Fields [60 0 R] /SigFlags 3 >> /Perms << /DocMDP 61 0 R >>", { { 1, "/Annots [60 0 R]" } });
    targetPdf.set(60, "<< /Type /Annot /Subtype /Widget /FT /Sig /T (cert) /V 61 0 R /Rect [0 0 0 0] /P 3 0 R >>");
    targetPdf.set(61, "<< /Type /Sig /Filter /Adobe.PPKLite /SubFilter /adbe.pkcs7.detached /ByteRange [0 0 0 0] /Contents <00> /Reference [<< /TransformMethod /DocMDP /TransformParams << /P 3 >> >>] >>");
    QTemporaryDir folder;
    const Tool tool({ Tool::Page{ H::createPage(folder.path(), QSize(150, 300), 1) } });
    const pdf::PDFDocumentToolResult result = tool.run(H::createContext(targetPdf.readPointer(), QStringLiteral("Certified.pdf")), H::createParameters(Tool::DESTINATION_ADD_TO_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(result.data.value(QStringLiteral("certificationRemoved")).toBool());
    QVERIFY(!H::getFact(result, QStringLiteral("certification")).isEmpty());
    const pdf::PDFDocumentPointer document = result.documents.front().document;
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(pdf::PDFDocMDPPermissions::getLevel(document.data()), pdf::PDFDocMDPPermissions::Level::NotCertified);
}

void DocumentToolScanTest::progressAndStop()
{
    // A step for a page; the stop comes between two pages, nothing of the run is used and the pages stay
    QTemporaryDir folder;
    const pdf::PDFScannedPage page = H::createPage(folder.path(), QSize(60, 80), 1);
    const Tool tool(std::vector<Tool::Page>(5, Tool::Page{ page }));
    const QVariantMap parameters = H::createParameters(Tool::DESTINATION_NEW_DOCUMENT);

    ScanToolProgress whole(1000);
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), parameters, &whole, &whole);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(!whole.getStarts().empty());
    QCOMPARE(whole.getStarts().front(), size_t(5));

    ScanToolProgress stopped(2);
    const pdf::PDFDocumentToolResult stoppedResult = tool.run(pdf::PDFDocumentToolContext(), parameters, &stopped, &stopped);
    QCOMPARE(stoppedResult.status, pdf::PDFDocumentToolResultStatus::Stopped);
    QVERIFY(stoppedResult.documents.empty());
    QCOMPARE(stopped.getSteps(), 2);
    QVERIFY(page.createFrame(nullptr));
}

void DocumentToolScanTest::addedToDocument()
{
    // The pages come after the last one; the pages of the document keep their objects (an incremental update)
    QTemporaryDir folder;
    const pdf::PDFDocumentPointer target = H::createDocument(2);
    const Tool tool({ Tool::Page{ H::createPage(folder.path(), QSize(150, 300), 1), pdf::PageRotation::None } });
    const pdf::PDFDocumentToolContext context = pdf::PDFDocumentToolContext::create(pdf::PDFDocumentToolInputDocument::create(target, QByteArray(), QStringLiteral("Report.pdf"), true));
    const pdf::PDFDocumentToolResult result = tool.run(context, H::createParameters(Tool::DESTINATION_ADD_TO_DOCUMENT), nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.documents.size(), size_t(1));
    QCOMPARE(result.documents.front().kind, pdf::PDFDocumentToolOutputDocument::Kind::Changed);

    const pdf::PDFDocumentPointer output = result.documents.front().document;
    QCOMPARE(output->getCatalog()->getPageCount(), size_t(3));
    for (size_t i = 0; i < 2; ++i)
    {
        QCOMPARE(output->getCatalog()->getPage(i)->getPageReference(), target->getCatalog()->getPage(i)->getPageReference());
        QCOMPARE(output->getCatalog()->getPage(i)->getMediaBox(), target->getCatalog()->getPage(i)->getMediaBox());
    }
    QCOMPARE(output->getCatalog()->getPage(2)->getMediaBox().size(), QSizeF(144.0, 288.0));
    QCOMPARE(target->getCatalog()->getPageCount(), size_t(2));

    // Without a document there is nothing to add to
    QCOMPARE(tool.run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_ADD_TO_DOCUMENT), nullptr, nullptr).status, pdf::PDFDocumentToolResultStatus::Failed);
}

void DocumentToolScanTest::withoutPages()
{
    // The registered instance (no pages) never makes an empty document
    const pdf::PDFDocumentToolResult result = Tool().run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_NEW_DOCUMENT), nullptr, nullptr);
    QCOMPARE(result.status, pdf::PDFDocumentToolResultStatus::Failed);
    QCOMPARE(result.message, QStringLiteral("Scan a page first."));
    QVERIFY(result.documents.empty());
}

void DocumentToolScanTest::withoutFile()
{
    // The file of a page has gone (a cleaner of the disk): the run fails and names the page, no document without it
    QTemporaryDir folder;
    const pdf::PDFScannedPage first = H::createPage(folder.path(), QSize(150, 300), 1);
    const QStringList firstFiles = QDir(folder.path()).entryList(QDir::Files);
    const pdf::PDFScannedPage second = H::createPage(folder.path(), QSize(150, 300), 2);
    for (const QString& fileName : QDir(folder.path()).entryList(QDir::Files))
    {
        if (!firstFiles.contains(fileName))
        {
            QVERIFY(QFile::remove(folder.filePath(fileName)));
        }
    }
    const Tool tool({ Tool::Page{ first, pdf::PageRotation::None }, Tool::Page{ second, pdf::PageRotation::None } });
    const pdf::PDFDocumentToolResult result = tool.run(pdf::PDFDocumentToolContext(), H::createParameters(Tool::DESTINATION_NEW_DOCUMENT), nullptr, nullptr);
    QCOMPARE(result.status, pdf::PDFDocumentToolResultStatus::Failed);
    QVERIFY2(result.message.startsWith(QStringLiteral("Page 2:")), qPrintable(result.message));
}

QTEST_MAIN(DocumentToolScanTest)

#include "tst_documenttoolscantest.moc"
