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

// The lossy compression of the tool Recognize Text (stage O4, package OUTPUT): the gate of the
// apply (PDFOCRApplyPlanner: a lossy mode is written only when the confirmation of the preview
// covers the settings and the pages to write), the estimate and the preview of one image
// (PDFOCRCompressionPreview) with the bound of 80 megapixels, the confirmation. The documents are
// written by hand (gray images without a filter, so the bytes and the pixels are known), the
// results are hand-made; no engine, no file.

#include "pdfdocument.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfocrapplyplan.h"
#include "pdfocrcompressionpreview.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrsession.h"

#include <QSignalSpy>
#include <QtTest>

#include <any>
#include <set>
#include <vector>

using namespace pdf;

class OCRCompressionTest : public QObject
{
    Q_OBJECT

private slots:
    // The gate of the apply
    void gateRefusesUnconfirmedLossyModes();
    void gateLetsLosslessAndOffPass();
    void gateConfirmedWritesTheLossyMode();
    void gateSettingChangedAfterConfirmation();
    void gateMorePagesThanConfirmed();
    void gateFewerPagesStayCovered();
    void gateNewRevisionDropsTheConfirmation();
    void gateComesAfterTheCertification();
    void applyEndToEndForEachLossyMode();

    // The preview of one image
    void previewOfATextScan();
    void previewOfAPictureStaysLossless();
    void previewLosslessKeepsThePixels();
    void previewExcludedImage();
    void previewOfASharedImageDecidesAsTheWrite();
    void previewNewestRequestWins();
    void previewRefusals();
    void previewBoundBeforeDecoding();
    void previewDroppedByANewRevision();
    void pagePreview();

    // The estimate and the confirmation
    void estimateOfThePagesToWrite();
    void estimateOfOffAndSharedImages();
    void confirmForwardsToThePlanner();

    // Stage O4, the fix wave
    void lossyModesKeepLargeImages();
    void lossyModesKeepImagesBeyondTheList();
    void writeKeepsImagesBeyondTheList();
    void estimateLeavesUntouchedImagesUnscaled();
    void losslessKeepsOtherColorSpaces();
    void unknownFilterNameShownByItsLetters();

    // The control review R12c (FX12c)
    void otherCallersCompressAsBefore();

private:
    /// An image of DeviceGray, 8 bits, without a filter: \p samples may be shorter than the size (a hostile image);
    /// another color space, depth or entries (a filter name, a decode array) for the rows that need them
    struct TestImage
    {
        int width = 0;
        int height = 0;
        QByteArray samples;
        QByteArray colorSpace = "/DeviceGray";
        int bitsPerComponent = 8;
        QByteArray extraEntries;
    };

    static int timeout(int milliseconds = 30000);

    /// A document of pages 200 x 100 pt; page i draws the images of \p pages[i] (indices into
    /// \p images) over the whole page, in this order
    static PDFDocumentPointer createDocument(const std::vector<TestImage>& images, const std::vector<std::vector<int>>& pages);

    /// A scan of a text: paper 235 with three lines of ink 30 (no mid tone, not black and white)
    static TestImage createTextScan();

    /// A picture: a gradient over the whole width (mid tones)
    static TestImage createPicture();

    static PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);
    static void setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document);
    static PDFOCRPageResult createResult(PDFInteger pageIndex, const QByteArray& fingerprint);

    /// The document with a result on each of \p resultPages, those pages checked
    static void setUp(PDFOCRDocumentState& state, const PDFDocumentPointer& document, const std::set<PDFInteger>& resultPages);

    static void setCompression(PDFOCRDocumentState& state, const PDFOCRCompressionSettings& settings);
    static PDFOCRCompressionSettings createSettings(PDFOCRCompressionMode mode);

    /// R12c-3: the settings as the tool Recognize Text gives them to the compressor (keepsUnpreviewableImages)
    static PDFOCRCompressionSettings createToolSettings(PDFOCRCompressionMode mode);

    /// The reference of the image object \p index of createDocument
    static PDFObjectReference getImageReference(const std::vector<std::vector<int>>& pages, int index);

    /// The answer of one preview request (waits for it)
    static PDFOCRCompressionImagePreview preview(PDFOCRCompressionPreview& preview, const PDFOCRCompressionSettings& settings, PDFInteger pageIndex, int imageIndex);

    static int gray(const QImage& image, int x, int y) { return qGray(image.pixel(x, y)); }
};

int OCRCompressionTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

PDFDocumentPointer OCRCompressionTest::createDocument(const std::vector<TestImage>& images, const std::vector<std::vector<int>>& pages)
{
    // Objects: 1 catalog, 2 pages, then a page and its content for each page, then the images
    const int pageCount = int(pages.size());
    QList<QByteArray> objects;
    objects << QByteArray("<< /Type /Catalog /Pages 2 0 R >>");
    QByteArray kids;
    for (int i = 0; i < pageCount; ++i)
    {
        kids += QByteArray::number(3 + 2 * i) + " 0 R ";
    }
    objects << QByteArray("<< /Type /Pages /Kids [") + kids + "] /Count " + QByteArray::number(pageCount) + " >>";

    for (int i = 0; i < pageCount; ++i)
    {
        QByteArray resources;
        QByteArray content;
        for (size_t k = 0; k < pages[size_t(i)].size(); ++k)
        {
            const int imageObject = 3 + 2 * pageCount + pages[size_t(i)][k];
            resources += "/Im" + QByteArray::number(qulonglong(k)) + " " + QByteArray::number(imageObject) + " 0 R ";
            content += "q 200 0 0 100 0 0 cm /Im" + QByteArray::number(qulonglong(k)) + " Do Q\n";
        }
        objects << QByteArray("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Resources << /XObject << ") + resources + ">> >> /Contents " + QByteArray::number(4 + 2 * i) + " 0 R >>";
        objects << QByteArray("<< /Length ") + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
    }

    for (const TestImage& image : images)
    {
        objects << QByteArray("<< /Type /XObject /Subtype /Image /Width ") + QByteArray::number(image.width) + " /Height " + QByteArray::number(image.height) +
                   " /ColorSpace " + image.colorSpace + " /BitsPerComponent " + QByteArray::number(image.bitsPerComponent) + " " + image.extraEntries +
                   " /Length " + QByteArray::number(image.samples.size()) + " >>\nstream\n" + image.samples + "\nendstream";
    }

    QByteArray data("%PDF-1.7\n");
    std::vector<qsizetype> offsets;
    for (qsizetype i = 0; i < objects.size(); ++i)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const qsizetype xref = data.size();
    data += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const qsizetype offset : offsets)
    {
        data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return PDFDocumentPointer();
    }
    return PDFDocumentPointer(new PDFDocument(std::move(document)));
}

OCRCompressionTest::TestImage OCRCompressionTest::createTextScan()
{
    TestImage image;
    image.width = 200;
    image.height = 100;
    image.samples = QByteArray(image.width * image.height, '\xEB');   // 235
    for (const int top : { 20, 45, 70 })
    {
        for (int y = top; y < top + 5; ++y)
        {
            for (int x = 20; x < 180; ++x)
            {
                image.samples[y * image.width + x] = char(30);
            }
        }
    }
    return image;
}

OCRCompressionTest::TestImage OCRCompressionTest::createPicture()
{
    TestImage image;
    image.width = 200;
    image.height = 100;
    image.samples.resize(image.width * image.height);
    for (int y = 0; y < image.height; ++y)
    {
        for (int x = 0; x < image.width; ++x)
        {
            image.samples[y * image.width + x] = char((x * 255) / (image.width - 1));
        }
    }
    return image;
}

