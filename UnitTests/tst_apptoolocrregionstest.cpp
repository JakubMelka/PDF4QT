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

// Recognize Text, O4 package REGIONS: the regions on the canvas - the drawing (frames 23 - 28, 45), the hit provider
// Region in the order of the arbiter, the selection and its status (frame 24), Delete, the modes of drawing (frame
// 26), moving and resizing, the overlaps (frame 45), the dialog of a region (frames 27, 28), the panel of the button
// Regions (frame 23), the menu of a region (frame 25), Regions from blocks, the accessible regions, many regions and
// the deletion order. Expected values come from the frames (GUI_overhaul/ocr_tool/navrh.md 2.1, 2.2), the contracts
// of PDFOCRRegionEdits and hand-made pages: pages of 200 x 100 points, regions at known rectangles, the mapping of the
// view written by hand.

#include "apptoolshellfixture.h"
#include "ocraccessibilityclient.h"

#include "pdfappocraccessiblewords.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfappocrregiondialog.h"
#include "pdfappocrregionmodes.h"
#include "pdfappocrregionpanel.h"
#include "pdfappocrregions.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrwords.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrregionedits.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrruntime.h"
#include "pdfocrsession.h"
#include "pdfthemefonts.h"

#include <QAccessible>
#include <QApplication>
#include <QContextMenuEvent>
#include <QFontMetricsF>
#include <QAction>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QTransform>
#include <QVBoxLayout>
#include <QtTest>

#include <atomic>
#include <cmath>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

using namespace pdftest;
using pdf::PDFAppOcrCanvasArbiter;
using pdf::PDFAppOcrCanvasHit;
using pdf::PDFAppOcrCanvasPart;
using pdf::PDFAppOcrCanvasRegions;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFAppOcrHitKind;
using pdf::PDFAppOcrMenuTarget;
using pdf::PDFAppOcrRegionSelection;
using pdf::PDFAppOcrRegionTexts;
using pdf::PDFDocumentPointer;
using pdf::PDFInteger;
using pdf::PDFOCRPageResult;
using pdf::PDFOCRRegion;
using pdf::PDFOCRRegionEdits;
using pdf::PDFOCRRegionType;
using pdf::PDFOCRWord;
using Command = pdf::PDFAppOcrCanvasRegions::Command;
using DrawMode = pdf::PDFAppOcrRegionDrawMode;
using Kind = pdf::PDFOCRCanvasImageRequest::Kind;

class AppToolOcrRegionsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The texts and the drawing
    void texts();
    void regionsDrawn();

    // The hit test and the selection
    void hitOrderWordBeforeRegion();
    void clickSelectsRegion();
    void selectionForgotten();
    void deleteKeyRemovesRegion();

    // The modes
    void drawRegionIsOneStep();
    void drawBandRefused();
    void drawGuardBeforeMode();
    void drawEscapeWritesNothing();
    void keyboardLeftWritesNothing_data();
    void keyboardLeftWritesNothing();
    void moveRegionIsOneStep();
    void dragBackWritesNothing();
    void resizeByCorner();
    void overlapsOfThePage();

    // The dialog
    void dialogSavesRegion();
    void dialogRefusalStays();
    void dialogClosedWithoutWrite();
    void doubleClickOpensDialog();

    // The panel, the menu, the commands
    void panelRows();
    void regionMenu();
    void regionsFromBlocks();

    // Accessibility, bounds and lifetime
    void accessibleRegions();
    void manyRegions();
    void deletionOrder_data();
    void deletionOrder();

    // The fix wave of stage O4 (FX12b)
    void keyboardWalksRegions();
    void selectedMarkAndCaptions();
    void rightPressSelectsRegion();
    void replacedDialogAnswersNobody();
    void dialogLanguagesInOrder();

    // The reserve agent of stage O4 (REZ)
    void openLanguagesPanelGetsTheNames();

    // Stage O7: drawing by the keyboard (pdfappocrregionmodes.h K1 - K6)
    void keyboardStartsInTheMiddle();
    void keyboardSteps_data();
    void keyboardSteps();
    void keyboardStaysOnThePage();
    void keyboardScrollsTheCanvas();
    void keyboardRegionIsThatOfThePointer();
    void keyboardRefusedBandStays();
    void keyboardGoesBack();
    void keyboardAndPointer();
    void keyboardKeysOfOthers();
    void keyboardAnnouncements();

private:
    struct Setup;

    /// A key pressed in the view (\p isRepeat = the repeat of a held key). \returns the canvas took it
    static bool sendKey(QWidget* view, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool isRepeat = false);

    /// The corner the keyboard moves, in the view
    static QPointF getViewCorner(const Setup& setup);

    /// Pages of 200 x 100 points
    static PDFDocumentPointer createDocument(int pageCount);

    /// A region of the page space (its order is its id)
    static PDFOCRRegion createRegion(int id, const QRectF& rect, const QString& name, PDFOCRRegionType type = PDFOCRRegionType::Recognize);

    /// A word of the page space
    static PDFOCRWord createWord(int id, const QString& text, const QRectF& rect);

    /// The workspace on the document, the canvas over it (800 x 600, shown) and the parts of the packages WORDS and
    /// REGIONS made by their tool contributions
    struct Setup
    {
        QPointer<QWidget> window;
        QPointer<pdf::PDFAppOcrWorkspace> workspace;
        QPointer<PDFAppOcrCanvasPart> canvas;
        QPointer<PDFAppOcrCanvasRegions> regions;
    };
    static Setup createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document);
    static void deleteSetup(AppToolShellFixture& fixture, Setup& setup);

    /// A record of the page with the regions and the words (one block of one line; no undo step)
    static bool setRecord(Setup& setup, PDFInteger pageIndex, std::vector<PDFOCRRegion> regions, std::vector<PDFOCRWord> words = { });

    /// The regions of the page in the session
    static std::vector<PDFOCRRegion> getRegions(const Setup& setup, PDFInteger pageIndex);

    /// The rectangle of the page space in the view on an unrotated page of 200 x 100 points
    static QRectF toView(PDFAppOcrCanvasPart* canvas, const QRectF& pageRect);
    static QPoint toViewPoint(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint);

    /// Page points per pixel of the view
    static qreal getPixel(PDFAppOcrCanvasPart* canvas);

    static void sendMouse(QWidget* view, QEvent::Type type, const QPoint& point);
    static void click(QWidget* view, const QPoint& point);
    static void drag(QWidget* view, const QPoint& from, const QPoint& to);

    static bool hasLabel(const QWidget* widget, const QString& text);
    static int countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate);
    static bool isBlue(QRgb rgb) { return qBlue(rgb) - qRed(rgb) > 40; }
    static bool isRed(QRgb rgb) { return qRed(rgb) - qBlue(rgb) > 40 && qRed(rgb) - qGreen(rgb) > 40; }

    /// Two rectangles agree to \p tolerance points in each edge
    static bool isNear(const QRectF& actual, const QRectF& expected, qreal tolerance);

    static int getTimeLimit() { return 30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); }

    /// C-14: holds every thread of the global pool from its construction until release() or its end, so the first
    /// refresh of the models of a workspace made meanwhile cannot end (a dialog opens before the list knows a name).
    /// Released on every way out of a row by its destructor; release it before the workspace is deleted.
    class PoolHold
    {
    public:
        PoolHold() : m_threads(QThreadPool::globalInstance()->maxThreadCount())
        {
            for (int i = 0; i < m_threads; ++i)
            {
                pdf::PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [this]() { ++m_held; while (!m_release) { QThread::msleep(1); } });
            }
        }
        ~PoolHold() { release(); }
        PoolHold(const PoolHold&) = delete;
        PoolHold& operator=(const PoolHold&) = delete;

        bool isHeld() const { return m_held == m_threads; }
        void release() { m_release = true; QThreadPool::globalInstance()->waitForDone(); }

    private:
        const int m_threads;
        std::atomic<bool> m_release = false;
        std::atomic<int> m_held = 0;
    };

    QTemporaryDir m_temporaryDirectory;
};

void AppToolOcrRegionsTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
}

void AppToolOcrRegionsTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrRegionsTest::init()
{
    // A row has only the canvas, the regions and the review: the tools are registered before the registry is cleared, so
    // the context of the row adds no parts
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    PDFAppOcrCanvasPart::registerPart();
    pdf::PDFAppOcrCanvasWords::registerPart();
    PDFAppOcrCanvasRegions::registerPart();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RegionsMenu, true);
}

void AppToolOcrRegionsTest::cleanup()
{
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

PDFDocumentPointer AppToolOcrRegionsTest::createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, 200, 100));
    }
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

PDFOCRRegion AppToolOcrRegionsTest::createRegion(int id, const QRectF& rect, const QString& name, PDFOCRRegionType type)
{
    PDFOCRRegion region;
    region.id = id;
    region.rect = rect;
    region.name = name;
    region.type = type;
    region.order = id;
    return region;
}

PDFOCRWord AppToolOcrRegionsTest::createWord(int id, const QString& text, const QRectF& rect)
{
    PDFOCRWord word;
    word.id = id;
    word.text = text;
    word.originalText = text;
    word.quad = pdf::PDFOCRQuad::fromRect(rect);
    word.confidence = pdf::PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
    word.inDictionary = true;
    return word;
}

AppToolOcrRegionsTest::Setup AppToolOcrRegionsTest::createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document)
{
    Setup setup;
    setup.workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    setup.workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext());
    setup.workspace->setCurrentPage(0);
    setup.window = new QWidget(nullptr);
    QVBoxLayout* layout = new QVBoxLayout(setup.window);
    layout->setContentsMargins(0, 0, 0, 0);
    setup.canvas = new PDFAppOcrCanvasPart(setup.workspace, setup.window);
    layout->addWidget(setup.canvas);
    setup.window->resize(800, 600);
    setup.window->show();
    QCoreApplication::processEvents();

    // The tool contributions of the packages make their parts of the canvas
    pdf::PDFAppOcrToolParts parts;
    parts.workspace = setup.workspace;
    parts.arbiter = setup.workspace->getArbiter();
    parts.canvas = setup.canvas;
    pdf::PDFAppOcrContributions::attachTool(parts);
    setup.regions = PDFAppOcrCanvasRegions::get(setup.workspace);
    return setup;
}

void AppToolOcrRegionsTest::deleteSetup(AppToolShellFixture& fixture, Setup& setup)
{
    if (setup.canvas)
    {
        fixture.retire(setup.canvas);
    }
    AppToolShellFixture::settle();
    AppToolShellFixture::deleteNow(setup.window.data());
    AppToolShellFixture::deleteNow(setup.workspace.data());
    AppToolShellFixture::settle();
}

bool AppToolOcrRegionsTest::setRecord(Setup& setup, PDFInteger pageIndex, std::vector<PDFOCRRegion> regions, std::vector<PDFOCRWord> words)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = words.empty() ? pdf::PDFOCRPageState::NoText : pdf::PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fingerprint");
    if (!words.empty())
    {
        pdf::PDFOCRBlock block;
        block.id = 90001;
        pdf::PDFOCRLine line;
        line.id = 90002;
        line.words = std::move(words);
        line.updateGeometryFromWords();
        block.lines.push_back(std::move(line));
        block.updateGeometryFromLines();
        result.blocks.push_back(std::move(block));
    }
    result.regions = std::move(regions);
    result.nextId = 100000;

    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    const bool isSet = state->setPageResult(state->getRevision(), std::move(result));
    QCoreApplication::processEvents();
    return isSet;
}

std::vector<PDFOCRRegion> AppToolOcrRegionsTest::getRegions(const Setup& setup, PDFInteger pageIndex)
{
    return PDFOCRRegionEdits(setup.workspace->getState()).getRegions(pageIndex);
}

QRectF AppToolOcrRegionsTest::toView(PDFAppOcrCanvasPart* canvas, const QRectF& pageRect)
{
    // The page of 200 x 100 points fills its pane; the y axis of the page grows upwards
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    const qreal sx = pane.width() / 200.0;
    const qreal sy = pane.height() / 100.0;
    return QRectF(pane.left() + pageRect.left() * sx, pane.top() + (100.0 - pageRect.bottom()) * sy, pageRect.width() * sx, pageRect.height() * sy);
}

QPoint AppToolOcrRegionsTest::toViewPoint(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint)
{
    return toView(canvas, QRectF(pagePoint, QSizeF(0, 0))).topLeft().toPoint();
}

qreal AppToolOcrRegionsTest::getPixel(PDFAppOcrCanvasPart* canvas)
{
    return 200.0 / canvas->getPaneRect(Kind::Original).width();
}

void AppToolOcrRegionsTest::sendMouse(QWidget* view, QEvent::Type type, const QPoint& point)
{
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, QPointF(point), view->mapToGlobal(QPointF(point)), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &event);
}

