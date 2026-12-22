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

// Recognize Text, O3 package WORDS: the words on the canvas - the pointer and the keys of the canvas reaching the
// arbiter (PDFAppOcrCanvasArbiter: the mode first, the hit order, the grab), the hit providers Word and Handle, the
// mark of the current word of the review cursor, the popup at the word (frames 65 - 68), the modes Edit box and Add
// text line and the dialog Insert word after (frames 70 - 73), the menu items, the accessible words and the deletion
// order. Expected values come from the frames (GUI_overhaul/ocr_tool/navrh.md 2.4), the contracts of the headers and
// hand-made pages: a page of 200 x 100 points, words at known rectangles, the mapping of the view written by hand.

#include "apptoolshellfixture.h"

#include "pdfappocraccessiblewords.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrreviewcommands.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrsnippet.h"
#include "pdfappocrwords.h"
#include "pdfappocrwordsmodes.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfconstants.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrenvironment.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdftooltip.h"

#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtTest>

#include <array>
#include <cmath>
#include <functional>
#include <memory>

using namespace pdftest;
using pdf::PDFAppOcrCanvasArbiter;
using pdf::PDFAppOcrCanvasHit;
using pdf::PDFAppOcrCanvasPart;
using pdf::PDFAppOcrCanvasPointer;
using pdf::PDFAppOcrCanvasWords;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFAppOcrHitKind;
using pdf::PDFDocumentPointer;
using pdf::PDFInteger;
using pdf::PDFOCRPageResult;
using pdf::PDFOCRQuad;
using pdf::PDFOCRReviewState;
using pdf::PDFOCRWord;
using Kind = pdf::PDFOCRCanvasImageRequest::Kind;

/// A mode, which records what reaches it
class AppToolOcrWordsTestMode : public pdf::PDFAppOcrCanvasMode
{
public:
    virtual QString getId() const override { return QStringLiteral("test"); }
    virtual QString getHint() const override { return QStringLiteral("Test mode"); }
    virtual void activate() override { ++activations; }
    virtual void deactivate() override { ++deactivations; }
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer) override { presses.push_back(pointer); return isTaking; }
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer) override { moves.push_back(pointer); return true; }
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer) override { releases.push_back(pointer); return true; }
    virtual void cancelPointer() override { ++cancels; }
    virtual bool keyPress(QKeyEvent* event) override { keys.push_back(event->key()); return isTakingKeys; }

    bool isTaking = true;
    bool isTakingKeys = false;
    int activations = 0;
    int deactivations = 0;
    int cancels = 0;
    std::vector<PDFAppOcrCanvasPointer> presses;
    std::vector<PDFAppOcrCanvasPointer> moves;
    std::vector<PDFAppOcrCanvasPointer> releases;
    std::vector<int> keys;
};

/// A provider of one kind, which records what reaches it
class AppToolOcrWordsTestProvider : public pdf::PDFAppOcrCanvasHitProvider
{
public:
    explicit AppToolOcrWordsTestProvider(PDFAppOcrHitKind kind) : m_kind(kind) { }

    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const override { return hitTestNear(pageIndex, pagePoint, 0.0); }
    virtual PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const override
    {
        Q_UNUSED(pagePoint);
        tolerances.push_back(tolerance);
        PDFAppOcrCanvasHit hit;
        hit.pageIndex = pageIndex;
        if (isHit)
        {
            hit.kind = m_kind;
            hit.id = 7;
        }
        return hit;
    }
    virtual void pointerPressed(const PDFAppOcrCanvasHit& hit) override { heard.push_back(hit); }
    virtual bool pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer) override { Q_UNUSED(pointer); pressed.push_back(hit); return isTaking; }
    virtual void moveObject(const PDFAppOcrCanvasPointer& pointer) override { Q_UNUSED(pointer); ++moves; }
    virtual void releaseObject(const PDFAppOcrCanvasPointer& pointer) override { Q_UNUSED(pointer); ++releases; }
    virtual void cancelPointer() override { ++cancels; }
    virtual bool keyPress(QKeyEvent* event) override { keys.push_back(event->key()); return isTakingKeys; }
    virtual bool isKeyWanted(const QKeyEvent* event) const override { return isTakingKeys && event->key() == Qt::Key_F2; }

    bool isHit = true;
    bool isTaking = true;
    bool isTakingKeys = false;
    mutable std::vector<qreal> tolerances;
    std::vector<PDFAppOcrCanvasHit> heard;
    std::vector<PDFAppOcrCanvasHit> pressed;
    int moves = 0;
    int releases = 0;
    int cancels = 0;
    std::vector<int> keys;

private:
    PDFAppOcrHitKind m_kind;
};

class AppToolOcrWordsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // The arbiter and the canvas
    void arbiterRoutesPointer();
    void arbiterCancelsGrab();
    void arbiterKeys();
    void canvasPointerMapping_data();
    void canvasPointerMapping();
    void canvasMouseReachesArbiter();
    void canvasPageChangeCancelsDrag();

    // The hit providers and the current word
    void hitWordOnRotatedQuad();
    void currentWordMarkAndScroll();
    void canvasKeysOpenPopup();

    // The popup at the word
    void clickOpensPopupOnAnyWord();
    void dragFromWordIsNoClick();
    void pressElsewhereClosesPopup();
    void popupTexts_data();
    void popupTexts();
    void popupConfirmMovesToNextWord();
    void popupKeys();
    void popupFollowsCursorToOtherPage();
    void popupShowsRefusal();
    void popupCopyGuard();
    void morePanelEmitsSignal();
    void popupChangedIsQueued();

    // The modes
    void editBoxMovesBoxOneStep();
    void editBoxCornerOfRotatedWord();
    void editBoxEscapeWritesNothing();
    void editBoxRefusedByGuard();
    void editBoxKeys();
    void insertWordDialog();
    void replacedInsertDialogAnswersNobody();
    void textLineDrawsAndAdds();
    void textLineGuardBeforeDrawing();
    void textLineTooSmallIsDropped();
    void menuItems();

    // Accessibility and lifetime
    void accessibleWords();
    void deletionOrder_data();
    void deletionOrder();

    // The fixes of stage O3 after R11b (FX11b) and the builds B3, B6, B7
    void secondButtonCancelsGrab();
    void editBoxStaysOnPage();
    void textLineCutToPage();
    void popupTypedTextIsNotLostSilently();
    void popupEnterOnButton();
    void splitAtCursorFromPopup();
    void textLineDialogShowsArea();
    void reviewCardShowsWord();
    void accessibleWordsAsChildren();

    // The fixes after the review R11c (stage O3, FX11c)
    void wordToolTip();

private:
    static int timeout(int milliseconds = 30000);

    /// Pages of 200 x 100 points with a gray stripe (nothing to recognize: the results are hand-made)
    static PDFDocumentPointer createDocument(int pageCount);

    /// A word of the result in the canonical page space (originalText = text)
    static PDFOCRWord createWord(int id, const QString& text, const QRectF& rect, double confidence, PDFOCRReviewState state);

    /// A result of the page with one block of one line of the words
    static PDFOCRPageResult createResult(PDFInteger pageIndex, std::vector<PDFOCRWord> words);

    /// The workspace on the document, the canvas over it (800 x 600, shown) and the words part made by the
    /// tool contribution of the package
    struct Setup
    {
        QPointer<QWidget> window;               ///< The window of the canvas (the parent of its dialogs)
        QPointer<pdf::PDFAppOcrWorkspace> workspace;
        QPointer<PDFAppOcrCanvasPart> canvas;
        QPointer<PDFAppOcrCanvasWords> words;
    };
    static Setup createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document);
    static void deleteSetup(AppToolShellFixture& fixture, Setup& setup);

    /// The result of the page into the held revision
    static bool setResult(Setup& setup, PDFOCRPageResult result);

    /// Waits until the canvas shows the done image of its page (no work runs)
    static bool waitForCanvasImage(PDFAppOcrCanvasPart* canvas);

    /// A page of 200 x 100 points with content the renderer draws (a gray stripe y 45 .. 55): the canvas gets its image
    static PDFDocumentPointer createRenderableDocument();

    /// The rectangle of the page space in the view on an unrotated page of 200 x 100 points
    static QRectF toView(PDFAppOcrCanvasPart* canvas, const QRectF& pageRect);
    static QPoint toViewPoint(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint);

    /// A mouse event of the left button to the view (press, move with the button held, release)
    static void sendMouse(QWidget* view, QEvent::Type type, const QPoint& point);
    static void click(QWidget* view, const QPoint& point);

    /// A label of the widget has the text
    static bool hasLabel(const QWidget* widget, const QString& text);

    static int countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate);
    static bool isBlue(QRgb rgb) { return qBlue(rgb) - qRed(rgb) > 40; }

    QTemporaryDir m_temporaryDirectory;
};

int AppToolOcrWordsTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrWordsTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
}

void AppToolOcrWordsTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrWordsTest::init()
{
    // A row has only the canvas, the words and the review: the tools are registered before the registry is cleared, so
    // the context of the row adds no parts
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    PDFAppOcrCanvasPart::registerPart();
    PDFAppOcrCanvasWords::registerPart();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
}

void AppToolOcrWordsTest::cleanup()
{
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

PDFDocumentPointer AppToolOcrWordsTest::createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        builder.appendPage(QRectF(0, 0, 200, 100));
    }
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

PDFOCRWord AppToolOcrWordsTest::createWord(int id, const QString& text, const QRectF& rect, double confidence, PDFOCRReviewState state)
{
    PDFOCRWord word;
    word.id = id;
    word.text = text;
    word.originalText = text;
    word.quad = PDFOCRQuad::fromRect(rect);
    word.confidence = confidence >= 0.0 ? pdf::PDFOCRConfidence::fromRaw(confidence, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word) : pdf::PDFOCRConfidence::unknown();
    word.reviewState = state;
    word.inDictionary = true;
    return word;
}

PDFOCRPageResult AppToolOcrWordsTest::createResult(PDFInteger pageIndex, std::vector<PDFOCRWord> words)
{
    PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = words.empty() ? pdf::PDFOCRPageState::NoText : pdf::PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fingerprint");
    // The identifiers of the block and the line differ from the words (a result has one set of identifiers)
    pdf::PDFOCRBlock block;
    block.id = 90001;
    pdf::PDFOCRLine line;
    line.id = 90002;
    line.words = std::move(words);
    line.updateGeometryFromWords();
    block.lines.push_back(std::move(line));
    if (!block.lines.front().words.empty())
    {
        result.blocks.push_back(std::move(block));
    }
    result.nextId = 100000;
    return result;
}

AppToolOcrWordsTest::Setup AppToolOcrWordsTest::createSetup(AppToolShellFixture& fixture, const PDFDocumentPointer& document)
{
    Q_UNUSED(fixture);
    Setup setup;
    setup.workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    setup.workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext());
    setup.workspace->setCurrentPage(0);
    // The canvas in a window of its own, as in the tool (a dialog belongs to the window)
    setup.window = new QWidget(nullptr);
    QVBoxLayout* layout = new QVBoxLayout(setup.window);
    layout->setContentsMargins(0, 0, 0, 0);
    setup.canvas = new PDFAppOcrCanvasPart(setup.workspace, setup.window);
    layout->addWidget(setup.canvas);
    setup.window->resize(800, 600);
    setup.window->show();
    QCoreApplication::processEvents();

    // The tool contribution of the package makes the words part of the canvas
    pdf::PDFAppOcrToolParts parts;
    parts.workspace = setup.workspace;
    parts.arbiter = setup.workspace->getArbiter();
    parts.canvas = setup.canvas;
    pdf::PDFAppOcrContributions::attachTool(parts);
    setup.words = PDFAppOcrCanvasWords::get(setup.workspace);
    return setup;
}

void AppToolOcrWordsTest::deleteSetup(AppToolShellFixture& fixture, Setup& setup)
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