PDFOCRRevisionEnvironmentPointer OCRCompressionTest::createEnvironment(const PDFDocumentPointer& document)
{
    PDFOCRRevisionSettings settings;
    settings.document = document;
    return PDFOCRRevisionEnvironment::create(settings);
}

void OCRCompressionTest::setDocument(PDFOCRDocumentState& state, const PDFDocumentPointer& document)
{
    state.setRevision(createEnvironment(document), PDFOCRDocumentFacts::create(document.data(), QString()));
}

PDFOCRPageResult OCRCompressionTest::createResult(PDFInteger pageIndex, const QByteArray& fingerprint)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = PDFOCRPageState::Done;
    result.pageFingerprint = fingerprint;
    result.generation = 1;

    PDFOCRBlock block;
    block.id = result.allocateId();
    PDFOCRLine line;
    line.id = result.allocateId();
    for (int j = 0; j < 2; ++j)
    {
        PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("word%1").arg(j);
        word.originalText = word.text;
        word.quad = PDFOCRQuad::fromRect(QRectF(20 + 60 * j, 10, 40, 12));
        word.confidence = PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, PDFOCRConfidenceLevel::Word);
        line.words.push_back(std::move(word));
    }
    line.updateGeometryFromWords();
    block.lines.push_back(std::move(line));
    block.updateGeometryFromLines();
    result.blocks.push_back(std::move(block));
    return result;
}

void OCRCompressionTest::setUp(PDFOCRDocumentState& state, const PDFDocumentPointer& document, const std::set<PDFInteger>& resultPages)
{
    setDocument(state, document);
    for (const PDFInteger pageIndex : resultPages)
    {
        QVERIFY(state.setPageResult(state.getRevision(), createResult(pageIndex, QByteArray::number(qlonglong(pageIndex)))));
    }
    state.setCheckedPages(resultPages);
}

void OCRCompressionTest::setCompression(PDFOCRDocumentState& state, const PDFOCRCompressionSettings& settings)
{
    PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.compression = settings;
    state.getSession()->setConfiguration(configuration);
}

PDFOCRCompressionSettings OCRCompressionTest::createSettings(PDFOCRCompressionMode mode)
{
    PDFOCRCompressionSettings settings;
    settings.mode = mode;
    return settings;
}

PDFOCRCompressionSettings OCRCompressionTest::createToolSettings(PDFOCRCompressionMode mode)
{
    PDFOCRCompressionSettings settings = createSettings(mode);
    settings.keepsUnpreviewableImages = true;
    return settings;
}

PDFObjectReference OCRCompressionTest::getImageReference(const std::vector<std::vector<int>>& pages, int index)
{
    return PDFObjectReference(3 + 2 * PDFInteger(pages.size()) + index, 0);
}

PDFOCRCompressionImagePreview OCRCompressionTest::preview(PDFOCRCompressionPreview& preview, const PDFOCRCompressionSettings& settings, PDFInteger pageIndex, int imageIndex)
{
    QSignalSpy spy(&preview, &PDFOCRCompressionPreview::imagePreviewReady);
    quint64 request = 0;
    const PDFOCRPartOutcome outcome = preview.requestImagePreview(PDFOCRApplyRequest(), settings, pageIndex, imageIndex, &request);
    if (!outcome.isDone())
    {
        PDFOCRCompressionImagePreview refused;
        refused.outcome = outcome;
        return refused;
    }
    if (!spy.wait(timeout()) && spy.isEmpty())
    {
        return PDFOCRCompressionImagePreview();
    }
    if (spy.front().front().toULongLong() != request)
    {
        return PDFOCRCompressionImagePreview();
    }
    return preview.getImagePreview();
}

// -------------------------------------------------------------------------
// The gate of the apply
// -------------------------------------------------------------------------

void OCRCompressionTest::gateRefusesUnconfirmedLossyModes()
{
    // No pixel of the document changes without the confirmation: both lossy modes refuse the apply
    // with the sentence of the gate, and no plan is made
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 }, { 0 } });
    QVERIFY(document);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2 });

    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        setCompression(state, createSettings(mode));
        const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
        QCOMPARE(forecast.outcome.status, PDFOCRPartStatus::Refused);
        QCOMPARE(forecast.outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
        QCOMPARE(forecast.gates, QStringList({ PDFOCRApplyPlanner::getCompressionNotConfirmedText() }));
        QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1, 2 }));
        QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);
        QCOMPARE(PDFOCRApplyPlanner::getConfirmedWriteCompression(&state, forecast.pagesToWrite), PDFOCRCompressionSettings());
    }

    // A removal of the text layer compresses nothing: no gate for it
    PDFOCRApplyRequest removal;
    removal.kind = PDFOCRToolPlan::Kind::RemoveLayer;
    QVERIFY(!PDFOCRApplyPlanner::forecast(&state, removal).gates.contains(PDFOCRApplyPlanner::getCompressionNotConfirmedText()));

    // Nothing to write: the reason is that, not the confirmation (no preview could confirm anything)
    state.setCheckedPages({ });
    PDFOCRDocumentState empty(nullptr);
    setDocument(empty, document);
    setCompression(empty, createSettings(PDFOCRCompressionMode::BitonalTextScans));
    const PDFOCRApplyForecast nothing = PDFOCRApplyPlanner::forecast(&empty, PDFOCRApplyRequest());
    QCOMPARE(nothing.gates, QStringList({ PDFOCRApplyPlanner::getNothingToWriteText() }));
}

void OCRCompressionTest::gateLetsLosslessAndOffPass()
{
    // Off and Lossless change no pixel: no confirmation, the plan writes them as they are
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });

    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::Off, PDFOCRCompressionMode::Lossless })
    {
        PDFOCRCompressionSettings settings = createSettings(mode);
        settings.bitonalEncoding = PDFOCRBitonalEncoding::CCITTGroup4;
        setCompression(state, settings);
        QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());
        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
        QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);
        QCOMPARE(std::any_cast<PDFOCRApplyWork>(&plan.work)->compression, settings);

        // R12c-3: the write of the tool gives the compressor the option of the tool (no effect without a lossy mode)
        PDFOCRCompressionSettings written = settings;
        written.keepsUnpreviewableImages = true;
        QCOMPARE(std::any_cast<PDFOCRApplyWork>(&plan.work)->processorPlan.compression, written);
    }
}

void OCRCompressionTest::gateConfirmedWritesTheLossyMode()
{
    // "Confirm for 2 Pages": the forecast passes and the plan carries exactly the confirmed settings
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });

    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        PDFOCRCompressionSettings settings = createSettings(mode);
        settings.thresholdMethod = PDFOCRThresholdMethod::Manual;
        settings.manualThreshold = 140;
        setCompression(state, settings);
        int pageCount = 0;
        QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, &pageCount).isDone());
        QCOMPARE(pageCount, 2);

        QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());
        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
        QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);
        const PDFOCRApplyWork* work = std::any_cast<PDFOCRApplyWork>(&plan.work);
        QCOMPARE(work->compression, settings);

        // R12c-3: the write of the tool gives the compressor the option of the tool (the images its preview cannot
        // show stay as they are)
        PDFOCRCompressionSettings written = settings;
        written.keepsUnpreviewableImages = true;
        QCOMPARE(work->processorPlan.compression, written);
        QVERIFY(work->processorPlan.compression.isKeepingUnpreviewableImages());
    }
}

