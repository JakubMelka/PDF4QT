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

// Recognize Text, O2 package CANVAS: the images of the canvas (PDFOCRCanvasImages, W13), the canvas of the tool
// (PDFAppOcrCanvasPart) with its views, zoom, word marks, info bar, context menu and accessible source, the View menu
// (PDFAppOcrViewPanel, PDFAppOcrViewOptions) and the deletion order of the part, the panel and the workspace. Expected
// values come from the frames (GUI_overhaul/ocr_tool/navrh.md 1.4, frames 6, 55, 56), the contracts of the headers and
// hand-made pages: a page of 200 x 100 points with a black rectangle at a known place.

#include "apptoolshellfixture.h"

#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrpagemenu.h"
#include "pdfappocrskewhint.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrwordmarks.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_preparescans.h"

#include <QScopeGuard>

#include <limits>
#include "pdfapptooltoolbar.h"
#include "pdfcomponentrows.h"
#include "pdfconstants.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolshell.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrdocumentstate.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumentview.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepass.h"
#include "pdfocrrun.h"
#include "pdfocrsession.h"
#include "pdfsettingdefinitions.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QToolButton>
#include <QWheelEvent>
#include <QtTest>

#include <functional>
#include <memory>

using namespace pdftest;
using pdf::PDFAppOcrCanvasPart;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFAppOcrPageView;
using pdf::PDFAppOcrViewOptions;
using pdf::PDFDocumentPointer;
using pdf::PDFInteger;
using pdf::PDFOCRCanvasImage;
using pdf::PDFOCRCanvasImageRequest;
using pdf::PDFOCRCanvasImages;
using pdf::PDFOCRDocumentState;
using pdf::PDFOCRPageResult;
using Kind = pdf::PDFOCRCanvasImageRequest::Kind;

/// A menu item of the page row (the test is the stage that fills the point)
class AppToolOcrCanvasTestMenu : public pdf::PDFAppOcrMenuContribution
{
public:
    virtual int getOrder() const override { return 100; }
    virtual int populate(QMenu* menu, pdf::PDFAppOcrWorkspace* workspace, const pdf::PDFAppOcrMenuTarget& target) const override
    {
        Q_UNUSED(workspace);
        QAction* action = new QAction(QStringLiteral("page%1").arg(target.pageIndex), menu);
        menu->addAction(action);
        return 1;
    }
};

/// A provider of words, which records the points it was asked for
class AppToolOcrCanvasTestHits : public pdf::PDFAppOcrCanvasHitProvider
{
public:
    virtual pdf::PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const override
    {
        points.push_back(pagePoint);
        pdf::PDFAppOcrCanvasHit hit;
        hit.pageIndex = pageIndex;
        return hit;
    }

    mutable std::vector<QPointF> points;
};

class AppToolOcrCanvasTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The images of the core
    void imagesRefusals();
    void imagesOriginal();
    void imagesWorkingMasks();
    void imagesLastRecognition();
    void imagesRotatedCropBox();
    void imagesNewestWinsOneSuperseded();
    void imagesNewRevisionDeliversNothing();
    void imagesFailedPage();
    void imagesStateGone();

    // The word marks
    void wordMarksClassify_data();
    void wordMarksClassify();
    void wordMarksOnePass();

    // The canvas
    void canvasShowsOriginal();
    void canvasViews();
    void canvasZoom();
    void canvasZoomOfAHugePage();
    void canvasCaptionOfChangedPreprocessing();
    void canvasSkewInfoBar();
    void canvasSkewNamesPrepareScans();
    void canvasZoomAtPointer();
    void canvasMarksAtPlaces_data();
    void canvasMarksAtPlaces();
    void canvasMarksOptions();
    void canvasInfoBar();
    void canvasPageAndRevision();
    void canvasContextMenu();
    void canvasAccessibility();

    // The View menu
    void viewPanelRowsAndOptions();
    void viewLegendRightToLeft();
    void viewMenuInTheTool();
    void rowMenuRefusalInTheTool();

    // Lifetime
    void deletionOrder_data();
    void deletionOrder();

    // The snippets of the canvas images (stage O3, B3 / B7)
    void snippetAnswersItsRequest();
    void snippetNewestRequestWins();
    void snippetIgnoresLateImages();
    void snippetIsBounded();

private:
    static int timeout(int milliseconds = 30000);

    /// A done image of the page 200 x 100 points at \p scale pixels per point (the y axis of the page up) of the revision
    static pdf::PDFOCRCanvasImage createSnippetSource(PDFInteger pageIndex, quint64 revision, qreal scale);

    /// Pages of 200 x 100 points; page 0 has the black rectangle (50, 25) - (150, 75), every other page the black
    /// left half (0, 0) - (100, 100)
    static PDFDocumentPointer createDocument(int pageCount);

    /// A page of the media box 300 x 200, the crop box (50, 50) - (250, 150) and /Rotate 90; black is the stripe
    /// (50, 50) - (100, 150): the left quarter of the crop box, and (0, 0) - (40, 200) outside of the crop box
    static PDFDocumentPointer createRotatedDocument();

    static pdf::PDFOCRRevisionEnvironmentPointer createEnvironment(const PDFDocumentPointer& document);

    /// The page content as a stream of the builder
    static void setContent(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference page, QByteArray content);

    static int countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate);
    static bool isDark(QRgb rgb) { return qGray(rgb) < 128; }
    static bool isAmber(QRgb rgb) { return qRed(rgb) - qBlue(rgb) > 40 && qRed(rgb) > qGreen(rgb) + 10; }
    static bool isBlue(QRgb rgb) { return qBlue(rgb) - qRed(rgb) > 40; }
    static bool isGreen(QRgb rgb) { return qGreen(rgb) - qRed(rgb) > 30 && qGreen(rgb) > qBlue(rgb); }
    static bool isInk(QRgb rgb) { return qMin(qRed(rgb), qMin(qGreen(rgb), qBlue(rgb))) < 235; }

    /// A word of the result in the canonical page space
    static pdf::PDFOCRWord createWord(int id, const QRectF& rect, double confidence, pdf::PDFOCRReviewState state);

    /// A result of the page with one block of one line of the words
    static PDFOCRPageResult createResult(PDFInteger pageIndex, std::vector<pdf::PDFOCRWord> words);

    /// The workspace on the document and the canvas over it (shown, of the size)
    static pdf::PDFAppOcrWorkspace* createWorkspace(AppToolShellFixture& fixture, const PDFDocumentPointer& document);
    static PDFAppOcrCanvasPart* createCanvas(pdf::PDFAppOcrWorkspace* workspace, const QSize& size);

    /// The images of the shown kinds are there for the shown page and nothing is computed
    static bool waitForCanvas(PDFAppOcrCanvasPart* canvas);

    /// The answer of the images (the signal), at most the time limit
    static bool waitForImage(PDFOCRCanvasImages* images, QSignalSpy& spy, int count);

    /// The rectangle of the page space in the view (y of the page grows upwards) on an unrotated page of 200 x 100 points
    static QRectF mapUnrotated(const QRectF& pane, const QRectF& pageRect);

    QTemporaryDir m_temporaryDirectory;
};

int AppToolOcrCanvasTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrCanvasTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
}

void AppToolOcrCanvasTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrCanvasTest::init()
{
    // The tools are registered before the registry is cleared: the context of a row adds no parts, a row has only its own
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    PDFAppOcrCanvasPart::registerPart();
}

void AppToolOcrCanvasTest::cleanup()
{
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

void AppToolOcrCanvasTest::setContent(pdf::PDFDocumentBuilder& builder, pdf::PDFObjectReference page, QByteArray content)
{
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), std::move(content))));

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Contents");
    factory << contentReference;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(page, factory.takeObject());
}

PDFDocumentPointer AppToolOcrCanvasTest::createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 100));
        setContent(builder, page, i == 0 ? QByteArrayLiteral("0 g 50 25 100 50 re f") : QByteArrayLiteral("0 g 0 0 100 100 re f"));
    }
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

PDFDocumentPointer AppToolOcrCanvasTest::createRotatedDocument()
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 200));
    builder.setPageCropBox(page, QRectF(50, 50, 200, 100));
    builder.setPageRotation(page, pdf::PageRotation::Rotate90);
    setContent(builder, page, QByteArrayLiteral("0 g 50 50 50 100 re f 0 0 40 200 re f"));
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

pdf::PDFOCRRevisionEnvironmentPointer AppToolOcrCanvasTest::createEnvironment(const PDFDocumentPointer& document)
{
    pdf::PDFOCRRevisionSettings settings;
    settings.document = document;
    return pdf::PDFOCRRevisionEnvironment::create(settings);
}

int AppToolOcrCanvasTest::countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate)
{
    const QImage converted = image.convertToFormat(QImage::Format_RGB32);
    const QRect area = rect.intersected(converted.rect());
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
    {
        for (int x = area.left(); x <= area.right(); ++x)
        {
            count += predicate(converted.pixel(x, y)) ? 1 : 0;
        }
    }
    return count;
}

pdf::PDFOCRWord AppToolOcrCanvasTest::createWord(int id, const QRectF& rect, double confidence, pdf::PDFOCRReviewState state)
{
    pdf::PDFOCRWord word;
    word.id = id;
    word.text = QStringLiteral("word%1").arg(id);
    word.originalText = word.text;
    word.quad = pdf::PDFOCRQuad::fromRect(rect);
    word.confidence = pdf::PDFOCRConfidence::fromRaw(confidence, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
    word.reviewState = state;
    if (state == pdf::PDFOCRReviewState::Modified)
    {
        word.text = QStringLiteral("corrected%1").arg(id);
    }
    return word;
}

PDFOCRPageResult AppToolOcrCanvasTest::createResult(PDFInteger pageIndex, std::vector<pdf::PDFOCRWord> words)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = words.empty() ? pdf::PDFOCRPageState::NoText : pdf::PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fingerprint");
    pdf::PDFOCRBlock block;
    block.id = 1;
    pdf::PDFOCRLine line;
    line.id = 2;
    line.words = std::move(words);
    block.lines.push_back(std::move(line));
    if (!block.lines.front().words.empty())
    {
        result.blocks.push_back(std::move(block));
    }
    result.nextId = 100000;
    return result;
}

pdf::PDFAppOcrWorkspace* AppToolOcrCanvasTest::createWorkspace(AppToolShellFixture& fixture, const PDFDocumentPointer& document)
{
    pdf::PDFAppOcrWorkspace* workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext());
    workspace->setCurrentPage(0);
    return workspace;
}

PDFAppOcrCanvasPart* AppToolOcrCanvasTest::createCanvas(pdf::PDFAppOcrWorkspace* workspace, const QSize& size)
{
    PDFAppOcrCanvasPart* canvas = new PDFAppOcrCanvasPart(workspace, nullptr);
    canvas->resize(size);
    canvas->show();
    return canvas;
}