bool AppToolOcrWordsTest::setResult(Setup& setup, PDFOCRPageResult result)
{
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    const bool isSet = state->setPageResult(state->getRevision(), std::move(result));
    QCoreApplication::processEvents();
    return isSet;
}

PDFDocumentPointer AppToolOcrWordsTest::createRenderableDocument()
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 100));
    QByteArray content = QByteArrayLiteral("0.5 g 0 45 200 10 re f");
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
    return PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
}

bool AppToolOcrWordsTest::waitForCanvasImage(PDFAppOcrCanvasPart* canvas)
{
    return AppToolShellFixture::waitFor([canvas]()
    {
        const pdf::PDFOCRCanvasImages* images = canvas->getImages(Kind::Original);
        return !canvas->isBusy() && images->getImage().outcome.isDone() && images->getImage().request.pageIndex == canvas->getShownPage() && !images->isRunning();
    }, timeout(15000));
}

QRectF AppToolOcrWordsTest::toView(PDFAppOcrCanvasPart* canvas, const QRectF& pageRect)
{
    // The page of 200 x 100 points fills its pane; the y axis of the page grows upwards
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    const qreal sx = pane.width() / 200.0;
    const qreal sy = pane.height() / 100.0;
    return QRectF(pane.left() + pageRect.left() * sx, pane.top() + (100.0 - pageRect.bottom()) * sy, pageRect.width() * sx, pageRect.height() * sy);
}

QPoint AppToolOcrWordsTest::toViewPoint(PDFAppOcrCanvasPart* canvas, const QPointF& pagePoint)
{
    return toView(canvas, QRectF(pagePoint, QSizeF(0, 0))).topLeft().toPoint();
}

void AppToolOcrWordsTest::sendMouse(QWidget* view, QEvent::Type type, const QPoint& point)
{
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, QPointF(point), view->mapToGlobal(QPointF(point)), button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &event);
}

void AppToolOcrWordsTest::click(QWidget* view, const QPoint& point)
{
    sendMouse(view, QEvent::MouseButtonPress, point);
    sendMouse(view, QEvent::MouseButtonRelease, point);
}

bool AppToolOcrWordsTest::hasLabel(const QWidget* widget, const QString& text)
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

int AppToolOcrWordsTest::countPixels(const QImage& image, const QRect& rect, const std::function<bool(QRgb)>& predicate)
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

// -------------------------------------------------------------------------
// The arbiter and the canvas
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::arbiterRoutesPointer()
{
    // pdfappocrcanvas.h: every provider hears a press; without a mode the provider of the hit takes it and holds the
    // grab (its moves and its release); an active mode gets the press first and, taking it, the drag - the provider
    // is not asked to press; a mode that does not take it leaves the press to the hit order
    PDFAppOcrCanvasArbiter arbiter(nullptr);
    AppToolOcrWordsTestMode mode;
    AppToolOcrWordsTestProvider provider(PDFAppOcrHitKind::Word);
    arbiter.setHitProvider(PDFAppOcrHitKind::Word, &provider);

    PDFAppOcrCanvasPointer pointer;
    pointer.pageIndex = 0;
    pointer.pagePoint = QPointF(10, 10);
    pointer.tolerance = 2.0;
    pointer.buttons = Qt::LeftButton;   // R11b-10: a drag goes on with the left button held

    QVERIFY(arbiter.mousePress(pointer));
    QCOMPARE(int(provider.heard.size()), 1);
    QCOMPARE(provider.heard.front().kind, PDFAppOcrHitKind::Word);
    QCOMPARE(int(provider.pressed.size()), 1);
    QCOMPARE(provider.pressed.front().id, 7);
    QCOMPARE(provider.tolerances.back(), 2.0);
    QVERIFY(arbiter.hasPointerGrab());
    QVERIFY(arbiter.mouseMove(pointer));
    QCOMPARE(provider.moves, 1);
    QVERIFY(arbiter.mouseRelease(pointer));
    QCOMPARE(provider.releases, 1);
    QVERIFY(!arbiter.hasPointerGrab());

    // The active mode first: it takes the press and its drag
    QVERIFY(arbiter.setActiveMode(&mode));
    QVERIFY(arbiter.mousePress(pointer));
    QCOMPARE(int(mode.presses.size()), 1);
    QCOMPARE(int(provider.heard.size()), 2);
    QCOMPARE(int(provider.pressed.size()), 1);
    QVERIFY(arbiter.mouseMove(pointer));
    QCOMPARE(int(mode.moves.size()), 1);
    QCOMPARE(provider.moves, 1);
    QVERIFY(arbiter.mouseRelease(pointer));
    QCOMPARE(int(mode.releases.size()), 1);
    QCOMPARE(provider.releases, 1);

    // A mode, which does not take the press, leaves it to the provider of the hit
    mode.isTaking = false;
    QVERIFY(arbiter.mousePress(pointer));
    QCOMPARE(int(mode.presses.size()), 2);
    QCOMPARE(int(provider.pressed.size()), 2);
    QVERIFY(arbiter.mouseRelease(pointer));
    QCOMPARE(provider.releases, 2);

    // Nothing hit, no mode: nobody takes the press, the providers heard it with the kind None
    arbiter.setActiveMode(nullptr);
    provider.isHit = false;
    QVERIFY(!arbiter.mousePress(pointer));
    QCOMPARE(provider.heard.back().kind, PDFAppOcrHitKind::None);
    QCOMPARE(int(provider.pressed.size()), 2);
    arbiter.removeHitProvider(&provider);
}

void AppToolOcrWordsTest::arbiterCancelsGrab()
{
    // A mode that starts ends the drag of the provider (cancelPointer, once); a mode that goes in its drag only
    // loses the grab (nothing of it is called); the moves after it reach nobody
    PDFAppOcrCanvasArbiter arbiter(nullptr);
    AppToolOcrWordsTestMode mode;
    AppToolOcrWordsTestProvider provider(PDFAppOcrHitKind::Word);
    arbiter.setHitProvider(PDFAppOcrHitKind::Word, &provider);
    PDFAppOcrCanvasPointer pointer;
    pointer.pageIndex = 0;

    QVERIFY(arbiter.mousePress(pointer));
    QVERIFY(arbiter.setActiveMode(&mode));
    QCOMPARE(provider.cancels, 1);
    QVERIFY(!arbiter.hasPointerGrab());
    QVERIFY(arbiter.mouseRelease(pointer) == false);
    QCOMPARE(provider.releases, 0);

    QVERIFY(arbiter.mousePress(pointer));
    QVERIFY(arbiter.hasPointerGrab());
    arbiter.removeMode(&mode);
    QVERIFY(!arbiter.hasPointerGrab());
    QCOMPARE(mode.cancels, 0);
    QVERIFY(!arbiter.mouseMove(pointer));
    QCOMPARE(int(mode.moves.size()), 0);

    // cancelPointer of the canvas tells the holder once
    QVERIFY(arbiter.mousePress(pointer));
    arbiter.cancelPointer();
    arbiter.cancelPointer();
    QCOMPARE(provider.cancels, 2);
    arbiter.removeHitProvider(&provider);
}

void AppToolOcrWordsTest::arbiterKeys()
{
    // A key goes to the active mode first, then to the providers in the hit order; isKeyWanted asks the same
    PDFAppOcrCanvasArbiter arbiter(nullptr);
    AppToolOcrWordsTestMode mode;
    AppToolOcrWordsTestProvider handles(PDFAppOcrHitKind::Handle);
    AppToolOcrWordsTestProvider words(PDFAppOcrHitKind::Word);
    arbiter.setHitProvider(PDFAppOcrHitKind::Handle, &handles);
    arbiter.setHitProvider(PDFAppOcrHitKind::Word, &words);
    arbiter.setActiveMode(&mode);
    words.isTakingKeys = true;

    QKeyEvent key(QEvent::KeyPress, Qt::Key_F2, Qt::NoModifier);
    QVERIFY(arbiter.isKeyWanted(&key));
    QVERIFY(arbiter.keyPress(&key));
    QCOMPARE(mode.keys, std::vector<int>({ Qt::Key_F2 }));
    QCOMPARE(handles.keys, std::vector<int>({ Qt::Key_F2 }));
    QCOMPARE(words.keys, std::vector<int>({ Qt::Key_F2 }));

    // The mode takes it: the providers do not see it
    mode.isTakingKeys = true;
    QVERIFY(arbiter.keyPress(&key));
    QCOMPARE(int(words.keys.size()), 1);
    QKeyEvent other(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier);
    QVERIFY(!arbiter.isKeyWanted(&other));
    arbiter.setActiveMode(nullptr);
    arbiter.removeHitProvider(&handles);
    arbiter.removeHitProvider(&words);
}

void AppToolOcrWordsTest::canvasPointerMapping_data()
{
    QTest::addColumn<bool>("isRotated");
    QTest::newRow("unrotated") << false;
    QTest::newRow("rotated 90 with a crop box") << true;
}