void OCRCompressionTest::gateSettingChangedAfterConfirmation()
{
    // Any change of a value of the compression ends the confirmation by itself (the rule compares
    // the settings); the same settings again are covered again
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());
    QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());

    PDFOCRCompressionSettings changed = settings;
    changed.bitonalEncoding = PDFOCRBitonalEncoding::Flate;
    setCompression(state, changed);
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);

    changed = settings;
    changed.excludedImages.push_back(getImageReference({ { 0 }, { 0 } }, 0));
    setCompression(state, changed);
    QCOMPARE(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());

    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());
}

void OCRCompressionTest::gateMorePagesThanConfirmed()
{
    // A page to write that was not confirmed (recognized after the confirmation) is not covered
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());
    QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());

    QVERIFY(state.setPageResult(state.getRevision(), createResult(2, QByteArrayLiteral("2"))));
    state.setCheckedPages({ 0, 1, 2 });
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(forecast.outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
    QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);
}

void OCRCompressionTest::gateFewerPagesStayCovered()
{
    // The user saw more than is written: fewer pages are covered (coordinator's decision 3)
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2 });
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::Custom);
    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());

    state.setCheckedPages({ 0, 2 });
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 2 }));
    QVERIFY(forecast.outcome.isDone());
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(std::any_cast<PDFOCRApplyWork>(&plan.work)->compression, settings);
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedPageCount(&state, settings, forecast.pagesToWrite), 3);
}

void OCRCompressionTest::gateNewRevisionDropsTheConfirmation()
{
    // A new revision: the images are other objects, the confirmation is gone - also when every
    // result matches its page again
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());
    QVERIFY(PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest()).outcome.isDone());

    setDocument(state, document);
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, QByteArrayLiteral("0")));
    QVERIFY(state.setPageFingerprint(state.getRevision(), 1, QByteArrayLiteral("1")));
    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.pagesToWrite, std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(forecast.outcome.reason, PDFOCRApplyPlanner::getCompressionNotConfirmedText());
}

void OCRCompressionTest::gateComesAfterTheCertification()
{
    // The order of the gates (the header of the planner): the certification first, then the
    // confirmation of the compression
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 } });
    PDFOCRDocumentState state(nullptr);
    PDFOCRDocumentFacts facts = PDFOCRDocumentFacts::create(document.data(), QString());
    facts.certificationPermissions = PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    state.setRevision(createEnvironment(document), facts);
    QVERIFY(state.setPageResult(state.getRevision(), createResult(0, QByteArrayLiteral("0"))));
    state.setCheckedPages({ 0 });
    setCompression(state, createSettings(PDFOCRCompressionMode::BitonalTextScans));

    const PDFOCRApplyForecast forecast = PDFOCRApplyPlanner::forecast(&state, PDFOCRApplyRequest());
    QCOMPARE(forecast.gates, QStringList({ PDFOCRApplyPlanner::getCertifiedNoChangesText(), PDFOCRApplyPlanner::getCompressionNotConfirmedText() }));
}

void OCRCompressionTest::applyEndToEndForEachLossyMode()
{
    // The whole way of a write for each lossy mode: unconfirmed nothing is planned, confirmed the run
    // of the tool replaces the gray samples of the text scan (8 bits, no filter) by its compressed
    // stream - for the black and white text scans by 1-bit samples
    const std::vector<std::vector<int>> pages = { { 0 } };
    const PDFDocumentPointer document = createDocument({ createTextScan() }, pages);
    const PDFObjectReference image = getImageReference(pages, 0);
    const QByteArray original = *document->getObjectByReference(image).getStream()->getContent();

    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        // The run verifies the content of the page: the result carries the fingerprint of the page
        PDFOCRDocumentState state(nullptr);
        setDocument(state, document);
        QVERIFY(state.setPageResult(state.getRevision(), createResult(0, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
        state.setCheckedPages({ 0 });
        const PDFOCRCompressionSettings settings = createSettings(mode);
        setCompression(state, settings);
        QCOMPARE(PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest()).kind, PDFOCRToolPlan::Kind::None);

        QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());
        const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
        QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);

        PDFDocumentToolContext context;
        PDFDocumentToolInputDocument input;
        input.document = document;
        input.fileName = QStringLiteral("Scan.pdf");
        context.documents.push_back(input);
        QVariantMap parameters;
        parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
        const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).run(context, parameters, nullptr, nullptr);
        QVERIFY2(result.isSuccess(), qPrintable(result.message));
        QVERIFY(!result.documents.empty());

        const PDFDocument* written = result.documents.front().document.data();
        const PDFObject& writtenImage = written->getObjectByReference(image);
        QVERIFY(writtenImage.isStream());
        QVERIFY(*writtenImage.getStream()->getContent() != original);
        QVERIFY(writtenImage.getStream()->getContent()->size() < original.size());
        if (mode == PDFOCRCompressionMode::BitonalTextScans)
        {
            PDFDocumentDataLoaderDecorator loader(written);
            QCOMPARE(loader.readIntegerFromDictionary(writtenImage.getStream()->getDictionary(), "BitsPerComponent", 0), PDFInteger(1));
        }
    }
}

// -------------------------------------------------------------------------
// The preview of one image
// -------------------------------------------------------------------------