void AppToolOcrRegionsTest::click(QWidget* view, const QPoint& point)
{
    sendMouse(view, QEvent::MouseButtonPress, point);
    sendMouse(view, QEvent::MouseButtonRelease, point);
}

void AppToolOcrRegionsTest::drag(QWidget* view, const QPoint& from, const QPoint& to)
{
    sendMouse(view, QEvent::MouseButtonPress, from);
    sendMouse(view, QEvent::MouseMove, (from + to) / 2);
    sendMouse(view, QEvent::MouseMove, to);
    sendMouse(view, QEvent::MouseButtonRelease, to);
}

bool AppToolOcrRegionsTest::hasLabel(const QWidget* widget, const QString& text)
{
    for (const QLabel* label : widget->findChildren<QLabel*>())
    {
        if (label->text() == text)
        {
            return true;
        }
    }
    return false;
}

int AppToolOcrRegionsTest::countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate)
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

bool AppToolOcrRegionsTest::isNear(const QRectF& actual, const QRectF& expected, qreal tolerance)
{
    return std::abs(actual.left() - expected.left()) <= tolerance && std::abs(actual.right() - expected.right()) <= tolerance &&
           std::abs(actual.top() - expected.top()) <= tolerance && std::abs(actual.bottom() - expected.bottom()) <= tolerance;
}

// -------------------------------------------------------------------------
// The texts and the drawing
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::texts()
{
    // The texts of the frames: 23 (the panel), 24 (the status), 26 (the status of drawing), 45 ("Paragraph · German"),
    // 23 ("Excluded · Chart"), 24 ("Text block *": the mark of the frame for an own setting other than languages)
    QCOMPARE(PDFAppOcrRegionTexts::getAddRegionText(), QStringLiteral("Add region"));
    QCOMPARE(PDFAppOcrRegionTexts::getAddRegionDescription(), QStringLiteral("Drag a rectangle of the area to recognize"));
    QCOMPARE(PDFAppOcrRegionTexts::getAddExcludedText(), QStringLiteral("Add excluded region"));
    QCOMPARE(PDFAppOcrRegionTexts::getAddExcludedDescription(), QStringLiteral("Drag a rectangle of an area that is not recognized"));
    QCOMPARE(PDFAppOcrRegionTexts::getFromBlocksText(), QStringLiteral("Regions from blocks"));
    QCOMPARE(PDFAppOcrRegionTexts::getPropertiesText(), QStringLiteral("Region properties…"));
    QCOMPARE(PDFAppOcrRegionTexts::getPropertiesDescription(), QStringLiteral("Name, type, reading order, languages and layout"));
    QCOMPARE(PDFAppOcrRegionTexts::getRemoveText(), QStringLiteral("Remove region"));
    QCOMPARE(PDFAppOcrRegionTexts::getRemoveDescription(), QStringLiteral("The Delete key removes it too"));
    QCOMPARE(PDFAppOcrRegionTexts::getSelectFirstText(), QStringLiteral("Select a region first"));
    QCOMPARE(PDFAppOcrRegionTexts::getSelectedStatus(QStringLiteral("Text block")),
             QStringLiteral("Region “Text block” selected · drag to move, drag a corner to resize · Delete removes it"));
    QCOMPARE(PDFAppOcrRegionTexts::getDrawHint(PDFOCRRegionType::Recognize), QStringLiteral("Add region: drag the rectangle of the area to recognize · Esc cancels"));

    PDFOCRRegion region = createRegion(1, QRectF(0, 0, 50, 50), QStringLiteral("Text block"));
    QCOMPARE(PDFAppOcrRegionTexts::getCaption(region, { }), QStringLiteral("Text block"));
    QCOMPARE(PDFAppOcrRegionTexts::getDescription(region, { }), QStringLiteral("Recognize text, common settings"));
    region.name = QStringLiteral("Paragraph");
    region.configuration.languages = QStringList{ QStringLiteral("deu") };
    QCOMPARE(PDFAppOcrRegionTexts::getCaption(region, { QStringLiteral("German") }), QStringLiteral("Paragraph · German"));
    QCOMPARE(PDFAppOcrRegionTexts::getDescription(region, { QStringLiteral("German") }), QStringLiteral("Recognize text, German"));
    region.configuration.languages.clear();
    region.configuration.segmentation = int(pdf::PDFOCRLayout::SingleBlock);
    region.name = QStringLiteral("Text block");
    // C-2: the mark " *" of frames 24 - 28 is the selection's (painted), never of an own layout in the caption
    QCOMPARE(PDFAppOcrRegionTexts::getCaption(region, { }), QStringLiteral("Text block"));
    QCOMPARE(PDFAppOcrRegionTexts::getSelectedCaption(QStringLiteral("Text block")), QStringLiteral("Text block *"));
    QCOMPARE(PDFAppOcrRegionTexts::getDescription(region, { }), QStringLiteral("Recognize text, Single block of text"));
    const PDFOCRRegion excluded = createRegion(2, QRectF(0, 0, 50, 50), QStringLiteral("Chart"), PDFOCRRegionType::Exclude);
    QCOMPARE(PDFAppOcrRegionTexts::getCaption(excluded, { }), QStringLiteral("Excluded · Chart"));
    QCOMPARE(PDFAppOcrRegionTexts::getDescription(excluded, { }), QStringLiteral("Leave out"));

    // Frame 27: "Page 3 · 483 × 186 pt"
    QCOMPARE(pdf::PDFAppOcrRegionDialog::getSubtitle(2, QRectF(10, 20, 483, 186)), QStringLiteral("Page 3 · 483 × 186 pt"));
}