bool AppToolOcrCanvasTest::waitForCanvas(PDFAppOcrCanvasPart* canvas)
{
    return AppToolShellFixture::waitFor([canvas]()
    {
        if (canvas->isBusy() || canvas->getShownPage() < 0)
        {
            return false;
        }
        for (const Kind kind : canvas->getShownKinds())
        {
            const PDFOCRCanvasImage& image = canvas->getImages(kind)->getImage();
            if (!image.outcome.isDone() || image.request.pageIndex != canvas->getShownPage())
            {
                return false;
            }
        }
        return true;
    }, timeout(15000));
}

bool AppToolOcrCanvasTest::waitForImage(PDFOCRCanvasImages* images, QSignalSpy& spy, int count)
{
    Q_UNUSED(images);
    QElapsedTimer timer;
    timer.start();
    while (spy.count() < count && timer.elapsed() < timeout())
    {
        spy.wait(100);
    }
    return spy.count() >= count;
}

QRectF AppToolOcrCanvasTest::mapUnrotated(const QRectF& pane, const QRectF& pageRect)
{
    const qreal sx = pane.width() / 200.0;
    const qreal sy = pane.height() / 100.0;
    return QRectF(pane.left() + pageRect.left() * sx, pane.top() + (100.0 - pageRect.bottom()) * sy, pageRect.width() * sx, pageRect.height() * sy);
}

// -------------------------------------------------------------------------
// The images of the core
// -------------------------------------------------------------------------

void AppToolOcrCanvasTest::imagesRefusals()
{
    // pdfocrcanvasimages.h: Refused without a held revision, for a page outside of the document and for an empty size
    PDFOCRDocumentState state(nullptr);
    PDFOCRCanvasImages images(&state, nullptr);
    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.maximumSize = QSize(100, 50);
    QCOMPARE(images.request(request).status, pdf::PDFOCRPartStatus::Refused);

    state.setRevision(createEnvironment(createDocument(1)), pdf::PDFOCRDocumentFacts());
    request.pageIndex = 1;
    QCOMPARE(images.request(request).status, pdf::PDFOCRPartStatus::Refused);
    request.pageIndex = -1;
    QCOMPARE(images.request(request).status, pdf::PDFOCRPartStatus::Refused);
    request.pageIndex = 0;
    request.maximumSize = QSize(0, 50);
    QCOMPARE(images.request(request).status, pdf::PDFOCRPartStatus::Refused);
    QVERIFY(!images.isRunning());
    QCOMPARE(images.getStartedWorkCount(), 0);
    QCOMPARE(images.getImage().outcome.status, pdf::PDFOCRPartStatus::NotBuilt);

    request.maximumSize = QSize(100, 50);
    QVERIFY(images.request(request).isDone());
    QVERIFY(images.isRunning());
    QCOMPARE(images.getStartedWorkCount(), 1);
}

void AppToolOcrCanvasTest::imagesOriginal()
{
    // The original page fills the asked size (400 x 200 for a page of 200 x 100 points: 144 DPI): the black rectangle
    // (50, 25) - (150, 75) lies at (100, 50) - (300, 150) of the image, the y axis of the image grows downwards
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument(1)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.kind = Kind::Original;
    request.maximumSize = QSize(400, 200);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    QCOMPARE(spy.count(), 1);

    const PDFOCRCanvasImage& image = images.getImage();
    QVERIFY(image.outcome.isDone());
    QCOMPARE(image.revision, state.getRevision());
    QCOMPARE(image.request, request);
    QCOMPARE(image.caption, PDFOCRCanvasImage::Caption::Original);
    QCOMPARE(image.image.size(), QSize(400, 200));
    QCOMPARE(image.fullSize, QSize(400, 200));
    QVERIFY(!images.isRunning());

    // Antialiased edges counted: the rectangle is 200 x 200 pixels, its border at most one pixel each side
    const int dark = countPixels(image.image, image.image.rect(), isDark);
    QVERIFY2(qAbs(dark - 20000) <= 800, qPrintable(QString::number(dark)));
    QVERIFY(isDark(image.image.pixel(200, 100)));
    QVERIFY(!isDark(image.image.pixel(20, 20)));
    QVERIFY(!isDark(image.image.pixel(200, 30)));

    // The transform: the page space to the pixels of the image
    const QPointF topLeft = image.pageToImage.map(QPointF(50, 75));
    const QPointF bottomRight = image.pageToImage.map(QPointF(150, 25));
    QVERIFY(qAbs(topLeft.x() - 100.0) < 0.01 && qAbs(topLeft.y() - 50.0) < 0.01);
    QVERIFY(qAbs(bottomRight.x() - 300.0) < 0.01 && qAbs(bottomRight.y() - 150.0) < 0.01);

    // The image is never larger than asked, also for another shape of the size
    request.maximumSize = QSize(1000, 50);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 2));
    QVERIFY(images.getImage().image.width() <= 1000 && images.getImage().image.height() <= 50);
    QCOMPARE(images.getImage().image.size(), QSize(100, 50));
}

void AppToolOcrCanvasTest::imagesWorkingMasks()
{
    // The working image (frame convert-ocr-menus-view: "Image the engine recognizes, after preprocessing"): the raster of
    // the configuration (300 DPI: 833 x 417 pixels of the page of 200 x 100 points) in grayscale, scaled down to the
    // asked size; annotations, unapplied redactions and excluded regions masked (SH04)
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument(1)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.kind = Kind::Working;
    request.maximumSize = QSize(400, 200);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    {
        const PDFOCRCanvasImage& image = images.getImage();
        QVERIFY(image.outcome.isDone());
        QCOMPARE(image.caption, PDFOCRCanvasImage::Caption::CurrentSettings);
        QCOMPARE(image.fullSize, QSize(833, 417));
        QVERIFY(image.image.width() <= 400 && image.image.height() <= 200);
        QVERIFY(image.image.width() >= 398 && image.image.height() >= 198);
        QVERIFY(image.image.isGrayscale());
        QVERIFY(!image.isOrientationPending);
        QVERIFY(isDark(image.image.pixel(image.pageToImage.map(QPointF(100, 50)).toPoint())));
    }

    // An annotation over the rectangle: masked in the working image only
    pdf::PDFOCRPageAnalysis analysis;
    analysis.annotationRectangles.push_back(QRectF(40, 15, 120, 70));
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, analysis));
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 2));
    QCOMPARE(countPixels(images.getImage().image, images.getImage().image.rect(), isDark), 0);

    // An unapplied redaction of the left half and an excluded region of the right half
    analysis = pdf::PDFOCRPageAnalysis();
    analysis.redactionRectangles.push_back(QRectF(40, 15, 60, 70));
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, analysis));
    pdf::PDFOCRRegion region;
    region.id = 1;
    region.type = pdf::PDFOCRRegionType::Exclude;
    region.rect = QRectF(100, 15, 60, 70);
    state.getSession()->getOrCreatePage(0).regions = { region };
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 3));
    QCOMPARE(countPixels(images.getImage().image, images.getImage().image.rect(), isDark), 0);

    // Without the redaction only the region masks: the left half of the rectangle is black again
    QVERIFY(state.setPageAnalysis(state.getRevision(), 0, pdf::PDFOCRPageAnalysis()));
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 4));
    const PDFOCRCanvasImage& image = images.getImage();
    QVERIFY(isDark(image.image.pixel(image.pageToImage.map(QPointF(75, 50)).toPoint())));
    QVERIFY(!isDark(image.image.pixel(image.pageToImage.map(QPointF(125, 50)).toPoint())));

    // The automatic orientation is decided by the engine only: the preview says so
    pdf::PDFOCRConfiguration configuration = state.getSession()->getConfiguration();
    configuration.preprocessing.autoOrientation = true;
    state.getSession()->setConfiguration(configuration);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 5));
    QVERIFY(images.getImage().isOrientationPending);
}

void AppToolOcrCanvasTest::imagesLastRecognition()
{
    // A page with a result shows the working image of its last recognition: its requested resolution (150 DPI: 417 x
    // 208 pixels) and its orientation (90 degrees: 208 x 417) - SH04
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument(1)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRPageResult result = createResult(0, { createWord(1, QRectF(10, 80, 40, 10), 99.0, pdf::PDFOCRReviewState::Unreviewed) });
    result.geometry.dpi = 150.0;
    result.geometry.requestedDpi = 150.0;
    QVERIFY(state.setPageResult(state.getRevision(), result));

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.kind = Kind::Working;
    request.maximumSize = QSize(1000, 1000);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    QCOMPARE(images.getImage().caption, PDFOCRCanvasImage::Caption::LastRecognition);
    QCOMPARE(images.getImage().fullSize, QSize(417, 208));
    QCOMPARE(images.getImage().image.size(), QSize(417, 208));

    pdf::PDFOCROrientation orientation;
    orientation.rotation = 90;
    orientation.confidence = 90.0;
    result.orientation = orientation;
    QVERIFY(state.setPageResult(state.getRevision(), result));
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 2));
    QCOMPARE(images.getImage().fullSize, QSize(208, 417));

    // The transform follows the turn: the black rectangle, wider than high on the page, is higher than wide
    const PDFOCRCanvasImage& image = images.getImage();
    const QRectF mapped = image.pageToImage.mapRect(QRectF(50, 25, 100, 50));
    QVERIFY2(mapped.height() > mapped.width() * 1.9, qPrintable(QStringLiteral("%1 x %2").arg(mapped.width()).arg(mapped.height())));
    QVERIFY(isDark(image.image.pixel(mapped.center().toPoint())));
}

void AppToolOcrCanvasTest::imagesRotatedCropBox()
{
    // /Rotate 90 and a crop box: the image shows the rotated crop box (100 x 200 points -> 200 x 400 pixels); the black
    // stripe of the left quarter of the crop box is the top quarter of the turned page; the black outside of the crop box
    // is not in the image
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createRotatedDocument()), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.maximumSize = QSize(200, 400);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    const PDFOCRCanvasImage& image = images.getImage();
    QCOMPARE(image.image.size(), QSize(200, 400));
    QVERIFY(isDark(image.image.pixel(100, 50)));
    QVERIFY(!isDark(image.image.pixel(100, 300)));
    const int dark = countPixels(image.image, image.image.rect(), isDark);
    QVERIFY2(qAbs(dark - 200 * 100) <= 600, qPrintable(QString::number(dark)));

    // The canonical point (75, 100) - the middle of the stripe - is at (100, 50)
    const QPointF mapped = image.pageToImage.map(QPointF(75, 100));
    QVERIFY2(qAbs(mapped.x() - 100.0) < 0.01 && qAbs(mapped.y() - 50.0) < 0.01, qPrintable(QStringLiteral("%1 %2").arg(mapped.x()).arg(mapped.y())));
}