void OCRCompressionTest::previewOfATextScan()
{
    // Page 1 draws a text scan and a picture: image 1 of 2 is the text scan - its facts from its
    // dictionary and stream, the original as it is, the compressed image black and white
    const std::vector<std::vector<int>> pages = { { 0, 1 } };
    const PDFDocumentPointer document = createDocument({ createTextScan(), createPicture() }, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    const PDFOCRCompressionImagePreview answer = preview(compressionPreview, createSettings(PDFOCRCompressionMode::BitonalTextScans), 0, 0);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QCOMPARE(answer.revision, state.getRevision());
    QCOMPARE(answer.pageIndex, PDFInteger(0));
    QCOMPARE(answer.imageIndex, 0);
    QCOMPARE(answer.imageCount, 2);
    QCOMPARE(answer.image, getImageReference(pages, 0));
    QCOMPARE(answer.pixelSize, QSize(200, 100));
    QCOMPARE(answer.kind, PDFOCRCompressionImagePreview::Kind::TextScan);
    QCOMPARE(answer.originalBytes, qint64(200 * 100));
    QCOMPARE(answer.originalEncoding, QStringLiteral("uncompressed"));
    QVERIFY(answer.isCompressed);
    QVERIFY(!answer.isExcluded);
    QVERIFY(answer.newBytes > 0 && answer.newBytes < answer.originalBytes);
    QVERIFY(QStringList({ QStringLiteral("JBIG2"), QStringLiteral("CCITT G4"), QStringLiteral("Flate") }).contains(answer.newEncoding));
    QCOMPARE(answer.reduction, 1);

    // The pixels: paper 235 and ink 30 in the original, white and black after the threshold
    QCOMPARE(answer.before.size(), QSize(200, 100));
    QCOMPARE(answer.after.size(), QSize(200, 100));
    QCOMPARE(gray(answer.before, 5, 5), 235);
    QCOMPARE(gray(answer.before, 50, 22), 30);
    QCOMPARE(gray(answer.after, 5, 5), 255);
    QCOMPARE(gray(answer.after, 50, 22), 0);

    // The images of the page: both originals, the text scan compressed, the picture as it is or smaller
    QCOMPARE(answer.pageBytesBefore, qint64(2 * 200 * 100));
    QVERIFY(answer.pageBytesAfter >= answer.newBytes && answer.pageBytesAfter <= answer.newBytes + qint64(200 * 100));
}

void OCRCompressionTest::previewOfAPictureStaysLossless()
{
    // The mode of the text scans keeps a picture lossless: its pixels are the original ones
    const std::vector<std::vector<int>> pages = { { 0, 1 } };
    const PDFDocumentPointer document = createDocument({ createTextScan(), createPicture() }, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    const PDFOCRCompressionImagePreview answer = preview(compressionPreview, createSettings(PDFOCRCompressionMode::BitonalTextScans), 0, 1);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QCOMPARE(answer.imageIndex, 1);
    QCOMPARE(answer.image, getImageReference(pages, 1));
    QCOMPARE(answer.kind, PDFOCRCompressionImagePreview::Kind::Picture);
    for (const int x : { 0, 57, 199 })
    {
        QCOMPARE(gray(answer.after, x, 50), (x * 255) / 199);
        QCOMPARE(gray(answer.before, x, 50), (x * 255) / 199);
    }
}

void OCRCompressionTest::previewLosslessKeepsThePixels()
{
    // Lossless: the compressed image decodes to the same pixels (Flate of the gray samples)
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    const PDFOCRCompressionImagePreview answer = preview(compressionPreview, createSettings(PDFOCRCompressionMode::Lossless), 0, 0);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QVERIFY(answer.isCompressed);
    QCOMPARE(answer.newEncoding, QStringLiteral("Flate"));
    QCOMPARE(answer.after.convertToFormat(QImage::Format_Grayscale8), answer.before.convertToFormat(QImage::Format_Grayscale8));
}

void OCRCompressionTest::previewExcludedImage()
{
    // An image the user excluded stays as it is in the write: so it does in the preview
    const std::vector<std::vector<int>> pages = { { 0 } };
    const PDFDocumentPointer document = createDocument({ createTextScan() }, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    settings.excludedImages.push_back(getImageReference(pages, 0));
    const PDFOCRCompressionImagePreview answer = preview(compressionPreview, settings, 0, 0);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QVERIFY(answer.isExcluded);
    QVERIFY(!answer.isCompressed);
    QCOMPARE(answer.newBytes, answer.originalBytes);
    QCOMPARE(answer.newEncoding, answer.originalEncoding);
    QCOMPARE(answer.kind, PDFOCRCompressionImagePreview::Kind::TextScan);
    QCOMPARE(gray(answer.after, 5, 5), 235);
    QCOMPARE(answer.pageBytesAfter, answer.pageBytesBefore);
}

void OCRCompressionTest::previewOfASharedImageDecidesAsTheWrite()
{
    // One image drawn by pages 1 and 3: with page 3 not written it is shared with a page that is not
    // written and stays as it is (compressSharedImages off); with page 3 written - or the option on
    // - the write compresses it, the preview of page 1 too
    const std::vector<std::vector<int>> pages = { { 0 }, { 1 }, { 0 } };
    const PDFDocumentPointer document = createDocument({ createTextScan(), createTextScan() }, pages);
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);

    {
        PDFOCRDocumentState state(nullptr);
        setUp(state, document, { 0, 1 });
        PDFOCRCompressionPreview compressionPreview(&state, nullptr);
        const PDFOCRCompressionImagePreview answer = preview(compressionPreview, settings, 0, 0);
        QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
        QVERIFY(!answer.isCompressed);
        QVERIFY(!answer.isExcluded);
        QCOMPARE(gray(answer.after, 5, 5), 235);

        PDFOCRCompressionSettings shared = settings;
        shared.compressSharedImages = true;
        const PDFOCRCompressionImagePreview sharedAnswer = preview(compressionPreview, shared, 0, 0);
        QVERIFY(sharedAnswer.isCompressed);
    }

    {
        PDFOCRDocumentState state(nullptr);
        setUp(state, document, { 0, 1, 2 });
        PDFOCRCompressionPreview compressionPreview(&state, nullptr);
        const PDFOCRCompressionImagePreview answer = preview(compressionPreview, settings, 0, 0);
        QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
        QVERIFY(answer.isCompressed);
        QCOMPARE(gray(answer.after, 5, 5), 255);
    }
}

void OCRCompressionTest::previewNewestRequestWins()
{
    // Every request gets a number; only the newest one is answered, a superseded one never
    const PDFDocumentPointer document = createDocument({ createTextScan(), createPicture() }, { { 0, 1 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::imagePreviewReady);

    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    quint64 first = 0;
    quint64 second = 0;
    quint64 third = 0;
    QVERIFY(compressionPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 0, 0, &first).isDone());
    QVERIFY(compressionPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 0, 0, &second).isDone());
    QVERIFY(compressionPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 0, 1, &third).isDone());
    QVERIFY(first > 0 && second > first && third > second);

    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    QCOMPARE(spy.front().front().toULongLong(), third);
    QCOMPARE(compressionPreview.getImagePreview().request, third);
    QCOMPARE(compressionPreview.getImagePreview().imageIndex, 1);
    QTest::qWait(100);
    QCOMPARE(spy.count(), 1);
}

void OCRCompressionTest::previewRefusals()
{
    // Without a document, for a page that is not written, for settings that are not valid, for an
    // image the page does not have - each with its reason, never a signal for the refused ones
    PDFOCRDocumentState empty(nullptr);
    PDFOCRCompressionPreview emptyPreview(&empty, nullptr);
    quint64 request = 7;
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    QCOMPARE(emptyPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 0, 0, &request).status, PDFOCRPartStatus::Refused);
    QCOMPARE(request, quint64(0));
    QCOMPARE(emptyPreview.requestEstimate(settings).status, PDFOCRPartStatus::Refused);

    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 }, { } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 2 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    const PDFOCRPartOutcome notWritten = compressionPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 1, 0, &request);
    QCOMPARE(notWritten.status, PDFOCRPartStatus::Refused);
    QCOMPARE(notWritten.reason, QStringLiteral("Page 2 is not written into the PDF, so its images are not compressed."));
    QCOMPARE(request, quint64(0));

    PDFOCRCompressionSettings invalid = settings;
    invalid.manualThreshold = 256;
    QCOMPARE(compressionPreview.requestImagePreview(PDFOCRApplyRequest(), invalid, 0, 0, &request).reason, invalid.validate().front());
    QCOMPARE(compressionPreview.requestEstimate(invalid).reason, invalid.validate().front());

    // The work answers for the images of the page
    PDFOCRCompressionImagePreview answer = preview(compressionPreview, settings, 0, 1);
    QCOMPARE(answer.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(answer.outcome.reason, QStringLiteral("Page 1 has no image 2."));
    QCOMPARE(answer.imageCount, 1);
    answer = preview(compressionPreview, settings, 2, 0);
    QCOMPARE(answer.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(answer.outcome.reason, QStringLiteral("Page 3 has no image that could be compressed."));
    QCOMPARE(answer.imageCount, 0);
}

void OCRCompressionTest::previewBoundBeforeDecoding()
{
    // Images declared above 80 megapixels with ten bytes of samples: the bound refuses them by
    // their dictionary - a decode would fail on the missing samples, so the reason proves that
    // nothing was decoded. Exactly 80 megapixels is not above the bound: it is decoded and fails.
    TestImage huge;
    huge.width = 8001;
    huge.height = 10000;
    huge.samples = QByteArray(10, char(0));
    TestImage atBound = huge;
    atBound.width = 8000;
    const std::vector<std::vector<int>> pages = { { 0 }, { 1, 2 }, { 3 } };
    const PDFDocumentPointer document = createDocument({ huge, createTextScan(), huge, atBound }, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);

    // C-1: a lossy write keeps such an image as it is, and the preview says so
    PDFOCRCompressionImagePreview answer = preview(compressionPreview, settings, 0, 0);
    QCOMPARE(answer.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(answer.outcome.reason, QStringLiteral("The image has 8001 × 10000 pixels: an image of more than 80 megapixels is not previewed, so a lossy compression keeps it as it is."));
    QCOMPARE(answer.pixelSize, QSize(8001, 10000));
    QVERIFY(answer.isKept);
    QCOMPARE(answer.keptImages, 1);
    QVERIFY(answer.before.isNull() && answer.after.isNull());

    // C-1: beside such an image the other image of the page is previewed in a lossy mode - the compression of the
    // page skips the large one by its dictionary (nothing of it is decoded: its ten bytes would fail)
    answer = preview(compressionPreview, settings, 1, 0);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QVERIFY(answer.isCompressed);
    QVERIFY(!answer.isKept);
    QCOMPARE(answer.keptImages, 1);

    // A mode that is not lossy would decode it: such a page is not previewed then
    answer = preview(compressionPreview, createSettings(PDFOCRCompressionMode::Lossless), 1, 0);
    QCOMPARE(answer.outcome.status, PDFOCRPartStatus::Refused);
    QCOMPARE(answer.outcome.reason, QStringLiteral("Image 2 of the page has 8001 × 10000 pixels: a page with an image of more than 80 megapixels is not previewed."));
    QCOMPARE(answer.keptImages, 0);

    answer = preview(compressionPreview, settings, 2, 0);
    QCOMPARE(answer.outcome.status, PDFOCRPartStatus::Failed);
    QVERIFY(answer.before.isNull());
}

void OCRCompressionTest::previewDroppedByANewRevision()
{
    // A new revision drops the kept answer and a running work; nothing of the old revision is answered
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    QVERIFY(preview(compressionPreview, settings, 0, 0).outcome.isDone());

    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::imagePreviewReady);
    QSignalSpy estimateSpy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);
    quint64 request = 0;
    QVERIFY(compressionPreview.requestImagePreview(PDFOCRApplyRequest(), settings, 0, 0, &request).isDone());
    QVERIFY(compressionPreview.requestEstimate(settings).isDone());
    setDocument(state, document);
    QCOMPARE(compressionPreview.getImagePreview().outcome.status, PDFOCRPartStatus::Canceled);
    QVERIFY(compressionPreview.getImagePreview().before.isNull());
    QCOMPARE(compressionPreview.getEstimate().outcome.status, PDFOCRPartStatus::Canceled);

    // The next request of the new revision is answered alone
    QVERIFY(state.setPageFingerprint(state.getRevision(), 0, QByteArrayLiteral("0")));
    QVERIFY(compressionPreview.requestEstimate(settings).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(estimateSpy.count(), 1, timeout());
    QCOMPARE(compressionPreview.getEstimate().revision, state.getRevision());
    QCOMPARE(spy.count(), 0);
}

void OCRCompressionTest::pagePreview()
{
    // The preview of a page (the first image of the page, the request of the page)
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::previewReady);
    QSignalSpy imageSpy(&compressionPreview, &PDFOCRCompressionPreview::imagePreviewReady);
    QVERIFY(compressionPreview.requestPreview(createSettings(PDFOCRCompressionMode::BitonalTextScans), 0).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    QCOMPARE(imageSpy.count(), 0);

    const PDFOCRCompressionPagePreview page = compressionPreview.getPreview();
    QVERIFY(page.outcome.isDone());
    QCOMPARE(page.pageIndex, PDFInteger(0));
    QCOMPARE(page.revision, state.getRevision());
    QCOMPARE(gray(page.before, 5, 5), 235);
    QCOMPARE(gray(page.after, 5, 5), 255);
}

// -------------------------------------------------------------------------
// The estimate and the confirmation
// -------------------------------------------------------------------------

void OCRCompressionTest::estimateOfThePagesToWrite()
{
    // Six pages of the same text scan (each its own image object): the images of the six pages
    // before, the sample of four pages compressed and scaled - equal images, so exactly six times
    // the compressed size of one of them (the preview of one image is the same compression)
    std::vector<TestImage> images;
    std::vector<std::vector<int>> pages;
    for (int i = 0; i < 6; ++i)
    {
        images.push_back(createTextScan());
        pages.push_back({ i });
    }
    const PDFDocumentPointer document = createDocument(images, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2, 3, 4, 5 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);

    const PDFOCRCompressionImagePreview one = preview(compressionPreview, settings, 3, 0);
    QVERIFY(one.isCompressed);

    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);
    QVERIFY(compressionPreview.requestEstimate(settings).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    const PDFOCRCompressionEstimate estimate = compressionPreview.getEstimate();
    QVERIFY2(estimate.outcome.isDone(), qPrintable(estimate.outcome.reason));
    QCOMPARE(estimate.revision, state.getRevision());
    QCOMPARE(estimate.bytesBefore, qint64(6 * 200 * 100));
    QCOMPARE(estimate.bytesAfter, 6 * one.newBytes);
    QCOMPARE(estimate.images, PDFOCRCompressionPreview::EstimateSamplePages);
    QCOMPARE(estimate.lossyImages, PDFOCRCompressionPreview::EstimateSamplePages);

    // Lossless changes no pixel: no lossy image
    QVERIFY(compressionPreview.requestEstimate(createSettings(PDFOCRCompressionMode::Lossless)).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, timeout());
    QCOMPARE(compressionPreview.getEstimate().lossyImages, 0);
    QCOMPARE(compressionPreview.getEstimate().images, PDFOCRCompressionPreview::EstimateSamplePages);
}

void OCRCompressionTest::estimateOfOffAndSharedImages()
{
    // Pages 1 and 2 written; page 3 is not and shares the image of page 1: the image counts before,
    // stays as it is (no lossy image of it), the own image of page 2 is compressed
    const std::vector<std::vector<int>> pages = { { 0 }, { 1 }, { 0 } };
    const PDFDocumentPointer document = createDocument({ createTextScan(), createTextScan() }, pages);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);

    QVERIFY(compressionPreview.requestEstimate(createSettings(PDFOCRCompressionMode::BitonalTextScans)).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    PDFOCRCompressionEstimate estimate = compressionPreview.getEstimate();
    QCOMPARE(estimate.bytesBefore, qint64(2 * 200 * 100));
    QCOMPARE(estimate.images, 2);
    QCOMPARE(estimate.lossyImages, 1);
    QVERIFY(estimate.bytesAfter > qint64(200 * 100) && estimate.bytesAfter < estimate.bytesBefore);

    // Off compresses nothing: the size stays
    QVERIFY(compressionPreview.requestEstimate(createSettings(PDFOCRCompressionMode::Off)).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, timeout());
    estimate = compressionPreview.getEstimate();
    QCOMPARE(estimate.bytesAfter, estimate.bytesBefore);
    QCOMPARE(estimate.lossyImages, 0);
}

void OCRCompressionTest::confirmForwardsToThePlanner()
{
    // confirm and isConfirmed are the planner's rule; the overloads without a request take the
    // request of the page (the session data of the state)
    const PDFDocumentPointer document = createDocument({ createTextScan() }, { { 0 }, { 0 }, { 0 } });
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::confirmationChanged);
    const PDFOCRCompressionSettings lossy = createSettings(PDFOCRCompressionMode::BitonalTextScans);

    int pageCount = 0;
    PDFOCRPartOutcome outcome = compressionPreview.confirm(PDFOCRApplyRequest(), createSettings(PDFOCRCompressionMode::Lossless), &pageCount);
    QCOMPARE(outcome.reason, PDFOCRApplyPlanner::getCompressionNotLossyText());
    QCOMPARE(spy.count(), 0);
    QVERIFY(!compressionPreview.isConfirmed(PDFOCRApplyRequest(), lossy));

    QVERIFY(compressionPreview.confirm(PDFOCRApplyRequest(), lossy, &pageCount).isDone());
    QCOMPARE(pageCount, 3);
    QCOMPARE(spy.count(), 1);
    QVERIFY(compressionPreview.isConfirmed(PDFOCRApplyRequest(), lossy));
    QVERIFY(PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, { 0, 1, 2 }));

    // The request of the page leaves page 2 out: two pages are confirmed
    PDFOCRApplyPlanner::clearCompressionConfirmation(&state);
    state.getSessionData<PDFOCRApplyRequest>().excludedPages = { 1 };
    QVERIFY(compressionPreview.confirm(lossy).isDone());
    QCOMPARE(PDFOCRApplyPlanner::getConfirmedPageCount(&state, lossy, { 0, 2 }), 2);
    QVERIFY(compressionPreview.isConfirmed(lossy));
    QVERIFY(!PDFOCRApplyPlanner::isCompressionConfirmed(&state, lossy, { 0, 1, 2 }));
}