void AppToolOcrWordsTest::canvasPointerMapping()
{
    QFETCH(bool, isRotated);

    // The pointer of the canvas: the point of the view mapped to the canonical page space by the pane, the tolerance
    // HIT_TOLERANCE (4) pixels as a length of the page. Hand mapping: the unrotated page of 200 x 100 points fills its
    // pane; the page 300 x 200 with the crop box (50, 50) - (250, 150) and /Rotate 90 shows the canonical point (x, y)
    // at ((y - 50) * s, (x - 50) * s) of its pane (s = the pane width / 100)
    AppToolShellFixture fixture;
    PDFDocumentPointer document;
    if (isRotated)
    {
        pdf::PDFDocumentBuilder builder;
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 200));
        builder.setPageCropBox(page, QRectF(50, 50, 200, 100));
        builder.setPageRotation(page, pdf::PageRotation::Rotate90);
        document = PDFDocumentPointer(new pdf::PDFDocument(builder.build()));
    }
    else
    {
        document = createDocument(1);
    }
    Setup setup = createSetup(fixture, document);
    PDFAppOcrCanvasPart* canvas = setup.canvas;
    const QRectF pane = canvas->getPaneRect(Kind::Original);
    QVERIFY(!pane.isEmpty());

    const QPointF canonical = isRotated ? QPointF(150, 80) : QPointF(100, 50);
    const qreal s = isRotated ? pane.width() / 100.0 : pane.width() / 200.0;
    const QPointF viewPoint = isRotated ? pane.topLeft() + QPointF((canonical.y() - 50.0) * s, (canonical.x() - 50.0) * s)
                                        : pane.topLeft() + QPointF(canonical.x() * s, (100.0 - canonical.y()) * s);
    const PDFAppOcrCanvasPointer pointer = canvas->createPointer(viewPoint);
    QCOMPARE(pointer.pageIndex, PDFInteger(0));
    QVERIFY2(QLineF(pointer.pagePoint, canonical).length() < 0.05, qPrintable(QStringLiteral("%1 %2").arg(pointer.pagePoint.x()).arg(pointer.pagePoint.y())));
    QVERIFY2(qAbs(pointer.tolerance - 4.0 / s) < 1e-3, qPrintable(QString::number(pointer.tolerance)));
    QVERIFY(QLineF(pointer.pageToView.map(pointer.pagePoint), viewPoint).length() < 1e-6);

    // The track around the page is no page
    QCOMPARE(canvas->createPointer(QPointF(2, 2)).pageIndex, PDFInteger(-1));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::canvasMouseReachesArbiter()
{
    // The press, the moves and the release of the view reach the active mode as pointers of the page; a drag that
    // leaves the pane is still mapped by the pane of its press (the page stays its page)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    AppToolOcrWordsTestMode mode;
    setup.workspace->getArbiter()->setActiveMode(&mode);
    QWidget* view = setup.canvas->getCanvasView();

    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(50, 50)));
    QCOMPARE(int(mode.presses.size()), 1);
    QVERIFY(QLineF(mode.presses.front().pagePoint, QPointF(50, 50)).length() < 1.0);
    sendMouse(view, QEvent::MouseMove, QPoint(2, 2));
    QCOMPARE(int(mode.moves.size()), 1);
    QCOMPARE(mode.moves.front().pageIndex, PDFInteger(0));
    QVERIFY(mode.moves.front().pagePoint.x() < 0.0 && mode.moves.front().pagePoint.y() > 100.0);
    sendMouse(view, QEvent::MouseButtonRelease, QPoint(2, 2));
    QCOMPARE(int(mode.releases.size()), 1);
    QCOMPARE(mode.releases.front().pageIndex, PDFInteger(0));

    setup.workspace->getArbiter()->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::canvasPageChangeCancelsDrag()
{
    // A page change ends the drag of the arbiter (cancelPointer of the mode, nothing half done); the retire of the
    // canvas too
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    AppToolOcrWordsTestMode mode;
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    arbiter->setActiveMode(&mode);
    QWidget* view = setup.canvas->getCanvasView();

    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(50, 50)));
    QVERIFY(arbiter->hasPointerGrab());
    setup.workspace->setCurrentPage(1);
    QCOMPARE(mode.cancels, 1);
    QVERIFY(!arbiter->hasPointerGrab());

    sendMouse(view, QEvent::MouseButtonPress, toViewPoint(setup.canvas, QPointF(50, 50)));
    QVERIFY(arbiter->hasPointerGrab());
    fixture.retire(setup.canvas);
    QCOMPARE(mode.cancels, 2);
    QVERIFY(!arbiter->hasPointerGrab());
    arbiter->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The hit providers and the current word
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::hitWordOnRotatedQuad()
{
    // The quad of a word turned by 45 degrees: o = (70, 30), along u = (1, 1) / sqrt 2, up n = (-1, 1) / sqrt 2, 40 x 10.
    // The point (95, 35) lies in its bounding rectangle but 14.14 below its bottom edge: no word; o + 20 u + 5 n
    // inside; o + 20 u - 1 n one unit below the edge: a word with the tolerance 2, none with 0.5
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    const qreal r = std::sqrt(0.5);
    const QPointF o(70, 30);
    const QPointF u(r, r);
    const QPointF n(-r, r);
    PDFOCRWord word = createWord(5, QStringLiteral("turned"), QRectF(), 30.0, PDFOCRReviewState::Unreviewed);
    word.quad.points = { o, o + 40.0 * u, o + 40.0 * u + 10.0 * n, o + 10.0 * n };
    QVERIFY(setResult(setup, createResult(0, { word })));
    PDFAppOcrCanvasWords* words = setup.words;
    QVERIFY(words);

    QVERIFY(word.quad.boundingRect().contains(QPointF(95, 35)));
    QCOMPARE(words->hitWord(0, QPointF(95, 35), 2.0).kind, PDFAppOcrHitKind::None);
    const PDFAppOcrCanvasHit inside = words->hitWord(0, o + 20.0 * u + 5.0 * n, 0.0);
    QCOMPARE(inside.kind, PDFAppOcrHitKind::Word);
    QCOMPARE(inside.id, 5);
    QCOMPARE(words->hitWord(0, o + 20.0 * u - 1.0 * n, 2.0).kind, PDFAppOcrHitKind::Word);
    QCOMPARE(words->hitWord(0, o + 20.0 * u - 1.0 * n, 0.5).kind, PDFAppOcrHitKind::None);
    QCOMPARE(words->hitWord(1, o + 20.0 * u + 5.0 * n, 0.0).kind, PDFAppOcrHitKind::None);

    // The hit order of the arbiter asks the word provider with the tolerance
    QCOMPARE(setup.workspace->getArbiter()->hitTestNear(0, o + 20.0 * u - 1.0 * n, 2.0).kind, PDFAppOcrHitKind::Word);

    // Rule B: without the review built, no word answers
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, false);
    QCOMPARE(words->hitWord(0, o + 20.0 * u + 5.0 * n, 0.0).kind, PDFAppOcrHitKind::None);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::currentWordMarkAndScroll()
{
    // The current word of the cursor gets the mark "Selected word" (the accent box) at the paint; a confirmed word
    // has no other mark, so the accent is the selection alone. At 800 % a word far from the shown part comes into view.
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("near"), QRectF(20, 60, 40, 10), 99.0, PDFOCRReviewState::Confirmed),
                                                createWord(2, QStringLiteral("far"), QRectF(170, 5, 25, 10), 99.0, PDFOCRReviewState::Confirmed) })));
    PDFAppOcrCanvasPart* canvas = setup.canvas;
    pdf::PDFOCRReviewCursor* cursor = setup.workspace->getReviewCursor();

    const QRect nearRect = toView(canvas, QRectF(20, 60, 40, 10)).toAlignedRect();
    QImage grab = canvas->getCanvasView()->grab().toImage();
    QVERIFY(!canvas->isCurrentWordMarked());
    QCOMPARE(countPixels(grab, nearRect.adjusted(-3, -3, 3, 3), isBlue), 0);

    QVERIFY(cursor->setCurrentWord(0, 1));
    grab = canvas->getCanvasView()->grab().toImage();
    QVERIFY(canvas->isCurrentWordMarked());
    QVERIFY(countPixels(grab, nearRect.adjusted(-3, -3, 3, 3), isBlue) > 20);
    QVERIFY(QLineF(canvas->getCurrentWordRect().center(), QRectF(nearRect).center()).length() < 2.0);

    // Far away at 800 %: the view scrolls the word into the viewport
    canvas->setZoom(8.0);
    canvas->getScrollArea()->horizontalScrollBar()->setValue(0);
    canvas->getScrollArea()->verticalScrollBar()->setValue(0);
    QVERIFY(cursor->setCurrentWord(0, 2));
    const QRectF farRect = canvas->getCurrentWordRect();
    QVERIFY(!farRect.isEmpty());
    QVERIFY2(QRectF(canvas->getVisibleViewRect()).contains(farRect), qPrintable(QStringLiteral("%1 %2").arg(farRect.left()).arg(canvas->getVisibleViewRect().left())));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::canvasKeysOpenPopup()
{
    // With the canvas focused, F2 opens the popup at the current word of the shown page (the keyboard reaches what
    // the click does); Esc of the canvas closes it
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QWidget* view = setup.canvas->getCanvasView();
    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, 1));

    view->setFocus();
    QTest::keyClick(view, Qt::Key_F2);
    QVERIFY(setup.words->isPopupOpen());
    QCOMPARE(setup.words->getPopup()->getWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));

    view->setFocus();
    QTest::keyClick(view, Qt::Key_Escape);
    QVERIFY(!setup.words->isPopupOpen());
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The popup at the word
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::clickOpensPopupOnAnyWord()
{
    // Frames 65 and 68: a click on ANY word (a confirmed one above the threshold too) makes it the current word and
    // opens the popup under its line: the text in the field, all of it selected; the confidence line; the state;
    // Restore Original disabled with "Restore Original – not available: the word is not corrected"
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRWord toReview = createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 61.0, PDFOCRReviewState::Unreviewed);
    toReview.inDictionary = false;
    QVERIFY(setResult(setup, createResult(0, { toReview, createWord(2, QStringLiteral("chapter"), QRectF(80, 60, 40, 10), 95.0, PDFOCRReviewState::Confirmed) })));
    QWidget* view = setup.canvas->getCanvasView();

    click(view, toView(setup.canvas, QRectF(80, 60, 40, 10)).center().toPoint());
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 2 }));
    QVERIFY(setup.words->isPopupOpen());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QCOMPARE(popup->getField()->text(), QStringLiteral("chapter"));
    QCOMPARE(popup->getField()->selectedText(), QStringLiteral("chapter"));
    QCOMPARE(popup->getConfidenceLabel()->text(), QStringLiteral("95/100 · engine score · in dictionary"));
    QCOMPARE(popup->getStateLabel()->text(), QStringLiteral("Confirmed"));
    QVERIFY(!popup->getRestoreButton()->isEnabled());
    QCOMPARE(popup->getRestoreButton()->toolTip(), QStringLiteral("Restore Original – not available: the word is not corrected"));
    QCOMPARE(popup->getConfirmButton()->toolTip(), QStringLiteral("Confirm (Enter)"));
    QCOMPARE(popup->getNotTextButton()->toolTip(), QStringLiteral("Not Text (Ctrl+Delete)"));
    QCOMPARE(popup->getMoreInPanelLink()->toolTip(), QStringLiteral("More in Panel – the word in the Review panel: line, box, merge, split, delete"));

    // Under the line of the word, at its leading edge
    const QRectF line = toView(setup.canvas, QRectF(20, 60, 100, 10));
    QVERIFY(!popup->isAbove());
    QCOMPARE(popup->y(), qRound(popup->getAnchorRect().bottom()) + pdf::PDFAppOcrWordPopup::ANCHOR_GAP);
    QVERIFY(qAbs(popup->getAnchorRect().bottom() - line.bottom()) < 1.0);

    // The other word: the same popup follows (frame 65)
    click(view, toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    QCOMPARE(setup.words->getPopup(), popup);
    QCOMPARE(popup->getWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));
    QCOMPARE(popup->getField()->text(), QStringLiteral("deve1oped"));
    QCOMPARE(popup->getConfidenceLabel()->text(), QStringLiteral("61/100 · engine score · not in dictionary"));
    QCOMPARE(popup->getStateLabel()->text(), QStringLiteral("To review"));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::dragFromWordIsNoClick()
{
    // A drag that starts on a word (more than the drag distance) chooses nothing and opens nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint start = toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint();

    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(QApplication::startDragDistance() + 10, 0));
    sendMouse(view, QEvent::MouseButtonRelease, start);
    QVERIFY(!setup.workspace->getReviewCursor()->hasCurrentWord());
    QVERIFY(!setup.words->isPopupOpen());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::pressElsewhereClosesPopup()
{
    // A press on the page outside of every word closes the popup (no change of the word)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QWidget* view = setup.canvas->getCanvasView();
    click(view, toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    QPointer<pdf::PDFAppOcrWordPopup> popup = setup.words->getPopup();
    QVERIFY(popup && popup->isVisible());

    click(view, toViewPoint(setup.canvas, QPointF(150, 20)));
    QVERIFY(!setup.words->isPopupOpen());
    QVERIFY(!popup || !popup->isVisible());
    AppToolShellFixture::settle();
    QVERIFY(!popup);
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupTexts_data()
{
    QTest::addColumn<int>("variant");
    QTest::addColumn<QString>("confidence");
    QTest::addColumn<QString>("state");
    QTest::addColumn<bool>("canRestore");

    // Frame 67: the corrected word with its original score and its recognized text; the line score; no score; not text
    QTest::newRow("corrected") << 0 << QStringLiteral("Manually corrected · original confidence 90/100") << QStringLiteral("Corrected · recognized as “rnarket”") << true;
    QTest::newRow("line score") << 1 << QStringLiteral("84/100 · score of the whole line · in dictionary") << QStringLiteral("Not reviewed") << false;
    QTest::newRow("no score") << 2 << QStringLiteral("Confidence is not available") << QStringLiteral("To review") << false;
    QTest::newRow("not text") << 3 << QStringLiteral("70/100 · engine score · in dictionary") << QStringLiteral("Not text") << true;
}

void AppToolOcrWordsTest::popupTexts()
{
    QFETCH(int, variant);
    QFETCH(QString, confidence);
    QFETCH(QString, state);
    QFETCH(bool, canRestore);

    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRWord word = createWord(1, QStringLiteral("market"), QRectF(20, 60, 40, 10), 90.0, PDFOCRReviewState::Unreviewed);
    switch (variant)
    {
        case 0:
            word.originalText = QStringLiteral("rnarket");
            word.reviewState = PDFOCRReviewState::Modified;
            break;
        case 1:
            word.confidence = pdf::PDFOCRConfidence::fromRaw(84.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Line);
            break;
        case 2:
            word.confidence = pdf::PDFOCRConfidence::unknown();
            break;
        case 3:
            word.confidence = pdf::PDFOCRConfidence::fromRaw(70.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
            word.reviewState = PDFOCRReviewState::Discarded;
            break;
        default:
            QFAIL("unknown variant");
    }
    QVERIFY(setResult(setup, createResult(0, { word })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup && popup->isVisible());
    QCOMPARE(popup->getConfidenceLabel()->text(), confidence);
    QCOMPARE(popup->getStateLabel()->text(), state);
    QCOMPARE(popup->getRestoreButton()->isEnabled(), canRestore);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupConfirmMovesToNextWord()
{
    // Frame 66: a typed text has the hint "Enter saves “developed” as Corrected and goes to the next word to review.";
    // Enter saves it as Corrected (one undo step) and the popup moves to the next word to review; Enter there confirms
    // it, no word to review is left and the popup closes (the review is complete)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("rnarket"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);

    QTest::keyClicks(popup->getField(), QStringLiteral("developed"));
    QCOMPARE(popup->getField()->text(), QStringLiteral("developed"));
    QVERIFY(popup->getHintLabel()->isVisibleTo(popup));
    QCOMPARE(popup->getHintLabel()->text(), QStringLiteral("Enter saves “developed” as Corrected and goes to the next word to review."));

    QTest::keyClick(popup->getField(), Qt::Key_Return);
    const pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QCOMPARE(session->getPage(0)->findWord(1)->text, QStringLiteral("developed"));
    QCOMPARE(session->getPage(0)->findWord(1)->reviewState, PDFOCRReviewState::Modified);
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 2 }));
    QCOMPARE(popup->getWord(), (pdf::PDFOCRReviewWord{ 0, 2 }));
    QCOMPARE(popup->getField()->text(), QStringLiteral("rnarket"));

    QTest::keyClick(popup->getField(), Qt::Key_Return);
    QCOMPARE(session->getPage(0)->findWord(2)->reviewState, PDFOCRReviewState::Confirmed);
    QVERIFY(setup.workspace->getReviewCursor()->isReviewComplete());
    QVERIFY(!setup.words->isPopupOpen());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupKeys()
{
    // Frame 65: Ctrl+Delete Not Text (the popup stays at the word), Ctrl+Right Skip, Shift+Enter Previous (cyclic: the
    // first word is not to review any more, so the third), Esc closes without a change
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("one"), QRectF(10, 60, 30, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("two"), QRectF(60, 60, 30, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(3, QStringLiteral("three"), QRectF(110, 60, 30, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(10, 60, 30, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);
    const pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    pdf::PDFOCRReviewCursor* cursor = setup.workspace->getReviewCursor();

    QTest::keyClick(popup->getField(), Qt::Key_Delete, Qt::ControlModifier);
    QCOMPARE(session->getPage(0)->findWord(1)->reviewState, PDFOCRReviewState::Discarded);
    QCOMPARE(cursor->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));
    QCOMPARE(popup->getStateLabel()->text(), QStringLiteral("Not text"));

    QTest::keyClick(popup->getField(), Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(cursor->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 2 }));
    QCOMPARE(popup->getWord(), (pdf::PDFOCRReviewWord{ 0, 2 }));
    QTest::keyClick(popup->getField(), Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(cursor->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 3 }));

    const QString undoText = session->getUndoText();
    QTest::keyClicks(popup->getField(), QStringLiteral("typed"));
    QTest::keyClick(popup->getField(), Qt::Key_Escape);
    QVERIFY(!setup.words->isPopupOpen());
    QCOMPARE(session->getPage(0)->findWord(3)->text, QStringLiteral("three"));
    QCOMPARE(session->getPage(0)->findWord(3)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(session->getUndoText(), undoText);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupFollowsCursorToOtherPage()
{
    // The cursor moved to a word of another page (by the tree, Find): the workspace shows that page, the popup follows
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("first"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(setResult(setup, createResult(1, { createWord(1, QStringLiteral("second"), QRectF(100, 20, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    QVERIFY(setup.words->isPopupOpen());

    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(1, 1));
    QCOMPARE(setup.workspace->getCurrentPage(), PDFInteger(1));
    QVERIFY(setup.words->isPopupOpen());
    QCOMPARE(setup.words->getPopup()->getWord(), (pdf::PDFOCRReviewWord{ 1, 1 }));
    QCOMPARE(setup.words->getPopup()->getField()->text(), QStringLiteral("second"));

    // No current word: the popup closes
    setup.workspace->getReviewCursor()->clearCurrentWord();
    QVERIFY(!setup.words->isPopupOpen());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupShowsRefusal()
{
    // A page in the job (PDFOCRDocumentState::setPagesInWork): Confirm and Not Text are disabled with the reason of the
    // guard as their tooltip, the field is read only, the state line shows the reason; Enter changes nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    const QString reason = pdf::PDFOCRReviewEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::InWork, 0);
    QVERIFY(!reason.isEmpty());

    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup && popup->isVisible());
    QVERIFY(!popup->getConfirmButton()->isEnabled());
    QVERIFY(!popup->getNotTextButton()->isEnabled());
    QCOMPARE(popup->getConfirmButton()->toolTip(), pdf::PDFAppOcrWordTexts::getUnavailableText(QStringLiteral("Confirm"), reason));
    QVERIFY(popup->getField()->isReadOnly());
    QCOMPARE(popup->getHintLabel()->text(), reason);

    QTest::keyClick(popup->getField(), Qt::Key_Return);
    QCOMPARE(state->getSession()->getPage(0)->findWord(1)->reviewState, PDFOCRReviewState::Unreviewed);
    QCOMPARE(popup->getHintLabel()->text(), reason);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupCopyGuard()
{
    // Decision D: without CopyContent the field gives no text away - Ctrl+C leaves the clipboard as it was, no drag;
    // with it Ctrl+C copies the selected text
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    pdf::PDFOCRRevisionSettings settings;
    settings.document = createDocument(1);
    pdf::PDFOCRDocumentFacts facts;
    facts.canModify = true;
    facts.canCopyContent = false;
    state->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), facts);
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("secret"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QClipboard* clipboard = QGuiApplication::clipboard();
    clipboard->setText(QStringLiteral("before"));

    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);
    QVERIFY(!popup->getField()->isCopyAllowed());
    QVERIFY(!popup->getField()->dragEnabled());
    popup->getField()->selectAll();
    QTest::keyClick(popup->getField(), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(clipboard->text(), QStringLiteral("before"));
    QTest::keyClick(popup->getField(), Qt::Key_X, Qt::ControlModifier);
    QCOMPARE(clipboard->text(), QStringLiteral("before"));
    QCOMPARE(popup->getField()->text(), QStringLiteral("secret"));

    // The permission granted: the field copies
    facts.canCopyContent = true;
    settings.document = createDocument(1);
    state->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), facts);
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("public"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    popup = setup.words->getPopup();
    QVERIFY(popup && popup->getField()->isCopyAllowed());
    popup->getField()->selectAll();
    QTest::keyClick(popup->getField(), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(clipboard->text(), QStringLiteral("public"));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::morePanelEmitsSignal()
{
    // "More in Panel": the popup closes and the part asks for the tab Review once (WIRE connects it)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    QSignalSpy spy(setup.words.data(), &PDFAppOcrCanvasWords::panelRequested);
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);

    popup->getMoreInPanelLink()->click();
    QCOMPARE(spy.count(), 1);
    QVERIFY(!setup.words->isPopupOpen());
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupChangedIsQueued()
{
    // WIRE (frame 65: the status while the popup is open): popupChanged comes from the event loop, once per change of
    // isPopupOpen - not inside of the open or the close, and not again for the same state
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    AppToolShellFixture::settle();
    QSignalSpy spy(setup.words.data(), &PDFAppOcrCanvasWords::popupChanged);
    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, 1));
    QVERIFY(setup.words->openPopup());
    QCOMPARE(spy.count(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);
    QVERIFY(setup.words->isPopupOpen());

    // Open again: the same state, no signal
    QVERIFY(setup.words->openPopup());
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 1);

    setup.words->closePopup();
    QCOMPARE(spy.count(), 1);
    QCoreApplication::processEvents();
    QCOMPARE(spy.count(), 2);
    QVERIFY(!setup.words->isPopupOpen());
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// The modes
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::editBoxMovesBoxOneStep()
{
    // Frame 70: the status "Edit box: move or resize the box of the word “word”", the help chip; a drag inside of the
    // box moves it by the drag (40 pixels = 40 * 200 / the pane width points); the release writes it as ONE undo step
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    const PDFOCRQuad original = session->getPage(0)->findWord(1)->quad;

    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    QCOMPARE(arbiter->getActiveMode(), setup.words->getEditBoxMode());
    QCOMPARE(arbiter->getEscapeHint(), QStringLiteral("Edit box: move or resize the box of the word “word”"));
    QCOMPARE(arbiter->getActiveMode()->getHelpText(), QStringLiteral("Drag the box or its corners. Enter confirms, Esc cancels."));
    QVERIFY(!session->canUndo());

    QWidget* view = setup.canvas->getCanvasView();
    const QPoint start = toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint();
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(20, 0));
    sendMouse(view, QEvent::MouseMove, start + QPoint(40, 0));
    QVERIFY(!session->canUndo());
    sendMouse(view, QEvent::MouseButtonRelease, start + QPoint(40, 0));

    const qreal dx = 40.0 * 200.0 / setup.canvas->getPaneRect(Kind::Original).width();
    const PDFOCRQuad moved = session->getPage(0)->findWord(1)->quad;
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY2(QLineF(moved.points[i], original.points[i] + QPointF(dx, 0.0)).length() < 1e-6, qPrintable(QString::number(i)));
    }
    QCOMPARE(session->getUndoText(), QStringLiteral("Change geometry"));

    // ONE step: one Undo brings the box back, nothing else is in the history
    session->undo();
    QCOMPARE(session->getPage(0)->findWord(1)->quad, original);
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::editBoxCornerOfRotatedWord()
{
    // A corner moves in the frame of the word (o = (70, 30), u = (1, 1) / sqrt 2, n = (-1, 1) / sqrt 2, 40 x 10): the
    // corner 2 dragged to o + 50 u + 20 n gives the rectangle 50 x 20 from o; the corner 0 to o - 10 u - 5 n gives the
    // rectangle from o - 10 u - 5 n to o + 40 u + 10 n; a drag past the opposite corner keeps the least size
    const qreal r = std::sqrt(0.5);
    const QPointF o(70, 30);
    const QPointF u(r, r);
    const QPointF n(-r, r);
    PDFOCRQuad quad;
    quad.points = { o, o + 40.0 * u, o + 40.0 * u + 10.0 * n, o + 10.0 * n };

    const auto isNear = [](const PDFOCRQuad& actual, const std::array<QPointF, 4>& expected)
    {
        for (int i = 0; i < 4; ++i)
        {
            if (QLineF(actual.points[i], expected[i]).length() > 1e-9)
            {
                return false;
            }
        }
        return true;
    };

    const PDFOCRQuad grown = pdf::PDFAppOcrEditBoxMode::moveCorner(quad, 2, o + 50.0 * u + 20.0 * n, 1.0);
    QVERIFY(isNear(grown, { o, o + 50.0 * u, o + 50.0 * u + 20.0 * n, o + 20.0 * n }));
    const PDFOCRQuad moved = pdf::PDFAppOcrEditBoxMode::moveCorner(quad, 0, o - 10.0 * u - 5.0 * n, 1.0);
    QVERIFY(isNear(moved, { o - 10.0 * u - 5.0 * n, o + 40.0 * u - 5.0 * n, o + 40.0 * u + 10.0 * n, o - 10.0 * u + 10.0 * n }));
    const PDFOCRQuad least = pdf::PDFAppOcrEditBoxMode::moveCorner(quad, 2, o - 5.0 * u - 5.0 * n, 2.0);
    QVERIFY(isNear(least, { o, o + 2.0 * u, o + 2.0 * u + 2.0 * n, o + 2.0 * n }));
}

void AppToolOcrWordsTest::editBoxEscapeWritesNothing()
{
    // Esc in the middle of a drag (the arbiter, as the shell does) and a page change in the middle of a drag end the
    // mode; the drag writes nothing (no undo step, the box as it was), and its late release does nothing
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    const PDFOCRQuad original = session->getPage(0)->findWord(1)->quad;
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint start = toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint();

    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(30, 10));
    QVERIFY(setup.words->getEditBoxMode()->isDragging());
    QVERIFY(arbiter->handleEscape());
    QVERIFY(!arbiter->getActiveMode());
    sendMouse(view, QEvent::MouseButtonRelease, start + QPoint(30, 10));
    QVERIFY(!session->canUndo());
    QCOMPARE(session->getPage(0)->findWord(1)->quad, original);

    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(30, 10));
    setup.workspace->setCurrentPage(1);
    QVERIFY(!arbiter->getActiveMode());
    sendMouse(view, QEvent::MouseButtonRelease, start + QPoint(30, 10));
    QVERIFY(!session->canUndo());
    QCOMPARE(session->getPage(0)->findWord(1)->quad, original);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::editBoxRefusedByGuard()
{
    // The guard of the page first: a page in work refuses Edit box with the reason, which is shown; no mode starts
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));

    const pdf::PDFOCRPartOutcome outcome = setup.words->startEditBox(0, 1);
    QCOMPARE(outcome.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, pdf::PDFOCRReviewEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::InWork, 0));
    QCOMPARE(setup.words->getLastRefusal(), outcome.reason);
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::editBoxKeys()
{
    // The arrow Right moves the box by one pixel of the view to the right (200 / the pane width points), one step; Enter
    // ends the mode
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    const PDFOCRQuad original = session->getPage(0)->findWord(1)->quad;
    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    view->setFocus();

    QTest::keyClick(view, Qt::Key_Right);
    const qreal dx = 200.0 / setup.canvas->getPaneRect(Kind::Original).width();
    const PDFOCRQuad moved = session->getPage(0)->findWord(1)->quad;
    QVERIFY2(qAbs(moved.points[0].x() - original.points[0].x() - dx) < 1e-6, qPrintable(QString::number(moved.points[0].x())));
    QVERIFY(qAbs(moved.points[0].y() - original.points[0].y()) < 1e-6);

    QTest::keyClick(view, Qt::Key_Return);
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    session->undo();
    QCOMPARE(session->getPage(0)->findWord(1)->quad, original);
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::insertWordDialog()
{
    // Frame 71: "Insert a word after “deve1oped”", "The new word is added to line 1 of block 1. ..."; Insert Word is
    // enabled for one word; the word is inserted after the word (its box estimated) and becomes the current word
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("during"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(setup.words->startInsertWord(0, 1).isDone());
    QPointer<pdf::PDFAppOcrInsertWordDialog> dialog = qobject_cast<pdf::PDFAppOcrInsertWordDialog*>(setup.words->getDialog());
    QVERIFY(dialog);
    QVERIFY(hasLabel(dialog, QStringLiteral("Insert a word after “deve1oped”")));
    QVERIFY(hasLabel(dialog, QStringLiteral("The new word is added to line 1 of block 1. Its box is estimated; adjust it with Edit box.")));
    QVERIFY(!dialog->getInsertButton()->isEnabled());
    dialog->getField()->setText(QStringLiteral("two words"));
    QVERIFY(!dialog->getInsertButton()->isEnabled());
    dialog->getField()->setText(QStringLiteral("rapidly"));
    QVERIFY(dialog->getInsertButton()->isEnabled());

    dialog->getInsertButton()->click();
    AppToolShellFixture::settle();
    const PDFOCRPageResult* result = setup.workspace->getState()->getSession()->getPage(0);
    const std::vector<PDFOCRWord>& words = result->blocks.front().lines.front().words;
    QCOMPARE(int(words.size()), 3);
    QCOMPARE(words[0].text, QStringLiteral("deve1oped"));
    QCOMPARE(words[1].text, QStringLiteral("rapidly"));
    QCOMPARE(words[1].geometryOrigin, pdf::PDFOCRGeometryOrigin::Estimated);
    QCOMPARE(words[2].text, QStringLiteral("during"));
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, words[1].id }));
    QVERIFY(!dialog);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::replacedInsertDialogAnswersNobody()
{
    // C-5: the dialog "Insert a word" after word 1 replaced by the one after word 2 (a program path); the late Rejected
    // of the first one (from the event loop, plain processEvents - not QTRY_*) must not forget the second: its Insert
    // Word inserts the word after word 2
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("alpha"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("beta"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(setup.words->startInsertWord(0, 1).isDone());
    QPointer<QDialog> first = setup.words->getDialog();
    QVERIFY(setup.words->startInsertWord(0, 2).isDone());
    QPointer<pdf::PDFAppOcrInsertWordDialog> second = qobject_cast<pdf::PDFAppOcrInsertWordDialog*>(setup.words->getDialog());
    QVERIFY(second);
    QVERIFY(first != second);
    for (int i = 0; i < 3; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(setup.words->getDialog(), static_cast<QDialog*>(second.data()));

    second->getField()->setText(QStringLiteral("gamma"));
    second->getInsertButton()->click();
    AppToolShellFixture::settle();
    const std::vector<PDFOCRWord>& words = setup.workspace->getState()->getSession()->getPage(0)->blocks.front().lines.front().words;
    QCOMPARE(int(words.size()), 3);
    QCOMPARE(words[0].text, QStringLiteral("alpha"));
    QCOMPARE(words[1].text, QStringLiteral("beta"));
    QCOMPARE(words[2].text, QStringLiteral("gamma"));

    // The same for "Add text line": the second dialog of the line keeps its answer
    setup.words->requestTextLine(0, PDFOCRQuad::fromRect(QRectF(20, 10, 100, 10)));
    QPointer<QDialog> firstLine = setup.words->getDialog();
    setup.words->requestTextLine(0, PDFOCRQuad::fromRect(QRectF(20, 30, 100, 10)));
    QPointer<pdf::PDFAppOcrTextLineDialog> secondLine = qobject_cast<pdf::PDFAppOcrTextLineDialog*>(setup.words->getDialog());
    QVERIFY(secondLine);
    QVERIFY(firstLine != secondLine);
    for (int i = 0; i < 3; ++i)
    {
        QCoreApplication::processEvents();
    }
    QCOMPARE(setup.words->getDialog(), static_cast<QDialog*>(secondLine.data()));
    secondLine->getField()->setText(QStringLiteral("Figure 12"));
    secondLine->getAddButton()->click();
    AppToolShellFixture::settle();
    const PDFOCRPageResult* result = setup.workspace->getState()->getSession()->getPage(0);
    QCOMPARE(int(result->blocks.size()), 2);
    QCOMPARE(result->blocks.back().lines.front().getText(), QStringLiteral("Figure 12"));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::textLineDrawsAndAdds()
{
    // Frames 72, 73: the status and the help chip of the drawing; the rectangle dragged on the view from the page point
    // (20, 40) to (120, 30) opens the dialog of the text; Add Line adds the line with the quad of the rectangle - its
    // baseline is the bottom of the rectangle on the screen: (20, 30), (120, 30), (120, 40), (20, 40) - as ONE step
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();

    QVERIFY(setup.words->startTextLine(0).isDone());
    QCOMPARE(arbiter->getActiveMode(), setup.words->getTextLineMode());
    QCOMPARE(arbiter->getEscapeHint(), QStringLiteral("Add text line: drag a rectangle around the missing line"));
    QCOMPARE(arbiter->getActiveMode()->getHelpText(), QStringLiteral("Drag a rectangle around the missing line. Esc cancels."));

    QWidget* view = setup.canvas->getCanvasView();
    const QPointF start = toView(setup.canvas, QRectF(20, 40, 0, 0)).topLeft();
    const QPointF end = toView(setup.canvas, QRectF(120, 30, 0, 0)).topLeft();
    sendMouse(view, QEvent::MouseButtonPress, start.toPoint());
    sendMouse(view, QEvent::MouseMove, end.toPoint());
    sendMouse(view, QEvent::MouseButtonRelease, end.toPoint());
    QPointer<pdf::PDFAppOcrTextLineDialog> dialog = qobject_cast<pdf::PDFAppOcrTextLineDialog*>(setup.words->getDialog());
    QVERIFY(dialog);
    QVERIFY(hasLabel(dialog, QStringLiteral("A missing line in the drawn rectangle on page 1. Its geometry is estimated and can be adjusted with Edit box.")));
    QVERIFY(setup.words->getTextLineMode()->getPendingQuad().has_value());
    QVERIFY(!dialog->getAddButton()->isEnabled());

    dialog->getField()->setText(QStringLiteral("Figure 12"));
    dialog->getAddButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!arbiter->getActiveMode());

    // The new line in a new block: its quad from the rectangle (a pixel of rounding is 200 / the pane width points)
    const PDFOCRPageResult* result = session->getPage(0);
    QCOMPARE(int(result->blocks.size()), 2);
    const pdf::PDFOCRLine& line = result->blocks.back().lines.front();
    QCOMPARE(line.getText(), QStringLiteral("Figure 12"));
    const qreal pixel = 200.0 / setup.canvas->getPaneRect(Kind::Original).width();
    const std::array<QPointF, 4> expected = { QPointF(20, 30), QPointF(120, 30), QPointF(120, 40), QPointF(20, 40) };
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY2(QLineF(line.quad.points[i], expected[i]).length() < 2.0 * pixel, qPrintable(QStringLiteral("%1: %2 %3").arg(i).arg(line.quad.points[i].x()).arg(line.quad.points[i].y())));
    }
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, line.words.front().id }));

    // ONE step
    session->undo();
    QCOMPARE(int(session->getPage(0)->blocks.size()), 1);
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::textLineGuardBeforeDrawing()
{
    // A page without a result, whose fingerprint is not known yet: Add text line is refused BEFORE the rectangle is
    // drawn (FingerprintUnknown, its reason shown, no mode); with the fingerprint known the drawing starts
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(2));
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    QVERIFY(state->getPageFingerprint(1).isEmpty());

    const pdf::PDFOCRPartOutcome refused = setup.words->startTextLine(1);
    QCOMPARE(refused.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(refused.reason, pdf::PDFOCRReviewEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::FingerprintUnknown, 1));
    QCOMPARE(setup.words->getLastRefusal(), refused.reason);
    QVERIFY(!arbiter->getActiveMode());

    QVERIFY(state->setPageFingerprint(state->getRevision(), 1, QByteArrayLiteral("page-1")));
    QVERIFY(setup.words->startTextLine(1).isDone());
    QCOMPARE(arbiter->getActiveMode(), setup.words->getTextLineMode());
    QCOMPARE(setup.workspace->getCurrentPage(), PDFInteger(1));
    arbiter->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::textLineTooSmallIsDropped()
{
    // A rectangle smaller than MINIMUM_DRAG_SIZE pixels opens nothing; the drawing goes on
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(setup.words->startTextLine(0).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint start = toViewPoint(setup.canvas, QPointF(100, 30));
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseButtonRelease, start + QPoint(30, 2));
    QVERIFY(!setup.words->getDialog());
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), setup.words->getTextLineMode());
    QVERIFY(!setup.words->getTextLineMode()->getPendingQuad().has_value());
    setup.workspace->getArbiter()->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::menuItems()
{
    // More on a word (frame 69): WORD Edit box and Insert word after… (Edit box first), LINE Add text line…; a page in
    // work disables them with the reason; a triggered item starts its mode from the event loop. The page menu has Add
    // text line… while the review is built.
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 0;
    target.wordId = 1;

    QPointer<QMenu> menu = setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::More, target, QPoint(10, 10), setup.canvas);
    QVERIFY(menu);
    QAction* editBox = menu->findChild<QAction*>(QStringLiteral("ocrWordEditBox"));
    QAction* insertWord = menu->findChild<QAction*>(QStringLiteral("ocrWordInsertAfter"));
    QAction* addLine = menu->findChild<QAction*>(QStringLiteral("ocrLineAddTextLine"));
    QVERIFY(editBox && insertWord && addLine);
    QCOMPARE(editBox->text(), QStringLiteral("Edit box"));
    QCOMPARE(insertWord->text(), QStringLiteral("Insert word after…"));
    QCOMPARE(addLine->text(), QStringLiteral("Add text line…"));
    const QList<QAction*> actions = menu->actions();
    QVERIFY(actions.indexOf(editBox) < actions.indexOf(insertWord));
    QVERIFY(actions.indexOf(insertWord) < actions.indexOf(addLine));
    QVERIFY(editBox->isEnabled() && insertWord->isEnabled() && addLine->isEnabled());

    // Triggered: the start waits for the event loop
    editBox->trigger();
    menu->close();
    QVERIFY(!setup.workspace->getArbiter()->getActiveMode());
    QCoreApplication::processEvents();
    QCOMPARE(setup.workspace->getArbiter()->getActiveMode(), setup.words->getEditBoxMode());
    setup.workspace->getArbiter()->setActiveMode(nullptr);
    AppToolShellFixture::settle();

    // A page in work: disabled with the reason
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    const QString reason = pdf::PDFOCRReviewEdits::getRefusalText(pdf::PDFOCRPageEditRefusal::InWork, 0);
    menu = setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::More, target, QPoint(10, 10), setup.canvas);
    QVERIFY(menu);
    editBox = menu->findChild<QAction*>(QStringLiteral("ocrWordEditBox"));
    QVERIFY(editBox && !editBox->isEnabled());
    QCOMPARE(editBox->toolTip(), pdf::PDFAppOcrWordTexts::getUnavailableText(QStringLiteral("Edit box"), reason));
    QVERIFY(!menu->findChild<QAction*>(QStringLiteral("ocrLineAddTextLine"))->isEnabled());
    setup.workspace->closeMenu();
    AppToolShellFixture::settle();

    // The page menu: the item of a page; none without the review built (rule B)
    pdf::PDFAppOcrMenuTarget pageTarget;
    pageTarget.pageIndex = 0;
    menu = setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::PageRow, pageTarget, QPoint(10, 10), setup.canvas);
    QVERIFY(menu && menu->findChild<QAction*>(QStringLiteral("ocrLineAddTextLine")));
    setup.workspace->closeMenu();
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, false);
    QVERIFY(!setup.workspace->openMenu(pdf::PDFAppOcrMenuPoint::PageRow, pageTarget, QPoint(10, 10), setup.canvas));
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

// -------------------------------------------------------------------------
// Accessibility and lifetime
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::accessibleWords()
{
    // The canvas is the accessible source: the page, then the words of the shown page in the reading order - the name
    // the text, the description the state ("61 of 100, to review", "corrected"), the box in the page space, Selected for
    // the current word; at most MAXIMUM_OBJECTS objects, and the canvas says the list is cut
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    PDFOCRWord corrected = createWord(2, QStringLiteral("market"), QRectF(80, 60, 40, 10), 90.0, PDFOCRReviewState::Modified);
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 61.0, PDFOCRReviewState::Unreviewed), corrected })));
    PDFAppOcrCanvasPart* canvas = setup.canvas;
    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, 2));

    QCOMPARE(canvas->getObjectCount(0), 3);
    QCOMPARE(canvas->getObject(0, 0).kind, PDFAppOcrHitKind::None);
    const pdf::PDFAppOcrAccessibleObject first = canvas->getObject(0, 1);
    QCOMPARE(first.kind, PDFAppOcrHitKind::Word);
    QCOMPARE(first.id, 1);
    QCOMPARE(first.name, QStringLiteral("deve1oped"));
    QCOMPARE(first.description, QStringLiteral("61 of 100, to review"));
    QCOMPARE(first.pageRect, QRectF(20, 60, 40, 10));
    QVERIFY(!first.isSelected);
    QVERIFY(first.isEditable);
    const pdf::PDFAppOcrAccessibleObject second = canvas->getObject(0, 2);
    QCOMPARE(second.description, QStringLiteral("corrected"));
    QVERIFY(second.isSelected);
    QCOMPARE(canvas->getObject(0, 3).kind, PDFAppOcrHitKind::None);
    QCOMPARE(canvas->getObject(0, 3).name, QString());

    // 2 500 words: the page and the first 1 999 words
    std::vector<PDFOCRWord> many;
    for (int i = 0; i < 2500; ++i)
    {
        many.push_back(createWord(i + 1, QStringLiteral("w%1").arg(i + 1), QRectF(qreal(i % 50) * 4.0, qreal(i / 50) * 2.0, 3.0, 1.5), 99.0, PDFOCRReviewState::Confirmed));
    }
    QVERIFY(setResult(setup, createResult(0, std::move(many))));
    QCOMPARE(canvas->getObjectCount(0), pdf::PDFAppOcrAccessibleSource::MAXIMUM_OBJECTS);
    QCOMPARE(canvas->getObject(0, pdf::PDFAppOcrAccessibleSource::MAXIMUM_OBJECTS - 1).name, QStringLiteral("w1999"));
    QVERIFY2(canvas->accessibleDescription().contains(QStringLiteral("Only the first")), qPrintable(canvas->accessibleDescription()));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::deletionOrder_data()
{
    QTest::addColumn<int>("order");

    QTest::newRow("canvas retired with the popup open") << 0;
    QTest::newRow("canvas retired in an Edit box drag") << 1;
    QTest::newRow("workspace first with the popup open") << 2;
    QTest::newRow("canvas retired with the text line dialog open") << 3;
    QTest::newRow("canvas retired with interfaces of words registered") << 4;
}

