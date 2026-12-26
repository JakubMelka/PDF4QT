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

#ifndef PDFAPPOCRCANVAS_H
#define PDFAPPOCRCANVAS_H

#include "pdfappglobal.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrviewmenu.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrmodel.h"

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QTransform>
#include <QWidget>

#include <map>
#include <optional>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QPainter;
class QScrollArea;

namespace pdf
{

class PDFAppOcrAccessibleWords;
class PDFAppOcrWorkspace;
class PDFLabel;
class PDFOCRDocumentState;
class PDFOCRReviewCursor;

/// What lies under a point of the page
enum class PDFAppOcrHitKind
{
    None,       ///< The page itself
    Region,     ///< A region (stage O4)
    Word,       ///< A recognized word (stage O3)
    Handle      ///< A handle of the selected word box, region or perspective corner (stages O3, O4)
};

struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasHit
{
    PDFAppOcrHitKind kind = PDFAppOcrHitKind::None;
    PDFInteger pageIndex = -1;
    int id = 0;                 ///< The word, the region, or the index of the handle
    int ownerId = 0;            ///< Handle: the word or the region it belongs to

    bool operator==(const PDFAppOcrCanvasHit&) const = default;
};

/// THE POINTER ON THE CANVAS (stage O3): an event of the mouse in the coordinates of the shown
/// page, made by the canvas (PDFAppOcrCanvasPart::createPointer) - the ONE home of the geometry:
/// the point of the view mapped by the transform of its pane (the original page or the working
/// image of Side by side; the rotation, the crop box and the bounded user unit as the canvas draws
/// them). While a drag runs, the pane of its press maps the point (the pointer may leave the pane).
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasPointer
{
    PDFInteger pageIndex = -1;          ///< The shown page; -1 = the point lies on no pane (the track around)
    QPointF pagePoint;                  ///< In the canonical page space
    QPointF viewPoint;                  ///< In the coordinates of the view (PDFAppOcrCanvasView)
    QTransform pageToView;              ///< Of the pane (identity without a page)
    qreal tolerance = 0.0;              ///< PDFAppOcrCanvasPart::HIT_TOLERANCE pixels as a length of the page space
    Qt::MouseButton button = Qt::NoButton;
    Qt::MouseButtons buttons = Qt::NoButton;
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    bool isDoubleClick = false;         ///< The press is the second click of a double click (stage O4: the dialog of a region)
};

/// Answers the hit test of ONE kind (the review answers words, the regions answer regions, each
/// mode with handles answers its handles). Owned by its part (a tool contribution creates it per
/// open tool). THE RULE OF THE TWO SIDES (the same for a mode): the provider holds the arbiter by
/// QPointer and in its destructor calls PDFAppOcrCanvasArbiter::removeHitProvider only while the
/// arbiter is still there; the arbiter never calls a provider or a mode from its destructor. So
/// either may go first - at the synchronous end of the application, or in a retire whose deletion
/// order follows the posted deletions.
///
/// THE POINTER (stage O3): a press the active mode does not take goes to the provider of the kind
/// of its hit (pressObject); the provider that takes it gets the moves and the release of that drag
/// (the grab of the arbiter). Before that, every provider hears of the press, whatever it hit
/// (pointerPressed: a provider closes what it has open). The defaults take nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasHitProvider
{
public:
    PDFAppOcrCanvasHitProvider() = default;
    virtual ~PDFAppOcrCanvasHitProvider();

    PDFAppOcrCanvasHitProvider(const PDFAppOcrCanvasHitProvider&) = delete;
    PDFAppOcrCanvasHitProvider& operator=(const PDFAppOcrCanvasHitProvider&) = delete;

    /// The object of the provider's kind at the point of the page (points of the page space);
    /// kind None = nothing of it there. Bounded by the objects of one page.
    virtual PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const = 0;

    /// The same with a tolerance (a length of the page space: the pixels of the pointer); the
    /// default ignores it
    virtual PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const;

    /// A press of the canvas, whatever it hit (also nothing, also one a mode takes)
    virtual void pointerPressed(const PDFAppOcrCanvasHit& hit);

    /// A press on an object of the provider's kind. \returns it is taken (the grab)
    virtual bool pressObject(const PDFAppOcrCanvasHit& hit, const PDFAppOcrCanvasPointer& pointer);

    /// The moves and the release of the drag the provider took
    virtual void moveObject(const PDFAppOcrCanvasPointer& pointer);
    virtual void releaseObject(const PDFAppOcrCanvasPointer& pointer);

    /// The drag the provider took ends without its release (the canvas goes, another page)
    virtual void cancelPointer();

    /// A key of the canvas, which no mode took. \returns it is taken
    virtual bool keyPress(QKeyEvent* event);

    /// The key goes to the canvas before a shortcut of the window takes it (Escape, Enter)
    virtual bool isKeyWanted(const QKeyEvent* event) const;
};

/// A mode of the canvas: drawing a region, moving a word box, the perspective corners, the text
/// line (stages O3, O4). At most ONE mode is active; the arbiter owns that rule. A mode holds the
/// arbiter by QPointer and calls forgetMode in its destructor only while the arbiter is still
/// there (the rule of the two sides of PDFAppOcrCanvasHitProvider).
///
/// THE POINTER AND THE KEYS (stage O3) reach the active mode FIRST: a press it takes gives it the
/// moves and the release of that drag; a press it does not take goes on to the hit order. A key it
/// takes ends there (its Escape: PDFAppOcrCanvasArbiter::handleEscape ends the mode). The mode
/// draws itself over the shown page (paint) and gives the help chip of its frame (getHelpText).
/// None of them may start another mode or delete the canvas; the defaults take nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasMode
{
public:
    PDFAppOcrCanvasMode() = default;
    virtual ~PDFAppOcrCanvasMode();

    PDFAppOcrCanvasMode(const PDFAppOcrCanvasMode&) = delete;
    PDFAppOcrCanvasMode& operator=(const PDFAppOcrCanvasMode&) = delete;

    virtual QString getId() const = 0;

    /// The status text of the mode ("Add region: drag the rectangle of the area to recognize · Esc cancels")
    virtual QString getHint() const = 0;

    /// The mode starts / ends (the end also when another mode takes over and when Esc leaves it):
    /// it drops what it had in progress. Neither may start another mode.
    virtual void activate() = 0;
    virtual void deactivate() = 0;

    /// The help chip on the canvas ("Drag the box or its corners. Enter confirms, Esc cancels."); empty = none
    virtual QString getHelpText() const;

    /// The pointer of the canvas (see the class). \returns the event is taken
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer);
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer);
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer);

    /// The drag in progress ends without its release (the canvas goes, another page): it is dropped
    virtual void cancelPointer();

    /// A key of the canvas (Enter, the arrows; Escape ends the mode by the arbiter). \returns it is taken
    virtual bool keyPress(QKeyEvent* event);
    virtual bool isKeyWanted(const QKeyEvent* event) const;

    /// Draws the mode over the shown page (\p pageToView of the pane); the caller restores the painter
    virtual void paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const;

    /// The shape of the pointer over the canvas while the mode is active
    virtual Qt::CursorShape getCursorShape() const;
};