// -------------------------------------------------------------------------
// Stage O4, the fix wave
// -------------------------------------------------------------------------

void OCRCompressionTest::lossyModesKeepLargeImages()
{
    // C-1: an image above 80 megapixels by its dictionary is never compressed lossy - kept as it is with the reason,
    // and never decoded (its ten bytes of samples would fail the decoding); Lossless is not changed by the rule
    TestImage huge;
    huge.width = 8001;
    huge.height = 10000;
    huge.samples = QByteArray(10, char(0));
    const std::vector<std::vector<int>> pages = { { 0, 1 } };
    const PDFDocumentPointer document = createDocument({ createTextScan(), huge }, pages);
    QVERIFY(document);
    const PDFObjectReference large = getImageReference(pages, 1);

    QCOMPARE(PDFOCRImageCompressor::getImagesKeptByLossyModes(document.data(), { 0 }, nullptr), std::set<PDFObjectReference>({ large }));
    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        PDFOCRCompressionReport report;
        const PDFDocument written = PDFOCRImageCompressor::compress(document.data(), { 0 }, createToolSettings(mode), qint64(1) << 30, nullptr, &report);
        QCOMPARE(report.images.size(), size_t(2));
        for (const PDFOCRCompressionImageResult& image : report.images)
        {
            if (image.reference == large)
            {
                QCOMPARE(image.action, PDFOCRCompressionImageResult::Action::SkippedUnsupported);
                QCOMPARE(image.message, PDFOCRImageCompressor::getKeptByLossyModesText());
            }
            else
            {
                QCOMPARE(image.action, PDFOCRCompressionImageResult::Action::Compressed);
            }
        }
        QCOMPARE(*written.getObjectByReference(large).getStream()->getContent(), huge.samples);
    }

    // Lossless decodes it (and fails on the missing samples): the rule is of the lossy modes only
    PDFOCRCompressionReport lossless;
    PDFOCRImageCompressor::compress(document.data(), { 0 }, createSettings(PDFOCRCompressionMode::Lossless), qint64(1) << 30, nullptr, &lossless);
    for (const PDFOCRCompressionImageResult& image : lossless.images)
    {
        if (image.reference == large)
        {
            QVERIFY(image.message != PDFOCRImageCompressor::getKeptByLossyModesText());
        }
    }

    // The estimate counts it and keeps its bytes on both sides
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);
    QVERIFY(compressionPreview.requestEstimate(createSettings(PDFOCRCompressionMode::BitonalTextScans)).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    const PDFOCRCompressionEstimate estimate = compressionPreview.getEstimate();
    QVERIFY2(estimate.outcome.isDone(), qPrintable(estimate.outcome.reason));
    QCOMPARE(estimate.keptImages, 1);
    QCOMPARE(estimate.bytesBefore, qint64(200 * 100 + 10));
    QVERIFY(estimate.bytesAfter >= qint64(10) && estimate.bytesAfter < qint64(200 * 100));
    QVERIFY(!PDFOCRCompressionPreview::getKeptImagesReason().isEmpty());
}