void AppToolOcrWordsTest::deletionOrder()
{
    QFETCH(int, order);

    // The canvas with its words part, its popup, its modes and dialogs, and the workspace with its arbiter, state and
    // cursor go in every order; the real cursor and state; nothing half done is written
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QPointer<pdf::PDFAppOcrWorkspace> workspace = setup.workspace;
    QPointer<PDFAppOcrCanvasPart> canvas = setup.canvas;
    QPointer<PDFAppOcrCanvasWords> words = setup.words;
    QPointer<PDFAppOcrCanvasArbiter> arbiter = workspace->getArbiter();
    pdf::PDFOCRSession* session = workspace->getState()->getSession();
    QWidget* view = canvas->getCanvasView();
    const QPoint wordPoint = toView(canvas, QRectF(20, 60, 40, 10)).center().toPoint();

    switch (order)
    {
        case 0:
        {
            click(view, wordPoint);
            QPointer<pdf::PDFAppOcrWordPopup> popup = words->getPopup();
            QVERIFY(popup);
            QVERIFY(fixture.retire(canvas));
            QVERIFY(!arbiter->getHitProvider(PDFAppOcrHitKind::Word));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !words && !popup);
            QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, 1));
            QCOMPARE(arbiter->hitTestNear(0, QPointF(30, 65), 1.0).kind, PDFAppOcrHitKind::None);
            break;
        }

        case 1:
        {
            const PDFOCRQuad original = session->getPage(0)->findWord(1)->quad;
            QVERIFY(words->startEditBox(0, 1).isDone());
            sendMouse(view, QEvent::MouseButtonPress, wordPoint);
            sendMouse(view, QEvent::MouseMove, wordPoint + QPoint(25, 0));
            QVERIFY(arbiter->hasPointerGrab());
            QVERIFY(fixture.retire(canvas));
            QVERIFY(!arbiter->getActiveMode());
            QVERIFY(!arbiter->hasPointerGrab());
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !words);
            QVERIFY(!session->canUndo());
            QCOMPARE(session->getPage(0)->findWord(1)->quad, original);
            break;
        }

        case 2:
        {
            click(view, wordPoint);
            QVERIFY(words->isPopupOpen());
            AppToolShellFixture::deleteNow(workspace.data());
            QVERIFY(!workspace && !arbiter);
            canvas->getCanvasView()->grab();
            click(view, wordPoint);
            QTest::keyClick(view, Qt::Key_F2);
            QVERIFY(fixture.retire(canvas));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !words);
            break;
        }

        case 3:
        {
            QVERIFY(words->startTextLine(0).isDone());
            sendMouse(view, QEvent::MouseButtonPress, toViewPoint(canvas, QPointF(20, 40)));
            sendMouse(view, QEvent::MouseButtonRelease, toViewPoint(canvas, QPointF(120, 30)));
            QPointer<QDialog> dialog = words->getDialog();
            QVERIFY(dialog);
            QVERIFY(fixture.retire(canvas));
            AppToolShellFixture::settle();
            QVERIFY(!canvas && !words && !dialog);
            QVERIFY(!arbiter->getActiveMode());
            QCOMPARE(int(session->getPage(0)->blocks.size()), 1);
            break;
        }

        case 4:
        {
            // B6: the interfaces of the words a client asked for go with the canvas (none outlives it)
            QAccessibleInterface* canvasInterface = QAccessible::queryAccessibleInterface(view);
            QVERIFY(canvasInterface && canvasInterface->childCount() >= 1);
            QAccessibleInterface* child = canvasInterface->child(0);
            QVERIFY(child && child->isValid());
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

    AppToolShellFixture::settle();
    AppToolShellFixture::deleteNow(setup.window.data());
    AppToolShellFixture::deleteNow(workspace.data());
    AppToolShellFixture::settle();
    QVERIFY(!workspace);
}