void AppToolOcrRegionsTest::regionsDrawn()
{
    // The regions of the shown page are drawn whenever the page has some: a region to recognize blue, an excluded one
    // red; "Show regions" off draws none
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setup.regions);
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")),
                                  createRegion(2, QRectF(120, 20, 60, 50), QStringLiteral("Chart"), PDFOCRRegionType::Exclude) }));

    // The left edge of each region in the middle of its height (a band of three pixels around the edge)
    QWidget* view = setup.canvas->getCanvasView();
    const QRectF first = toView(setup.canvas, QRectF(20, 20, 60, 50));
    const QRectF second = toView(setup.canvas, QRectF(120, 20, 60, 50));
    const QRect firstEdge(qRound(first.left()) - 1, qRound(first.center().y()) - 10, 3, 20);
    const QRect secondEdge(qRound(second.left()) - 1, qRound(second.center().y()) - 10, 3, 20);
    QImage image = view->grab().toImage();
    QVERIFY2(countPixels(image, firstEdge, &AppToolOcrRegionsTest::isBlue) >= 10, "the outline of the region to recognize");
    QVERIFY2(countPixels(image, secondEdge, &AppToolOcrRegionsTest::isRed) >= 5, "the dashed outline of the excluded region");

    // Hidden by the View menu
    pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(false);
    QCoreApplication::processEvents();
    image = view->grab().toImage();
    QCOMPARE(countPixels(image, firstEdge, &AppToolOcrRegionsTest::isBlue), 0);
    QCOMPARE(countPixels(image, secondEdge, &AppToolOcrRegionsTest::isRed), 0);
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The hit test and the selection
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::hitOrderWordBeforeRegion()
{
    // The arbiter's order: a word inside of a region is the word's, the region elsewhere in it; of two regions the inner
    // one; outside of every region the page; hidden regions are hit by nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(10, 10, 180, 80), QStringLiteral("Outer")), createRegion(2, QRectF(100, 20, 40, 30), QStringLiteral("Inner")) },
                      { createWord(5, QStringLiteral("word"), QRectF(20, 60, 40, 10)) }));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();

    QCOMPARE(arbiter->hitTestNear(0, QPointF(30, 65), 0.5).kind, PDFAppOcrHitKind::Word);
    const PDFAppOcrCanvasHit outer = arbiter->hitTestNear(0, QPointF(60, 30), 0.5);
    QCOMPARE(outer.kind, PDFAppOcrHitKind::Region);
    QCOMPARE(outer.id, 1);
    const PDFAppOcrCanvasHit inner = arbiter->hitTestNear(0, QPointF(120, 35), 0.5);
    QCOMPARE(inner.kind, PDFAppOcrHitKind::Region);
    QCOMPARE(inner.id, 2);
    QCOMPARE(arbiter->hitTestNear(0, QPointF(5, 5), 0.5).kind, PDFAppOcrHitKind::None);

    // The tolerance of the pointer reaches the region from outside
    QCOMPARE(arbiter->hitTestNear(0, QPointF(8, 50), 3.0).kind, PDFAppOcrHitKind::Region);
    QCOMPARE(arbiter->hitTestNear(0, QPointF(8, 50), 1.0).kind, PDFAppOcrHitKind::None);

    // The menu of a hit region is the menu point Region with its id
    QCOMPARE(PDFAppOcrCanvasArbiter::getMenuPoint(inner), pdf::PDFAppOcrMenuPoint::Region);
    QCOMPARE(PDFAppOcrCanvasArbiter::createMenuTarget(inner).regionId, 2);

    // With the outer region selected, a click on the word inside of it is still the word's (the current word of the
    // review), the region is neither moved nor deselected
    QVERIFY(setup.regions->selectRegion(0, 1));
    click(setup.canvas->getCanvasView(), toViewPoint(setup.canvas, QPointF(30, 65)));
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 5 }));
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, 1 }));
    QCOMPARE(setup.regions->getDragWriteCount(), 0);
    setup.workspace->getArbiter()->setActiveMode(nullptr);

    pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(false);
    QCOMPARE(arbiter->hitTestNear(0, QPointF(60, 30), 0.5).kind, PDFAppOcrHitKind::None);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::clickSelectsRegion()
{
    // A click on a region selects it (frame 24: the mode of the selection, its status); a press on nothing and Esc end
    // the selection; the signal of a change is emitted once per change
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    QWidget* view = setup.canvas->getCanvasView();
    QSignalSpy spy(setup.regions.data(), &PDFAppOcrCanvasRegions::selectedRegionChanged);

    click(view, toViewPoint(setup.canvas, QPointF(50, 45)));
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, 1 }));
    QCOMPARE(arbiter->getActiveMode(), setup.regions->getSelectMode());
    QCOMPARE(arbiter->getEscapeHint(), QStringLiteral("Region “Text block” selected · drag to move, drag a corner to resize · Delete removes it"));
    QCOMPARE(setup.regions->getStatusText(), arbiter->getEscapeHint());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(setup.canvas->getSelectedRegionId(), 1);

    // A click on nothing
    click(view, toViewPoint(setup.canvas, QPointF(150, 80)));
    QVERIFY(!setup.regions->getSelectedRegion().isValid());
    QVERIFY(!arbiter->getActiveMode());
    QCOMPARE(spy.count(), 2);

    // Esc
    click(view, toViewPoint(setup.canvas, QPointF(50, 45)));
    QVERIFY(setup.regions->getSelectedRegion().isValid());
    QVERIFY(arbiter->handleEscape());
    QVERIFY(!setup.regions->getSelectedRegion().isValid());
    QCOMPARE(spy.count(), 4);
    QVERIFY(!setup.workspace->getState()->getSession()->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::selectionForgotten()
{
    // The selection is forgotten on a page change, when the region is gone (Undo), on a new revision, when the regions
    // are hidden and when another mode starts
    AppToolShellFixture fixture;
    const PDFDocumentPointer document = createDocument(2);
    Setup setup = createSetup(fixture, document);
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    PDFAppOcrCanvasRegions* regions = setup.regions;

    QVERIFY(regions->selectRegion(0, 1));
    setup.workspace->setCurrentPage(1);
    QVERIFY(!regions->getSelectedRegion().isValid());
    setup.workspace->setCurrentPage(0);

    // A region made by an edit, gone by its Undo
    int addedId = 0;
    QVERIFY(PDFOCRRegionEdits(setup.workspace->getState()).addRegion(0, createRegion(0, QRectF(120, 20, 40, 40), QStringLiteral("New")), &addedId).isDone());
    QVERIFY(regions->selectRegion(0, addedId));
    QVERIFY(pdf::PDFOCRReviewEdits(setup.workspace->getState()).undo().isDone());
    QVERIFY(!regions->getSelectedRegion().isValid());
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());

    QVERIFY(regions->selectRegion(0, 1));
    pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(false);
    QVERIFY(!regions->getSelectedRegion().isValid());
    QVERIFY(!regions->selectRegion(0, 1));
    pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(true);

    QVERIFY(regions->selectRegion(0, 1));
    QVERIFY(setup.workspace->getArbiter()->setActiveMode(nullptr));
    QVERIFY(!regions->getSelectedRegion().isValid());

    QVERIFY(regions->selectRegion(0, 1));
    setup.workspace->setDocument(document, 2, QString(), pdf::PDFDocumentToolRenderContext());
    QCoreApplication::processEvents();
    QVERIFY(!regions->getSelectedRegion().isValid());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::deleteKeyRemovesRegion()
{
    // Delete removes the selected region: one undo step; the selection goes with it
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")), createRegion(2, QRectF(120, 20, 40, 40), QStringLiteral("Table")) }));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QWidget* view = setup.canvas->getCanvasView();

    click(view, toViewPoint(setup.canvas, QPointF(50, 45)));
    QVERIFY(setup.regions->getSelectedRegion().isValid());
    view->setFocus();
    QTest::keyClick(view, Qt::Key_Delete);
    std::vector<PDFOCRRegion> regions = getRegions(setup, 0);
    QCOMPARE(int(regions.size()), 1);
    QCOMPARE(regions.front().id, 2);
    QVERIFY(!setup.regions->getSelectedRegion().isValid());

    QVERIFY(session->canUndo());
    session->undo();
    QCOMPARE(int(getRegions(setup, 0).size()), 2);
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The modes
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::drawRegionIsOneStep()
{
    // Frame 26: Add region - the status of the mode; the band dragged from the page point (120, 80) to (170, 30) is the
    // region (120, 30) - (170, 80), named after the regions of the page, ONE undo step; the new region is selected from
    // the event loop
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();

    QVERIFY(setup.regions->executeCommand(Command::AddRegion, setup.regions->getPanelTarget()).isDone());
    QCOMPARE(arbiter->getActiveMode(), setup.regions->getDrawMode());
    QCOMPARE(arbiter->getEscapeHint(), QStringLiteral("Add region: drag the rectangle of the area to recognize · Esc cancels"));

    drag(setup.canvas->getCanvasView(), toViewPoint(setup.canvas, QPointF(120, 80)), toViewPoint(setup.canvas, QPointF(170, 30)));
    std::vector<PDFOCRRegion> regions = getRegions(setup, 0);
    QCOMPARE(int(regions.size()), 2);
    const PDFOCRRegion& added = regions.back();
    QVERIFY2(isNear(added.rect, QRectF(120, 30, 50, 50), 2.0 * getPixel(setup.canvas)), qPrintable(QStringLiteral("%1 %2 %3 %4").arg(added.rect.left()).arg(added.rect.top()).arg(added.rect.width()).arg(added.rect.height())));
    QCOMPARE(added.type, PDFOCRRegionType::Recognize);
    QCOMPARE(added.name, QStringLiteral("Region 2"));

    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, added.id }));
    QCOMPARE(arbiter->getActiveMode(), setup.regions->getSelectMode());

    session->undo();
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QVERIFY(!session->canUndo());

    // Add excluded region: the type of its band
    QVERIFY(setup.regions->executeCommand(Command::AddExcluded, setup.regions->getPanelTarget()).isDone());
    drag(setup.canvas->getCanvasView(), toViewPoint(setup.canvas, QPointF(120, 80)), toViewPoint(setup.canvas, QPointF(170, 30)));
    QCOMPARE(getRegions(setup, 0).back().type, PDFOCRRegionType::Exclude);
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::drawBandRefused()
{
    // A band, which would be refused (smaller than PDFOCRRegionEdits::MinimumRegionSize = 4 points), is drawn so while it
    // is dragged and its reason is the help chip; its release writes nothing and shows the reason; the drawing goes on
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();

    // 30 x 2 points
    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(50, 50)));
    sendMouse(view, QEvent::MouseMove, toViewPoint(setup.canvas, QPointF(80, 48)));
    QVERIFY(mode->isDrawing());
    QCOMPARE(mode->getBandOutcome().status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(mode->getHelpText(), PDFOCRRegionEdits::getRegionTooSmallText());
    sendMouse(view, QEvent::MouseButtonRelease, toViewPoint(setup.canvas, QPointF(80, 48)));
    QVERIFY(getRegions(setup, 0).empty());
    QCOMPARE(setup.regions->getLastRefusal(), PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), mode);

    // A band large enough is accepted while it is dragged
    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(50, 50)));
    sendMouse(view, QEvent::MouseMove, toViewPoint(setup.canvas, QPointF(80, 20)));
    QVERIFY(mode->getBandOutcome().isDone());
    QCOMPARE(mode->getHelpText(), QStringLiteral("Drag a rectangle around the area to recognize, or press an arrow key to draw it by the keyboard. Esc cancels."));
    setup.workspace->getArbiter()->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::drawGuardBeforeMode()
{
    // getRegionEditGuard BEFORE the mode starts: while the text layer is written nothing starts and the reason is shown;
    // the item of the panel is disabled with the same reason
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Applying));

    const QString reason = PDFOCRRegionEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::Applying, 0);
    const pdf::PDFOCRPartOutcome outcome = setup.regions->startDrawing(PDFOCRRegionType::Recognize);
    QCOMPARE(outcome.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, reason);
    QCOMPARE(setup.regions->getLastRefusal(), reason);
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    QCOMPARE(setup.regions->getCommandGuard(Command::AddRegion, setup.regions->getPanelTarget()).reason, reason);
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::drawEscapeWritesNothing()
{
    // A band in progress, which Esc or a page change ends, writes nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QWidget* view = setup.canvas->getCanvasView();
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();

    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(20, 80)));
    sendMouse(view, QEvent::MouseMove, toViewPoint(setup.canvas, QPointF(90, 20)));
    QVERIFY(arbiter->handleEscape());
    sendMouse(view, QEvent::MouseButtonRelease, toViewPoint(setup.canvas, QPointF(90, 20)));
    QVERIFY(getRegions(setup, 0).empty());

    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(20, 80)));
    sendMouse(view, QEvent::MouseMove, toViewPoint(setup.canvas, QPointF(90, 20)));
    setup.workspace->setCurrentPage(1);
    QVERIFY(!arbiter->getActiveMode());
    sendMouse(view, QEvent::MouseButtonRelease, toViewPoint(setup.canvas, QPointF(90, 20)));
    QVERIFY(getRegions(setup, 0).empty());
    QVERIFY(getRegions(setup, 1).empty());
    QVERIFY(!setup.workspace->getState()->getSession()->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardLeftWritesNothing_data()
{
    QTest::addColumn<int>("way");
    QTest::newRow("page change") << 0;
    QTest::newRow("new revision") << 1;
    QTest::newRow("hidden regions") << 2;
}

void AppToolOcrRegionsTest::keyboardLeftWritesNothing()
{
    // R14b, the drawing by the keyboard with the first corner set and the place of the other one waiting for its
    // announcement: the end of the mode from outside writes nothing, forgets the corners and says nothing afterwards
    QFETCH(int, way);
    AppToolShellFixture fixture;
    const PDFDocumentPointer document = createDocument(2);
    Setup setup = createSetup(fixture, document);
    QWidget* view = setup.canvas->getCanvasView();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QTimer* timer = setup.regions->findChild<QTimer*>(QStringLiteral("ocrRegionCornerTimer"));
    QVERIFY(timer);
    OcrAccessibilityClient client;

    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCoreApplication::processEvents();
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ControlModifier));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::OppositeCorner);
    QVERIFY(timer->isActive());
    client.clear();

    switch (way)
    {
        case 0:
            setup.workspace->setCurrentPage(1);
            break;
        case 1:
            setup.workspace->setDocument(document, 2, QString(), pdf::PDFDocumentToolRenderContext());
            break;
        default:
            pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(false);
            break;
    }
    AppToolShellFixture::settle();
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    QVERIFY(!mode->getKeyboardPoint());
    QVERIFY(!mode->isDrawing());
    QVERIFY(!timer->isActive());

    // The Enter that would have added the region is no key of the mode any more; no place is told
    sendKey(view, Qt::Key_Return);
    AppToolShellFixture::settle();
    QVERIFY(getRegions(setup, 0).empty());
    QVERIFY(getRegions(setup, 1).empty());
    QVERIFY(!setup.workspace->getState()->getSession()->canUndo());
    QVERIFY2(!client.isAnnounced(QStringLiteral("from the left")), qPrintable(client.getAnnouncements().join(QLatin1Char('|'))));
    deleteSetup(fixture, setup);
}

bool AppToolOcrRegionsTest::sendKey(QWidget* view, int key, Qt::KeyboardModifiers modifiers, bool isRepeat)
{
    QKeyEvent event(QEvent::KeyPress, key, modifiers, QString(), isRepeat);
    event.ignore();
    QCoreApplication::sendEvent(view, &event);
    return event.isAccepted();
}

QPointF AppToolOcrRegionsTest::getViewCorner(const Setup& setup)
{
    const std::optional<QPointF> point = setup.regions->getDrawMode()->getKeyboardPoint();
    const std::optional<QTransform> pageToView = setup.canvas->getPageToView(Kind::Original);
    return point && pageToView ? pageToView->map(*point) : QPointF(-1.0, -1.0);
}

void AppToolOcrRegionsTest::keyboardStartsInTheMiddle()
{
    // K1: "Add region" gives the canvas the focus; the first arrow, Enter or Space starts the first corner in the middle
    // of the visible part of the page and moves nothing; no band, nothing written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    view->clearFocus();
    setup.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.window.data(), getTimeLimit()));

    for (const Qt::Key key : { Qt::Key_Right, Qt::Key_Up, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space })
    {
        QVERIFY(setup.regions->executeCommand(Command::AddRegion, setup.regions->getPanelTarget()).isDone());
        QCOMPARE(setup.window->focusWidget(), view);
        QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
        QVERIFY(!mode->getKeyboardPoint());

        QVERIFY(sendKey(view, key));
        QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::FirstCorner);
        QVERIFY(!mode->isDrawing());
        const QPointF distance = *mode->getKeyboardPoint() - QPointF(100.0, 50.0);
        QVERIFY2(qAbs(distance.x()) <= getPixel(setup.canvas) && qAbs(distance.y()) <= getPixel(setup.canvas), qPrintable(QStringLiteral("%1 %2").arg(distance.x()).arg(distance.y())));

        // A whole pixel of the view: a place a pointer can have
        const QPointF corner = getViewCorner(setup);
        QVERIFY(qAbs(corner.x() - std::round(corner.x())) < 1.0e-6 && qAbs(corner.y() - std::round(corner.y())) < 1.0e-6);
        QVERIFY(setup.workspace->getArbiter()->handleEscape());
        QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    }
    QVERIFY(getRegions(setup, 0).empty());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardSteps_data()
{
    QTest::addColumn<int>("rotation");
    QTest::addColumn<QPointF>("right");     // The direction of the page space, which is right in the view
    QTest::addColumn<QPointF>("down");

    // ISO 32000-2, Table 31, Rotate: the page is turned clockwise when it is shown
    QTest::newRow("0") << 0 << QPointF(1.0, 0.0) << QPointF(0.0, -1.0);
    QTest::newRow("90") << 1 << QPointF(0.0, 1.0) << QPointF(1.0, 0.0);
    QTest::newRow("180") << 2 << QPointF(-1.0, 0.0) << QPointF(0.0, 1.0);
}