/// THE ARBITER OF THE CANVAS: one object per open tool that decides who gets the pointer and the
/// keys, so the modes of the stages O3 and O4 never negotiate with each other.
///
///  - ONE ACTIVE MODE: setActiveMode ends the active mode first (deactivate), then starts the new
///    one; nullptr = the plain view. A mode that goes calls forgetMode, the hook of its owner removeMode.
///  - THE ORDER OF THE HIT TEST is fixed here and nowhere else: a Handle wins over a Word, a Word
///    over a Region, a Region over the page (a handle belongs to the selected object and lies on
///    top; a word lies inside of its region). hitTest asks the providers in that order and returns
///    the first answer.
///  - ESC: handleEscape leaves the active mode (true), or does nothing (false: the shell goes on
///    with its own rule); getEscapeHint is the hint of the active mode for the status bar.
///  - THE CONTEXT MENU: getMenuPoint says which contribution point a hit opens (a region its own
///    menu, a word "More", the page the menu of its page row) and createMenuTarget fills the
///    target; the canvas builds the menu by PDFAppOcrContributions::populate.
///  - THE POINTER AND THE KEYS (stage O3): the canvas gives every press, move, release, double
///    click (a press) and key here. The active mode gets them first. A press it does not take is
///    heard by every provider (pointerPressed) and goes to the provider of the kind of its hit in
///    the hit order (pressObject, with the tolerance of the pointer); who takes a press holds THE
///    GRAB: the moves and the release of that drag go to it alone, and cancelPointer (the canvas
///    goes, another page, a new revision, a mode starts or ends) tells it the drag is over. A
///    move without a grab goes to the active mode only (no hover of the objects). A key the mode
///    does not take goes to the providers in the hit order. The wheel never comes here: the scroll
///    and the zoom of the view (stage O2) stay the view's.
///
/// Signals: activeModeChanged, emitted last (the GUI of the tool updates the status bar from it:
/// the Esc hint of the mode). GUI thread; a child of the workspace, deleted by the workspace's
/// destructor before the state. The destructor forgets the modes and the providers without
/// calling them (the rule of the two sides).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasArbiter : public QObject
{
    Q_OBJECT

public:
    explicit PDFAppOcrCanvasArbiter(QObject* parent);
    virtual ~PDFAppOcrCanvasArbiter() override;

    /// \returns the mode is the active one now
    bool setActiveMode(PDFAppOcrCanvasMode* mode);
    PDFAppOcrCanvasMode* getActiveMode() const { return m_activeMode; }

    /// The mode is going (the hook of its owner): when it is the active one, the canvas is back in the plain view.
    /// deactivate is NOT called
    void removeMode(PDFAppOcrCanvasMode* mode);

    /// The same without the signal, for the destructor of a mode: it may run inside of the destructor of the canvas
    /// (a window closed with a mode active, nothing retired before), where a slot of activeModeChanged would read a
    /// half destroyed canvas - its QPointer is not cleared yet. \returns the mode was the active one
    bool forgetMode(PDFAppOcrCanvasMode* mode);

    /// One provider per kind (a second one replaces the first); nullptr or removeHitProvider removes
    void setHitProvider(PDFAppOcrHitKind kind, PDFAppOcrCanvasHitProvider* provider);
    void removeHitProvider(PDFAppOcrCanvasHitProvider* provider);

    /// The provider of the kind (nullptr = none)
    PDFAppOcrCanvasHitProvider* getHitProvider(PDFAppOcrHitKind kind) const;

    PDFAppOcrCanvasHit hitTest(PDFInteger pageIndex, const QPointF& pagePoint) const;

    /// The hit order with a tolerance (a length of the page space)
    PDFAppOcrCanvasHit hitTestNear(PDFInteger pageIndex, const QPointF& pagePoint, qreal tolerance) const;

    bool handleEscape();
    QString getEscapeHint() const;

    /// The pointer and the keys of the canvas (see the class). \returns the event is taken
    bool mousePress(const PDFAppOcrCanvasPointer& pointer);
    bool mouseMove(const PDFAppOcrCanvasPointer& pointer);
    bool mouseRelease(const PDFAppOcrCanvasPointer& pointer);
    bool keyPress(QKeyEvent* event);
    bool isKeyWanted(const QKeyEvent* event) const;

    /// The drag in progress ends without its release: the holder of the grab is told (cancelPointer)
    void cancelPointer();

    /// A press was taken and its release has not come yet
    bool hasPointerGrab() const { return m_grabMode || m_grabProvider; }

    static PDFAppOcrMenuPoint getMenuPoint(const PDFAppOcrCanvasHit& hit);
    static PDFAppOcrMenuTarget createMenuTarget(const PDFAppOcrCanvasHit& hit);

Q_SIGNALS:
    void activeModeChanged();

private:
    PDFAppOcrCanvasMode* m_activeMode = nullptr;
    std::map<PDFAppOcrHitKind, PDFAppOcrCanvasHitProvider*> m_hitProviders;
    PDFAppOcrCanvasMode* m_grabMode = nullptr;              ///< The mode, which took the press of the drag
    PDFAppOcrCanvasHitProvider* m_grabProvider = nullptr;   ///< The provider, which took it
};