// -------------------------------------------------------------------------
// The fixes of stage O3 after R11b (FX11b) and the builds B3, B6, B7
// -------------------------------------------------------------------------

void AppToolOcrWordsTest::secondButtonCancelsGrab()
{
    // R11b-10: a move of a grab without the left button ends the grab (the holder is told once, the release goes to
    // nobody); on the canvas a right press during a drag of Edit box ends the drag before the context menu - afterwards
    // the box does not follow the pointer and nothing is written
    {
        PDFAppOcrCanvasArbiter arbiter(nullptr);
        AppToolOcrWordsTestMode mode;
        QVERIFY(arbiter.setActiveMode(&mode));
        PDFAppOcrCanvasPointer pointer;
        pointer.pageIndex = 0;
        pointer.buttons = Qt::LeftButton;
        QVERIFY(arbiter.mousePress(pointer));
        QVERIFY(arbiter.hasPointerGrab());
        pointer.buttons = Qt::NoButton;
        arbiter.mouseMove(pointer);
        QCOMPARE(mode.cancels, 1);
        QVERIFY(!arbiter.hasPointerGrab());
        QVERIFY(!arbiter.mouseRelease(pointer));
        QCOMPARE(int(mode.releases.size()), 0);
        arbiter.setActiveMode(nullptr);
    }

    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    const PDFOCRQuad original = session->getPage(0)->findWord(1)->quad;
    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    const QPoint start = toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint();

    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(25, 0));
    QVERIFY(arbiter->hasPointerGrab());
    QMouseEvent right(QEvent::MouseButtonPress, QPointF(start + QPoint(25, 0)), view->mapToGlobal(QPointF(start + QPoint(25, 0))), Qt::RightButton, Qt::LeftButton | Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &right);
    QVERIFY(!arbiter->hasPointerGrab());
    QVERIFY(!setup.words->getEditBoxMode()->isDragging());
    QMouseEvent hover(QEvent::MouseMove, QPointF(start + QPoint(60, 10)), view->mapToGlobal(QPointF(start + QPoint(60, 10))), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &hover);
    QCOMPARE(setup.words->getEditBoxMode()->getQuad(), original);
    QVERIFY(!session->canUndo());
    arbiter->setActiveMode(nullptr);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::editBoxStaysOnPage()
{
    // R11b-9: the box stays on the page (its crop box 0 0 200 100): a drag 300 pixels down stops at the bottom edge - the
    // box of 10 points lies on y 0 .. 10, x 20 .. 60 as before - as ONE step; Shift+Down at the edge writes no step, an
    // auto-repeat neither; a box with no part on the page (x 250 .. 280) is not moved further away, a move of it is
    // refused with the reason
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("out"), QRectF(250, 60, 30, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QWidget* view = setup.canvas->getCanvasView();
    const qreal pixel = 200.0 / setup.canvas->getPaneRect(Kind::Original).width();

    QVERIFY(setup.words->startEditBox(0, 1).isDone());
    const QPoint start = toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint();
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, start + QPoint(0, 150));
    sendMouse(view, QEvent::MouseMove, start + QPoint(0, 300));
    sendMouse(view, QEvent::MouseButtonRelease, start + QPoint(0, 300));
    const QRectF moved = session->getPage(0)->findWord(1)->quad.boundingRect();
    QVERIFY2(qAbs(moved.top()) < 1e-9 && qAbs(moved.bottom() - 10.0) < 1e-9, qPrintable(QStringLiteral("%1 %2").arg(moved.top()).arg(moved.bottom())));
    QVERIFY(qAbs(moved.left() - 20.0) < pixel && qAbs(moved.width() - 40.0) < 1e-9);
    QCOMPARE(setup.words->getEditBoxMode()->getWrittenStepCount(), 1);

    view->setFocus();
    QTest::keyClick(view, Qt::Key_Down, Qt::ShiftModifier);
    QTest::keyClick(view, Qt::Key_Down, Qt::ShiftModifier);
    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier, QString(), true);
    QCoreApplication::sendEvent(view, &repeat);
    QCOMPARE(setup.words->getEditBoxMode()->getWrittenStepCount(), 1);
    QCOMPARE(session->getPage(0)->findWord(1)->quad.boundingRect(), moved);
    setup.workspace->getArbiter()->setActiveMode(nullptr);

    // The box outside of the page
    const PDFOCRQuad outside = session->getPage(0)->findWord(2)->quad;
    QVERIFY(setup.words->startEditBox(0, 2).isDone());
    view->setFocus();
    QTest::keyClick(view, Qt::Key_Right);
    QCOMPARE(session->getPage(0)->findWord(2)->quad, outside);
    QTest::keyClick(view, Qt::Key_Left);
    QCOMPARE(setup.words->getLastRefusal(), QStringLiteral("The area lies outside of the page."));
    QCOMPARE(session->getPage(0)->findWord(2)->quad, outside);
    setup.workspace->getArbiter()->setActiveMode(nullptr);
    session->undo();
    QVERIFY(!session->canUndo());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::textLineCutToPage()
{
    // R11b-9: a rectangle drawn from the page point (20, 40) into the track below and right of the page adds the line
    // on the part on the page: (20, 0) .. (200, 40)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(setup.words->startTextLine(0).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    const QRectF pane = setup.canvas->getPaneRect(Kind::Original);
    const QPoint start = toView(setup.canvas, QRectF(20, 40, 0, 0)).topLeft().toPoint();
    const QPoint end = (pane.bottomRight() + QPointF(12.0, 12.0)).toPoint();
    sendMouse(view, QEvent::MouseButtonPress, start);
    sendMouse(view, QEvent::MouseMove, end);
    sendMouse(view, QEvent::MouseButtonRelease, end);
    QPointer<pdf::PDFAppOcrTextLineDialog> dialog = qobject_cast<pdf::PDFAppOcrTextLineDialog*>(setup.words->getDialog());
    QVERIFY(dialog);
    dialog->getField()->setText(QStringLiteral("Figure 12"));
    dialog->getAddButton()->click();
    AppToolShellFixture::settle();

    const pdf::PDFOCRLine& line = setup.workspace->getState()->getSession()->getPage(0)->blocks.back().lines.front();
    QCOMPARE(line.getText(), QStringLiteral("Figure 12"));
    const QRectF box = line.quad.boundingRect();
    const qreal pixel = 200.0 / pane.width();
    QVERIFY2(qAbs(box.left() - 20.0) < 2.0 * pixel && qAbs(box.top()) < 2.0 * pixel && qAbs(box.right() - 200.0) < 2.0 * pixel && qAbs(box.bottom() - 40.0) < 2.0 * pixel,
             qPrintable(QStringLiteral("%1 %2 %3 %4").arg(box.left()).arg(box.top()).arg(box.right()).arg(box.bottom())));
    QVERIFY(QRectF(0, 0, 200, 100).contains(box));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupTypedTextIsNotLostSilently()
{
    // R11b-3: the rule of the panel in the popup - a text typed and not saved is told (the notice of the panel, a
    // transient message of the host from the event loop) when another word is clicked, when a press elsewhere closes
    // the popup and when the cursor moves from outside; Esc drops it on purpose and Confirm saves it: no notice
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("market"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(3, QStringLiteral("during"), QRectF(140, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    QWidget* view = setup.canvas->getCanvasView();
    const auto wordPoint = [&setup](qreal x) { return toView(setup.canvas, QRectF(x, 60, 40, 10)).center().toPoint(); };

    click(view, wordPoint(20));
    QTest::keyClicks(setup.words->getPopup()->getField(), QStringLiteral("developed"));
    click(view, wordPoint(80));
    QCOMPARE(setup.words->getPopup()->getField()->text(), QStringLiteral("market"));
    AppToolShellFixture::settle();
    QCOMPARE(setup.words->getLastNotice(), QStringLiteral("The text “developed” typed for “deve1oped” was not saved."));

    QTest::keyClicks(setup.words->getPopup()->getField(), QStringLiteral("markets"));
    click(view, toViewPoint(setup.canvas, QPointF(150, 20)));
    QVERIFY(!setup.words->isPopupOpen());
    AppToolShellFixture::settle();
    QCOMPARE(setup.words->getLastNotice(), QStringLiteral("The text “markets” typed for “market” was not saved."));

    click(view, wordPoint(140));
    QTest::keyClicks(setup.words->getPopup()->getField(), QStringLiteral("x"));
    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, 1));
    AppToolShellFixture::settle();
    QCOMPARE(setup.words->getLastNotice(), QStringLiteral("The text “x” typed for “during” was not saved."));

    // Esc and Confirm: no notice
    QVERIFY(setup.words->isPopupOpen());
    QTest::keyClicks(setup.words->getPopup()->getField(), QStringLiteral("y"));
    QTest::keyClick(setup.words->getPopup()->getField(), Qt::Key_Escape);
    AppToolShellFixture::settle();
    click(view, wordPoint(80));
    QTest::keyClicks(setup.words->getPopup()->getField(), QStringLiteral("markets"));
    QTest::keyClick(setup.words->getPopup()->getField(), Qt::Key_Return);
    AppToolShellFixture::settle();
    QCOMPARE(setup.workspace->getState()->getSession()->getPage(0)->findWord(2)->text, QStringLiteral("markets"));
    QCOMPARE(setup.words->getLastNotice(), QStringLiteral("The text “x” typed for “during” was not saved."));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::popupEnterOnButton()
{
    // R11b-20: a plain Enter on a focused button of the popup clicks that button, as in the panel: Enter on Not Text marks
    // the word Not text (it is not confirmed with the text of the field)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("market"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);
    QPushButton* notText = popup->getNotTextButton();
    notText->setFocus();
    QTest::keyClick(notText, Qt::Key_Return);
    QCOMPARE(setup.workspace->getState()->getSession()->getPage(0)->findWord(1)->reviewState, PDFOCRReviewState::Discarded);
    QCOMPARE(setup.workspace->getReviewCursor()->getCurrentWord(), (pdf::PDFOCRReviewWord{ 0, 1 }));
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::splitAtCursorFromPopup()
{
    // R11b-13: while the popup shows the current word its field is the split source - the text cursor at 4 of
    // "deve1oped" splits it into "deve" and "1oped" (one step); at 0 the item says the reason of the popup; with the
    // popup closed (and no field Text of the panel the user sees) the reason of the field Text
    using Command = pdf::PDFAppOcrReviewCommands::Command;
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("market"), QRectF(80, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFAppOcrReviewCommands* commands = pdf::PDFAppOcrReviewCommands::get(setup.workspace);
    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 0;
    target.wordId = 1;
    target.lineId = 90002;

    click(setup.canvas->getCanvasView(), toView(setup.canvas, QRectF(20, 60, 40, 10)).center().toPoint());
    pdf::PDFAppOcrWordPopup* popup = setup.words->getPopup();
    QVERIFY(popup);
    popup->getField()->setCursorPosition(0);
    QCOMPARE(commands->getGuard(Command::SplitAtCursor, target).reason, pdf::PDFAppOcrReviewCommands::getNoSplitPlaceInPopupText());
    popup->getField()->setCursorPosition(4);
    QVERIFY(commands->getGuard(Command::SplitAtCursor, target).isDone());
    QVERIFY(commands->run(Command::SplitAtCursor, target, setup.canvas).isDone());
    const pdf::PDFOCRSession* session = setup.workspace->getState()->getSession();
    QCOMPARE(session->getPage(0)->blocks.front().lines.front().getText(), QStringLiteral("deve 1oped market"));
    const_cast<pdf::PDFOCRSession*>(session)->undo();
    QVERIFY(!session->canUndo());
    AppToolShellFixture::settle();

    setup.words->closePopup();
    AppToolShellFixture::settle();
    QCOMPARE(commands->getGuard(Command::SplitAtCursor, target).reason, pdf::PDFAppOcrReviewCommands::getNoSplitPlaceText());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::textLineDialogShowsArea()
{
    // B7, frame 73: the dialog shows the drawn area cut from the image of the canvas (no render for it): the rectangle
    // 100 x 10 points with a margin of a quarter of its height (2.5) - an image in the shape 105 : 15 = 7, at most the
    // asked size, with the mark of the rectangle in its middle (100 / 105 of its width)
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createRenderableDocument());
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("word"), QRectF(20, 60, 40, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRCanvasImages* images = setup.canvas->getImages(Kind::Original);
    QVERIFY2(waitForCanvasImage(setup.canvas), qPrintable(QStringLiteral("%1 %2 %3").arg(int(images->getImage().outcome.status)).arg(images->isRunning()).arg(images->getImage().outcome.reason)));
    const int startedWorks = images->getStartedWorkCount();

    QVERIFY(setup.words->startTextLine(0).isDone());
    QWidget* view = setup.canvas->getCanvasView();
    sendMouse(view, QEvent::MouseButtonPress, toView(setup.canvas, QRectF(20, 40, 0, 0)).topLeft().toPoint());
    sendMouse(view, QEvent::MouseMove, toView(setup.canvas, QRectF(120, 30, 0, 0)).topLeft().toPoint());
    sendMouse(view, QEvent::MouseButtonRelease, toView(setup.canvas, QRectF(120, 30, 0, 0)).topLeft().toPoint());
    QPointer<pdf::PDFAppOcrTextLineDialog> dialog = qobject_cast<pdf::PDFAppOcrTextLineDialog*>(setup.words->getDialog());
    QVERIFY(dialog);
    pdf::PDFAppOcrWordSnippetView* snippet = dialog->getSnippetView();
    QVERIFY(snippet);
    QTRY_VERIFY_WITH_TIMEOUT(snippet->hasImage(), timeout());
    const QImage& image = snippet->getImage();
    const qreal ratio = qMax<qreal>(1.0, snippet->devicePixelRatioF());
    QVERIFY(image.width() <= qRound(pdf::PDFAppOcrWordSnippetView::MAXIMUM_WIDTH * ratio) && image.height() <= qRound(pdf::PDFAppOcrWordSnippetView::AREA_HEIGHT * ratio));
    QVERIFY2(qAbs(qreal(image.width()) / qreal(image.height()) - 7.0) < 0.35, qPrintable(QStringLiteral("%1 x %2").arg(image.width()).arg(image.height())));
    const QRectF mark = snippet->getMarkRect();
    QVERIFY(qAbs(mark.center().x() - image.width() / 2.0) < 2.0 && qAbs(mark.center().y() - image.height() / 2.0) < 2.0);
    QVERIFY2(qAbs(mark.width() - image.width() * 100.0 / 105.0) < 2.0, qPrintable(QString::number(mark.width())));
    QCOMPARE(images->getStartedWorkCount(), startedWorks);

    dialog->getCancelButton()->click();
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QVERIFY(!setup.words->getTextLineSnippets()->getPendingRequest());
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::reviewCardShowsWord()
{
    // B3, frames 59, 63, 64: the card of the tab Review shows the image of the current word in its line - one request per
    // current word, cut from the image of the canvas (no render for it), the mark of the word in the middle of the area;
    // another word replaces it; no current word: the placeholder
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createRenderableDocument());
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("market"), QRectF(80, 45, 40, 10), 30.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("during"), QRectF(90, 20, 20, 10), 30.0, PDFOCRReviewState::Unreviewed) })));
    pdf::PDFOCRCanvasImages* images = setup.canvas->getImages(Kind::Original);
    QVERIFY2(waitForCanvasImage(setup.canvas), qPrintable(QStringLiteral("%1 %2 %3").arg(int(images->getImage().outcome.status)).arg(images->isRunning()).arg(images->getImage().outcome.reason)));
    const int startedWorks = images->getStartedWorkCount();

    QPointer<QWidget> panel = new QWidget(nullptr);
    QVBoxLayout* layout = new QVBoxLayout(panel);
    QPointer<pdf::PDFAppOcrReviewPart> part = new pdf::PDFAppOcrReviewPart(setup.workspace, panel, setup.canvas);
    layout->addWidget(part);
    panel->resize(360, 1100);
    panel->show();
    QCoreApplication::processEvents();
    pdf::PDFAppOcrWordSnippetView* snippet = part->getSnippetView();
    QVERIFY(snippet && !snippet->hasImage());

    for (const int wordId : { 1, 2 })
    {
        QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, wordId));
        QTRY_VERIFY_WITH_TIMEOUT(snippet->hasImage(), timeout());
        const QImage& image = snippet->getImage();
        const QRectF mark = snippet->getMarkRect();
        QVERIFY(!mark.isEmpty());
        QVERIFY2(qAbs(mark.center().x() - image.width() / 2.0) < 2.0 && qAbs(mark.center().y() - image.height() / 2.0) < 2.0,
                 qPrintable(QStringLiteral("%1 %2 in %3 x %4").arg(mark.center().x()).arg(mark.center().y()).arg(image.width()).arg(image.height())));
        // The area has the height of two boxes: the mark is half of the height of the image
        QVERIFY(qAbs(mark.height() - image.height() / 2.0) < 2.0);
    }
    QCOMPARE(images->getStartedWorkCount(), startedWorks);

    setup.workspace->getReviewCursor()->clearCurrentWord();
    QVERIFY(!snippet->hasImage());
    AppToolShellFixture::deleteNow(panel.data());
    AppToolShellFixture::settle();
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::accessibleWordsAsChildren()
{
    // B6: the view of the canvas gives a screen reader the words of the shown page as its children, in the reading order
    // before the child widgets - role StaticText, the name its text also without the permission CopyContent (ISO
    // 32000-2 Table 22: for assistive technology a reader behaves as if bit 5 was set; bit 10 is not used), the
    // description of getWordDescription, the rectangle of its box on the screen (each edge rounded), Selected and
    // Focused for the current word, Editable where the page may be edited. A new current word sends ONE Focus while the
    // view has the focus; a new result ends the old interfaces at once (deleted in the turn) and sends ONE ObjectReorder
    AppToolShellFixture fixture;
    const PDFDocumentPointer document = createDocument(1);
    Setup setup = createSetup(fixture, document);
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    pdf::PDFOCRDocumentFacts facts = pdf::PDFOCRDocumentFacts::create(document.data(), QString());
    facts.canCopyContent = false;
    pdf::PDFOCRRevisionSettings settings;
    settings.document = document;
    state->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), facts);
    QCoreApplication::processEvents();
    QVERIFY(!pdf::PDFOCRReviewEdits(state).getCopyTextGuard().isDone());
    QVERIFY(setResult(setup, createResult(0, { createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 61.0, PDFOCRReviewState::Unreviewed),
                                                createWord(2, QStringLiteral("market"), QRectF(80, 60, 40, 10), 90.0, PDFOCRReviewState::Modified) })));
    AppToolShellFixture::settle();
    PDFAppOcrCanvasPart* canvas = setup.canvas;
    QWidget* view = canvas->getCanvasView();
    pdf::PDFAppOcrAccessibleWords* holder = canvas->getAccessibleWords();
    QVERIFY(holder);

    QAccessibleInterface* canvasInterface = QAccessible::queryAccessibleInterface(view);
    QVERIFY(canvasInterface);
    QCOMPARE(holder->getCreatedInterfaceCount(), 0);
    QVERIFY(canvasInterface->childCount() >= 2);
    QAccessibleInterface* first = canvasInterface->child(0);
    QAccessibleInterface* second = canvasInterface->child(1);
    QVERIFY(first && second && first->isValid());
    QCOMPARE(first->role(), QAccessible::StaticText);
    QCOMPARE(first->text(QAccessible::Name), QStringLiteral("deve1oped"));
    QCOMPARE(first->text(QAccessible::Description), QStringLiteral("61 of 100, to review"));
    QCOMPARE(second->text(QAccessible::Name), QStringLiteral("market"));
    QCOMPARE(second->text(QAccessible::Description), QStringLiteral("corrected"));
    QCOMPARE(canvasInterface->indexOfChild(second), 1);
    QCOMPARE(canvasInterface->child(1), second);
    QCOMPARE(first->parent(), canvasInterface);
    QVERIFY(first->state().editable && !first->state().readOnly && !first->state().selected);
    QCOMPARE(holder->getCreatedInterfaceCount(), 2);

    const QRectF viewRect = toView(canvas, QRectF(20, 60, 40, 10));
    const QRect expected = QRect(QPoint(qRound(viewRect.left()), qRound(viewRect.top())), QPoint(qRound(viewRect.right()) - 1, qRound(viewRect.bottom()) - 1)).translated(view->mapToGlobal(QPoint(0, 0)));
    QCOMPARE(first->rect(), expected);
    QCOMPARE(canvasInterface->childAt(expected.center().x(), expected.center().y()), first);

    // The current word: Selected; with the focus of the view Focused and focusChild; ONE Focus event in the turn. The
    // switch of the process is put back on every way out of the row (R11c-10: a failed assertion returns at once)
    QAccessible::setActive(true);
    const auto accessibilityOff = qScopeGuard([]() { QAccessible::setActive(false); });
    setup.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(setup.window.data()));
    view->setFocus();
    AppToolShellFixture::settle();
    QVERIFY(view->hasFocus());
    const int focusEvents = holder->getFocusEventCount();
    QVERIFY(setup.workspace->getReviewCursor()->setCurrentWord(0, 2));
    QVERIFY(second->state().selected);
    QVERIFY(second->state().focused);
    QVERIFY(!first->state().focused);
    QCOMPARE(canvasInterface->focusChild(), second);
    AppToolShellFixture::settle();
    QCOMPARE(holder->getFocusEventCount(), focusEvents + 1);

    // A new result: the old interfaces are not valid at once, deleted in the turn; ONE reorder
    const QAccessible::Id firstId = QAccessible::uniqueId(first);
    const int reorders = holder->getReorderEventCount();
    // (the pointer is used only until the next turn of the event loop: the turn deletes the interface)
    QVERIFY(state->setPageResult(state->getRevision(), createResult(0, { createWord(5, QStringLiteral("new"), QRectF(20, 60, 40, 10), 61.0, PDFOCRReviewState::Unreviewed) })));
    QVERIFY(!first->isValid());
    AppToolShellFixture::settle();
    QVERIFY(!QAccessible::accessibleInterface(firstId));
    QCOMPARE(holder->getReorderEventCount(), reorders + 1);
    QCOMPARE(canvasInterface->child(0)->text(QAccessible::Name), QStringLiteral("new"));
    QAccessible::setActive(false);
    deleteSetup(fixture, setup);
}