void AppToolOcrRegionsTest::keyboardSteps()
{
    // K2: the arrows move the corner in the direction of the view, 1 pixel, with Shift 10, with Ctrl 100
    QFETCH(int, rotation);
    QFETCH(QPointF, right);
    QFETCH(QPointF, down);

    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 100));
    const pdf::PageRotation rotations[] = { pdf::PageRotation::None, pdf::PageRotation::Rotate90, pdf::PageRotation::Rotate180 };
    builder.setPageRotation(page, rotations[rotation]);

    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, PDFDocumentPointer(new pdf::PDFDocument(builder.build())));
    QWidget* view = setup.canvas->getCanvasView();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Right));
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();

    struct Step
    {
        Qt::Key key;
        Qt::KeyboardModifiers modifiers;
        QPointF move;
    };
    const Step steps[] = { { Qt::Key_Right, Qt::NoModifier, QPointF(1, 0) }, { Qt::Key_Left, Qt::ShiftModifier, QPointF(-10, 0) },
                           { Qt::Key_Right, Qt::ControlModifier, QPointF(100, 0) }, { Qt::Key_Down, Qt::ShiftModifier | Qt::KeypadModifier, QPointF(0, 10) },
                           { Qt::Key_Up, Qt::ControlModifier, QPointF(0, -100) }, { Qt::Key_Down, Qt::NoModifier, QPointF(0, 1) } };
    for (const Step& step : steps)
    {
        const QPointF viewBefore = getViewCorner(setup);
        const QPointF pageBefore = *mode->getKeyboardPoint();
        QVERIFY(sendKey(view, step.key, step.modifiers));
        const QPointF viewMove = getViewCorner(setup) - viewBefore;
        QVERIFY2((viewMove - step.move).manhattanLength() < 1.0e-6, qPrintable(QStringLiteral("%1 %2").arg(viewMove.x()).arg(viewMove.y())));

        const QPointF pageMove = *mode->getKeyboardPoint() - pageBefore;
        const QPointF direction = right * step.move.x() + down * step.move.y();
        QVERIFY(QPointF::dotProduct(pageMove, direction) > 0.0);
        QVERIFY(qAbs(pageMove.x() * direction.y() - pageMove.y() * direction.x()) < 1.0e-6);
    }
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardStaysOnThePage()
{
    // K2: never outside of the crop box, however far the arrows go
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 100));
    const QRectF cropBox(20, 10, 160, 80);
    builder.setPageCropBox(page, cropBox);

    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, PDFDocumentPointer(new pdf::PDFDocument(builder.build())));
    QWidget* view = setup.canvas->getCanvasView();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Right));
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();

    const std::pair<Qt::Key, Qt::Key> corners[] = { { Qt::Key_Left, Qt::Key_Up }, { Qt::Key_Right, Qt::Key_Down } };
    const QPointF expected[] = { QPointF(20, 90), QPointF(180, 10) };
    for (int i = 0; i < 2; ++i)
    {
        for (int step = 0; step < 20; ++step)
        {
            QVERIFY(sendKey(view, corners[i].first, Qt::ControlModifier, step > 0));
            QVERIFY(sendKey(view, corners[i].second, Qt::ControlModifier, step > 0));
        }
        QVERIFY2((*mode->getKeyboardPoint() - expected[i]).manhattanLength() < 1.0e-6, qPrintable(QStringLiteral("%1 %2").arg(mode->getKeyboardPoint()->x()).arg(mode->getKeyboardPoint()->y())));
        if (i == 0)
        {
            QVERIFY(sendKey(view, Qt::Key_Return));
        }
    }

    // The whole crop box is a region
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QVERIFY(isNear(getRegions(setup, 0).front().rect, cropBox, 1.0e-6));
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardScrollsTheCanvas()
{
    // K2: on a page larger than the canvas the start is in the visible part and the canvas follows the corner; a zoom
    // meanwhile does not move the corner on the page
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    setup.canvas->setZoom(8.0);
    AppToolShellFixture::settle();
    QVERIFY(setup.canvas->getPaneRect(Kind::Original).width() > 2.0 * setup.canvas->getVisibleViewRect().width());
    setup.canvas->ensureVisible(QRectF(setup.canvas->getPaneRect(Kind::Original).topLeft(), QSizeF(10, 10)));
    AppToolShellFixture::settle();

    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(QRectF(setup.canvas->getVisibleViewRect()).contains(getViewCorner(setup)));
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QVERIFY(mode->getKeyboardPoint()->x() < 100.0);

    const QRect visibleBefore = setup.canvas->getVisibleViewRect();
    for (int step = 0; step < 40; ++step)
    {
        QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
        const QRectF visible(setup.canvas->getVisibleViewRect());
        QVERIFY2(visible.adjusted(-1, -1, 1, 1).contains(getViewCorner(setup)), qPrintable(QString::number(step)));
    }
    QVERIFY(setup.canvas->getVisibleViewRect().left() > visibleBefore.right());

    const QPointF point = *mode->getKeyboardPoint();
    QVERIFY(sendKey(view, Qt::Key_Minus));
    QCOMPARE(*mode->getKeyboardPoint(), point);
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::FirstCorner);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardRegionIsThatOfThePointer()
{
    // K3: the region of the keyboard is the region a drag between the same pixels gives - the rectangle, the name, the
    // type, one undo step, the selection from the event loop
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();

    QVERIFY(setup.regions->executeCommand(Command::AddExcluded, setup.regions->getPanelTarget()).isDone());
    QVERIFY(sendKey(view, Qt::Key_Space));
    QVERIFY(sendKey(view, Qt::Key_Left, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ShiftModifier));
    const QPoint from = getViewCorner(setup).toPoint();
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::OppositeCorner);
    QVERIFY(mode->isDrawing());

    // The repeat of a held Enter does not set the other corner
    QVERIFY(sendKey(view, Qt::Key_Return, Qt::NoModifier, true));
    QCOMPARE(mode->getHelpText(), PDFAppOcrRegionTexts::getKeyboardOppositeCornerHelp());

    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Up, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Right));
    const QPoint to = getViewCorner(setup).toPoint();
    QCOMPARE(to - from, QPoint(101, -100));
    QVERIFY(mode->getBandOutcome().isDone());
    const QRectF band = mode->getBandRect();
    QVERIFY(!session->canUndo());
    QVERIFY(sendKey(view, Qt::Key_Return));

    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    const PDFOCRRegion byKeyboard = getRegions(setup, 0).front();
    QVERIFY(isNear(byKeyboard.rect, band, 1.0e-9));
    QCOMPARE(byKeyboard.type, PDFOCRRegionType::Exclude);
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, byKeyboard.id }));
    session->undo();
    QVERIFY(getRegions(setup, 0).empty());
    QVERIFY(!session->canUndo());

    QVERIFY(setup.regions->executeCommand(Command::AddExcluded, setup.regions->getPanelTarget()).isDone());
    drag(view, from, to);
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    const PDFOCRRegion byPointer = getRegions(setup, 0).front();
    QVERIFY(isNear(byKeyboard.rect, byPointer.rect, 1.0e-6));
    QCOMPARE(byKeyboard.name, byPointer.name);
    QCOMPARE(byKeyboard.type, byPointer.type);
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardRefusedBandStays()
{
    // K3: a band under the drag distance adds nothing and the chip says so; a band the rules of the regions refuse
    // (under 4 points) keeps the phase and says its reason; the drawing goes on with both corners
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::OppositeCorner);

    // Wide enough, no height: under the drag distance in one direction
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(mode->getHelpText(), QStringLiteral("The rectangle is too small. Move the opposite corner further from the first one."));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::OppositeCorner);
    QVERIFY(setup.regions->getLastRefusal().isEmpty());

    // At the drag distance, still under 4 points of the page
    for (int i = 0; i < QApplication::startDragDistance(); ++i)
    {
        QVERIFY(sendKey(view, Qt::Key_Down));
    }
    QVERIFY(QApplication::startDragDistance() * getPixel(setup.canvas) < PDFOCRRegionEdits::MinimumRegionSize);
    QCOMPARE(mode->getBandOutcome().status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(mode->getHelpText(), PDFOCRRegionEdits::getRegionTooSmallText());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(setup.regions->getLastRefusal(), PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::OppositeCorner);
    QVERIFY(getRegions(setup, 0).empty());
    QVERIFY(!setup.workspace->getState()->getSession()->canUndo());

    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardGoesBack()
{
    // K4: Backspace returns to the first corner where it was set, then to the beginning, then it is not of the mode; Esc
    // ends the mode in the middle of a band and nothing is written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Left, Qt::ShiftModifier));
    const QPointF first = *mode->getKeyboardPoint();
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ControlModifier));

    QVERIFY(sendKey(view, Qt::Key_Backspace));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::FirstCorner);
    QCOMPARE(*mode->getKeyboardPoint(), first);
    QVERIFY(!mode->isDrawing());

    // The repeat of the held key does not leave the phase
    QVERIFY(sendKey(view, Qt::Key_Backspace, Qt::NoModifier, true));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::FirstCorner);
    QVERIFY(sendKey(view, Qt::Key_Backspace));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    QCOMPARE(arbiter->getActiveMode(), setup.regions->getDrawMode());
    QVERIFY(!sendKey(view, Qt::Key_Backspace));

    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ControlModifier));
    QVERIFY(mode->isDrawing());
    QVERIFY(arbiter->handleEscape());
    QVERIFY(!arbiter->getActiveMode());
    QVERIFY(!mode->isDrawing());
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    QVERIFY(getRegions(setup, 0).empty());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardAndPointer()
{
    // K4: the pointer over the canvas does not move the corner of the keyboard; its press drops the phase and draws its
    // own band, which the keys do not touch
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    const QRectF band = mode->getBandRect();

    const QPoint hover = toViewPoint(setup.canvas, QPointF(30, 20));
    // Without a button Qt delivers the move only to a view with mouse tracking; with the right button always
    for (const Qt::MouseButton button : { Qt::NoButton, Qt::RightButton })
    {
        QMouseEvent move(QEvent::MouseMove, QPointF(hover), view->mapToGlobal(QPointF(hover)), Qt::NoButton, button, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &move);
        QCOMPARE(mode->getBandRect(), band);
    }

    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(20, 80)));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    sendMouse(view, QEvent::MouseMove, toViewPoint(setup.canvas, QPointF(70, 30)));
    QVERIFY(isNear(mode->getBandRect(), QRectF(20, 30, 50, 50), 2.0 * getPixel(setup.canvas)));

    const QRectF pointerBand = mode->getBandRect();
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    QCOMPARE(mode->getBandRect(), pointerBand);
    sendMouse(view, QEvent::MouseButtonRelease, toViewPoint(setup.canvas, QPointF(70, 30)));
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QVERIFY(isNear(getRegions(setup, 0).front().rect, pointerBand, 1.0e-6));
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardKeysOfOthers()
{
    // K5: only the keys of the mode are taken; the others go on to their owners, also while the corner is moved
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    QWidget* view = setup.canvas->getCanvasView();
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    const pdf::PDFAppOcrRegionDrawMode* mode = setup.regions->getDrawMode();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(sendKey(view, Qt::Key_Return));
    const QPointF point = *mode->getKeyboardPoint();

    const std::pair<int, Qt::KeyboardModifiers> others[] = { { Qt::Key_R, Qt::NoModifier }, { Qt::Key_R, Qt::ShiftModifier }, { Qt::Key_BracketLeft, Qt::NoModifier },
                                                             { Qt::Key_BracketRight, Qt::NoModifier }, { Qt::Key_Tab, Qt::NoModifier }, { Qt::Key_Right, Qt::AltModifier },
                                                             { Qt::Key_Right, Qt::ControlModifier | Qt::ShiftModifier }, { Qt::Key_Return, Qt::ControlModifier },
                                                             { Qt::Key_Backspace, Qt::ControlModifier }, { Qt::Key_Delete, Qt::NoModifier }, { Qt::Key_Z, Qt::ControlModifier } };
    for (const auto& [key, modifiers] : others)
    {
        QKeyEvent press(QEvent::KeyPress, key, modifiers);
        QVERIFY2(!arbiter->isKeyWanted(&press), qPrintable(QString::number(key, 16)));
        QVERIFY2(!arbiter->keyPress(&press), qPrintable(QString::number(key, 16)));
    }
    QCOMPARE(*mode->getKeyboardPoint(), point);
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::FirstCorner);
    QCOMPARE(arbiter->getActiveMode(), setup.regions->getDrawMode());
    QVERIFY(!setup.regions->getSelectedRegion().isValid());

    // The arrows are claimed before a shortcut of the application gets them
    QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_Right, Qt::ControlModifier);
    override.ignore();
    QCoreApplication::sendEvent(view, &override);
    QVERIFY(override.isAccepted());

    // The zoom is the canvas's
    const qreal zoom = setup.canvas->getZoom();
    QVERIFY(sendKey(view, Qt::Key_Plus));
    QVERIFY(setup.canvas->getZoom() > zoom);

    // Without the mode an arrow draws nothing: it goes on to the canvas, which scrolls
    QVERIFY(arbiter->handleEscape());
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QVERIFY(!arbiter->isKeyWanted(&press));
    sendKey(view, Qt::Key_Right);
    QVERIFY(!mode->getKeyboardPoint());
    QCOMPARE(mode->getKeyboardPhase(), DrawMode::KeyboardPhase::None);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardAnnouncements()
{
    // K6: the start of a phase says what the keys do and where the corner is; the moves say the place ONCE, 400 ms after
    // the last one; a refused band says its reason once; the end "Region added". Polite, of the canvas view. Without a
    // client nothing is sent
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QWidget* view = setup.canvas->getCanvasView();
    pdf::PDFAppOcrAnnouncer* announcer = pdf::PDFAppOcrAnnouncer::get(view);
    QTimer* timer = setup.regions->findChild<QTimer*>(QStringLiteral("ocrRegionCornerTimer"));
    QVERIFY(timer);
    QVERIFY(timer->isSingleShot());
    QCOMPARE(timer->interval(), 400);

    // The client is active only inside of the block; the platform of the test has none of its own
    if (!QAccessible::isActive())
    {
        QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
        QVERIFY(sendKey(view, Qt::Key_Return));
        QVERIFY(sendKey(view, Qt::Key_Left));
        QVERIFY(!timer->isActive());
        QCoreApplication::processEvents();
        QCOMPARE(announcer->getEventCount(), 0);
        QVERIFY(setup.workspace->getArbiter()->handleEscape());
    }

    OcrAccessibilityClient client;
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ PDFAppOcrRegionTexts::getDrawHelp(PDFOCRRegionType::Recognize) });
    QCOMPARE(client.getLastObject(), view);
    client.clear();

    QVERIFY(sendKey(view, Qt::Key_Return));
    QCOMPARE(client.getAnnouncements().size(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Arrow keys move the first corner, with Shift or Ctrl faster. Enter sets it, Backspace goes back, Esc cancels. "
                                                                    "50 % from the left, 50 % from the top") });
    client.clear();

    // A held arrow: nothing while it moves (the wait is started again by each move), then the last place once
    const QRectF pane = setup.canvas->getPaneRect(Kind::Original);
    const int percent = qRound((getViewCorner(setup).x() - 200.0 - pane.left()) / pane.width() * 100.0);
    for (int i = 0; i < 20; ++i)
    {
        QVERIFY(sendKey(view, Qt::Key_Left, Qt::ShiftModifier, i > 0));
        QVERIFY(timer->isActive());
    }
    QCOMPARE(client.getAnnouncements().size(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(!client.getAnnouncements().isEmpty(), getTimeLimit());
    QVERIFY(!timer->isActive());
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("%1 % from the left, 50 % from the top").arg(percent) });
    client.clear();

    // The first corner; Enter says its own text, not the waiting place
    QVERIFY(sendKey(view, Qt::Key_Left));
    QVERIFY(sendKey(view, Qt::Key_Return));
    QVERIFY(!timer->isActive());
    QCoreApplication::processEvents();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("The first corner is set. Arrow keys move the opposite corner, with Shift or Ctrl faster. Enter adds the region, "
                                                                    "Backspace goes back, Esc cancels.") });
    client.clear();

    // A refused band: its reason with the place. At Enter the canvas itself says nothing: the refusal is a message of the
    // host of the tool, which tells it once (O7, row 22) - this canvas has no host, UnitTestsAppToolOcrAccessibility
    // transientMessages has the same refusal in the open tool
    QVERIFY(sendKey(view, Qt::Key_Right, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ShiftModifier));
    QCOMPARE(setup.regions->getDrawMode()->getCornerText().section(QStringLiteral(". "), 1), PDFOCRRegionEdits::getRegionTooSmallText());
    QVERIFY(sendKey(view, Qt::Key_Return));
    AppToolShellFixture::settle();
    QCOMPARE(setup.regions->getLastRefusal(), PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(client.getAnnouncements(), QStringList());
    client.clear();

    QVERIFY(sendKey(view, Qt::Key_Down, Qt::ControlModifier));
    QVERIFY(sendKey(view, Qt::Key_Return));
    AppToolShellFixture::settle();
    QCOMPARE(client.getAnnouncements(), QStringList{ QStringLiteral("Region added") });
    QCOMPARE(client.getAssertiveCount(), 0);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::moveRegionIsOneStep()
{
    // A press on the region (no word there) and a drag of 40 pixels to the right move it by 40 pixels of the page:
    // changeRegion ONCE at the release; the moves before it write nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint from = toViewPoint(setup.canvas, QPointF(50, 45));
    const qreal pixel = getPixel(setup.canvas);

    sendMouse(view, QEvent::MouseButtonPress, from);
    sendMouse(view, QEvent::MouseMove, from + QPoint(20, 0));
    QVERIFY(setup.regions->isDragging());
    QVERIFY(!session->canUndo());
    QVERIFY(isNear(*setup.regions->getDragRect(), QRectF(20 + 20 * pixel, 20, 60, 50), 1.0e-6));
    sendMouse(view, QEvent::MouseMove, from + QPoint(40, 0));
    sendMouse(view, QEvent::MouseButtonRelease, from + QPoint(40, 0));
    QVERIFY(!setup.regions->isDragging());
    QCOMPARE(setup.regions->getDragWriteCount(), 1);
    QVERIFY(isNear(getRegions(setup, 0).front().rect, QRectF(20 + 40 * pixel, 20, 60, 50), 1.0e-6));

    session->undo();
    QVERIFY(isNear(getRegions(setup, 0).front().rect, QRectF(20, 20, 60, 50), 1.0e-9));
    QVERIFY(!session->canUndo());

    // A move stops at the edge of the page
    const QPoint second = toViewPoint(setup.canvas, QPointF(50, 45));
    sendMouse(view, QEvent::MouseButtonPress, second);
    sendMouse(view, QEvent::MouseMove, second - QPoint(qRound(60.0 / pixel), 0));
    sendMouse(view, QEvent::MouseButtonRelease, second - QPoint(qRound(60.0 / pixel), 0));
    QVERIFY(isNear(getRegions(setup, 0).front().rect, QRectF(0, 20, 60, 50), 1.0e-6));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::dragBackWritesNothing()
{
    // A drag that ends where it began writes nothing (no undo step); a press without a move writes nothing either
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint from = toViewPoint(setup.canvas, QPointF(50, 45));

    sendMouse(view, QEvent::MouseButtonPress, from);
    sendMouse(view, QEvent::MouseMove, from + QPoint(30, 10));
    sendMouse(view, QEvent::MouseMove, from);
    sendMouse(view, QEvent::MouseButtonRelease, from);
    click(view, from);
    QCOMPARE(setup.regions->getDragWriteCount(), 0);
    QVERIFY(!session->canUndo());
    QCOMPARE(getRegions(setup, 0).front().rect, QRectF(20, 20, 60, 50));

    // A region at the left edge of the page dragged further to the left stays where it was: the release is elsewhere,
    // the rectangle is the same - nothing is written
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(0, 20, 60, 50), QStringLiteral("Text block")) }));
    const QPoint edge = toViewPoint(setup.canvas, QPointF(30, 45));
    drag(view, edge, edge - QPoint(30, 0));
    QCOMPARE(setup.regions->getDragWriteCount(), 0);
    QVERIFY(!session->canUndo());
    QCOMPARE(getRegions(setup, 0).front().rect, QRectF(0, 20, 60, 50));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::resizeByCorner()
{
    // The handle of the corner top-right of the selected region (the page point (80, 70)) dragged to (100, 90): the
    // opposite corner (20, 20) stays - ONE step; the handle wins over a word under it (the mode gets the press first)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) },
                      { createWord(5, QStringLiteral("corner"), QRectF(76, 66, 8, 8)) }));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QWidget* view = setup.canvas->getCanvasView();
    QVERIFY(setup.regions->selectRegion(0, 1));

    drag(view, toViewPoint(setup.canvas, QPointF(80, 70)), toViewPoint(setup.canvas, QPointF(100, 90)));
    QCOMPARE(setup.regions->getDragWriteCount(), 1);
    QVERIFY2(isNear(getRegions(setup, 0).front().rect, QRectF(20, 20, 80, 70), 2.0 * getPixel(setup.canvas)),
             qPrintable(QStringLiteral("%1 %2 %3 %4").arg(getRegions(setup, 0).front().rect.left()).arg(getRegions(setup, 0).front().rect.top())
                        .arg(getRegions(setup, 0).front().rect.width()).arg(getRegions(setup, 0).front().rect.height())));
    QVERIFY(!setup.workspace->getReviewCursor()->getCurrentWord().isValid());
    session->undo();
    QCOMPARE(getRegions(setup, 0).front().rect, QRectF(20, 20, 60, 50));

    // A corner dragged to make the region too small is refused with the reason, nothing is written
    QVERIFY(setup.regions->selectRegion(0, 1));
    drag(view, toViewPoint(setup.canvas, QPointF(80, 70)), toViewPoint(setup.canvas, QPointF(22, 22)));
    QCOMPARE(setup.regions->getLastRefusal(), PDFOCRRegionEdits::getRegionTooSmallText());
    QCOMPARE(getRegions(setup, 0).front().rect, QRectF(20, 20, 60, 50));
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::overlapsOfThePage()
{
    // Frame 45: two regions to recognize with different languages overlap - their common area is the red dashed box
    // (the data of PDFOCRRegionEdits::getRegionOverlaps); the same settings are no conflict; it follows a change of
    // the regions (not a repaint)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRRegion paragraph = createRegion(2, QRectF(50, 40, 100, 40), QStringLiteral("Paragraph"));
    paragraph.configuration.languages = QStringList{ QStringLiteral("deu") };
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")), paragraph }));

    const std::vector<pdf::PDFOCRRegionOverlap>& overlaps = setup.regions->getOverlaps();
    QCOMPARE(int(overlaps.size()), 1);
    QCOMPARE(overlaps.front().rect, QRectF(50, 40, 30, 30));

    // The name of the language comes with the list of the models, read in another thread
    pdf::PDFOCRRuntime* runtime = setup.workspace->getRuntime();
    QVERIFY(runtime);
    QTRY_VERIFY_WITH_TIMEOUT(runtime->isModelListReady() && !runtime->isModelRefreshRunning(), getTimeLimit());
    QCoreApplication::processEvents();
    const std::shared_ptr<pdf::PDFOCREngineFactory> engine = pdf::PDFOCREngineRegistry::getInstance()->getFactory(pdf::PDFAppOcrSettingsBinder::getConfiguration(setup.workspace).engineId);
    const bool hasManagedList = engine && engine->usesManagedModels();
    QCOMPARE(setup.regions->getCaption(getRegions(setup, 0)[1]), hasManagedList ? QStringLiteral("Paragraph · German") : QStringLiteral("Paragraph · deu"));

    // The same languages: no conflict
    const QRect box = toView(setup.canvas, QRectF(55, 45, 20, 20)).toRect();
    const QImage withOverlap = setup.canvas->getCanvasView()->grab().toImage().convertToFormat(QImage::Format_RGB32);
    PDFOCRRegion changed = getRegions(setup, 0)[1];
    changed.configuration.languages.clear();
    QVERIFY(PDFOCRRegionEdits(setup.workspace->getState()).changeRegion(0, changed).isDone());
    QVERIFY(setup.regions->getOverlaps().empty());

    // The red box inside of the common area (away from the outlines): redder with the conflict than without it
    const QImage withoutOverlap = setup.canvas->getCanvasView()->grab().toImage().convertToFormat(QImage::Format_RGB32);
    int redder = 0;
    for (int y = box.top(); y <= box.bottom(); ++y)
    {
        for (int x = box.left(); x <= box.right(); ++x)
        {
            const QRgb first = withOverlap.pixel(x, y);
            const QRgb second = withoutOverlap.pixel(x, y);
            redder += (qRed(first) - qGreen(first)) - (qRed(second) - qGreen(second)) > 15 ? 1 : 0;
        }
    }
    QVERIFY2(redder > box.width() * box.height() / 2, qPrintable(QString::number(redder)));
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The dialog
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::dialogSavesRegion()
{
    // Frames 27, 28: "Region", "Page 1 · 60 × 50 pt"; Name, Type, Reading order, Languages (the common settings; the own
    // list of the region is a row of its own), Layout (Common settings + 12 layouts); Save Region writes ONE step.
    // C-14: the model list is the row's - every thread of the pool is held before the workspace starts its first
    // refresh of the models, so the dialog opens before the list knows any name (the codes are shown); released, the
    // list comes (the bundled catalog: "German", "English"; the model folders of the program are its temporary ones)
    // and the open dialog shows the names
    AppToolShellFixture fixture;
    const auto timeout = []() { return 30000 * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR")); };
    std::atomic<bool> release = false;
    std::atomic<int> held = 0;
    const int threads = QThreadPool::globalInstance()->maxThreadCount();
    auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
    for (int i = 0; i < threads; ++i)
    {
        pdf::PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [&release, &held]() { ++held; while (!release) { QThread::msleep(1); } });
    }
    QVERIFY(QTest::qWaitFor([&held, threads]() { return held == threads; }, timeout()));
    Setup setup = createSetup(fixture, createDocument(1));
    pdf::PDFOCRRuntime* runtime = setup.workspace->getRuntime();
    QVERIFY(runtime);
    QVERIFY(!runtime->isModelListReady());
    PDFOCRRegion region = createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Region 1"));
    region.configuration.languages = QStringList{ QStringLiteral("deu"), QStringLiteral("eng") };
    QVERIFY(setRecord(setup, 0, { region }));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(dialog);
    QVERIFY(hasLabel(dialog, QStringLiteral("Region")));
    QVERIFY(hasLabel(dialog, QStringLiteral("Page 1 · 60 × 50 pt")));
    QCOMPARE(dialog->getNameField()->text(), QStringLiteral("Region 1"));
    QCOMPARE(dialog->getOrderBox()->value(), 1);
    QCOMPARE(dialog->getTypeBox()->count(), 2);
    QCOMPARE(dialog->getTypeBox()->itemText(0), QStringLiteral("Recognize text"));
    QCOMPARE(dialog->getTypeBox()->itemText(1), QStringLiteral("Leave out"));
    // Frame 28: Common settings, a divider (C-8: a row without a value), the 12 layouts
    QCOMPARE(dialog->getLayoutBox()->count(), 14);
    QCOMPARE(dialog->getLayoutBox()->getChoiceCount(), 13);
    QCOMPARE(dialog->getLayoutBox()->itemText(0), QStringLiteral("Common settings"));
    QVERIFY(dialog->getLayoutBox()->isDecorationRow(1));
    QCOMPARE(dialog->getLayoutBox()->itemText(2), QStringLiteral("Automatic"));
    QCOMPARE(dialog->getLayoutBox()->itemText(3), QStringLiteral("Automatic with orientation detection"));
    QCOMPARE(dialog->getLayoutBox()->itemText(6), QStringLiteral("Single block of text"));
    QCOMPARE(dialog->getLayoutBox()->itemText(13), QStringLiteral("Raw line"));
    QCOMPARE(dialog->getLayoutBox()->getValue(0), pdf::PDFAppOcrRegionDialog::COMMON_LAYOUT);

    // C-3: the select of the page settings dialog - the own list of the region (two languages), the common settings
    // in its panel
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("deu + eng"));
    QCOMPARE(dialog->getOwnLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("deu"), QStringLiteral("eng") })));

    // C-14: the list comes while the dialog is open - its names are shown (a build without the engine of the managed
    // models, PDF4QT_ENABLE_OCR off, has no list: the codes stay)
    release = true;
    QTRY_VERIFY_WITH_TIMEOUT(runtime->isModelListReady() && !runtime->isModelRefreshRunning(), timeout());
    QCoreApplication::processEvents();
    const std::shared_ptr<pdf::PDFOCREngineFactory> engine = pdf::PDFOCREngineRegistry::getInstance()->getFactory(pdf::PDFAppOcrSettingsBinder::getConfiguration(setup.workspace).engineId);
    const bool hasManagedList = engine && engine->usesManagedModels();
    QCOMPARE(dialog->getLanguagesBox()->currentText(), hasManagedList ? QStringLiteral("German + English") : QStringLiteral("deu + eng"));
    dialog->getLanguagesBox()->showPopup();
    QPointer<pdf::PDFAppOcrPageLanguagesPanel> panel = dialog->getLanguagesPanel();
    QVERIFY(panel);
    QVERIFY(panel->getSearchField());
    QVERIFY(!panel->getCommonRow()->isChecked());
    panel->chooseCommon();
    QVERIFY(dialog->getLanguagesBox()->currentText().startsWith(QStringLiteral("Common settings (")));
    QVERIFY(panel->getCommonRow()->isChecked());
    panel->close();

    dialog->getNameField()->setText(QStringLiteral("Text block"));
    dialog->getTypeBox()->setValue(int(PDFOCRRegionType::Exclude));
    dialog->getOrderBox()->setValue(3);
    dialog->getLayoutBox()->setValue(int(pdf::PDFOCRLayout::SingleBlock));
    dialog->getSaveButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);

    const PDFOCRRegion saved = getRegions(setup, 0).front();
    QCOMPARE(saved.name, QStringLiteral("Text block"));
    QCOMPARE(saved.type, PDFOCRRegionType::Exclude);
    QCOMPARE(saved.order, 3);
    QVERIFY(saved.configuration.languages.isEmpty());
    QCOMPARE(saved.configuration.segmentation, int(pdf::PDFOCRLayout::SingleBlock));
    QCOMPARE(saved.rect, QRectF(20, 20, 60, 50));
    session->undo();
    QCOMPARE(getRegions(setup, 0).front(), region);
    QVERIFY(!session->canUndo());

    // Cancel writes nothing
    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    dialog->getNameField()->setText(QStringLiteral("Other"));
    dialog->getCancelButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::dialogRefusalStays()
{
    // Save Region asks checkRegion and the guard: a refusal is shown in the dialog with its text and the dialog stays
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(dialog);
    QVERIFY(dialog->getErrorText().isEmpty());

    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Applying));
    dialog->getNameField()->setText(QStringLiteral("Other"));
    dialog->getSaveButton()->click();
    QCoreApplication::processEvents();
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(dialog->getErrorText(), PDFOCRRegionEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::Applying, 0));
    QCOMPARE(getRegions(setup, 0).front().name, QStringLiteral("Text block"));

    // The rule of the region: a name, which is no valid text (a lone low surrogate)
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    dialog->getNameField()->setText(QStringLiteral("Bad") + QChar(0xDC00));
    dialog->getSaveButton()->click();
    QCoreApplication::processEvents();
    QVERIFY(dialog);
    QCOMPARE(dialog->getErrorText(), PDFOCRRegionEdits::getInvalidRegionNameText());
    QVERIFY(!state->getSession()->canUndo());
    dialog->getCancelButton()->click();
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::dialogClosedWithoutWrite()
{
    // The region gone (Undo of its making) or a new revision close the dialog without a write
    AppToolShellFixture fixture;
    const PDFDocumentPointer document = createDocument(1);
    Setup setup = createSetup(fixture, document);
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    int regionId = 0;
    QVERIFY(PDFOCRRegionEdits(state).addRegion(0, createRegion(0, QRectF(20, 20, 60, 50), QStringLiteral("Text block")), &regionId).isDone());

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, regionId }).isDone());
    QPointer<QDialog> dialog = setup.regions->getDialog();
    QVERIFY(dialog);
    QVERIFY(pdf::PDFOCRReviewEdits(state).undo().isDone());
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(getRegions(setup, 0).empty());
    QVERIFY(!state->getSession()->canUndo());

    // R12b-9: it says why
    QCOMPARE(setup.regions->getLastRefusal(), PDFAppOcrRegionTexts::getDialogClosedText(PDFOCRRegionEdits::getNoRegionText()));

    QVERIFY(pdf::PDFOCRReviewEdits(state).redo().isDone());
    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, regionId }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> regionDialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(regionDialog);
    regionDialog->getNameField()->setText(QStringLiteral("Other"));
    setup.workspace->setDocument(document, 2, QString(), pdf::PDFDocumentToolRenderContext());
    AppToolShellFixture::settle();
    QVERIFY(!regionDialog);
    QCOMPARE(getRegions(setup, 0).front().name, QStringLiteral("Text block"));
    QCOMPARE(setup.regions->getLastRefusal(), QStringLiteral("The region dialog was closed without a change: The document has changed."));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::doubleClickOpensDialog()
{
    // A double click on the selected region opens its dialog (from the event loop)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint point = toViewPoint(setup.canvas, QPointF(50, 45));

    click(view, point);
    QVERIFY(!setup.regions->getDialog());
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(point), view->mapToGlobal(QPointF(point)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &doubleClick);
    sendMouse(view, QEvent::MouseButtonRelease, point);
    QCoreApplication::processEvents();
    QPointer<QDialog> dialog = setup.regions->getDialog();
    QVERIFY(qobject_cast<pdf::PDFAppOcrRegionDialog*>(dialog.data()));
    QVERIFY(!setup.workspace->getState()->getSession()->canUndo());
    dialog->reject();
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The panel, the menu, the commands
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::panelRows()
{
    // Frame 23: Add region, Add excluded region, Regions from blocks ("Available after the recognition"), a divider,
    // Region properties… and Remove region ("Select a region first"); with a result and a selected region the rows are
    // enabled with the descriptions of the frames; a click closes the panel and starts the command from the event loop
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QToolButton* button = new QToolButton(setup.window);
    button->setCheckable(true);
    QPointer<pdf::PDFAppOcrRegionsPanel> panel = new pdf::PDFAppOcrRegionsPanel(setup.workspace, button, nullptr, button);

    setup.workspace->setCurrentPage(1);
    panel->updateRows();
    QVERIFY(panel->getRow(Command::AddRegion)->isEnabled());
    QCOMPARE(panel->getRow(Command::AddRegion)->getDescription(), QStringLiteral("Drag a rectangle of the area to recognize"));
    QVERIFY(panel->getRow(Command::AddExcluded)->isEnabled());
    QVERIFY(!panel->getRow(Command::FromBlocks)->isEnabled());
    QCOMPARE(panel->getRow(Command::FromBlocks)->getDescription(), QStringLiteral("Available after the recognition"));
    QCOMPARE(panel->getRow(Command::FromBlocks)->accessibleDescription(), QStringLiteral("Available after the recognition"));
    QVERIFY(!panel->getRow(Command::Properties)->isEnabled());
    QCOMPARE(panel->getRow(Command::Properties)->getDescription(), QStringLiteral("Select a region first"));
    QVERIFY(!panel->getRow(Command::Remove)->isEnabled());
    QCOMPARE(panel->getRow(Command::Remove)->getDescription(), QStringLiteral("Select a region first"));

    setup.workspace->setCurrentPage(0);
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }, { createWord(5, QStringLiteral("word"), QRectF(120, 60, 40, 10)) }));
    QVERIFY(setup.regions->selectRegion(0, 1));
    panel->updateRows();
    QVERIFY(panel->getRow(Command::FromBlocks)->isEnabled());
    QVERIFY(panel->getRow(Command::Properties)->isEnabled());
    QCOMPARE(panel->getRow(Command::Properties)->getDescription(), QStringLiteral("Name, type, reading order, languages and layout"));
    QCOMPARE(panel->getRow(Command::Remove)->getDescription(), QStringLiteral("The Delete key removes it too"));

    // Remove region of the panel: the selected region
    panel->getRow(Command::Remove)->click();
    QVERIFY(!panel->isVisible());
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QCoreApplication::processEvents();
    QVERIFY(getRegions(setup, 0).empty());

    // Add region of the panel: the drawing mode; the button is checked while it is active
    panel->getRow(Command::AddRegion)->click();
    QCoreApplication::processEvents();
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), setup.regions->getDrawMode());
    QVERIFY(button->isChecked());
    setup.workspace->getArbiter()->setActiveMode(nullptr);
    QVERIFY(!button->isChecked());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::regionMenu()
{
    // Frame 25: Region properties… and Remove region on a region (their descriptions as tooltips); a page in work
    // disables them with the reason; a triggered item runs from the event loop
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    const PDFAppOcrMenuTarget target{ 0, 0, 0, 1 };

    QPointer<QMenu> menu = setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::Region, target, QPoint(10, 10), setup.canvas);
    QVERIFY(menu);
    QAction* properties = menu->findChild<QAction*>(QStringLiteral("ocrRegionProperties"));
    QAction* remove = menu->findChild<QAction*>(QStringLiteral("ocrRegionRemove"));
    QVERIFY(properties && remove);
    QCOMPARE(properties->text(), QStringLiteral("Region properties…"));
    QCOMPARE(properties->toolTip(), QStringLiteral("Name, type, reading order, languages and layout"));
    QCOMPARE(remove->text(), QStringLiteral("Remove region"));
    QCOMPARE(remove->toolTip(), QStringLiteral("The Delete key removes it too"));
    QVERIFY(properties->isEnabled() && remove->isEnabled());

    remove->trigger();
    setup.workspace->closeMenu();
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QCoreApplication::processEvents();
    QVERIFY(getRegions(setup, 0).empty());
    AppToolShellFixture::settle();

    // In work: disabled with the reason
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    menu = setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::Region, target, QPoint(10, 10), setup.canvas);
    QVERIFY(menu);
    remove = menu->findChild<QAction*>(QStringLiteral("ocrRegionRemove"));
    QVERIFY(remove && !remove->isEnabled());
    QCOMPARE(remove->toolTip(), PDFOCRRegionEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::InWork, 0));
    setup.workspace->closeMenu();
    QVERIFY(state->setPagesInWork(state->getRevision(), { }));
    AppToolShellFixture::settle();

    // Not built: no item
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RegionsMenu, false);
    QVERIFY(!setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::Region, target, QPoint(10, 10), setup.canvas));
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::regionsFromBlocks()
{
    // Regions from blocks: a region for every block of the result (one undo step); refused with its reason when every
    // block has its region
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { }, { createWord(5, QStringLiteral("word"), QRectF(20, 60, 40, 10)) }));
    const PDFAppOcrMenuTarget target = setup.regions->getPanelTarget();
    QVERIFY(setup.regions->getCommandGuard(Command::FromBlocks, target).isDone());
    QVERIFY(setup.regions->executeCommand(Command::FromBlocks, target).isDone());
    QCOMPARE(int(getRegions(setup, 0).size()), 1);
    QVERIFY(setup.workspace->getState()->getSession()->canUndo());

    const pdf::PDFOCRPartOutcome again = setup.regions->executeCommand(Command::FromBlocks, target);
    QCOMPARE(again.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(setup.regions->getLastRefusal(), PDFOCRRegionEdits::getNoBlockWithoutRegionText());
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// Accessibility, bounds and lifetime
// -------------------------------------------------------------------------

void AppToolOcrRegionsTest::accessibleRegions()
{
    // The regions of the shown page among the accessible objects - after the page, before the words, in their reading
    // order: the name of the region, its type and own settings, its rectangle, Selected; the canvas interface lists
    // them first (role Grouping) and the selected region is its focus child
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRRegion second = createRegion(2, QRectF(120, 20, 60, 50), QStringLiteral("Chart"), PDFOCRRegionType::Exclude);
    PDFOCRRegion first = createRegion(7, QRectF(20, 20, 60, 50), QStringLiteral("Text block"));
    first.order = 1;
    second.order = 2;
    QVERIFY(setRecord(setup, 0, { second, first }, { createWord(5, QStringLiteral("word"), QRectF(30, 30, 20, 10)) }));
    PDFAppOcrCanvasPart* canvas = setup.canvas;

    QCOMPARE(canvas->getRegionObjectCount(), 2);
    QCOMPARE(canvas->getObjectCount(0), 4);
    const pdf::PDFAppOcrAccessibleObject regionObject = canvas->getObject(0, 1);
    QCOMPARE(regionObject.kind, PDFAppOcrHitKind::Region);
    QCOMPARE(regionObject.id, 7);
    QCOMPARE(regionObject.name, QStringLiteral("Text block"));
    QCOMPARE(regionObject.description, QStringLiteral("Recognize text, common settings"));
    QCOMPARE(regionObject.pageRect, QRectF(20, 20, 60, 50));
    QVERIFY(!regionObject.isSelected);
    QCOMPARE(canvas->getObject(0, 2).description, QStringLiteral("Leave out"));
    QCOMPARE(canvas->getObject(0, 3).kind, PDFAppOcrHitKind::Word);
    QCOMPARE(canvas->getObject(0, 3).name, QStringLiteral("word"));
    QCOMPARE(canvas->getWordId(0), 5);

    QVERIFY(setup.regions->selectRegion(0, 2));
    QVERIFY(canvas->getObject(0, 2).isSelected);
    pdf::PDFAppOcrAccessibleWords* holder = canvas->getAccessibleWords();
    QCOMPARE(holder->getRegionCount(), 2);
    QCOMPARE(holder->getWordCount(), 1);
    QCOMPARE(holder->getSelectedRegionIndex(), 1);

    QWidget* view = canvas->getCanvasView();
    setup.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.window));
    view->setFocus();
    QVERIFY(view->hasFocus());
    QAccessibleInterface* canvasInterface = QAccessible::queryAccessibleInterface(view);
    QVERIFY(canvasInterface);
    QVERIFY(canvasInterface->childCount() >= 3);
    QAccessibleInterface* child = canvasInterface->child(0);
    QVERIFY(child && child->isValid());
    QCOMPARE(child->role(), QAccessible::Grouping);
    QCOMPARE(child->text(QAccessible::Name), QStringLiteral("Text block"));
    QCOMPARE(canvasInterface->child(2)->role(), QAccessible::StaticText);
    QCOMPARE(canvasInterface->indexOfChild(canvasInterface->child(2)), 2);
    QAccessibleInterface* focus = canvasInterface->focusChild();
    QVERIFY(focus);
    QCOMPARE(focus->text(QAccessible::Name), QStringLiteral("Chart"));
    QVERIFY(focus->state().focused);

    // Hidden regions are no objects
    pdf::PDFAppOcrViewOptions::get(setup.workspace)->setShowRegions(false);
    QCOMPARE(canvas->getRegionObjectCount(), 0);
    QCOMPARE(canvas->getObjectCount(0), 2);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::manyRegions()
{
    // A page with the bound of 10 000 regions stays usable: the hit test finds the one region under the point, the
    // overlaps are capped by the contract (64), the accessible regions by the source (MAXIMUM_OBJECTS - 1) and the canvas
    // says the list is cut
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    std::vector<PDFOCRRegion> regions;
    for (int i = 0; i < pdf::PDFOCRValidator::MaximumRegionsPerPage; ++i)
    {
        // A grid of 100 x 100 cells of 2 x 1 points; every region overlaps its right neighbor by a half (different languages)
        PDFOCRRegion region = createRegion(i + 1, QRectF(qreal(i % 100) * 1.9, qreal(i / 100) * 0.95, 2.0, 1.0), QStringLiteral("R%1").arg(i + 1));
        region.configuration.languages = QStringList{ (i % 2) ? QStringLiteral("eng") : QStringLiteral("deu") };
        regions.push_back(std::move(region));
    }
    QVERIFY(setRecord(setup, 0, std::move(regions)));

    const PDFAppOcrCanvasHit hit = setup.workspace->getArbiter()->hitTestNear(0, QPointF(50 * 1.9 + 0.5, 37 * 0.95 + 0.5), 0.0);
    QCOMPARE(hit.kind, PDFAppOcrHitKind::Region);
    QCOMPARE(hit.id, 37 * 100 + 50 + 1);
    QCOMPARE(int(setup.regions->getOverlaps().size()), PDFOCRRegionEdits::MaximumOverlaps);
    QCOMPARE(setup.canvas->getRegionObjectCount(), pdf::PDFAppOcrAccessibleSource::MAXIMUM_OBJECTS - 1);
    QCOMPARE(setup.canvas->getObjectCount(0), pdf::PDFAppOcrAccessibleSource::MAXIMUM_OBJECTS);
    QCOMPARE(setup.canvas->getObject(0, 1).name, QStringLiteral("R1"));
    QVERIFY2(setup.canvas->accessibleDescription().contains(QStringLiteral("regions of the page are listed")), qPrintable(setup.canvas->accessibleDescription()));
    QVERIFY(!setup.canvas->getCanvasView()->grab().isNull());
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::deletionOrder_data()
{
    QTest::addColumn<int>("order");

    QTest::newRow("canvas retired with the dialog open") << 0;
    QTest::newRow("canvas retired in a drag of a region") << 1;
    QTest::newRow("canvas retired while drawing a band") << 2;
    QTest::newRow("panel open, canvas retired, then the panel") << 3;
    QTest::newRow("workspace first with a region selected") << 4;
    QTest::newRow("canvas retired with interfaces of regions registered") << 5;
}

void AppToolOcrRegionsTest::deletionOrder()
{
    QFETCH(int, order);

    // The canvas with its regions part, its modes, its dialog and the panel of the button go in every order; the real
    // state and PDFOCRRegionEdits; nothing half done is written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    QPointer<pdf::PDFAppOcrWorkspace> workspace = setup.workspace;
    QPointer<PDFAppOcrCanvasPart> canvas = setup.canvas;
    QPointer<PDFAppOcrCanvasRegions> regions = setup.regions;
    QPointer<PDFAppOcrCanvasArbiter> arbiter = workspace->getArbiter();
    pdf::PDFOCRSession* session = workspace->getState()->getSession();
    QWidget* view = canvas->getCanvasView();
    const QPoint regionPoint = toViewPoint(canvas, QPointF(50, 45));

    switch (order)
    {
        case 0:
        {
            QVERIFY(regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
            QPointer<pdf::PDFAppOcrRegionDialog> dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(regions->getDialog());
            QVERIFY(dialog);
            dialog->getNameField()->setText(QStringLiteral("Other"));
            QVERIFY(fixture.retire(canvas));
            QVERIFY(!arbiter->getHitProvider(PDFAppOcrHitKind::Region));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !regions && !dialog);
            QCOMPARE(PDFOCRRegionEdits(workspace->getState()).getRegions(0).front().name, QStringLiteral("Text block"));
            break;
        }

        case 1:
        {
            sendMouse(view, QEvent::MouseButtonPress, regionPoint);
            sendMouse(view, QEvent::MouseMove, regionPoint + QPoint(30, 0));
            QVERIFY(arbiter->hasPointerGrab());
            QVERIFY(regions->isDragging());
            QVERIFY(fixture.retire(canvas));
            QVERIFY(!arbiter->getActiveMode());
            QVERIFY(!arbiter->hasPointerGrab());
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !regions);
            QVERIFY(!session->canUndo());
            QCOMPARE(PDFOCRRegionEdits(workspace->getState()).getRegions(0).front().rect, QRectF(20, 20, 60, 50));
            break;
        }

        case 2:
        {
            QVERIFY(regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
            sendMouse(view, QEvent::MouseButtonPress, toViewPoint(canvas, QPointF(120, 80)));
            sendMouse(view, QEvent::MouseMove, toViewPoint(canvas, QPointF(170, 30)));
            QVERIFY(fixture.retire(canvas));
            QVERIFY(!arbiter->getActiveMode());
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !regions);
            QCOMPARE(int(PDFOCRRegionEdits(workspace->getState()).getRegions(0).size()), 1);
            QVERIFY(!session->canUndo());
            break;
        }

        case 3:
        {
            QToolButton* button = new QToolButton(setup.window);
            QPointer<pdf::PDFAppOcrRegionsPanel> panel = new pdf::PDFAppOcrRegionsPanel(workspace, button, nullptr, button);
            panel->updateRows();
            QVERIFY(regions->selectRegion(0, 1));
            QVERIFY(fixture.retire(canvas));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !regions);

            // The panel without a regions part: every row disabled with a reason, a click does nothing
            panel->updateRows();
            QVERIFY(!panel->getRow(Command::AddRegion)->isEnabled());
            QVERIFY(!panel->getRow(Command::AddRegion)->getDescription().isEmpty());
            panel->getRow(Command::Remove)->click();
            QCoreApplication::processEvents();
            QVERIFY(fixture.retire(panel));
            AppToolShellFixture::settle();
            QVERIFY(!panel);
            QCOMPARE(int(PDFOCRRegionEdits(workspace->getState()).getRegions(0).size()), 1);
            break;
        }

        case 4:
        {
            click(view, regionPoint);
            QVERIFY(regions->getSelectedRegion().isValid());
            AppToolShellFixture::deleteNow(workspace.data());
            QVERIFY(!workspace && !arbiter);
            canvas->getCanvasView()->grab();
            click(view, regionPoint);
            QTest::keyClick(view, Qt::Key_Delete);
            QVERIFY(fixture.retire(canvas));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !regions);
            break;
        }

        case 5:
        {
            QAccessibleInterface* canvasInterface = QAccessible::queryAccessibleInterface(view);
            QVERIFY(canvasInterface && canvasInterface->childCount() >= 1);
            QAccessibleInterface* child = canvasInterface->child(0);
            QVERIFY(child && child->isValid());
            QCOMPARE(child->role(), QAccessible::Grouping);
            const QAccessible::Id id = QAccessible::uniqueId(child);
            QPointer<pdf::PDFAppOcrAccessibleWords> holder = canvas->getAccessibleWords();
            QCOMPARE(holder->getLiveInterfaceCount(), 1);
            QVERIFY(fixture.retire(canvas));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !holder);
            QVERIFY(!QAccessible::accessibleInterface(id));
            break;
        }

        default:
            QFAIL("unknown order");
    }

    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::keyboardWalksRegions()
{
    // R12b-5: with the canvas focused, R selects the next region in the reading order (from the event loop), Shift+R
    // the previous one, after the last the first; Region properties… of the panel is enabled then; the accessible
    // region has the action Press, which selects it. Another active mode keeps its keys (R is not taken).
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRRegion first = createRegion(1, QRectF(10, 10, 40, 30), QStringLiteral("First"));
    first.order = 2;
    PDFOCRRegion second = createRegion(2, QRectF(60, 10, 40, 30), QStringLiteral("Second"));
    second.order = 1;
    PDFOCRRegion third = createRegion(3, QRectF(110, 10, 40, 30), QStringLiteral("Third"));
    third.order = 3;
    QVERIFY(setRecord(setup, 0, { first, second, third }));
    QWidget* view = setup.canvas->getCanvasView();
    view->setFocus();
    const PDFAppOcrMenuTarget panelTarget = setup.regions->getPanelTarget();
    QCOMPARE(setup.regions->getCommandGuard(Command::Properties, panelTarget).reason, PDFAppOcrRegionTexts::getSelectFirstText());

    // The order 1 (region 2) first; the selection waits for the event loop
    QTest::keyClick(view, Qt::Key_R);
    QVERIFY(!setup.regions->getSelectedRegion().isValid());
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, 2 }));
    QVERIFY(setup.regions->getCommandGuard(Command::Properties, setup.regions->getPanelTarget()).isDone());
    QVERIFY(setup.regions->getCommandGuard(Command::Remove, setup.regions->getPanelTarget()).isDone());

    QTest::keyClick(view, Qt::Key_R);
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion().regionId, 1);
    QTest::keyClick(view, Qt::Key_R);
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion().regionId, 3);
    QTest::keyClick(view, Qt::Key_R);
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion().regionId, 2);
    QTest::keyClick(view, Qt::Key_R, Qt::ShiftModifier);
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion().regionId, 3);

    // Another modifier is a shortcut of the application: not taken
    QKeyEvent control(QEvent::KeyPress, Qt::Key_R, Qt::ControlModifier);
    QVERIFY(!setup.workspace->getArbiter()->isKeyWanted(&control));

    // The accessible region: the action Press selects it (from the event loop)
    setup.regions->clearSelection();
    pdf::PDFAppOcrAccessibleWords* accessible = setup.canvas->getAccessibleWords();
    QVERIFY(accessible);
    QAccessibleInterface* region = accessible->getRegionChild(0);
    QVERIFY(region);
    QAccessibleActionInterface* action = region->actionInterface();
    QVERIFY(action);
    QCOMPARE(action->actionNames(), QStringList(QAccessibleActionInterface::pressAction()));
    action->doAction(QAccessibleActionInterface::pressAction());
    QCoreApplication::processEvents();
    QCOMPARE(setup.regions->getSelectedRegion().regionId, setup.canvas->getRegionId(0));

    // Add region: its mode keeps the key
    setup.regions->clearSelection();
    QVERIFY(setup.regions->startDrawing(PDFOCRRegionType::Recognize).isDone());
    QVERIFY(!setup.regions->canWalkRegions());
    QTest::keyClick(view, Qt::Key_R);
    QCoreApplication::processEvents();
    QVERIFY(!setup.regions->getSelectedRegion().isValid());
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), static_cast<pdf::PDFAppOcrCanvasMode*>(setup.regions->getDrawMode()));
    setup.regions->endMode();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::selectedMarkAndCaptions()
{
    // C-2: " *" marks the SELECTED region, painted only (the accessible name and the description never carry it);
    // R12b-13: a caption is elided to the width of its region, a region too small on the screen has none; a move of a
    // drag asks to paint only what it changes
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRRegion longName = createRegion(1, QRectF(20, 20, 60, 50), QString(128, QLatin1Char('W')));
    longName.configuration.segmentation = int(pdf::PDFOCRLayout::SingleBlock);
    const PDFOCRRegion tiny = createRegion(2, QRectF(150, 60, 2, 2), QStringLiteral("Tiny"));
    QVERIFY(setRecord(setup, 0, { longName, tiny }));
    QWidget* view = setup.canvas->getCanvasView();

    view->grab();
    QCOMPARE(setup.regions->getPaintedCaptionCount(), 1);
    QVERIFY(setup.regions->getPaintedSelectedCaption().isEmpty());

    // The elided caption fits the region (with the padding of its chip)
    const QFontMetricsF metrics(pdf::PDFThemeFonts::getFont(QFont::Medium, 11));
    const qreal regionWidth = toView(setup.canvas, longName.rect).width();
    const QString elided = PDFAppOcrCanvasRegions::elideCaption(metrics, longName.name, false, regionWidth);
    QVERIFY(elided.endsWith(QChar(0x2026)));
    QVERIFY(metrics.horizontalAdvance(elided) + 2 * PDFAppOcrCanvasRegions::CAPTION_PADDING <= regionWidth + 1.0);
    QCOMPARE(PDFAppOcrCanvasRegions::elideCaption(metrics, QStringLiteral("Text block"), false, regionWidth), QStringLiteral("Text block"));
    QCOMPARE(PDFAppOcrCanvasRegions::elideCaption(metrics, QStringLiteral("Text block"), false, 1.0), QString(QChar(0x2026)));

    // Selected: the painted caption ends with the mark; the accessible texts do not
    QVERIFY(setup.regions->selectRegion(0, 1));
    view->grab();
    QVERIFY(setup.regions->getPaintedSelectedCaption().endsWith(QStringLiteral(" *")));
    QVERIFY(setup.regions->getPaintedSelectedCaption().contains(QChar(0x2026)));
    QVERIFY(!setup.regions->getCaption(longName).contains(QLatin1Char('*')));
    QVERIFY(!setup.regions->getDescription(longName).contains(QLatin1Char('*')));
    for (int index = 1; index <= 2; ++index)
    {
        const pdf::PDFAppOcrAccessibleObject object = setup.canvas->getObject(0, index);
        QCOMPARE(object.kind, PDFAppOcrHitKind::Region);
        QVERIFY(!object.name.contains(QLatin1Char('*')));
        QVERIFY(!object.description.contains(QLatin1Char('*')));
    }

    // A drag of the selected region: the asked rectangle covers the old and the new place, not the whole view
    const QPoint from = toViewPoint(setup.canvas, QPointF(50, 45));
    const QPoint to = from + QPoint(20, 0);
    sendMouse(view, QEvent::MouseButtonPress, from);
    sendMouse(view, QEvent::MouseMove, from + QPoint(10, 0));
    sendMouse(view, QEvent::MouseMove, to);
    QVERIFY(setup.regions->isDragging());
    const QRect update = setup.regions->getLastDragUpdate();
    const QRect regionNow = toView(setup.canvas, *setup.regions->getDragRect()).toAlignedRect();
    QVERIFY(update.contains(regionNow.adjusted(1, 1, -1, -1)));
    QVERIFY(update.width() < view->width());
    QVERIFY(update.height() < view->height());
    sendMouse(view, QEvent::MouseButtonRelease, to);
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::rightPressSelectsRegion()
{
    // R12b-12, frame 25 ("As 24"): the context menu of a region selects it first (handles, the status of 24)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Text block")) }));
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint point = toViewPoint(setup.canvas, QPointF(50, 45));

    QContextMenuEvent event(QContextMenuEvent::Mouse, point, view->mapToGlobal(point));
    QCoreApplication::sendEvent(view, &event);
    QCOMPARE(setup.regions->getSelectedRegion(), (PDFAppOcrRegionSelection{ 0, 1 }));
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), static_cast<pdf::PDFAppOcrCanvasMode*>(setup.regions->getSelectMode()));
    QCOMPARE(setup.regions->getStatusText(), PDFAppOcrRegionTexts::getSelectedStatus(QStringLiteral("Text block")));
    setup.workspace->closeMenu();
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::replacedDialogAnswersNobody()
{
    // R12b-8 / C-5: the dialog of region 1 replaced by the dialog of region 2 (a program path); the late Rejected of the
    // first one (from the event loop) must not forget the second - its Save Region writes region 2
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setRecord(setup, 0, { createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("One")), createRegion(2, QRectF(100, 20, 60, 50), QStringLiteral("Two")) }));

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    QPointer<QDialog> first = setup.regions->getDialog();
    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 2 }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> second = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(second);
    QVERIFY(first != second);

    // Plain event processing (not QTRY_*, which delivers the deferred deletions)
    for (int i = 0; i < 3; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(setup.regions->getDialog(), second.data());
    second->getNameField()->setText(QStringLiteral("Renamed"));
    second->getSaveButton()->click();
    AppToolShellFixture::settle();
    QCOMPARE(getRegions(setup, 0).at(1).name, QStringLiteral("Renamed"));
    QCOMPARE(getRegions(setup, 0).at(0).name, QStringLiteral("One"));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::dialogLanguagesInOrder()
{
    // C-3, frame 28: the languages of a region are a list with an order (the panel of the page settings dialog):
    // Alt+Down moves the current language, Save Region writes the new order. The rows and the text are the codes: the
    // pool is held until the save, so the first refresh of the models cannot bring the names meanwhile (C-14, REZ: the
    // row depended on that timing as dialogSavesRegion did)
    AppToolShellFixture fixture;
    PoolHold hold;
    QVERIFY(QTest::qWaitFor([&hold]() { return hold.isHeld(); }, getTimeLimit()));
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRRegion region = createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Region 1"));
    region.configuration.languages = QStringList{ QStringLiteral("deu"), QStringLiteral("eng") };
    QVERIFY(setRecord(setup, 0, { region }));

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(dialog);
    dialog->getLanguagesBox()->showPopup();
    pdf::PDFAppOcrPageLanguagesPanel* panel = dialog->getLanguagesPanel();
    QVERIFY(panel);
    QCOMPARE(panel->getRowIds(), QStringList({ QStringLiteral("deu"), QStringLiteral("eng") }));
    panel->getList()->setCurrentIndex(panel->findRow(QStringLiteral("deu")));
    QTest::keyClick(panel->getList(), Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(dialog->getOwnLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("eng"), QStringLiteral("deu") })));
    QCOMPARE(dialog->getLanguagesBox()->currentText(), QStringLiteral("eng + deu"));
    panel->close();
    dialog->getSaveButton()->click();
    hold.release();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(getRegions(setup, 0).front().configuration.languages, QStringList({ QStringLiteral("eng"), QStringLiteral("deu") }));
    deleteSetup(fixture, setup);
}