void AppToolOcrCanvasTest::imagesNewestWinsOneSuperseded()
{
    // R9a-16: fast scrolling leaves no pile of canceled renders. Forty requests while the first one runs start no work:
    // the first work is superseded and the newest request waits for its end. Exactly two works run, only the newest
    // request is answered (once).
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument(2)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.kind = Kind::Working;
    request.maximumSize = QSize(400, 200);
    for (int i = 0; i < 41; ++i)
    {
        request.pageIndex = i % 2;
        request.maximumSize = QSize(400 - i, 200);
        QVERIFY(images.request(request).isDone());
        QCOMPARE(images.getStartedWorkCount(), 1);
    }
    QCOMPARE(images.getPendingRequest().value(), request);

    QVERIFY(waitForImage(&images, spy, 1));
    QTRY_VERIFY_WITH_TIMEOUT(!images.isRunning(), timeout());
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(images.getStartedWorkCount(), 2);
    QCOMPARE(images.getImage().request, request);
    QCOMPARE(images.getImage().request.pageIndex, PDFInteger(0));
}

void AppToolOcrCanvasTest::imagesNewRevisionDeliversNothing()
{
    // A new revision supersedes the running work and drops the image (NotBuilt again); a late result of the old revision
    // is never delivered: the request of the new revision is the only answer
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(createDocument(2)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.maximumSize = QSize(400, 200);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    QVERIFY(images.getImage().outcome.isDone());

    request.pageIndex = 1;
    QVERIFY(images.request(request).isDone());
    state.setRevision(createEnvironment(createDocument(2)), pdf::PDFOCRDocumentFacts());
    QCOMPARE(images.getImage().outcome.status, pdf::PDFOCRPartStatus::NotBuilt);
    QVERIFY(images.getImage().image.isNull());
    QVERIFY(!images.isRunning());

    // The canvas asks again: its answer is of the new revision, and it is the only one after the change
    request.pageIndex = 0;
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 2));
    QTRY_VERIFY_WITH_TIMEOUT(!images.isRunning(), timeout());
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 2);
    QCOMPARE(images.getImage().revision, state.getRevision());
    QCOMPARE(images.getImage().request.pageIndex, PDFInteger(0));
    QCOMPARE(images.getStartedWorkCount(), 3);
}

void AppToolOcrCanvasTest::imagesFailedPage()
{
    // A page, which cannot be rendered (an empty media box), is answered Failed with the reason
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 0, 0));
    PDFOCRDocumentState state(nullptr);
    state.setRevision(createEnvironment(PDFDocumentPointer(new pdf::PDFDocument(builder.build()))), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(&state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.maximumSize = QSize(100, 100);
    QVERIFY(images.request(request).isDone());
    QVERIFY(waitForImage(&images, spy, 1));
    QCOMPARE(images.getImage().outcome.status, pdf::PDFOCRPartStatus::Failed);
    QVERIFY(!images.getImage().outcome.reason.isEmpty());
    QVERIFY(images.getImage().image.isNull());
}

void AppToolOcrCanvasTest::imagesStateGone()
{
    // The state is held by QPointer: deleted while a work runs, nothing is delivered and every request is refused
    PDFOCRDocumentState* state = new PDFOCRDocumentState(nullptr);
    state->setRevision(createEnvironment(createDocument(1)), pdf::PDFOCRDocumentFacts());
    PDFOCRCanvasImages images(state, nullptr);
    QSignalSpy spy(&images, &PDFOCRCanvasImages::imageReady);

    PDFOCRCanvasImageRequest request;
    request.pageIndex = 0;
    request.kind = Kind::Working;
    request.maximumSize = QSize(400, 200);
    QVERIFY(images.request(request).isDone());
    delete state;

    QTRY_VERIFY_WITH_TIMEOUT(!images.isRunning(), timeout());
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 0);
    QCOMPARE(images.request(request).status, pdf::PDFOCRPartStatus::Refused);
}

// -------------------------------------------------------------------------
// The word marks
// -------------------------------------------------------------------------

void AppToolOcrCanvasTest::wordMarksClassify_data()
{
    QTest::addColumn<int>("reviewState");
    QTest::addColumn<double>("confidence");
    QTest::addColumn<bool>("overlapsExcludedRegion");
    QTest::addColumn<int>("inDictionary");     // -1 unknown, 0 not found, 1 found
    QTest::addColumn<bool>("isToReview");
    QTest::addColumn<bool>("isMustReview");
    QTest::addColumn<bool>("isCorrected");
    QTest::addColumn<bool>("isOutsideDictionary");
    QTest::addColumn<bool>("isNotText");
    QTest::addColumn<bool>("isConfirmed");

    // The legend of frame 6 with the review criteria of the configuration (threshold 80, the dictionary criterion on)
    using State = pdf::PDFOCRReviewState;
    QTest::newRow("to review: below the threshold") << int(State::Unreviewed) << 61.0 << false << -1 << true << false << false << false << false << false;
    QTest::newRow("not to review: above the threshold") << int(State::Unreviewed) << 95.0 << false << 1 << false << false << false << false << false << false;
    QTest::newRow("must be reviewed: excluded region") << int(State::Unreviewed) << 95.0 << true << 1 << true << true << false << false << false << false;
    QTest::newRow("not in the dictionary") << int(State::Unreviewed) << 95.0 << false << 0 << true << false << false << true << false << false;
    QTest::newRow("corrected") << int(State::Modified) << 61.0 << false << 0 << false << false << true << false << false << false;
    QTest::newRow("not text") << int(State::Discarded) << 61.0 << false << -1 << false << false << false << false << true << false;
    QTest::newRow("confirmed") << int(State::Confirmed) << 61.0 << false << 0 << false << false << false << false << false << true;
}

void AppToolOcrCanvasTest::wordMarksClassify()
{
    QFETCH(int, reviewState);
    QFETCH(double, confidence);
    QFETCH(bool, overlapsExcludedRegion);
    QFETCH(int, inDictionary);

    pdf::PDFOCRWord word = createWord(1, QRectF(0, 0, 40, 10), confidence, pdf::PDFOCRReviewState(reviewState));
    word.text = QStringLiteral("developed");
    word.originalText = reviewState == int(pdf::PDFOCRReviewState::Modified) ? QStringLiteral("deve1oped") : word.text;
    word.overlapsExcludedRegion = overlapsExcludedRegion;
    if (inDictionary >= 0)
    {
        word.inDictionary = inDictionary == 1;
    }

    const pdf::PDFOCRReviewCriteria criteria = pdf::PDFOCRReviewCriteria::create(80.0, true, QStringList());
    const pdf::PDFAppOcrWordMarkSet marks = pdf::PDFAppOcrWordMarks::classify(word, criteria);
    QTEST(marks.isToReview, "isToReview");
    QTEST(marks.isMustReview, "isMustReview");
    QTEST(marks.isCorrected, "isCorrected");
    QTEST(marks.isOutsideDictionary, "isOutsideDictionary");
    QTEST(marks.isNotText, "isNotText");
    QTEST(marks.isConfirmed, "isConfirmed");
}