void AppToolOcrWordsTest::wordToolTip()
{
    // R11c-4, frame 63: the pointer resting on a word of the canvas shows its tooltip - the text of the word and the
    // confidence line of the popup at the word (one wording: "61/100 · engine score · not in dictionary"); beside the
    // word none (a shown one is hidden); none while a mode owns the pointer and on a page in work; a word longer than
    // TOOLTIP_WORD_LENGTH characters is cut to 63 characters and "…"
    AppToolShellFixture fixture;
    Setup setup = createSetup(fixture, createDocument(1));
    auto hideToolTip = qScopeGuard([]() { pdf::PDFToolTip::hideText(); });
    PDFOCRWord toReview = createWord(1, QStringLiteral("deve1oped"), QRectF(20, 60, 40, 10), 61.0, PDFOCRReviewState::Unreviewed);
    toReview.inDictionary = false;
    const QString longText(100, QChar('a'));
    QVERIFY(setResult(setup, createResult(0, { toReview, createWord(2, longText, QRectF(80, 60, 40, 10), 95.0, PDFOCRReviewState::Unreviewed) })));
    PDFAppOcrCanvasPart* canvas = setup.canvas;
    QWidget* view = canvas->getCanvasView();
    const QPoint center = toView(canvas, QRectF(20, 60, 40, 10)).center().toPoint();
    const QPoint beside = toViewPoint(canvas, QPointF(40, 20));

    PDFAppOcrCanvasPart::WordToolTip toolTip = canvas->getWordToolTip(center);
    QCOMPARE(toolTip.title, QStringLiteral("deve1oped"));
    QCOMPARE(toolTip.description, QStringLiteral("61/100 · engine score · not in dictionary"));
    QHelpEvent help(QEvent::ToolTip, center, view->mapToGlobal(center));
    QCoreApplication::sendEvent(view, &help);
    QVERIFY(pdf::PDFToolTip::isVisible());
    QCOMPARE(pdf::PDFToolTip::getTitle(), QStringLiteral("deve1oped"));

    // Beside the word
    QVERIFY(canvas->getWordToolTip(beside).title.isEmpty());
    QHelpEvent besideHelp(QEvent::ToolTip, beside, view->mapToGlobal(beside));
    QCoreApplication::sendEvent(view, &besideHelp);
    QVERIFY(!pdf::PDFToolTip::isVisible());

    // The long word
    toolTip = canvas->getWordToolTip(toView(canvas, QRectF(80, 60, 40, 10)).center().toPoint());
    QCOMPARE(toolTip.title, QString(63, QChar('a')) + QChar(0x2026));
    QCOMPARE(toolTip.title.size(), qsizetype(PDFAppOcrCanvasPart::TOOLTIP_WORD_LENGTH));
    QCOMPARE(toolTip.description, QStringLiteral("95/100 · engine score · in dictionary"));

    // A mode owns the pointer
    PDFAppOcrCanvasArbiter* arbiter = setup.workspace->getArbiter();
    AppToolOcrWordsTestMode mode;
    QVERIFY(arbiter->setActiveMode(&mode));
    auto endMode = qScopeGuard([arbiter]() { arbiter->setActiveMode(nullptr); });
    QVERIFY(canvas->getWordToolTip(center).title.isEmpty());
    arbiter->setActiveMode(nullptr);
    QCOMPARE(canvas->getWordToolTip(center).title, QStringLiteral("deve1oped"));

    // A page in work
    pdf::PDFOCRDocumentState* state = setup.workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    QVERIFY(canvas->getWordToolTip(center).title.isEmpty());
    QVERIFY(state->setPagesInWork(state->getRevision(), { }));
    QCOMPARE(canvas->getWordToolTip(center).title, QStringLiteral("deve1oped"));

    // The mode has ended above; the guard must not call the arbiter, which the setup deletes
    endMode.dismiss();
    deleteSetup(fixture, setup);
}

QTEST_MAIN(AppToolOcrWordsTest)

#include "tst_apptoolocrwordstest.moc"
