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

#ifndef PDFAPPPREPARECANVAS_H
#define PDFAPPPREPARECANVAS_H

#include "pdfappglobal.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfscanpreparationsession.h"

#include <QPointer>
#include <QRectF>
#include <QScrollBar>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QTransform>
#include <QWidget>

#include <array>
#include <optional>

class QStackedLayout;

namespace pdf
{

class PDFAppToolGUIPrepareScans;
class PDFOCRCanvasImages;
class PDFOCRDocumentState;
struct PDFOCRCanvasImage;

/// The kinds of the views of the canvas zone of Prepare Scanned Pages
enum class PDFAppPrepareViewKind
{
    Page,       ///< The page with its handles (PREPPAGE, PDFAppPreparePageCanvas; the default)
    Table,      ///< The table of the pages (frame convert-prepare-scans-table; the toolbar button `table`)
    Result      ///< The output pages of the current page (frame convert-prepare-scans-result; the toolbar button `pages`)
};

/// THE CANVAS ZONE OF PREPARE SCANNED PAGES (the object name PDFAppToolGUIPrepareScans::ZONE_CANVAS): ONE view per
/// kind in a stack, the view of the current kind shown. The page view is built by the page of the tool; the table view
/// and the result view are given by setView (the package WIRE gives the views of PREPVIEWS in
/// PDFAppToolGUIPrepareScans::createCanvasPage). The two toolbar buttons `pages` (Result) and `table` (Table) choose the
/// kind; a kind without a view keeps its button disabled with getNoViewReason. The views share the current page of
/// the tool (PDFAppToolGUIPrepareScans::getCurrentPage / setCurrentPage / currentPageChanged).
///
/// Ownership: a part of the shell (the canvas page), closed with it; the views are its children. Signals emitted last.
/// GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPrepareCanvasHost : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPrepareCanvasHost(QWidget* parent);
    virtual ~PDFAppPrepareCanvasHost() override;

    static constexpr int VIEW_KIND_COUNT = 3;

    /// Takes the view widget of the kind: the host becomes its parent and shows it while the kind is current; a widget
    /// already there for the kind is retired (PDFDeferredDeletion). nullptr = the kind has no view (a current kind
    /// without a view falls back to Page). viewsChanged is emitted last.
    void setView(PDFAppPrepareViewKind kind, QWidget* view);

    QWidget* getView(PDFAppPrepareViewKind kind) const;
    bool hasView(PDFAppPrepareViewKind kind) const { return getView(kind) != nullptr; }

    PDFAppPrepareViewKind getCurrentKind() const { return m_currentKind; }

    /// Shows the view of the kind. \returns the kind is current (false: it has no view, nothing changes).
    /// currentKindChanged is emitted last, only when the kind changed.
    bool setCurrentKind(PDFAppPrepareViewKind kind);

    /// The tooltip and the accessible description of the toolbar button of a kind without a view (no frame)
    static QString getNoViewReason(PDFAppPrepareViewKind kind);

    /// The name of a view ("Page view", "Table view", "Result view")
    static QString getViewName(PDFAppPrepareViewKind kind);

Q_SIGNALS:
    void currentKindChanged();
    void viewsChanged();

private:
    QStackedLayout* m_stack = nullptr;
    std::array<QPointer<QWidget>, VIEW_KIND_COUNT> m_views;
    PDFAppPrepareViewKind m_currentKind = PDFAppPrepareViewKind::Page;
};