void AppToolOcrCanvasTest::wordMarksOnePass()
{
    // 10 000 words to review in one pass; the painted rectangle leaves out the words outside of it
    std::vector<pdf::PDFOCRWord> words;
    words.reserve(10000);
    for (int i = 0; i < 10000; ++i)
    {
        const int column = i % 100;
        const int row = i / 100;
        words.push_back(createWord(i + 1, QRectF(column * 10.0, 1000.0 - (row + 1) * 10.0, 8.0, 8.0), 30.0, pdf::PDFOCRReviewState::Unreviewed));
    }
    const PDFOCRPageResult result = createResult(0, std::move(words));
    const pdf::PDFOCRReviewCriteria criteria = pdf::PDFOCRReviewCriteria::create(80.0, false, QStringList());

    // The page of 1 000 x 1 000 points into an image of 1 000 x 1 000 pixels (y grows downwards)
    QImage image(1000, 1000, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    const QTransform pageToDevice(1.0, 0.0, 0.0, -1.0, 0.0, 1000.0);
    {
        QPainter painter(&image);
        QCOMPARE(pdf::PDFAppOcrWordMarks::paint(&painter, result, pageToDevice, criteria, pdf::PDFAppOcrWordMarkOptions(), QRectF()), 10000);
    }

    // The painted rectangle: a word is painted when its box grown by the room of its marks (the badge and the
    // underlines: BADGE_SIZE + 4 pixels) meets the rectangle. Words 40 pixels apart: one of them.
    std::vector<pdf::PDFOCRWord> sparseWords;
    for (int i = 0; i < 100; ++i)
    {
        sparseWords.push_back(createWord(i + 1, QRectF((i % 10) * 40.0, 1000.0 - ((i / 10) + 1) * 40.0, 8.0, 8.0), 30.0, pdf::PDFOCRReviewState::Unreviewed));
    }
    const PDFOCRPageResult sparse = createResult(0, std::move(sparseWords));
    {
        QImage sparseImage(400, 400, QImage::Format_ARGB32_Premultiplied);
        sparseImage.fill(Qt::white);
        QPainter painter(&sparseImage);
        QCOMPARE(pdf::PDFAppOcrWordMarks::paint(&painter, sparse, pageToDevice, criteria, pdf::PDFAppOcrWordMarkOptions(), QRectF(83.0, 35.0, 2.0, 2.0)), 1);
        QCOMPARE(pdf::PDFAppOcrWordMarks::paint(&painter, sparse, pageToDevice, criteria, pdf::PDFAppOcrWordMarkOptions(), QRectF(25.0, 15.0, 2.0, 2.0)), 0);
    }

    // Every word box has amber ink: the first and the last word
    QVERIFY(countPixels(image, QRect(0, 0, 10, 10), isAmber) > 0);
    QVERIFY(countPixels(image, QRect(990, 990, 10, 10), isAmber) > 0);

    // Marks off: nothing is drawn
    pdf::PDFAppOcrWordMarkOptions off;
    off.markWordsToReview = false;
    QImage empty(100, 100, QImage::Format_ARGB32_Premultiplied);
    empty.fill(Qt::white);
    QPainter painter(&empty);
    QCOMPARE(pdf::PDFAppOcrWordMarks::paint(&painter, result, pageToDevice, criteria, off, QRectF()), 0);
}

// -------------------------------------------------------------------------
// The canvas
// -------------------------------------------------------------------------

void AppToolOcrCanvasTest::canvasShowsOriginal()
{
    // Fit (the default): the page of 200 x 100 points in the canvas 800 x 600 with MARGIN 20 around: 760 x 380 pixels,
    // horizontally at 20, vertically centered (110); the zoom is 760 / 200 * 72 / 96 = 285 %
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(2));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));

    QVERIFY(canvas->isFitPage());
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    QCOMPARE(pane, QRectF(20, 110, 760, 380));
    QCOMPARE(canvas->getZoomText(), QStringLiteral("285 %"));
    QCOMPARE(canvas->getCaptionText(Kind::Original), QStringLiteral("Original"));
    QVERIFY(canvas->getPaneRect(Kind::Working).isEmpty());

    // The image in the size of the page: the black rectangle at its place (antialiased edges counted)
    const QImage grab = canvas->getCanvasView()->grab().toImage();
    const QRect blackRect = mapUnrotated(pane, QRectF(50, 25, 100, 50)).toRect();
    const int dark = countPixels(grab, blackRect.adjusted(2, 2, -2, -2), isDark);
    QCOMPARE(dark, blackRect.adjusted(2, 2, -2, -2).width() * blackRect.adjusted(2, 2, -2, -2).height());
    QCOMPARE(countPixels(grab, mapUnrotated(pane, QRectF(160, 30, 30, 30)).toRect(), isDark), 0);
    QCOMPARE(canvas->getImages(Kind::Original)->getImage().request.maximumSize, QSize(760, 380));

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasViews()
{
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(2));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    PDFAppOcrViewOptions* options = PDFAppOcrViewOptions::get(workspace);
    QVERIFY(options);
    QCOMPARE(canvas->getView(), PDFAppOcrPageView::Original);

    // Working image: the caption names the settings and the size of the image of the engine (833 x 417 at 300 DPI)
    options->setView(PDFAppOcrPageView::Working);
    QCOMPARE(canvas->getShownKinds(), std::vector<Kind>({ Kind::Working }));
    QVERIFY(waitForCanvas(canvas));
    QCOMPARE(canvas->getCaptionText(Kind::Working), QStringLiteral("Preview of the current settings, 833 × 417 pixels"));
    QVERIFY(canvas->getPaneRect(Kind::Original).isEmpty());

    // Side by side: the original at the leading side, one scale for both (equal heights of equal pages)
    options->setView(PDFAppOcrPageView::SideBySide);
    QVERIFY(waitForCanvas(canvas));
    const QRectF original = canvas->getPaneRect(Kind::Original);
    const QRectF working = canvas->getPaneRect(Kind::Working);
    QVERIFY(!original.isEmpty() && !working.isEmpty());
    QVERIFY(original.right() < working.left());
    QCOMPARE(working.left() - original.right(), qreal(PDFAppOcrCanvasPart::PANE_GAP));
    QVERIFY(qAbs(original.height() - working.height()) < 1.0);
    QVERIFY(qAbs(original.width() - working.width()) < 1.0);
    // Fit: (800 - 2 * 20 - 20) / 400 points
    QVERIFY(qAbs(original.width() - 370.0) < 0.5);

    // Right to left: the original at the right, the pages themselves not mirrored
    canvas->setLayoutDirection(Qt::RightToLeft);
    AppToolShellFixture::settle();
    QVERIFY(canvas->getPaneRect(Kind::Original).left() > canvas->getPaneRect(Kind::Working).right());
    const QImage grab = canvas->getCanvasView()->grab().toImage();
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    QVERIFY(isDark(grab.pixel(mapUnrotated(pane, QRectF(50, 25, 100, 50)).center().toPoint())));
    QVERIFY(!isDark(grab.pixel(mapUnrotated(pane, QRectF(160, 30, 30, 30)).center().toPoint())));

    // A kind not shown computes nothing
    options->setView(PDFAppOcrPageView::Original);
    QVERIFY(!canvas->getImages(Kind::Working)->isRunning());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasZoom()
{
    // Frame convert-ocr-menus-view: "+" and "−" zoom by the step, "0" fits the page; the limits hold; zoomChanged follows
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    QSignalSpy spy(canvas, &PDFAppOcrCanvasPart::zoomChanged);
    const qreal fit = canvas->getZoom();
    QVERIFY(qAbs(fit - 2.85) < 1e-6);

    QTest::keyClick(canvas->getCanvasView(), Qt::Key_Plus);
    QVERIFY(!canvas->isFitPage());
    QVERIFY(qAbs(canvas->getZoom() - fit * PDFAppOcrCanvasPart::ZOOM_STEP) < 1e-6);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(canvas->getZoomText(), QStringLiteral("342 %"));

    // The view grows with the zoom and scrolls
    QVERIFY(canvas->getCanvasView()->width() > canvas->getScrollArea()->viewport()->width());

    QTest::keyClick(canvas->getCanvasView(), Qt::Key_Minus);
    QTest::keyClick(canvas->getCanvasView(), Qt::Key_Minus);
    QVERIFY(qAbs(canvas->getZoom() - fit / PDFAppOcrCanvasPart::ZOOM_STEP) < 1e-6);
    QCOMPARE(spy.count(), 3);

    QTest::keyClick(canvas->getCanvasView(), Qt::Key_0);
    QVERIFY(canvas->isFitPage());
    QVERIFY(qAbs(canvas->getZoom() - fit) < 1e-6);
    QCOMPARE(spy.count(), 4);

    // The limits
    canvas->setZoom(100.0);
    QCOMPARE(canvas->getZoom(), PDFAppOcrCanvasPart::MAXIMUM_ZOOM);
    canvas->zoomIn();
    QCOMPARE(canvas->getZoom(), PDFAppOcrCanvasPart::MAXIMUM_ZOOM);
    canvas->setZoom(0.0);
    QCOMPARE(canvas->getZoom(), PDFAppOcrCanvasPart::MINIMUM_ZOOM);
    canvas->zoomActualSize();
    QCOMPARE(canvas->getZoomText(), QStringLiteral("100 %"));

    // 100 %: a point is 1/72 inch at 96 dpi - the page of 200 x 100 points is 266.7 x 133.3 pixels
    QVERIFY(qAbs(canvas->getPaneRect(Kind::Original).width() - 200.0 * 96.0 / 72.0) < 0.01);

    // A modifier: the shortcut of the application, not the canvas
    const qreal zoom = canvas->getZoom();
    QTest::keyClick(canvas->getCanvasView(), Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(canvas->getZoom(), zoom);

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasZoomOfAHugePage()
{
    // The largest page /UserUnit allows (ISO 32000-2, 14.11.2 and Table 31: 14 400 units of 75 000 points) is about
    // 1.44e9 pixels at 100 %: the zoom is bounded so that the view stays within the largest widget (QWIDGETSIZE_MAX),
    // every size is an int in its range and the image asked is bounded too - no conversion out of range
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 14400, 14400));
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("UserUnit");
    factory << pdf::PDFReal(75000.0);
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(page, factory.takeObject());
    const PDFDocumentPointer document(new pdf::PDFDocument(builder.build()));
    QCOMPARE(document->getCatalog()->getPage(0)->getEffectiveUserUnit(), 75000.0);

    // The page needs less than one dot per inch for any image the canvas may ask: the core refuses to rasterize it
    // (PDFOCRPagePreparer, "too large to be rasterized") - the canvas only waits until nothing is computed
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, document);
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(AppToolShellFixture::waitFor([canvas]() { return !canvas->isBusy(); }, timeout(15000)));

    // The bound: the content of the page (with its margins) fills the largest widget
    const qreal pixelsAtActualSize = 14400.0 * 75000.0 * PDFAppOcrCanvasPart::ACTUAL_DPI / 72.0;
    const qreal bound = (qreal(QWIDGETSIZE_MAX) - 2.0 * PDFAppOcrCanvasPart::MARGIN) / pixelsAtActualSize;
    QVERIFY2(qAbs(canvas->getMaximumZoom() - bound) <= bound * 1e-9, qPrintable(QString::number(canvas->getMaximumZoom(), 'g', 12)));

    // The maximum is below MINIMUM_ZOOM: the minimum is the zoom of Fit, so the whole page can still be seen
    QVERIFY(canvas->isFitPage());
    QVERIFY(canvas->getMinimumZoom() < canvas->getMaximumZoom());
    QCOMPARE(canvas->getZoom(), canvas->getMinimumZoom());
    QVERIFY(canvas->getPaneRect(Kind::Original).width() <= canvas->getScrollArea()->viewport()->width());

    // Actual Size and five steps of Zoom In stay at the bound
    canvas->zoomActualSize();
    QCOMPARE(canvas->getZoom(), canvas->getMaximumZoom());
    for (int i = 0; i < 5; ++i)
    {
        canvas->zoomIn();
    }
    QCOMPARE(canvas->getZoom(), canvas->getMaximumZoom());
    QVERIFY(canvas->getCanvasView()->width() > 0 && canvas->getCanvasView()->width() <= QWIDGETSIZE_MAX);
    QVERIFY(canvas->getCanvasView()->height() > 0 && canvas->getCanvasView()->height() <= QWIDGETSIZE_MAX);
    QVERIFY(canvas->getPaneRect(Kind::Original).width() <= qreal(QWIDGETSIZE_MAX));

    // The image asked: positive and bounded (the image itself is bounded by PDFOCRCanvasImages)
    PDFOCRCanvasImages* images = canvas->getImages(Kind::Original);
    const std::optional<PDFOCRCanvasImageRequest>& pending = images->getPendingRequest();
    const QSize asked = pending ? pending->maximumSize : images->getImage().request.maximumSize;
    QVERIFY2(asked.width() > 0 && asked.height() > 0, qPrintable(QStringLiteral("%1 x %2").arg(asked.width()).arg(asked.height())));
    const qreal ratio = canvas->getCanvasView()->devicePixelRatioF();
    QVERIFY(asked.width() <= qCeil(QWIDGETSIZE_MAX * ratio) && asked.height() <= qCeil(QWIDGETSIZE_MAX * ratio));

    // Zoom Out leaves the bound, a page of an ordinary size has the constant bounds again
    canvas->zoomOut();
    QVERIFY(canvas->getZoom() < canvas->getMaximumZoom());
    QVERIFY(AppToolShellFixture::waitFor([canvas]() { return !canvas->isBusy(); }, timeout(15000)));
    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);

    pdf::PDFAppOcrWorkspace* ordinary = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* ordinaryCanvas = createCanvas(ordinary, QSize(800, 600));
    QVERIFY(waitForCanvas(ordinaryCanvas));
    QCOMPARE(ordinaryCanvas->getMaximumZoom(), PDFAppOcrCanvasPart::MAXIMUM_ZOOM);
    QCOMPARE(ordinaryCanvas->getMinimumZoom(), PDFAppOcrCanvasPart::MINIMUM_ZOOM);
    AppToolShellFixture::deleteNow(ordinaryCanvas);
    AppToolShellFixture::deleteNow(ordinary);
}