/// THE ACCESSIBLE OBJECTS OF THE CANVAS - the contract for the stages O3 (words) and O4 (regions),
/// following the canvas of Edit Content (stage E6.5): a word and a region of the shown page are
/// objects a screen reader can reach, not pixels.
///
///  - A word: the role StaticText, the name = its text, the description = its confidence and its
///    state in words ("61 of 100, to review", "corrected", "confirmed"), the rectangle = its box
///    on the screen, the state Selected / Focused of the review cursor; the actions "Confirm" and
///    "Edit" where the page is editable.
///  - A region: the role Grouping, the name = its label ("Text block"), the description = its type
///    and its own settings ("Recognize text, German + English"), the rectangle, Selected.
///  - The objects are children of the canvas widget in the reading order of the page (regions
///    first, then the words of the blocks and lines); at most MAXIMUM_OBJECTS of a page are
///    exposed (the first ones in the reading order) and the canvas says in its description that the
///    list is cut.
///  - An object is identified by its kind and its id; a change of the page, of the result or of
///    the regions tells the screen reader that the children have changed (one event, not one per
///    word).
///
/// The source below is what a stage implements. Stage O3: the canvas part is the one source - the
/// page with its view (index 0), then the words of the shown page in the reading order (its result
/// when it matches the held revision), at most MAXIMUM_OBJECTS objects in all. Stage O4: the regions
/// of the shown page (while they are shown) come between the page and the words - the objects
/// 1 .. getRegionObjectCount(), by their reading order - and the words fill the rest of the bound.
struct PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAccessibleObject
{
    PDFAppOcrHitKind kind = PDFAppOcrHitKind::None;     ///< Word or Region; None = the page itself with its view (the source of the canvas, O2)
    int id = 0;
    QString name;
    QString description;
    QRectF pageRect;            ///< In the page space; the canvas maps it to the screen
    bool isSelected = false;
    bool isEditable = false;
};