void OCRCompressionTest::lossyModesKeepImagesBeyondTheList()
{
    // R12a-7: a page drawing PDFOCRCompressionPreview::MaximumPageImages small images and then a text scan: the preview
    // lists the first MaximumPageImages, a lossy compression keeps the last one as it is; Lossless still compresses it
    std::vector<TestImage> images;
    std::vector<int> drawn;
    TestImage dot;
    dot.width = 1;
    dot.height = 1;
    dot.samples = QByteArray(1, '\x80');
    for (int i = 0; i < PDFOCRCompressionPreview::MaximumPageImages; ++i)
    {
        images.push_back(dot);
        drawn.push_back(i);
    }
    images.push_back(createTextScan());
    drawn.push_back(PDFOCRCompressionPreview::MaximumPageImages);
    const std::vector<std::vector<int>> pages = { drawn };
    const PDFDocumentPointer document = createDocument(images, pages);
    QVERIFY(document);
    const PDFObjectReference last = getImageReference(pages, PDFOCRCompressionPreview::MaximumPageImages);
    QCOMPARE(PDFOCRImageCompressor::getImagesKeptByLossyModes(document.data(), { 0 }, nullptr), std::set<PDFObjectReference>({ last }));

    PDFOCRCompressionReport report;
    PDFOCRImageCompressor::compress(document.data(), { 0 }, createToolSettings(PDFOCRCompressionMode::BitonalTextScans), qint64(1) << 30, nullptr, &report);
    bool isLastSeen = false;
    for (const PDFOCRCompressionImageResult& image : report.images)
    {
        if (image.reference == last)
        {
            isLastSeen = true;
            QCOMPARE(image.action, PDFOCRCompressionImageResult::Action::SkippedUnsupported);
            QCOMPARE(image.message, PDFOCRImageCompressor::getKeptByLossyModesText());
        }
    }
    QVERIFY(isLastSeen);

    PDFOCRCompressionReport lossless;
    PDFOCRImageCompressor::compress(document.data(), { 0 }, createSettings(PDFOCRCompressionMode::Lossless), qint64(1) << 30, nullptr, &lossless);
    for (const PDFOCRCompressionImageResult& image : lossless.images)
    {
        if (image.reference == last)
        {
            QCOMPARE(image.action, PDFOCRCompressionImageResult::Action::Compressed);
        }
    }

    // The preview of the page lists MaximumPageImages images and counts the one it does not list
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    const PDFOCRCompressionImagePreview answer = preview(compressionPreview, createSettings(PDFOCRCompressionMode::BitonalTextScans), 0, 0);
    QVERIFY2(answer.outcome.isDone(), qPrintable(answer.outcome.reason));
    QCOMPARE(answer.imageCount, PDFOCRCompressionPreview::MaximumPageImages);
    QCOMPARE(answer.keptImages, 1);

    // R12c-3: the compression of the page in the preview keeps it as the write does - its 200 x 100 bytes stay in the
    // bytes of the page after the compression (a text scan in black and white would take a small part of them)
    QVERIFY2(answer.pageBytesAfter >= qint64(200 * 100), qPrintable(QString::number(answer.pageBytesAfter)));

    // R12c-3: the estimate of the tool keeps it too: with the small images excluded nothing is compressed lossy
    PDFOCRCompressionSettings withoutDots = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    for (int i = 0; i < PDFOCRCompressionPreview::MaximumPageImages; ++i)
    {
        withoutDots.excludedImages.push_back(getImageReference(pages, i));
    }
    QSignalSpy estimateSpy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);
    QVERIFY(compressionPreview.requestEstimate(withoutDots).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(estimateSpy.count(), 1, timeout());
    QVERIFY2(compressionPreview.getEstimate().outcome.isDone(), qPrintable(compressionPreview.getEstimate().outcome.reason));
    QCOMPARE(compressionPreview.getEstimate().lossyImages, 0);

    // The same image listed by another page of the write is shown there - it may be compressed
    const std::vector<std::vector<int>> twoPages = { drawn, { PDFOCRCompressionPreview::MaximumPageImages } };
    const PDFDocumentPointer twoPageDocument = createDocument(images, twoPages);
    QVERIFY(twoPageDocument);
    QVERIFY(PDFOCRImageCompressor::getImagesKeptByLossyModes(twoPageDocument.data(), { 0, 1 }, nullptr).empty());
}