void AppToolOcrCanvasTest::canvasCaptionOfChangedPreprocessing()
{
    // The working image of a result is made with the preprocessing of now and the resolution and orientation of the
    // recognition: when the preprocessing differs from the one its result records, the caption says that the image is
    // preprocessed with the current settings (no frame)
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    PDFOCRDocumentState* state = workspace->getState();

    // The settings of now: grayscale alone, as the recognition recorded it
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.preprocessing = pdf::PDFOCRPreprocessing();
    configuration.preprocessing.grayscale = true;
    configuration.preprocessing.binarization = pdf::PDFOCRBinarization::Automatic;
    state->getSession()->setConfiguration(configuration);
    PDFOCRPageResult result = createResult(0, { createWord(1, QRectF(10, 80, 40, 10), 99.0, pdf::PDFOCRReviewState::Unreviewed) });
    result.geometry.dpi = 150.0;
    result.geometry.requestedDpi = 150.0;
    result.geometry.pipeline = QStringList({ QStringLiteral("grayscale") });
    QVERIFY(state->setPageResult(state->getRevision(), result));
    PDFAppOcrViewOptions::get(workspace)->setView(PDFAppOcrPageView::Working);
    QVERIFY(waitForCanvas(canvas));
    QCOMPARE(canvas->getCaptionText(Kind::Working), QStringLiteral("Working image of the last recognition, 417 × 208 pixels"));

    // Grayscale off now: the recognition had it
    configuration.preprocessing.grayscale = false;
    state->getSession()->setConfiguration(configuration);
    QVERIFY(waitForCanvas(canvas));
    QTRY_COMPARE_WITH_TIMEOUT(canvas->getCaptionText(Kind::Working), QStringLiteral("Working image of the last recognition, preprocessed with the current settings, 417 × 208 pixels"), timeout());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasSkewInfoBar()
{
    // Frame convert-ocr-skewed (117): the skew the analysis found is said under the page while the working image is
    // not straightened - "Page 1 is skewed by 1.8°. Turn on Settings › Image › Straighten skewed pages …"; below
    // the bound of the row detail (0.5°) and with the straightening on, there is no bar. The sentence without Prepare
    // Scanned Pages: the released tool is taken out for the row (the sentence with it: canvasSkewNamesPrepareScans)
    AppToolShellFixture fixture;
    auto restore = qScopeGuard([]() { pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(true); });
    pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(false);
    QVERIFY(!pdf::PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered());
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    PDFOCRDocumentState* state = workspace->getState();
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.preprocessing.deskew = false;
    state->getSession()->setConfiguration(configuration);
    QVERIFY(canvas->getInfoText().isEmpty());

    // The page without a bar: centered in the view
    const QRectF paneWithoutBar = canvas->getPaneRect(Kind::Original);

    // The skew of the pass (its data of the revision), told by the pass (pageReady)
    pdf::PDFOCRPagePassData* passData = state->getRevisionData<pdf::PDFOCRPagePassData>(state->getRevision());
    QVERIFY(passData);
    passData->skewAngles[0] = -1.8;
    Q_EMIT workspace->getPagePass()->pageReady(0);
    AppToolShellFixture::settle();
    QCOMPARE(canvas->getInfoText(), QStringLiteral("Page 1 is skewed by 1.8°. Turn on Settings › Image › Straighten skewed pages to straighten the working image."));

    // The bar lies under the page (its text is ink); the page and the bar are centered together
    const QRectF paneWithBar = canvas->getPaneRect(Kind::Original);
    QVERIFY(paneWithBar.top() < paneWithoutBar.top());
    const QRect barArea(int(paneWithBar.left()) + 10, int(paneWithBar.bottom()) + PDFAppOcrCanvasPart::INFO_GAP + 2, int(paneWithBar.width()) - 20, 30);
    QVERIFY(countPixels(canvas->getCanvasView()->grab().toImage(), barArea, isDark) > 20);

    // The straightening on: no bar - the layout follows the change of the settings at once
    configuration.preprocessing.deskew = true;
    state->getSession()->setConfiguration(configuration);
    QVERIFY(canvas->getInfoText().isEmpty());
    QCOMPARE(canvas->getPaneRect(Kind::Original), paneWithoutBar);

    // The straightening off again: the bar again
    configuration.preprocessing.deskew = false;
    state->getSession()->setConfiguration(configuration);
    QVERIFY(!canvas->getInfoText().isEmpty());
    QCOMPARE(canvas->getPaneRect(Kind::Original), paneWithBar);
    QVERIFY(countPixels(canvas->getCanvasView()->grab().toImage(), barArea, isDark) > 20);

    // A skew below the bound of the detail of the row says nothing
    passData = state->getRevisionData<pdf::PDFOCRPagePassData>(state->getRevision());
    passData->skewAngles[0] = 0.4;
    QVERIFY(canvas->getInfoText().isEmpty());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasSkewNamesPrepareScans()
{
    // Frame 117 (stage O5 + O6 + O8, WIRE): with its part registered and while Prepare Scanned Pages exists, the bar of a
    // skewed page names the other tool - "…to straighten the working image; to straighten the visible page permanently,
    // run Prepare Scanned Pages before the recognition." (the name only, no link); without the tool the sentence of O2
    const bool wasRegistered = pdf::PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered();
    auto restore = qScopeGuard([wasRegistered]() { pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(wasRegistered); });
    pdf::PDFAppOcrSkewHint::registerPart();
    QVERIFY(pdf::PDFAppOcrSkewHint::isRegistered());

    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    PDFOCRDocumentState* state = workspace->getState();
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.preprocessing.deskew = false;
    state->getSession()->setConfiguration(configuration);
    pdf::PDFOCRPagePassData* passData = state->getRevisionData<pdf::PDFOCRPagePassData>(state->getRevision());
    QVERIFY(passData);
    passData->skewAngles[0] = 1.84;
    Q_EMIT workspace->getPagePass()->pageReady(0);
    AppToolShellFixture::settle();

    pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(true);
    QCOMPARE(canvas->getInfoText(), QStringLiteral("Page 1 is skewed by 1.8°. Turn on Settings › Image › Straighten skewed pages to straighten the working image; to straighten the "
                                                   "visible page permanently, run Prepare Scanned Pages before the recognition."));
    pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(false);
    QCOMPARE(canvas->getInfoText(), QStringLiteral("Page 1 is skewed by 1.8°. Turn on Settings › Image › Straighten skewed pages to straighten the working image."));

    // The text alone: the page number from 1, the absolute value with one decimal; nothing for a value that is no number
    pdf::PDFAppToolGUIPrepareScans::registerPrepareScansTools(true);
    QCOMPARE(pdf::PDFAppOcrSkewHint::getInfoText(9, -1.8), QStringLiteral("Page 10 is skewed by 1.8°. Turn on Settings › Image › Straighten skewed pages to straighten the working "
                                                                          "image; to straighten the visible page permanently, run Prepare Scanned Pages before the recognition."));
    QVERIFY(pdf::PDFAppOcrSkewHint::getInfoText(0, std::numeric_limits<double>::quiet_NaN()).isEmpty());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasZoomAtPointer()
{
    // Ctrl+wheel zooms at the pointer: the point of the page under the pointer stays under it
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    canvas->setZoom(4.0);
    QScrollArea* area = canvas->getScrollArea();

    const QPoint viewportPosition(600, 200);
    const QPointF viewPoint = QPointF(viewportPosition) + QPointF(area->horizontalScrollBar()->value(), area->verticalScrollBar()->value());
    const QPointF pagePoint = canvas->getPageToView(Kind::Original)->inverted().map(viewPoint);

    const QPoint position = canvas->getCanvasView()->mapFrom(area->viewport(), viewportPosition);
    QWheelEvent wheel(position, canvas->getCanvasView()->mapToGlobal(position), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(canvas->getCanvasView(), &wheel);
    QVERIFY(qAbs(canvas->getZoom() - 4.0 * PDFAppOcrCanvasPart::ZOOM_STEP) < 1e-6);

    const QPointF newViewPoint = QPointF(viewportPosition) + QPointF(area->horizontalScrollBar()->value(), area->verticalScrollBar()->value());
    const QPointF newPagePoint = canvas->getPageToView(Kind::Original)->inverted().map(newViewPoint);
    QVERIFY2(QLineF(pagePoint, newPagePoint).length() < 1.0, qPrintable(QStringLiteral("%1 %2 -> %3 %4").arg(pagePoint.x()).arg(pagePoint.y()).arg(newPagePoint.x()).arg(newPagePoint.y())));

    // Without Ctrl the wheel scrolls, the zoom stays
    const qreal zoom = canvas->getZoom();
    QWheelEvent scroll(position, canvas->getCanvasView()->mapToGlobal(position), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(canvas->getCanvasView(), &scroll);
    QCOMPARE(canvas->getZoom(), zoom);

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasMarksAtPlaces_data()
{
    QTest::addColumn<bool>("isRotated");
    QTest::addColumn<double>("zoom");      // 0 = Fit

    QTest::newRow("fit") << false << 0.0;
    QTest::newRow("200 %") << false << 2.0;
    QTest::newRow("rotated, fit") << true << 0.0;
    QTest::newRow("rotated, 300 %") << true << 3.0;
}

void AppToolOcrCanvasTest::canvasMarksAtPlaces()
{
    QFETCH(bool, isRotated);
    QFETCH(double, zoom);

    // Frame convert-ocr-done: a word to review has the amber box, a corrected word the blue underline, a word that is not
    // text the gray cross, a confirmed word nothing. The words lie at their places of the page in each zoom and on a page
    // with /Rotate 90 and a crop box (hand mapping: the canonical point (x, y) of the crop box (50, 50) - (250, 150) is at
    // ((y - 50) * s, (x - 50) * s) of the turned page)
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, isRotated ? createRotatedDocument() : createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    const QPointF offset = isRotated ? QPointF(50, 50) : QPointF(0, 0);
    const QRectF review(QPointF(10, 80) + offset, QSizeF(40, 10));
    const QRectF corrected(QPointF(60, 80) + offset, QSizeF(40, 10));
    const QRectF notText(QPointF(110, 80) + offset, QSizeF(40, 10));
    const QRectF confirmed(QPointF(160, 80) + offset, QSizeF(30, 10));
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), createResult(0, {
        createWord(1, review, 30.0, pdf::PDFOCRReviewState::Unreviewed),
        createWord(2, corrected, 30.0, pdf::PDFOCRReviewState::Modified),
        createWord(3, notText, 30.0, pdf::PDFOCRReviewState::Discarded),
        createWord(4, confirmed, 99.0, pdf::PDFOCRReviewState::Confirmed) })));
    if (zoom > 0.0)
    {
        canvas->setZoom(zoom);
    }
    QVERIFY(waitForCanvas(canvas));

    const QImage grab = canvas->getCanvasView()->grab().toImage();
    QCOMPARE(canvas->getMarkedWordCount(), 3);
    const QRectF pane = canvas->getPaneRect(Kind::Original);

    // The rectangle of a word in the view by the hand mapping; the turned page is 100 x 200 points
    if (isRotated)
    {
        QVERIFY2(qAbs(pane.height() / 200.0 - pane.width() / 100.0) < 1e-3, "the turned page keeps its shape");
    }
    const auto toView = [&](const QRectF& rect) -> QRectF
    {
        if (!isRotated)
        {
            return mapUnrotated(pane, rect);
        }
        const qreal s = pane.width() / 100.0;
        return QRectF(pane.left() + (rect.top() - 50.0) * s, pane.top() + (rect.left() - 50.0) * s, rect.height() * s, rect.width() * s);
    };

    // The box of the word to review: amber at its edges, none far from it
    const QRect reviewRect = toView(review).toAlignedRect();
    QVERIFY(countPixels(grab, reviewRect.adjusted(-2, -2, 2, 2), isAmber) > 10);
    QCOMPARE(countPixels(grab, reviewRect.adjusted(-2, -2, 2, 2).translated(0, -reviewRect.height() - 30), isAmber), 0);

    // The corrected word: blue at its bottom edge (its baseline: the bottom of the page rectangle); unrotated only, the
    // turned baseline is the leading edge
    const QRect correctedRect = toView(corrected).toAlignedRect();
    QVERIFY(countPixels(grab, correctedRect.adjusted(-4, -4, 4, 4), isBlue) > 5);
    if (!isRotated)
    {
        QVERIFY(countPixels(grab, QRect(correctedRect.left() + 8, correctedRect.bottom() - 1, correctedRect.width() - 16, 5), isBlue) > 5);
    }

    // Not text: the crossing lines through its middle are ink
    const QRect notTextRect = toView(notText).toAlignedRect();
    QVERIFY(countPixels(grab, QRect(notTextRect.center() - QPoint(2, 2), QSize(5, 5)), isInk) > 0);
    QCOMPARE(countPixels(grab, notTextRect, isAmber), 0);

    // The confirmed word: no mark without "Outline all words"
    const QRect confirmedRect = toView(confirmed).toAlignedRect();
    QCOMPARE(countPixels(grab, confirmedRect.adjusted(-3, -3, 3, 3), isInk), 0);

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasMarksOptions()
{
    // "Outline all words" draws a thin outline of every word (confirmed green); "Mark words to review" off drops the box
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    const QRectF review(10, 80, 40, 10);
    const QRectF confirmed(160, 80, 30, 10);
    const QRectF plain(60, 80, 40, 10);
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), createResult(0, {
        createWord(1, review, 30.0, pdf::PDFOCRReviewState::Unreviewed),
        createWord(2, plain, 95.0, pdf::PDFOCRReviewState::Unreviewed),
        createWord(4, confirmed, 99.0, pdf::PDFOCRReviewState::Confirmed) })));
    QVERIFY(waitForCanvas(canvas));
    PDFAppOcrViewOptions* options = PDFAppOcrViewOptions::get(workspace);
    const QRectF pane = canvas->getPaneRect(Kind::Original);

    QImage grab = canvas->getCanvasView()->grab().toImage();
    QCOMPARE(canvas->getMarkedWordCount(), 1);
    QCOMPARE(countPixels(grab, mapUnrotated(pane, plain).toAlignedRect().adjusted(-2, -2, 2, 2), isInk), 0);

    options->setOutlineAllWords(true);
    grab = canvas->getCanvasView()->grab().toImage();
    QCOMPARE(canvas->getMarkedWordCount(), 3);
    QVERIFY(countPixels(grab, mapUnrotated(pane, confirmed).toAlignedRect().adjusted(-2, -2, 2, 2), isGreen) > 10);
    QVERIFY(countPixels(grab, mapUnrotated(pane, plain).toAlignedRect().adjusted(-2, -2, 2, 2), isInk) > 10);
    QVERIFY(countPixels(grab, mapUnrotated(pane, review).toAlignedRect().adjusted(-2, -2, 2, 2), isAmber) > 10);

    options->setOutlineAllWords(false);
    options->setMarkWordsToReview(false);
    grab = canvas->getCanvasView()->grab().toImage();
    QCOMPARE(canvas->getMarkedWordCount(), 0);
    QCOMPARE(countPixels(grab, mapUnrotated(pane, review).toAlignedRect().adjusted(-2, -2, 2, 2), isAmber), 0);

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasInfoBar()
{
    // Frame convert-ocr-page-no-text: a page without text, which is not empty, has the info bar under the page
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    QVERIFY(canvas->getInfoText().isEmpty());

    PDFOCRPageResult result = createResult(0, { });
    result.analysis.contentClass = pdf::PDFOCRPageContentClass::Image;
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), result));
    QCOMPARE(canvas->getInfoText(), QStringLiteral("Page 1: no text was found, although the page is not empty. Try a different resolution, language or layout, or turn off Detect blank pages."));

    // The bar lies under the page (its text is ink)
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    const QImage grab = canvas->getCanvasView()->grab().toImage();
    QVERIFY(countPixels(grab, QRect(int(pane.left()) + 10, int(pane.bottom()) + PDFAppOcrCanvasPart::INFO_GAP + 2, int(pane.width()) - 20, 30), isDark) > 20);

    // An empty page has no bar
    result.analysis.contentClass = pdf::PDFOCRPageContentClass::Empty;
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), result));
    QVERIFY(canvas->getInfoText().isEmpty());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasPageAndRevision()
{
    // Another page: the canvas asks for its image and never shows the image of the old page; a new version of the
    // document: the images of the old revision are gone and asked again
    AppToolShellFixture fixture;
    const PDFDocumentPointer document = createDocument(2);
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, document);
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    const QPoint rightHalf = mapUnrotated(pane, QRectF(140, 40, 20, 20)).center().toPoint();
    QVERIFY(!isDark(canvas->getCanvasView()->grab().toImage().pixel(rightHalf)));

    workspace->setCurrentPage(1);
    QCOMPARE(canvas->getShownPage(), PDFInteger(1));
    QVERIFY(canvas->isBusy());
    QCOMPARE(canvas->getImages(Kind::Original)->getPendingRequest()->pageIndex, PDFInteger(1));
    QVERIFY(canvas->accessibleDescription().contains(QStringLiteral("rendering")));
    QVERIFY(waitForCanvas(canvas));
    QImage grab = canvas->getCanvasView()->grab().toImage();
    QVERIFY(isDark(grab.pixel(mapUnrotated(pane, QRectF(20, 40, 20, 20)).center().toPoint())));
    QVERIFY(!isDark(grab.pixel(rightHalf)));

    const quint64 revision = workspace->getState()->getRevision();
    QVERIFY(workspace->setDocument(createDocument(2), 2, QString(), pdf::PDFDocumentToolRenderContext()));
    QVERIFY(workspace->getState()->getRevision() != revision);
    QVERIFY(canvas->isBusy());
    QVERIFY(waitForCanvas(canvas));
    QCOMPARE(canvas->getImages(Kind::Original)->getImage().revision, workspace->getState()->getRevision());

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasContextMenu()
{
    // The page row menu on the canvas (PDFAppOcrMenuPoint::PageRow): the point under the pointer goes through the hit test
    // of the arbiter in the page space; the menu carries the page
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(2));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, std::make_shared<AppToolOcrCanvasTestMenu>());
    AppToolOcrCanvasTestHits hits;
    workspace->getArbiter()->setHitProvider(pdf::PDFAppOcrHitKind::Word, &hits);

    const QRectF pane = canvas->getPaneRect(Kind::Original);
    const QPoint position = mapUnrotated(pane, QRectF(99, 49, 2, 2)).center().toPoint();
    QContextMenuEvent event(QContextMenuEvent::Mouse, position, canvas->getCanvasView()->mapToGlobal(position));
    QCoreApplication::sendEvent(canvas->getCanvasView(), &event);

    QCOMPARE(int(hits.points.size()), 1);
    QVERIFY2(QLineF(hits.points.front(), QPointF(100, 50)).length() < 1.0, qPrintable(QStringLiteral("%1 %2").arg(hits.points.front().x()).arg(hits.points.front().y())));
    QPointer<QMenu> menu = workspace->getMenu();
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), 1);
    QCOMPARE(menu->actions().constFirst()->text(), QStringLiteral("page0"));

    // Outside of the page: the menu of the shown page, no hit test
    workspace->setCurrentPage(1);
    QContextMenuEvent outside(QContextMenuEvent::Mouse, QPoint(3, 3), canvas->getCanvasView()->mapToGlobal(QPoint(3, 3)));
    QCoreApplication::sendEvent(canvas->getCanvasView(), &outside);
    QCOMPARE(int(hits.points.size()), 1);
    QVERIFY(workspace->getMenu());
    QCOMPARE(workspace->getMenu()->actions().constFirst()->text(), QStringLiteral("page1"));

    workspace->getArbiter()->removeHitProvider(&hits);
    workspace->closeMenu();
    AppToolShellFixture::settle();
    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::canvasAccessibility()
{
    // The canvas is the accessible source of the page: one object (the page with its view); the name says which page, the
    // description which view
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(2));
    PDFAppOcrCanvasPart* canvas = createCanvas(workspace, QSize(800, 600));
    QVERIFY(waitForCanvas(canvas));

    QCOMPARE(canvas->accessibleName(), QStringLiteral("Page 1 of 2"));
    QCOMPARE(canvas->accessibleDescription(), QStringLiteral("Original page"));
    QCOMPARE(canvas->getCanvasView()->accessibleName(), QStringLiteral("Page 1 of 2"));
    QCOMPARE(canvas->getObjectCount(0), 1);
    QCOMPARE(canvas->getObjectCount(1), 0);
    const pdf::PDFAppOcrAccessibleObject object = canvas->getObject(0, 0);
    QCOMPARE(object.kind, pdf::PDFAppOcrHitKind::None);
    QCOMPARE(object.name, QStringLiteral("Page 1"));
    QCOMPARE(object.description, QStringLiteral("Original page"));
    QCOMPARE(object.pageRect, QRectF(0, 0, 200, 100));
    QCOMPARE(canvas->getObject(0, 1).name, QString());

    PDFAppOcrViewOptions::get(workspace)->setView(PDFAppOcrPageView::Working);
    QVERIFY(waitForCanvas(canvas));
    QCOMPARE(canvas->accessibleDescription(), QStringLiteral("Preview of the current settings, 833 × 417 pixels"));

    workspace->setCurrentPage(1);
    QCOMPARE(canvas->accessibleName(), QStringLiteral("Page 2 of 2"));
    QCOMPARE(canvas->getObjectCount(1), 1);
    QCOMPARE(canvas->getObjectCount(0), 0);

    AppToolShellFixture::deleteNow(canvas);
    AppToolShellFixture::deleteNow(workspace);
}