class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrAccessibleSource
{
public:
    PDFAppOcrAccessibleSource() = default;
    virtual ~PDFAppOcrAccessibleSource();

    PDFAppOcrAccessibleSource(const PDFAppOcrAccessibleSource&) = delete;
    PDFAppOcrAccessibleSource& operator=(const PDFAppOcrAccessibleSource&) = delete;

    /// Objects of the canvas exposed per page
    static constexpr int MAXIMUM_OBJECTS = 2000;

    /// The objects of the source on the page, in the reading order; at most MAXIMUM_OBJECTS
    virtual int getObjectCount(PDFInteger pageIndex) const = 0;
    virtual PDFAppOcrAccessibleObject getObject(PDFInteger pageIndex, int index) const = 0;
};

class PDFAppOcrCanvasPart;

/// The content of the scroll area of the canvas: the page (or the two pages of Side by side) at the
/// zoom with its margins, the track around them. It only forwards its events to its part (the
/// paint, the wheel, the mouse, the keys, the context menu); a child of the scroll area of the part.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrCanvasView(PDFAppOcrCanvasPart* part, QWidget* parent);
    virtual ~PDFAppOcrCanvasView() override;

protected:
    virtual bool event(QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QMouseEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;

private:
    /// The event to the part (the arbiter). \returns it is taken, or the view is gone
    bool forwardMouse(QMouseEvent* event);

    QPointer<PDFAppOcrCanvasPart> m_part;
};