void OCRCompressionTest::writeKeepsImagesBeyondTheList()
{
    // R12a-7 through the write of the tool: confirmed and applied, the text scan beyond the list stays as it is,
    // the text scan of another page within its list becomes black and white
    std::vector<TestImage> images;
    std::vector<int> drawn;
    TestImage dot;
    dot.width = 1;
    dot.height = 1;
    dot.samples = QByteArray(1, '\x80');
    for (int i = 0; i < PDFOCRCompressionPreview::MaximumPageImages; ++i)
    {
        images.push_back(dot);
        drawn.push_back(i);
    }
    images.push_back(createTextScan());
    drawn.push_back(PDFOCRCompressionPreview::MaximumPageImages);
    images.push_back(createTextScan());
    const std::vector<std::vector<int>> pages = { drawn, { PDFOCRCompressionPreview::MaximumPageImages + 1 } };
    const PDFDocumentPointer document = createDocument(images, pages);
    QVERIFY(document);
    const PDFObjectReference last = getImageReference(pages, PDFOCRCompressionPreview::MaximumPageImages);
    const PDFObjectReference listed = getImageReference(pages, PDFOCRCompressionPreview::MaximumPageImages + 1);
    const QByteArray original = *document->getObjectByReference(last).getStream()->getContent();

    PDFOCRDocumentState state(nullptr);
    setDocument(state, document);
    QVERIFY(state.setPageResult(state.getRevision(), createResult(0, PDFOCRPagePreparer::computePageFingerprint(document.data(), 0))));
    QVERIFY(state.setPageResult(state.getRevision(), createResult(1, PDFOCRPagePreparer::computePageFingerprint(document.data(), 1))));
    state.setCheckedPages({ 0, 1 });
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    setCompression(state, settings);
    QVERIFY(PDFOCRApplyPlanner::confirmCompression(&state, PDFOCRApplyRequest(), settings, nullptr).isDone());
    const PDFOCRToolPlan plan = PDFOCRApplyPlanner::createPlan(&state, PDFOCRApplyRequest());
    QCOMPARE(plan.kind, PDFOCRToolPlan::Kind::Apply);

    PDFDocumentToolContext context;
    PDFDocumentToolInputDocument input;
    input.document = document;
    input.fileName = QStringLiteral("Scan.pdf");
    context.documents.push_back(input);
    QVariantMap parameters;
    parameters.insert(QLatin1String(PDFDocumentToolOcr::PARAMETER_MODE), PDFDocumentToolOcr::getModeOf(plan.kind));
    const PDFDocumentToolResult result = PDFDocumentToolOcr(plan).run(context, parameters, nullptr, nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    const PDFDocument* written = result.documents.front().document.data();
    QCOMPARE(*written->getObjectByReference(last).getStream()->getContent(), original);
    PDFDocumentDataLoaderDecorator loader(written);
    QCOMPARE(loader.readIntegerFromDictionary(written->getObjectByReference(last).getStream()->getDictionary(), "BitsPerComponent", 0), PDFInteger(8));
    QCOMPARE(loader.readIntegerFromDictionary(written->getObjectByReference(listed).getStream()->getDictionary(), "BitsPerComponent", 0), PDFInteger(1));
}

void OCRCompressionTest::estimateLeavesUntouchedImagesUnscaled()
{
    // R12a-16: six pages to write with their own text scans; page 2 also draws an image shared with page 7, which is
    // not written. The sample (pages 1, 3, 4, 6) never holds the shared image: the estimate keeps its bytes on both
    // sides and scales only the images a write may compress - exactly 6 x the compressed size of one text scan
    std::vector<TestImage> images;
    std::vector<std::vector<int>> pages;
    for (int i = 0; i < 6; ++i)
    {
        images.push_back(createTextScan());
        pages.push_back({ i });
    }
    images.push_back(createTextScan());
    pages[1].push_back(6);
    pages.push_back({ 6 });
    const PDFDocumentPointer document = createDocument(images, pages);
    QVERIFY(document);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0, 1, 2, 3, 4, 5 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);
    const PDFOCRCompressionSettings settings = createSettings(PDFOCRCompressionMode::BitonalTextScans);
    const PDFOCRCompressionImagePreview one = preview(compressionPreview, settings, 3, 0);
    QVERIFY(one.isCompressed);

    QSignalSpy spy(&compressionPreview, &PDFOCRCompressionPreview::estimateReady);
    QVERIFY(compressionPreview.requestEstimate(settings).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, timeout());
    const PDFOCRCompressionEstimate estimate = compressionPreview.getEstimate();
    QVERIFY2(estimate.outcome.isDone(), qPrintable(estimate.outcome.reason));
    QCOMPARE(estimate.bytesBefore, qint64(7 * 200 * 100));
    QCOMPARE(estimate.bytesAfter, qint64(200 * 100) + 6 * one.newBytes);
    QCOMPARE(estimate.keptImages, 0);

    // An image the user excluded is left unscaled too
    PDFOCRCompressionSettings excluded = settings;
    excluded.excludedImages.push_back(getImageReference(pages, 0));
    QVERIFY(compressionPreview.requestEstimate(excluded).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, timeout());
    QCOMPARE(compressionPreview.getEstimate().bytesAfter, qint64(2 * 200 * 100) + 5 * one.newBytes);
}