// -------------------------------------------------------------------------
// The View menu
// -------------------------------------------------------------------------

void AppToolOcrCanvasTest::viewPanelRowsAndOptions()
{
    // Frame convert-ocr-menus-view: Original page checked, Mark words to review checked, Outline all words not; Show regions
    // is hidden until stage O4; a click changes the options of the open tool and the rows follow the options
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    PDFAppOcrViewOptions* options = PDFAppOcrViewOptions::get(workspace);
    QCOMPARE(PDFAppOcrViewOptions::get(workspace), options);
    QToolButton* button = new QToolButton(nullptr);
    pdf::PDFAppOcrViewPanel* panel = new pdf::PDFAppOcrViewPanel(options, nullptr, button);

    QVERIFY(panel->getViewRow(PDFAppOcrPageView::Original)->isChecked());
    QVERIFY(!panel->getViewRow(PDFAppOcrPageView::Working)->isChecked());
    QVERIFY(!panel->getViewRow(PDFAppOcrPageView::SideBySide)->isChecked());
    QVERIFY(panel->getMarkWordsRow()->isChecked());
    QVERIFY(!panel->getOutlineWordsRow()->isChecked());
    QVERIFY(panel->getShowRegionsRow()->isHidden());
    QCOMPARE(panel->getViewRow(PDFAppOcrPageView::Working)->getTitle(), QStringLiteral("Working image"));
    QCOMPARE(panel->getViewRow(PDFAppOcrPageView::Working)->getDescription(), QStringLiteral("Image the engine recognizes, after preprocessing"));

    // The legend of O2: the nine rows of the frame without the selection (O3) and the two of the regions (O4)
    QCOMPARE(panel->getLegend()->getItems(), std::vector<pdf::PDFAppOcrLegendItem>({ pdf::PDFAppOcrLegendItem::WordToReview,
                                                                                     pdf::PDFAppOcrLegendItem::MustReview,
                                                                                     pdf::PDFAppOcrLegendItem::CorrectedWord,
                                                                                     pdf::PDFAppOcrLegendItem::NotInDictionary,
                                                                                     pdf::PDFAppOcrLegendItem::NotText,
                                                                                     pdf::PDFAppOcrLegendItem::ConfirmedWord }));

    panel->getViewRow(PDFAppOcrPageView::SideBySide)->click();
    QCOMPARE(options->getView(), PDFAppOcrPageView::SideBySide);
    QVERIFY(panel->getViewRow(PDFAppOcrPageView::SideBySide)->isChecked());
    QVERIFY(!panel->getViewRow(PDFAppOcrPageView::Original)->isChecked());

    // A click on the chosen view keeps it
    panel->getViewRow(PDFAppOcrPageView::SideBySide)->click();
    QCOMPARE(options->getView(), PDFAppOcrPageView::SideBySide);
    QVERIFY(panel->getViewRow(PDFAppOcrPageView::SideBySide)->isChecked());

    panel->getMarkWordsRow()->click();
    QVERIFY(!options->isMarkWordsToReview());
    QVERIFY(!panel->getMarkWordsRow()->isChecked());
    panel->getOutlineWordsRow()->click();
    QVERIFY(options->isOutlineAllWords());

    // The options changed elsewhere (another toolbar built again): the rows follow
    options->setView(PDFAppOcrPageView::Working);
    options->setMarkWordsToReview(true);
    QVERIFY(panel->getViewRow(PDFAppOcrPageView::Working)->isChecked());
    QVERIFY(panel->getMarkWordsRow()->isChecked());

    // With the stages O3 and O4 built the legend and the rows have them
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RegionsMenu, true);
    pdf::PDFAppOcrViewPanel* later = new pdf::PDFAppOcrViewPanel(options, nullptr, button);
    QCOMPARE(int(later->getLegend()->getItems().size()), 9);
    QVERIFY(!later->getShowRegionsRow()->isHidden());

    AppToolShellFixture::deleteNow(button);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::viewLegendRightToLeft()
{
    // The swatch is at the leading side of its row: at the left in left-to-right, at the right in right-to-left
    pdf::PDFAppOcrViewLegend legend(nullptr);
    legend.resize(288, legend.sizeHint().height());
    QCOMPARE(legend.getItems().front(), pdf::PDFAppOcrLegendItem::WordToReview);
    QCOMPARE(legend.getSwatchRect(0).left(), qreal(pdf::PDFAppOcrViewLegend::SIDE_PADDING));

    QImage image = legend.grab().toImage();
    const QRect firstRow(0, 0, legend.width(), pdf::PDFAppOcrViewLegend::ROW_HEIGHT);
    QVERIFY(countPixels(image, firstRow.adjusted(0, 0, -(legend.width() - 50), 0), isAmber) > 10);
    QCOMPARE(countPixels(image, firstRow.adjusted(legend.width() - 50, 0, 0, 0), isAmber), 0);

    legend.setLayoutDirection(Qt::RightToLeft);
    QCOMPARE(legend.getSwatchRect(0).right(), qreal(legend.width() - pdf::PDFAppOcrViewLegend::SIDE_PADDING));
    image = legend.grab().toImage();
    QVERIFY(countPixels(image, firstRow.adjusted(legend.width() - 50, 0, 0, 0), isAmber) > 10);
    QCOMPARE(countPixels(image, firstRow.adjusted(0, 0, -(legend.width() - 50), 0), isAmber), 0);

    // The panel (a popup window) takes the direction of the application, its legend follows it
    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace* workspace = createWorkspace(fixture, createDocument(1));
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    auto restore = qScopeGuard([]() { QGuiApplication::setLayoutDirection(Qt::LeftToRight); });
    QToolButton* button = new QToolButton(nullptr);
    pdf::PDFAppOcrViewPanel* panel = new pdf::PDFAppOcrViewPanel(PDFAppOcrViewOptions::get(workspace), nullptr, button);
    pdf::PDFAppOcrViewLegend* panelLegend = panel->getLegend();
    QCOMPARE(panelLegend->layoutDirection(), Qt::RightToLeft);
    panelLegend->resize(288, panelLegend->sizeHint().height());
    QCOMPARE(panelLegend->getSwatchRect(0).right(), qreal(288 - pdf::PDFAppOcrViewLegend::SIDE_PADDING));
    AppToolShellFixture::deleteNow(button);
    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrCanvasTest::viewMenuInTheTool()
{
    // The open tool: the canvas of the tool replaces the view of the tab (CanvasImages built), the View button of the
    // toolbar is shown and opens its panel without a nested event loop; the status shows "Page 1 of 3". The tool with all
    // of its parts, as the application registers it (init has cleared them)
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    AppToolShellFixture fixture;
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    AppToolShellFixture::settle();
    pdf::PDFAppDocumentTab* tab = fixture.open(AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Scan.pdf"), 3));
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    AppToolShellFixture::settle();
    pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    QVERIFY(shell);
    AppToolShellFixture::settle();
    pdf::PDFAppToolGUIOcr* gui = qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI());
    QVERIFY(gui);

    PDFAppOcrCanvasPart* canvas = gui->getCanvasPart();
    QVERIFY(canvas);
    QVERIFY(canvas->isVisible());
    QVERIFY(waitForCanvas(canvas));
    QCOMPARE(gui->getOwnTabPageText(), QStringLiteral("Page 1 of 3"));

    QToolButton* button = gui->getToolbarPart() ? gui->getToolbarPart()->getButton(PDFAppOcrFeature::ViewMenu) : nullptr;
    QVERIFY(button);
    QVERIFY(!button->isHidden());
    pdf::PDFAppOcrViewPanel* panel = pdf::PDFAppOcrViewMenuContribution::getPanel(button);
    QVERIFY(panel);
    QCOMPARE(gui->getToolbar()->openPanel(button), static_cast<pdf::PDFAppToolPanelPopup*>(panel));
    QVERIFY(panel->isVisible());

    // The panel and the canvas share the options of the open tool
    panel->getViewRow(PDFAppOcrPageView::Working)->click();
    QCOMPARE(canvas->getView(), PDFAppOcrPageView::Working);
    QVERIFY(waitForCanvas(canvas));
}

void AppToolOcrCanvasTest::rowMenuRefusalInTheTool()
{
    // "Recognize this page" of the row menu while the plan refuses (no language checked, frame 5): the refusal is told
    // as the confirm button tells it - a transient message in the status bar of the tool, not silence. The tool with all
    // of its parts, as the application registers it (init has cleared them)
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    AppToolShellFixture fixture;
    const std::shared_ptr<pdf::PDFOCRTestEngineFactory> engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);
    auto restore = qScopeGuard([]() { pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER)); });
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    AppToolShellFixture::settle();
    pdf::PDFAppDocumentTab* tab = fixture.open(AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Scan.pdf"), 3));
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    AppToolShellFixture::settle();
    pdf::PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    QVERIFY(shell);
    AppToolShellFixture::settle();
    pdf::PDFAppToolGUIOcr* gui = qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI());
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(workspace);

    // The test engine, no language
    pdf::PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages.clear();
    workspace->getState()->getSession()->setConfiguration(configuration);
    workspace->updateEngine();
    AppToolShellFixture::settle();
    QVERIFY(workspace->isEngineAvailable());

    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 0;
    QPointer<QMenu> menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::PageRow, target, QPoint(10, 10), gui->getPageListPart());
    QVERIFY(menu);
    QAction* recognize = menu->findChild<QAction*>(QStringLiteral("ocrPageRecognize"));
    QVERIFY(recognize);
    QVERIFY(recognize->isEnabled());
    recognize->trigger();
    menu->close();
    QCoreApplication::processEvents();

    // Refused with the reason of the plan, which the status bar shows; nothing runs
    pdf::PDFAppOcrPageCommands* commands = pdf::PDFAppOcrPageCommands::get(workspace);
    QVERIFY(commands);
    QCOMPARE(commands->getLastOutcome().status, pdf::PDFOCRPartStatus::Refused);
    QVERIFY(!commands->getLastOutcome().reason.isEmpty());
    QCOMPARE(pdf::PDFAppOcrPageCommands::getHost(workspace), gui->getHost());
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), commands->getLastOutcome().reason);
    QVERIFY(!workspace->getRun()->isRunning());
    AppToolShellFixture::settle();
}