/// THE PAGE VIEW OF PREPARE SCANNED PAGES (frames convert-prepare-scans r1.0, -detecting r1.1, -split r1.4, -grid r1.5):
/// the current page of the tool in the view, the image turned by the applied angle, the crop rectangle (the
/// output rectangle of the session, PDFScanPreparationPageFacts::outputRects) with its 8 handles and the darkened
/// outside, the size chip in millimeters, for a split page the gutter band with the dashed line, the grid of the
/// defaults (PDFScanPreparationDefaults::isGridShown, gridSpacing).
///
///  - THE IMAGE of the page (the rotated crop box) comes off the GUI thread from PDFOCRCanvasImages (the canvas images
///    of Recognize Text: the newest request wins, nothing cached per page) over a document state of its own that holds
///    the revision of the tool (PDFAppToolGUIPrepareScans::getEnvironment); asked again when the page, the revision or
///    the size of the view changes. Until it comes the page is a plain sheet.
///  - THE POINTER: a drag of a handle or of the rectangle makes the crop Manual with the dragged rectangle (the session
///    refuses Manual for a split page and says why), a drag of the split line moves the position. While it moves every
///    candidate is checked by PDFScanPreparationSession::checkPageSettings (a refused one keeps the last accepted one
///    shown and its reason is the drag text); the release writes the last accepted one by setPageSettings - ONE undo
///    step per drag; a drag that ends where it began (the rectangle or the line of its start) writes nothing (R13c-8).
///    A refused write snaps back to getPageSettings and its reason goes to the status bar. Escape, a new revision,
///    another page, a detection, the retire, a move without the left button held, the loss of the focus and a
///    deactivated window (R13c-7) end a drag without a write. No drag and no key write while the detection of the tool
///    runs (PDFAppToolGUIPrepareScans::isOwnRunActive, also between two calls of a chain - R13c-10).
///  - THE KEYS: `[` and `]` turn the page by ANGLE_STEP (with Shift by ten steps; the straightening switches on); the
///    arrows move a Manual crop by a point (Shift resizes it) - everything the mouse does is also in the right panel.
///  - THE ZOOM AND THE SCROLLING (build B-1; the rules of the canvas of Recognize Text, navrh.md line 95): Fit (the
///    whole page in the view with MARGIN around - the start, and again after a new revision) or a factor (100 % = a
///    point of the page is 1/72 inch at ACTUAL_DPI), changed by "+" / "−" and Ctrl+wheel at the pointer (the point of
///    the page under the pointer stays) in steps of ZOOM_STEP between getMinimumZoom and getMaximumZoom, "0" fits the
///    page; the zoom commands of the application reach it through the GUI (PDFAppToolGUIPrepareScans::
///    handleDocumentCommand), the zoom item of the status bar shows getZoomText. A page larger than the view has scroll
///    bars (children; the wheel scrolls, Shift+wheel sideways); the handles, the split line, the size chip, the grid and
///    the keys work at every zoom (everything goes through getPageToWidget). The image is asked in the size it is shown
///    in, at most PDFOCRCanvasImages::MaximumImagePixels pixels. zoomChanged is emitted last after a change of the
///    factor shown.
///  - ACCESSIBILITY: the accessible name is the page ("Page 3 of 48"), the description its state (angle, split, crop
///    size) - getStateDescription.
///
/// Ownership: a child of the canvas host; the GUI and the session are held by QPointer and connected by
/// PDFDeferredDeletion::connect. The hook retire() cancels the image and the drag. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPreparePageCanvas : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppPreparePageCanvas(PDFAppToolGUIPrepareScans* gui, QWidget* parent);
    virtual ~PDFAppPreparePageCanvas() override;

    /// Space around the page (logical pixels), the size of a handle, the pointer tolerance
    static constexpr int MARGIN = 20;
    static constexpr qreal HANDLE_SIZE = 8.0;
    static constexpr qreal HIT_TOLERANCE = 4.0;

    /// Points per millimeter
    static constexpr double POINTS_PER_MILLIMETER = 72.0 / 25.4;

    /// The part of the page under the pointer
    enum class Part
    {
        None,
        TopLeft,
        Top,
        TopRight,
        Right,
        BottomRight,
        Bottom,
        BottomLeft,
        Left,
        Inside,     ///< The crop rectangle itself
        SplitLine   ///< The line of a split page
    };

    /// The page shown (-1 = none)
    PDFInteger getShownPage() const;

    /// The rectangle of the page in the widget (empty = no page)
    QRectF getPageRect() const;

    /// From the points of the visible page (PDFScanPreparationPageSettings) to the widget
    QTransform getPageToWidget() const;

    /// The settings shown: those of the session, or the candidate of a drag
    const PDFScanPreparationPageSettings& getShownSettings() const { return m_shownSettings; }

    /// The crop rectangle drawn (points of the visible page; empty = none)
    QRectF getCropRect() const;

    /// The part at a point of the widget
    Part getPartAt(const QPointF& position) const;

    /// A drag runs
    bool isDragging() const { return m_dragPart != Part::None; }

    /// Ends a drag without a write. \returns a drag ran
    bool cancelDrag();

    /// The image of the page is awaited
    bool isImageAwaited() const;

    /// The text of the size chip ("198 × 285 mm"), empty = no chip
    QString getSizeChipText() const;

    /// The accessible description of the page state
    QString getStateDescription() const;

    /// The keys of the canvas for a screen reader (stage O7; no frame): the accessible interface of the canvas adds
    /// them to its description
    static QString getKeysText();

    /// The reason of the last refused drag or key (empty = none); the GUI shows it in the status bar
    const QString& getRefusalText() const { return m_refusalText; }

    /// The text of the size of a rectangle of points in millimeters ("198 × 285 mm")
    static QString getSizeText(const QSizeF& size);

    /// The angle a key gives: \p angle by \p steps steps of ANGLE_STEP, rounded to the step
    static double getSteppedAngle(double angle, int steps);

    /// The images of the page (tests)
    PDFOCRCanvasImages* getImages() const { return m_images; }

    // ------------------------------------------------------------------ the zoom (build B-1, see the class)

    /// The limits and the step of the zoom (1.0 = 100 %), the logical pixels of 100 % per inch
    static constexpr qreal MINIMUM_ZOOM = 0.1;
    static constexpr qreal MAXIMUM_ZOOM = 8.0;
    static constexpr qreal ZOOM_STEP = 1.2;
    static constexpr qreal ACTUAL_DPI = 96.0;

    /// The largest side of the zoomed page in logical pixels (the largest widget of Qt): the maximum zoom of a huge
    /// page is lower
    static constexpr qreal MAXIMUM_PAGE_PIXELS = 16777215.0;

    /// The factor shown (Fit: the factor of Fit for the page and the view)
    qreal getZoom() const;
    bool isFitPage() const { return m_isFitPage; }

    /// The bounds of the zoom of the shown page: MAXIMUM_ZOOM, lower for a page whose side would exceed
    /// MAXIMUM_PAGE_PIXELS; MINIMUM_ZOOM, at most the maximum
    qreal getMaximumZoom() const;
    qreal getMinimumZoom() const;

    /// A factor (bounded) about the center of the view; zoomChanged when the factor shown changes
    void setZoom(qreal zoom);
    void zoomIn();
    void zoomOut();
    void fitPage();
    void zoomActualSize();

    /// The zoom multiplied by \p factor (bounded) at a point of the widget: the point of the page under it stays there
    /// as far as the scroll bars allow
    void zoomAt(qreal factor, const QPointF& widgetPosition);

    /// The text of the zoom item of the status bar ("151 %", PDFAppLocale)
    QString getZoomText() const;

    /// The part of the widget the page is shown in (the widget without its visible scroll bars)
    QRectF getViewportRect() const;

    /// The scroll bars (children; hidden while the page fits)
    QScrollBar* getHorizontalScrollBar() const { return m_horizontalBar.data(); }
    QScrollBar* getVerticalScrollBar() const { return m_verticalBar.data(); }