void OCRCompressionTest::losslessKeepsOtherColorSpaces()
{
    // R12a-6: Lossless and the lossless branch of the text scans write a black and white image as 1-bit DeviceGray -
    // only an image in DeviceGray or DeviceRGB without a decode array may be written so (ISO 32000-2, 8.6.4 - 8.6.6:
    // a spot color, CMYK or an indexed space keeps its samples)
    // 256 x 256 pixels of stripes: a black and white encoding is far smaller than the samples, so the old rule
    // re-encoded each of them
    constexpr int side = 256;
    TestImage indexed;
    indexed.width = side;
    indexed.height = side;
    indexed.colorSpace = "[/Indexed /DeviceRGB 1 <000000FFFFFF>]";
    indexed.bitsPerComponent = 1;
    indexed.samples = QByteArray(side * side / 8, '\xF0');
    TestImage cmyk;
    cmyk.width = side;
    cmyk.height = side;
    cmyk.colorSpace = "/DeviceCMYK";
    for (int i = 0; i < side * side; ++i)
    {
        cmyk.samples += (i / 4) % 2 == 0 ? QByteArray("\x00\x00\x00\xFF", 4) : QByteArray(4, char(0));
    }
    TestImage decoded;
    decoded.width = side;
    decoded.height = side;
    decoded.bitsPerComponent = 1;
    decoded.extraEntries = "/Decode [1 0]";
    decoded.samples = QByteArray(side * side / 8, '\xF0');
    TestImage gray = decoded;
    gray.extraEntries.clear();

    const std::vector<std::vector<int>> pages = { { 0, 1, 2, 3 } };
    const PDFDocumentPointer document = createDocument({ indexed, cmyk, decoded, gray }, pages);
    QVERIFY(document);
    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::Lossless, PDFOCRCompressionMode::BitonalTextScans })
    {
        PDFOCRCompressionReport report;
        const PDFDocument written = PDFOCRImageCompressor::compress(document.data(), { 0 }, createSettings(mode), qint64(1) << 30, nullptr, &report);
        for (int index = 0; index < 3; ++index)
        {
            const PDFObjectReference reference = getImageReference(pages, index);
            QCOMPARE(*written.getObjectByReference(reference).getStream()->getContent(), *document->getObjectByReference(reference).getStream()->getContent());
            QVERIFY(written.getObjectByReference(reference).getStream()->getDictionary()->get("ColorSpace") == document->getObjectByReference(reference).getStream()->getDictionary()->get("ColorSpace"));
        }

        // The 1-bit DeviceGray without a decode array may still be re-encoded (the color space is the same)
        const PDFObject& grayImage = written.getObjectByReference(getImageReference(pages, 3));
        PDFDocumentDataLoaderDecorator loader(&written);
        QCOMPARE(loader.readIntegerFromDictionary(grayImage.getStream()->getDictionary(), "BitsPerComponent", 0), PDFInteger(1));
        for (const PDFOCRCompressionImageResult& image : report.images)
        {
            if (image.reference != getImageReference(pages, 3))
            {
                QVERIFY(image.action != PDFOCRCompressionImageResult::Action::Compressed);
            }
        }
    }
}

void OCRCompressionTest::unknownFilterNameShownByItsLetters()
{
    // R12b-1: the name of a filter the preview does not know is bytes of the document - it is shown by its letters
    // and digits only (a label could read markup in it), at most 32 of them. The image decodes as raw samples
    // (the decoder skips a filter it does not know).
    TestImage markup = createTextScan();
    markup.extraEntries = "/Filter /#3Cb#3Ex#3C#2Fb#3E";
    TestImage longName = createTextScan();
    longName.extraEntries = "/Filter /" + QByteArray(40, 'a');
    const std::vector<std::vector<int>> pages = { { 0, 1 } };
    const PDFDocumentPointer document = createDocument({ markup, longName }, pages);
    QVERIFY(document);
    PDFOCRDocumentState state(nullptr);
    setUp(state, document, { 0 });
    PDFOCRCompressionPreview compressionPreview(&state, nullptr);

    const PDFOCRCompressionImagePreview first = preview(compressionPreview, createSettings(PDFOCRCompressionMode::BitonalTextScans), 0, 0);
    QCOMPARE(first.originalEncoding, QStringLiteral("bxb"));
    const PDFOCRCompressionImagePreview second = preview(compressionPreview, createSettings(PDFOCRCompressionMode::BitonalTextScans), 0, 1);
    QCOMPARE(second.originalEncoding, QString(32, QChar('a')));
}

void OCRCompressionTest::otherCallersCompressAsBefore()
{
    // R12c-3: the compressor driven as PDFOCRApplyProcessor of "PdfTool ocr" and the old Editor drive it (their settings,
    // keepsUnpreviewableImages off) compresses as before stage O4: an image of 90 megapixels by its dictionary is not
    // kept by the rule of the tool (which reports it as kept by its dictionary, nothing decoded) - the walk of the page
    // reads it as before and leaves it out of the report, as its 10 bytes of samples are too short for its size (no
    // pixel is made: the declared size cannot be shown decoded without a large image, so this half pins the option);
    // a text scan beyond the first 1 000 images of its page is compressed. The settings of the tool keep both.
    TestImage huge;
    huge.width = 9000;
    huge.height = 10000;
    huge.samples = QByteArray(10, char(0));
    const std::vector<std::vector<int>> largePages = { { 0, 1 } };
    const PDFDocumentPointer largeDocument = createDocument({ createTextScan(), huge }, largePages);
    QVERIFY(largeDocument);
    const PDFObjectReference large = getImageReference(largePages, 1);

    std::vector<TestImage> images;
    std::vector<int> drawn;
    TestImage dot;
    dot.width = 1;
    dot.height = 1;
    dot.samples = QByteArray(1, '\x80');
    for (int i = 0; i < PDFOCRCompressionPreview::MaximumPageImages; ++i)
    {
        images.push_back(dot);
        drawn.push_back(i);
    }
    images.push_back(createTextScan());
    drawn.push_back(PDFOCRCompressionPreview::MaximumPageImages);
    const std::vector<std::vector<int>> listPages = { drawn };
    const PDFDocumentPointer listDocument = createDocument(images, listPages);
    QVERIFY(listDocument);
    const PDFObjectReference last = getImageReference(listPages, PDFOCRCompressionPreview::MaximumPageImages);

    const auto findImage = [](const PDFOCRCompressionReport& report, PDFObjectReference reference) -> const PDFOCRCompressionImageResult*
    {
        for (const PDFOCRCompressionImageResult& image : report.images)
        {
            if (image.reference == reference)
            {
                return &image;
            }
        }
        return nullptr;
    };

    for (const PDFOCRCompressionMode mode : { PDFOCRCompressionMode::BitonalTextScans, PDFOCRCompressionMode::Custom })
    {
        // Another caller: not kept by the rule of the preview
        PDFOCRCompressionReport other;
        PDFOCRImageCompressor::compress(largeDocument.data(), { 0 }, createSettings(mode), qint64(1) << 30, nullptr, &other);
        const PDFOCRCompressionImageResult* otherLarge = findImage(other, large);
        QVERIFY(!otherLarge);

        PDFOCRCompressionReport otherList;
        PDFOCRImageCompressor::compress(listDocument.data(), { 0 }, createSettings(mode), qint64(1) << 30, nullptr, &otherList);
        const PDFOCRCompressionImageResult* otherLast = findImage(otherList, last);
        QVERIFY(otherLast);
        QCOMPARE(otherLast->action, PDFOCRCompressionImageResult::Action::Compressed);

        // The tool: both kept as they are
        PDFOCRCompressionReport tool;
        PDFOCRImageCompressor::compress(largeDocument.data(), { 0 }, createToolSettings(mode), qint64(1) << 30, nullptr, &tool);
        const PDFOCRCompressionImageResult* toolLarge = findImage(tool, large);
        QVERIFY(toolLarge);
        QCOMPARE(toolLarge->message, PDFOCRImageCompressor::getKeptByLossyModesText());

        PDFOCRCompressionReport toolList;
        PDFOCRImageCompressor::compress(listDocument.data(), { 0 }, createToolSettings(mode), qint64(1) << 30, nullptr, &toolList);
        const PDFOCRCompressionImageResult* toolLast = findImage(toolList, last);
        QVERIFY(toolLast);
        QCOMPARE(toolLast->action, PDFOCRCompressionImageResult::Action::SkippedUnsupported);
    }

    // The option is not stored with the settings (it is not a setting of the user)
    PDFOCRCompressionSettings stored = createToolSettings(PDFOCRCompressionMode::BitonalTextScans);
    QVERIFY(!PDFOCRCompressionSettings::fromJson(stored.toJson()).keepsUnpreviewableImages);
}

QTEST_MAIN(OCRCompressionTest)

#include "tst_ocrcompressiontest.moc"