// -------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------

void AppToolOcrCanvasTest::deletionOrder_data()
{
    QTest::addColumn<int>("first");    // 0 the part, 1 the panel, 2 the workspace

    QTest::newRow("the part first") << 0;
    QTest::newRow("the panel first") << 1;
    QTest::newRow("the workspace first") << 2;
}

void AppToolOcrCanvasTest::deletionOrder()
{
    QFETCH(int, first);

    // The part, the panel of the View menu and the workspace (with its state and options) are deleted in every order while
    // images are computed; each of them holds the others by QPointer and connects them with a context
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppOcrWorkspace> workspace = createWorkspace(fixture, createDocument(2));
    QPointer<PDFAppOcrCanvasPart> canvas = createCanvas(workspace, QSize(400, 300));
    PDFAppOcrViewOptions::get(workspace)->setView(PDFAppOcrPageView::SideBySide);
    QPointer<QToolButton> button = new QToolButton(nullptr);
    QPointer<pdf::PDFAppOcrViewPanel> panel = new pdf::PDFAppOcrViewPanel(PDFAppOcrViewOptions::get(workspace), nullptr, button);
    QVERIFY(canvas->isBusy());

    switch (first)
    {
        case 0:
            QVERIFY(pdf::PDFDeferredDeletion::isRetired(canvas) == false);
            fixture.retire(canvas);
            AppToolShellFixture::settle();
            QVERIFY(!canvas);
            PDFAppOcrViewOptions::get(workspace)->setView(PDFAppOcrPageView::Original);
            QVERIFY(panel->getViewRow(PDFAppOcrPageView::Original)->isChecked());
            AppToolShellFixture::deleteNow(button.data());
            AppToolShellFixture::deleteNow(workspace.data());
            break;

        case 1:
            AppToolShellFixture::deleteNow(button.data());
            QVERIFY(!panel);
            PDFAppOcrViewOptions::get(workspace)->setView(PDFAppOcrPageView::Original);
            QCOMPARE(canvas->getView(), PDFAppOcrPageView::Original);
            AppToolShellFixture::deleteNow(workspace.data());
            QVERIFY(canvas);
            canvas->getCanvasView()->grab();
            fixture.retire(canvas);
            break;

        case 2:
        {
            AppToolShellFixture::deleteNow(workspace.data());
            QVERIFY(!workspace);
            QCOMPARE(canvas->getShownPage(), PDFInteger(-1));
            QCOMPARE(canvas->getView(), PDFAppOcrPageView::Original);
            canvas->getCanvasView()->grab();
            panel->getViewRow(PDFAppOcrPageView::Working)->click();
            QCOMPARE(canvas->getImages(Kind::Original)->request(PDFOCRCanvasImageRequest{ 0, Kind::Original, QSize(10, 10) }).status, pdf::PDFOCRPartStatus::Refused);
            AppToolShellFixture::deleteNow(button.data());
            fixture.retire(canvas);
            break;
        }

        default:
            QFAIL("unknown order");
    }

    AppToolShellFixture::settle();
    QVERIFY(!canvas);
    QVERIFY(!panel);
    QVERIFY(!workspace);
}