/// THE CANVAS OF THE TOOL (the part of the zone "canvas", stage O2; frames convert-ocr,
/// -menus-view, -done, -page-no-text, -done-errors*, -running): the current page of the workspace in
/// the view of the View menu (PDFAppOcrViewOptions: the original page, the working image, both
/// side by side with one zoom), the caption chip of each page ("Original", "Working image of the
/// last recognition, 2,480 × 3,508 pixels"), the word marks of the result of the page
/// (PDFAppOcrWordMarks), the info bar of a page without text, the busy chip while an image is
/// computed, the zoom and the scroll. The words as objects are O3, the regions O4.
///
///  - THE IMAGES come from two PDFOCRCanvasImages (children; one per kind, so Side by side asks
///    both): the part asks for the image of each shown page in the size it is shown in (device
///    pixels), again when the page, the revision, the result or the settings of the page change,
///    and when the zoom needs a larger image (or one less than half as large). A request waits
///    while an older one is superseded; nothing is cached per page.
///  - THE ZOOM: Fit (the whole page, or both pages, in the viewport with MARGIN around; the default
///    and after "0") or a factor (100 % = a point of the page is 1/72 inch at 96 dpi), changed by
///    "+" / "−" and Ctrl+wheel at the pointer in steps of ZOOM_STEP between MINIMUM_ZOOM and
///    MAXIMUM_ZOOM (lower for a page so large that the view would exceed the largest widget:
///    getMinimumZoom, getMaximumZoom; every size is bounded before it becomes an int; the user unit
///    is PDFPage::getEffectiveUserUnit). zoomChanged() is emitted after a change of the factor shown (the zoom item of
///    the status bar, getZoomText). The page is never mirrored for right-to-left; Side by side puts
///    the original at the leading side.
///  - THE CONTEXT MENU: the point under the pointer goes through the hit test of the arbiter (O3 /
///    O4 add their providers); the page is the menu of its page row (PDFAppOcrMenuPoint::PageRow),
///    opened by the workspace without a nested event loop.
///  - ACCESSIBILITY: the part is the PDFAppOcrAccessibleSource of the page (the object of kind None:
///    the page and its view, then the words of stage O3); its name says which page ("Page 3 of 48")
///    and its description which view is shown ("Original page", the caption of the working image,
///    "Rendering…").
///  - THE POINTER AND THE KEYS (stage O3): a press, move, release and double click (a press) of the
///    left button and every key go to the arbiter of the workspace (PDFAppOcrCanvasArbiter: the
///    active mode first, then the hit order) as a PDFAppOcrCanvasPointer of the pane under the
///    point (createPointer; while a drag runs, of the pane of its press). What the arbiter does not
///    take stays the view's: the wheel scrolls (Ctrl zooms at the pointer), "+" / "−" / "0" zoom, the
///    right button opens the context menu. A drag that starts on a word is no click: the word is
///    chosen only when the release comes within the drag distance of the press (the words part).
///    A page change, a new revision and the retire end the drag (cancelPointer) - nothing half done.
///  - THE CURRENT WORD of the review cursor (PDFOCRReviewCursor::getCurrentWord, while it is on the
///    shown page) gets the mark "Selected word" over its marks, drawn from the cursor at the paint;
///    the slot of currentWordChanged repaints and scrolls it into view. The active mode draws over
///    the page (PDFAppOcrCanvasMode::paint) and its help chip at the bottom of the visible area.
///
/// Ownership: a part created by PDFAppToolGUIOcr::createCanvasPage, owned by the shell, closed with
/// it. The workspace, the state, the cursor and the options are held by QPointer and connected by
/// PDFDeferredDeletion::connect (outside of its subtree): the part may outlive each of them and
/// each may outlive the part. The hook retire() cancels the images and the drag of the arbiter.
/// Signals: zoomChanged, emitted last. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrCanvasPart : public QWidget, public PDFAppOcrAccessibleSource, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppOcrCanvasPart(PDFAppOcrWorkspace* workspace, QWidget* parent);
    virtual ~PDFAppOcrCanvasPart() override;

    /// The features this part builds (CanvasImages, ViewMenu) and its contributions (the View menu)
    static void registerPart();

    /// The limits and the step of the zoom (1.0 = 100 %)
    static constexpr qreal MINIMUM_ZOOM = 0.1;
    static constexpr qreal MAXIMUM_ZOOM = 8.0;
    static constexpr qreal ZOOM_STEP = 1.2;

    /// Logical pixels of 100 % per inch (a point is 1/72 inch)
    static constexpr qreal ACTUAL_DPI = 96.0;

    /// Space around the pages and between the two pages of Side by side; the gap of the info bar
    static constexpr int MARGIN = 20;
    static constexpr int PANE_GAP = 20;
    static constexpr int INFO_GAP = 12;

    using ImageKind = PDFOCRCanvasImageRequest::Kind;

    /// The page shown (the current page of the workspace), -1 = none
    PDFInteger getShownPage() const;

    /// The view of the options (Original without options)
    PDFAppOcrPageView getView() const;

    /// The keys of the canvas for a screen reader (stage O7; no frame): the hint of the active mode, else the keys of
    /// the zoom, of the regions and of the current word. The accessible interface of the view adds it to its description
    QString getKeysText() const;

    /// The kinds shown, in their order from the leading side
    std::vector<ImageKind> getShownKinds() const;

    qreal getZoom() const { return m_zoom; }
    bool isFitPage() const { return m_isFitPage; }

    /// The bounds of the zoom for the shown pages: MINIMUM_ZOOM - MAXIMUM_ZOOM; the maximum is lower
    /// for pages so large that the view would exceed QWIDGETSIZE_MAX, and when it is below
    /// MINIMUM_ZOOM the minimum is the zoom of Fit (at most the maximum). The zoom commands of the
    /// application read them (enabled until the bound itself).
    qreal getMaximumZoom() const { return m_maximumZoom; }
    qreal getMinimumZoom() const { return m_minimumZoom; }
    void setZoom(qreal zoom);
    void zoomIn();
    void zoomOut();
    void fitPage();
    void zoomActualSize();

    /// The text of the zoom item of the status bar ("151 %")
    QString getZoomText() const;

    /// An image of a shown page is being computed (the busy chip)
    bool isBusy() const;

    /// The text of the caption chip of the kind (empty: no image of the page yet)
    QString getCaptionText(ImageKind kind) const;

    /// The text of the info bar under the page (empty = no bar): a page without text that is not empty
    QString getInfoText() const;

    PDFOCRCanvasImages* getImages(ImageKind kind) const;

    /// The rectangle of the page of the kind in the coordinates of the view (empty = not shown)
    QRectF getPaneRect(ImageKind kind) const;

    /// From the canonical page space to the coordinates of the view for the page of the kind (where the
    /// marks are drawn); nullopt = no image of the shown page of the kind yet (Original: always, when shown)
    std::optional<QTransform> getPageToView(ImageKind kind) const;

    PDFAppOcrCanvasView* getCanvasView() const { return m_view.data(); }
    QScrollArea* getScrollArea() const { return m_scrollArea.data(); }
    PDFAppOcrWorkspace* getWorkspace() const;

    /// The words with a mark in the last paint (tests)
    int getMarkedWordCount() const { return m_markedWordCount; }

    // ------------------------------------------------------------------ the pointer (stage O3)

    /// Pixels of the screen around the pointer, which still hit a word or a handle
    static constexpr qreal HIT_TOLERANCE = 4.0;

    /// The pointer at the point of the view (see the class): the pane under the point, else
    /// pageIndex -1. \p paneKind forces the pane (a drag keeps the pane of its press).
    PDFAppOcrCanvasPointer createPointer(const QPointF& viewPoint) const;
    PDFAppOcrCanvasPointer createPointer(const QPointF& viewPoint, ImageKind paneKind) const;

    /// The transform of the first shown pane that has one (the leading side; nullopt = none)
    std::optional<QTransform> getLeadingPageToView() const;

    /// The part of the view inside of the viewport (coordinates of the view)
    QRect getVisibleViewRect() const;

    /// Scrolls the view so the rectangle of the view is inside of the viewport (as much as fits)
    void ensureVisible(const QRectF& viewRect);

    /// The result of the shown page when it matches the held revision (the one the marks and the
    /// words come from); nullptr = none
    const PDFOCRPageResult* getShownResult() const;

    /// The review cursor of the workspace (nullptr without one)
    PDFOCRReviewCursor* getReviewCursor() const;

    /// The box of the current word of the cursor on the leading pane in the view (empty = the word
    /// is not on the shown page); the mark "Selected word" (tests)
    QRectF getCurrentWordRect() const;

    /// The current word got its mark in the last paint (tests)
    bool isCurrentWordMarked() const { return m_isCurrentWordMarked; }

    // PDFAppOcrAccessibleSource: the page with its view, then the words of the shown page
    virtual int getObjectCount(PDFInteger pageIndex) const override;
    virtual PDFAppOcrAccessibleObject getObject(PDFInteger pageIndex, int index) const override;

    /// The id of the word of the index of the words of the shown page (the object index + 1 + getRegionObjectCount()
    /// of the source; 0 out of range) and the version of that list and of the list of the regions (raised whenever
    /// the lists are forgotten: a page, a result, a region, a revision)
    int getWordId(int index) const;
    quint64 getWordPlacesVersion() const { return m_wordPlacesVersion; }

    /// THE REGIONS AMONG THE OBJECTS (stage O4): the regions of the shown page while the View menu shows them and the
    /// record of the page matches the held revision, in their reading order (the order, then the order of making),
    /// at most MAXIMUM_OBJECTS - 1; the objects 1 .. getRegionObjectCount() of the source
    int getRegionObjectCount() const;

    /// The id of the region of the index of the regions of the shown page (0 out of range)
    int getRegionId(int index) const;

    /// The region selected on the shown page (the regions part of the canvas; 0 = none)
    int getSelectedRegionId() const;

    /// The words of the shown page for a screen reader (stage O3 B6; a child of the view)
    PDFAppOcrAccessibleWords* getAccessibleWords() const;

    /// The description of a word for a screen reader ("61 of 100, to review", "corrected",
    /// "confirmed", "not text")
    static QString getWordDescription(const PDFOCRWord& word, const PDFOCRReviewCriteria& criteria);

    /// Characters of the text of a word in its tooltip at most (a longer text is cut, "…" at its end)
    static constexpr int TOOLTIP_WORD_LENGTH = 64;

    /// THE TOOLTIP OF A WORD (frame 63, R11c-4): the word under the point of the view by the hit test of the arbiter
    /// (as a click finds it, with HIT_TOLERANCE) - the title is its text (at most TOOLTIP_WORD_LENGTH characters), the
    /// description the confidence line of the popup at the word (PDFAppOcrWordTexts::getConfidenceText, the one
    /// wording). None (two empty texts) outside of a word, while a mode owns the pointer (an active mode or a grab of
    /// the arbiter) and on a page in work. One hit test per call (bounded by the words of the shown page); a tooltip
    /// shows the text, it copies nothing - no gate of CopyContent. The view shows it on QEvent::ToolTip.
    struct WordToolTip
    {
        QString title;
        QString description;
    };
    WordToolTip getWordToolTip(const QPoint& viewPosition) const;

    /// The text of a word cut for its tooltip (see TOOLTIP_WORD_LENGTH; a surrogate pair is never split)
    static QString getToolTipWordText(const QString& text);