Q_SIGNALS:
    /// The reason of a refused value (empty = cleared); the GUI updates the status bar
    void refusalChanged();

    /// The factor shown changed (the zoom item of the status bar, the zoom commands)
    void zoomChanged();

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;
    virtual bool event(QEvent* event) override;
    virtual void retire() override;

private:
    void onRevisionChanged();
    void onPageChanged(qint64 pageIndex);
    void onPagesChanged();
    void onCurrentPageChanged();
    void onDetectionStateChanged();
    void onImageReady();
    void onScrolled();

    /// The lock of the detection (R13c-10): PDFAppToolGUIPrepareScans::isOwnRunActive, without the GUI the session
    bool isDetectionLocked() const;

    /// Pixels of the widget per point of the page (Fit: the scale of Fit)
    qreal getScale() const;

    /// The scroll bars for the zoomed page and the view (hidden at Fit), their ranges and places
    void updateScrollBars();

    /// The zoom becomes \p zoom (bounded) with the point of the page under \p anchor kept there; zoomChanged last
    void applyZoom(qreal zoom, const QPointF& anchor);

    /// The scroll bars, the picture and the image after a change of the zoom or of the page; zoomChanged last when the
    /// factor shown differs from \p oldZoom or the Fit state from \p wasFit
    void finishZoomChange(qreal oldZoom, bool wasFit);

    /// The size of the shown page in points (the visible size of the session, else the rotated crop box)
    QSizeF getPageSize() const;

    /// The image of the shown page of the held revision (nullptr = none yet)
    const PDFOCRCanvasImage* getShownImage() const;

    /// The settings and the facts of the shown page again from the session (a drag is not touched)
    void updateFromSession();

    /// The document state of the images takes the revision of the GUI (when it changed)
    void updateImageRevision();

    /// Asks for the image of the shown page in the size it is shown in
    void requestImage();

    void updateAccessibility();

    /// The settings of a drag for the point of the page
    PDFScanPreparationPageSettings getDraggedSettings(const QPointF& pagePoint) const;

    /// Writes the settings by setPageSettings (one undo step); a refused value snaps back. The last call.
    void commitSettings(const PDFScanPreparationPageSettings& settings);

    void setRefusalText(const QString& text);

    QRectF getHandleRect(Part part, const QRectF& widgetBox) const;
    void updateCursor(Part part);

    PDFScanPreparationSession* getSession() const;

    QPointer<PDFAppToolGUIPrepareScans> m_gui;
    QPointer<PDFScanPreparationSession> m_session;
    PDFOCRDocumentState* m_imageState = nullptr;    ///< A child: holds the revision of the images
    PDFOCRCanvasImages* m_images = nullptr;         ///< A child
    const void* m_imageEnvironment = nullptr;       ///< The environment the image state holds (identity only)
    PDFInteger m_requestedPage = -1;                ///< The last request of an image
    quint64 m_requestedRevision = 0;
    QSize m_requestedSize;
    PDFInteger m_shownPage = -1;
    PDFScanPreparationPageSettings m_settings;      ///< Of the session
    PDFScanPreparationPageSettings m_shownSettings; ///< Of the session or of the drag
    PDFScanPreparationPageFacts m_facts;
    Part m_dragPart = Part::None;
    QPointF m_dragStart;                            ///< Points of the page
    PDFScanPreparationPageSettings m_dragStartSettings;
    QRectF m_dragStartCrop;
    quint64 m_dragRevision = 0;
    QString m_refusalText;

    // The zoom (B-1)
    qreal m_zoom = 1.0;
    bool m_isFitPage = true;
    QPointer<QScrollBar> m_horizontalBar;           ///< A child
    QPointer<QScrollBar> m_verticalBar;             ///< A child
};

}   // namespace pdf

#endif // PDFAPPPREPARECANVAS_H