// -------------------------------------------------------------------------
// The snippets of the canvas images (stage O3, B3 / B7)
// -------------------------------------------------------------------------

PDFOCRCanvasImage AppToolOcrCanvasTest::createSnippetSource(PDFInteger pageIndex, quint64 revision, qreal scale)
{
    // The page 200 x 100 points at scale pixels per point: x' = s x, y' = 100 s - s y (the y axis of the page up)
    PDFOCRCanvasImage image;
    image.outcome = pdf::PDFOCRPartOutcome::done();
    image.revision = revision;
    image.request.pageIndex = pageIndex;
    image.image = QImage(qRound(200.0 * scale), qRound(100.0 * scale), QImage::Format_RGB32);
    image.image.fill(Qt::white);
    image.pageToImage = QTransform(scale, 0.0, 0.0, -scale, 0.0, 100.0 * scale);
    image.fullSize = image.image.size();
    return image;
}

void AppToolOcrCanvasTest::snippetAnswersItsRequest()
{
    // The area (20, 60) 40 x 10 points of an image at 2 pixels per point is the image rectangle x 40 .. 120, y 200 - 140
    // = 60 .. 80: a snippet of 80 x 20 pixels (the asked 100 x 50 is larger: never enlarged); the mark (30, 62) 20 x 6
    // is x 60 .. 100, y 64 .. 76 of the image, (20, 4) 40 x 12 of the snippet - black there in the source, so in the
    // snippet too
    PDFOCRCanvasImage source = createSnippetSource(0, 5, 2.0);
    {
        QPainter painter(&source.image);
        painter.fillRect(QRect(60, 64, 40, 12), Qt::black);
    }
    pdf::PDFOCRCanvasSnippets snippets(nullptr);
    QSignalSpy ready(&snippets, &pdf::PDFOCRCanvasSnippets::snippetReady);
    pdf::PDFOCRCanvasSnippetRequest request;
    request.key = 1;
    request.pageIndex = 0;
    request.revision = 5;
    request.pageRect = QRectF(20, 60, 40, 10);
    request.markRect = QRectF(30, 62, 20, 6);
    request.maximumSize = QSize(100, 50);

    pdf::PDFOCRCanvasSnippetRequest empty = request;
    empty.pageRect = QRectF();
    QCOMPARE(snippets.request(empty).status, pdf::PDFOCRPartStatus::Refused);
    QVERIFY(!snippets.getPendingRequest());

    QVERIFY(snippets.request(request).isDone());
    QVERIFY(snippets.getPendingRequest());
    QVERIFY(snippets.getSnippet().image.isNull());
    QVERIFY(snippets.offer(source));
    QCOMPARE(ready.count(), 1);
    QCOMPARE(snippets.getAnsweredCount(), 1);
    QVERIFY(!snippets.getPendingRequest());
    const pdf::PDFOCRCanvasSnippet& snippet = snippets.getSnippet();
    QCOMPARE(snippet.request.key, quint64(1));
    QCOMPARE(snippet.image.size(), QSize(80, 20));
    QCOMPARE(snippet.markRect, QRectF(20, 4, 40, 12));
    QCOMPARE(qGray(snippet.image.pixel(40, 10)), 0);
    QCOMPARE(qGray(snippet.image.pixel(5, 2)), 255);

    // The same request again: the answer stays, nothing waits
    QVERIFY(snippets.request(request).isDone());
    QVERIFY(!snippets.getPendingRequest());
    QCOMPARE(snippets.getSnippet().image.size(), QSize(80, 20));

    // Another word (key): the snippet goes until its own answer (the placeholder)
    request.key = 2;
    QVERIFY(snippets.request(request).isDone());
    QVERIFY(snippets.getSnippet().image.isNull());
}

void AppToolOcrCanvasTest::snippetNewestRequestWins()
{
    // A request of page 1 supersedes the waiting one of page 0: an image of page 0 answers nothing, the image of page 1
    // answers the newest (once); the superseded request is never answered
    pdf::PDFOCRCanvasSnippets snippets(nullptr);
    QSignalSpy ready(&snippets, &pdf::PDFOCRCanvasSnippets::snippetReady);
    pdf::PDFOCRCanvasSnippetRequest first;
    first.key = 1;
    first.pageIndex = 0;
    first.revision = 5;
    first.pageRect = QRectF(20, 60, 40, 10);
    first.maximumSize = QSize(100, 50);
    pdf::PDFOCRCanvasSnippetRequest second = first;
    second.key = 2;
    second.pageIndex = 1;

    QVERIFY(snippets.request(first).isDone());
    QVERIFY(snippets.request(second).isDone());
    QVERIFY(!snippets.offer(createSnippetSource(0, 5, 2.0)));
    QCOMPARE(ready.count(), 0);
    QVERIFY(snippets.offer(createSnippetSource(1, 5, 2.0)));
    QCOMPARE(ready.count(), 1);
    QCOMPARE(snippets.getSnippet().request.key, quint64(2));
    QVERIFY(!snippets.offer(createSnippetSource(0, 5, 2.0)));
    QCOMPARE(snippets.getAnsweredCount(), 1);
}

void AppToolOcrCanvasTest::snippetIgnoresLateImages()
{
    // An image of another revision or a failed image does not answer: the request keeps waiting with no snippet; the
    // done image of its revision answers it
    pdf::PDFOCRCanvasSnippets snippets(nullptr);
    pdf::PDFOCRCanvasSnippetRequest request;
    request.key = 3;
    request.pageIndex = 0;
    request.revision = 6;
    request.pageRect = QRectF(20, 60, 40, 10);
    request.maximumSize = QSize(100, 50);
    QVERIFY(snippets.request(request).isDone());

    QVERIFY(!snippets.offer(createSnippetSource(0, 5, 2.0)));
    PDFOCRCanvasImage failed = createSnippetSource(0, 6, 2.0);
    failed.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("failed"));
    QVERIFY(!snippets.offer(failed));
    QVERIFY(snippets.getPendingRequest());
    QVERIFY(snippets.getSnippet().image.isNull());
    QVERIFY(snippets.offer(createSnippetSource(0, 6, 2.0)));
    QCOMPARE(snippets.getSnippet().image.size(), QSize(80, 20));

    // cancel drops the request and the snippet
    snippets.cancel();
    QVERIFY(!snippets.getPendingRequest());
    QVERIFY(snippets.getSnippet().image.isNull());
}

void AppToolOcrCanvasTest::snippetIsBounded()
{
    // The asked size: the whole page of 400 x 200 pixels asked in 100 x 100 is 100 x 50. MaximumSnippetPixels: the whole
    // page at 10 pixels per point (2 000 x 1 000) asked in 4 000 x 4 000 is scaled to at most 262 144 pixels, the shape
    // 2 : 1 kept
    pdf::PDFOCRCanvasSnippetRequest request;
    request.key = 1;
    request.pageIndex = 0;
    request.revision = 5;
    request.pageRect = QRectF(0, 0, 200, 100);
    request.maximumSize = QSize(100, 100);
    QCOMPARE(pdf::PDFOCRCanvasSnippets::cut(createSnippetSource(0, 5, 2.0), request).image.size(), QSize(100, 50));

    request.maximumSize = QSize(4000, 4000);
    const QImage image = pdf::PDFOCRCanvasSnippets::cut(createSnippetSource(0, 5, 10.0), request).image;
    const qint64 pixels = qint64(image.width()) * image.height();
    QVERIFY2(pixels <= pdf::PDFOCRCanvasSnippets::MaximumSnippetPixels, qPrintable(QString::number(pixels)));
    QVERIFY(pixels > pdf::PDFOCRCanvasSnippets::MaximumSnippetPixels * 99 / 100);
    QVERIFY(qAbs(image.width() - 2 * image.height()) <= 2);

    // An area outside of the image gives no snippet
    request.pageRect = QRectF(300, 0, 50, 50);
    QVERIFY(pdf::PDFOCRCanvasSnippets::cut(createSnippetSource(0, 5, 2.0), request).image.isNull());
}

QTEST_MAIN(AppToolOcrCanvasTest)

#include "tst_apptoolocrcanvastest.moc"