Q_SIGNALS:
    void zoomChanged();

protected:
    virtual void contextMenuEvent(QContextMenuEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual void retire() override;

private:
    friend class PDFAppOcrCanvasView;

    /// One page shown in the view
    struct Pane
    {
        ImageKind kind = ImageKind::Original;
        QRectF rect;        ///< In the view
    };

    void onCurrentPageChanged();
    void onRevisionChanged();
    void onStatePageChanged(qint64 pageIndex);
    void onStatePagesChanged();
    void onConfigurationChanged();
    void onOptionsChanged();
    void onImageReady();
    void onCurrentWordChanged();
    void onActiveModeChanged();
    void onScrolled();

    // Events of the view
    void paintView(QPainter* painter, const QRect& rect);
    void paintCurrentWord(QPainter* painter, const PDFOCRPageResult& result, const QTransform& pageToView);
    void paintHelpChip(QPainter* painter);
    void handleViewWheel(QWheelEvent* event);
    void handleViewKey(QKeyEvent* event);
    bool isViewKeyWanted(const QKeyEvent* event) const;
    void handleViewMouse(QMouseEvent* event);
    void openContextMenu(const QPoint& viewPosition, const QPoint& globalPosition);

    /// The arbiter of the workspace while the part and the workspace live (nullptr otherwise)
    PDFAppOcrCanvasArbiter* getArbiter() const;

    /// The drag of the arbiter ends (a page change, a new revision, the retire)
    void cancelPointer();

    /// The places of the words of the shown page in the reading order (the accessible objects),
    /// made when they are read and forgotten when the page or its result changes
    struct WordPlace
    {
        int block = 0;
        int line = 0;
        int word = 0;
    };
    const std::vector<WordPlace>& getWordPlaces() const;
    void forgetWordPlaces();

    /// The indices of the regions of the record of the shown page in their reading order (the accessible objects),
    /// made with the places of the words and forgotten with them
    const std::vector<int>& getRegionPlaces() const;

    /// The record of the shown page, whose regions are shown (the View menu, a record matching the held revision)
    const PDFOCRPageResult* getShownRegionRecord() const;

    /// The size of the page of the kind in points (the rotated crop box, or the working image)
    QSizeF getPagePointSize(ImageKind kind) const;

    /// The image of the kind, when it is the answer for the shown page of the held revision
    const PDFOCRCanvasImage* getShownImage(ImageKind kind) const;

    /// The panes, the size of the view and the zoom of Fit; \p anchor keeps the point of the view
    /// under the position of the viewport (the zoom at the pointer)
    void updateLayout(const std::optional<QPointF>& anchor = std::nullopt, const QPointF& anchorViewport = QPointF());

    /// Asks the images of the shown kinds (a request only where the image does not fit); \p isForced asks again
    void requestImages(bool isForced);

    /// The zoom changed by a step at the position of the viewport (nullopt = the center)
    void zoomBy(qreal factor, const std::optional<QPointF>& viewportPosition);
    void applyZoom(qreal zoom, bool isFit, const std::optional<QPointF>& viewportPosition);

    void updateAccessibility();
    QString getViewDescription() const;

    QPointer<PDFAppOcrWorkspace> m_workspace;
    QPointer<PDFOCRDocumentState> m_state;
    QPointer<PDFAppOcrViewOptions> m_options;
    QPointer<QScrollArea> m_scrollArea;             ///< A child
    QPointer<PDFAppOcrCanvasView> m_view;           ///< A child of the scroll area
    std::map<ImageKind, PDFOCRCanvasImages*> m_images;  ///< Children
    std::vector<Pane> m_panes;
    qreal m_zoom = 1.0;
    qreal m_maximumZoom = MAXIMUM_ZOOM;             ///< The bounds of the zoom for the shown pages (updateLayout)
    qreal m_minimumZoom = MINIMUM_ZOOM;
    bool m_isFitPage = true;
    QRectF m_infoRect;                              ///< The info bar in the view (empty = none)
    int m_markedWordCount = 0;
    bool m_isCurrentWordMarked = false;
    QString m_accessibleName;
    QString m_accessibleDescription;
    QPointer<PDFOCRReviewCursor> m_cursor;
    std::optional<ImageKind> m_dragPane;            ///< The pane of the press of a drag of the arbiter
    mutable std::vector<WordPlace> m_wordPlaces;
    mutable std::vector<int> m_regionPlaces;
    mutable bool m_areWordPlacesOld = true;
    quint64 m_wordPlacesVersion = 1;
    QPointer<PDFAppOcrAccessibleWords> m_accessibleWords;  ///< A child of the view (stage O3 B6)
};

}   // namespace pdf

#endif // PDFAPPOCRCANVAS_H