void AppToolOcrRegionsTest::openLanguagesPanelGetsTheNames()
{
    // C-14 (REZ): the languages panel of the region dialog (the panel of the page settings dialog) opens before the model
    // list knows any name - every thread of the pool is held, so the first refresh of the models cannot end: its rows
    // are the codes of the own list. Released, the list comes (the bundled catalog: "English", "German"; the model
    // folders of the program are its temporary ones) and the OPEN panel shows the names - the checked rows stay checked
    // and first in their order, the search text and the current row stay. A build without the engine of the managed
    // models (PDF4QT_ENABLE_OCR off) has no list: the codes stay.
    AppToolShellFixture fixture;
    PoolHold hold;
    QVERIFY(QTest::qWaitFor([&hold]() { return hold.isHeld(); }, getTimeLimit()));
    Setup setup = createSetup(fixture, createDocument(1));
    pdf::PDFOCRRuntime* runtime = setup.workspace->getRuntime();
    QVERIFY(runtime);
    QVERIFY(!runtime->isModelListReady());
    PDFOCRRegion region = createRegion(1, QRectF(20, 20, 60, 50), QStringLiteral("Region 1"));
    region.configuration.languages = QStringList{ QStringLiteral("eng"), QStringLiteral("deu") };
    QVERIFY(setRecord(setup, 0, { region }));

    QVERIFY(setup.regions->executeCommand(Command::Properties, PDFAppOcrMenuTarget{ 0, 0, 0, 1 }).isDone());
    QPointer<pdf::PDFAppOcrRegionDialog> dialog = qobject_cast<pdf::PDFAppOcrRegionDialog*>(setup.regions->getDialog());
    QVERIFY(dialog);
    dialog->getLanguagesBox()->showPopup();
    QPointer<pdf::PDFAppOcrPageLanguagesPanel> panel = dialog->getLanguagesPanel();
    QVERIFY(panel);
    panel->getSearchField()->setText(QStringLiteral("e"));
    panel->getList()->setCurrentIndex(panel->findRow(QStringLiteral("deu")));
    QCOMPARE(panel->getRowIds(), QStringList({ QStringLiteral("eng"), QStringLiteral("deu") }));
    QCOMPARE(panel->findRow(QStringLiteral("eng")).data().toString(), QStringLiteral("eng"));
    QCOMPARE(panel->findRow(QStringLiteral("deu")).data().toString(), QStringLiteral("deu"));

    hold.release();
    QTRY_VERIFY_WITH_TIMEOUT(runtime->isModelListReady() && !runtime->isModelRefreshRunning(), getTimeLimit());
    QCoreApplication::processEvents();
    const std::shared_ptr<pdf::PDFOCREngineFactory> engine = pdf::PDFOCREngineRegistry::getInstance()->getFactory(pdf::PDFAppOcrSettingsBinder::getConfiguration(setup.workspace).engineId);
    const bool hasManagedList = engine && engine->usesManagedModels();
    QVERIFY(panel);
    QCOMPARE(panel->findRow(QStringLiteral("eng")).data().toString(), hasManagedList ? QStringLiteral("English") : QStringLiteral("eng"));
    QCOMPARE(panel->findRow(QStringLiteral("deu")).data().toString(), hasManagedList ? QStringLiteral("German") : QStringLiteral("deu"));
    QCOMPARE(panel->getRowIds().mid(0, 2), QStringList({ QStringLiteral("eng"), QStringLiteral("deu") }));
    QCOMPARE(panel->findRow(QStringLiteral("eng")).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(panel->findRow(QStringLiteral("deu")).data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QCOMPARE(panel->getRowIds().size() > 2, hasManagedList);
    QCOMPARE(panel->getSearchField()->text(), QStringLiteral("e"));
    QCOMPARE(panel->getList()->currentIndex().data(pdf::PDFAppOcrPageLanguagesPanel::MODEL_ID_ROLE).toString(), QStringLiteral("deu"));
    QCOMPARE(dialog->getOwnLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("eng"), QStringLiteral("deu") })));

    // A click the relay of the list has queued is handled on the rows it was made on when the list changes right after
    // it (the panel rebuilds its rows from the event loop, after the click): "deu" is unchecked
    Q_EMIT panel->getList()->clicked(panel->findRow(QStringLiteral("deu")));
    Q_EMIT runtime->modelsRefreshed();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY(panel);
    QCOMPARE(dialog->getOwnLanguages(), std::optional<QStringList>(QStringList({ QStringLiteral("eng") })));
    QCOMPARE(panel->findRow(QStringLiteral("deu")).data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));

    panel->close();
    dialog->getCancelButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    deleteSetup(fixture, setup);
}

QTEST_MAIN(AppToolOcrRegionsTest)
#include "tst_apptoolocrregionstest.moc"
