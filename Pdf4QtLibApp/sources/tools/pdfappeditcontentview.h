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

#ifndef PDFAPPEDITCONTENTVIEW_H
#define PDFAPPEDITCONTENTVIEW_H

#include "pdfappglobal.h"
#include "pdfappeditcontentpreview.h"
#include "pdfdeferreddeletion.h"
#include "pdfglobal.h"
#include "pdfpage.h"

#include <QGraphicsView>
#include <QKeySequence>
#include <QPointer>
#include <QWidget>

#include <map>
#include <utility>
#include <vector>

class QTimer;

namespace pdf
{

class PDFAppEditContentAccessibleObjects;
class PDFAppEditContentContext;
class PDFAppEditContentScene;

// Edit Content, stage E1, package P11 (canvas). Plan: zadani_gui.md 4.15 (view, overlays over
// the view), 4.16 (events of the tools, drag out of the canvas, drops), 4.20 (keys of the
// canvas, way 1), 4.23 (accessibility).

/// The view of the canvas: one page (zadani_gui.md 4.15).
///
/// - /Rotate of the page is shown by the rotation of the view; the coordinate fields and the
///   rulers show the page space, which is not rotated. The background is the token BgTrack.
/// - The zoom and the scroll position are remembered per page until the tool closes: the view
///   keeps a map page -> zoom and center itself (the canvas is created once per entry of the
///   tool and is not rebuilt by a change of the language, so the view may keep this state).
/// - Mouse events go to the tool controller of the context with the point of the scene; the
///   items get none. A right click asks PDFAppEditContentContext::requestContextMenu(
///   PDFAppEditContentMenuIds::CONTEXT, ...).
/// - Key events (only while the view has the focus): PDFAppEditContentToolController::keyPress;
///   Tab and Shift+Tab walk through the objects (focusNextPrevChild). A ShortcutOverride of a key
///   the controller would use is accepted, so a shortcut of the application rebound by the user
///   to a bare key does not take it.
/// - The shortcuts of the application commands of the scope Canvas (Ctrl+A / C / X / V,
///   Ctrl+Shift+V, Delete; their actions live on the hidden canvas of the document and never
///   fire here): the view accepts their ShortcutOverride and turns the key press into
///   PDFAppEditContentContext::handleApplicationCommand of the command, whose current shortcut it
///   is (PDFAppContext::getCommandRegistry: a shortcut rebound by the user is followed), when the
///   context answers Enabled for it; else the key goes to the controller as above
///   (pe1_skeleton_notes.md 8.2, 11). The keys of the tool entries and the canvas keys of the
///   action entries of the registry are asked first: the tool's own keys win on its canvas (R6-6:
///   P is Preview there; view.fitPage stays reachable by the menu and the status bar).
/// - Typing (stage E2, PDFAppEditContentTypingItem, PDFAppEditContentScene::beginTyping): while
///   the typing item is the focus item of the scene, a ShortcutOverride of a key its
///   isShortcutOverride takes is accepted; a key press goes first to the routed commands of the
///   scope Canvas (the active tool answers them), then to the typing item (never to the keys of
///   the tools; Esc goes on as without typing); Tab / Shift+Tab do nothing (no character, no walk
///   of the objects); the input method goes to the item by QGraphicsView. A press (not the middle
///   button) inside of the typing item (isTypingHit) goes with its moves and its release to the
///   item and not to the controller; a press outside ends typing first (endTyping), then goes to
///   the controller as without typing.
/// - A drop from outside goes to the first drop entry of the registry, which can take it.
/// - A drag of an object out of the canvas toward the left panel starts a QDrag (the allowed
///   exception of the nested event loops): the view holds itself by a QPointer and checks
///   PDFDeferredDeletion::isRetired after exec; its hook retire() cancels the drag.
/// - While the editing is not allowed (Preview, a run) the events are not forwarded; in Preview
///   the view shows the picture of PDFAppEditContentPreview instead of the items.
///
/// Threads and ownership: a part - a child of the canvas, created once at the entry of the tool,
/// deleted with the view of the document or by the shell. GUI thread. It owns its scene (a
/// child). The context is held by a QPointer and checked in every handler. The hook retire():
/// the drag is canceled, the mouse grab and the override cursor are released, the timers stop.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentView : public QGraphicsView, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QGraphicsView;

public:
    /// The limits of the zoom (1.0 = 100 %: one point of the page is 1/72 inch of the screen)
    static constexpr qreal MINIMUM_ZOOM = 0.08;
    static constexpr qreal MAXIMUM_ZOOM = 64.0;

    /// The MIME type of a drag of objects out of the canvas (onto a row of the tabs Layers and
    /// Structure) and of rows of the tab Objects: the node identifiers of the selection, no content
    static constexpr const char* NODES_MIME_TYPE = "application/x-pdf4qt-content-nodes";

    explicit PDFAppEditContentView(PDFAppEditContentContext* context, QWidget* parent);
    virtual ~PDFAppEditContentView() override;

    PDFAppEditContentScene* getContentScene() const;

    /// The zoom (1.0 = 100 %); setZoom keeps the center of the view, clamps to the limits and
    /// emits viewChanged last
    qreal getZoom() const;
    void setZoom(qreal zoom);

    /// The commands of the application routed to the tool (zadani_gui.md 4.20, way 2): the steps
    /// of the zoom of the application, Ctrl+0 = 100 %, the fits of the paper
    void zoomIn();
    void zoomOut();
    void zoomActualSize();
    void fitPage();
    void fitWidth();
    void fitHeight();

    /// The size of a pixel of the screen in the units of the scene (1 / zoom scaled by the
    /// resolution): the tools and the selection item draw constant sizes with it
    qreal getPixelSize() const;

    /// The center of the visible part of the page in the coordinates of the scene (Paste, a new
    /// text by the keyboard)
    QPointF getVisibleCenter() const;

    /// Scrolls so that the rectangle of the scene is visible (a selection made in the tree, the
    /// object of an error of writing)
    void ensureVisible(const QRectF& sceneRectangle);

    /// The text of the zoom item of the status bar ("151 %"; PDFAppLocale)
    QString getZoomText() const;

    // ---- P11 (the canvas and its tests; no other package calls these) ----

    /// The step of zoomIn / zoomOut (the step of the application, PDFDrawWidgetProxy::ZOOM_STEP)
    static constexpr qreal ZOOM_STEP = 1.2;

    /// The margin of a fit of the paper (pixels of the screen)
    static constexpr int FIT_MARGIN = 16;

    /// The command of the application of the scope Canvas, whose current shortcut is the key of the
    /// event (pe1_skeleton_notes.md 8.2); empty = none
    QString getCanvasCommand(const QKeyEvent* event) const;

    /// The request of a picture of Preview for the visible part of the paper (an invalid request
    /// without a page)
    PDFAppEditContentPreviewRequest getPreviewRequest() const;

    /// The heights (pixels) of the overlays of the canvas over the top edge (the bar of the group,
    /// the floating panels, the mode label) and over the bottom edge (the notice) of the view: the
    /// scroll range grows by them, so the edges of the paper can be scrolled into the clear area
    /// (zadani_gui.md 4.15). PDFAppEditContentCanvas sets them when it places the overlays.
    void setOverlayMargins(int top, int bottom);

    /// Stage E3 (the frame -grid-rulers): the strips of the rulers over the top edge and over the leading edge of
    /// the view (pixels; 0 = no ruler there). The view is not made smaller: the scroll range grows by the leading
    /// strip (the top one is a part of setOverlayMargins), and the fits of the paper (fitPage, fitWidth, fitHeight)
    /// fit and center it in the part of the viewport the strips do not cover. PDFAppEditContentCanvas sets them
    /// when it places the rulers. Emits nothing; the zoom and the scroll position do not change by the call.
    void setRulerMargins(int leading, int top);
    int getRulerLeadingMargin() const { return m_rulerLeading; }
    int getRulerTopMargin() const { return m_rulerTop; }

    /// The announcement of the selection and of the mode for the assistive technologies (zadani_gui.md 4.23, contract 9
    /// item 3 of pdfappeditcontentaccessibility.h): one event per turn of the event loop (more changes in one turn are
    /// one announcement). A change of the selection announces the description of the canvas
    /// (PDFAppEditContentAccessibility::getSelectionDescription: "Path selected. Select tool."); a change of the mode -
    /// the active tool, the isolation of a group entered or left, Preview on or off - announces the text of the status
    /// bar the GUI of the tool shows for it (the description, when there is no GUI or it says nothing). The count is
    /// for the tests.
    const QString& getAnnouncementText() const { return m_announcementText; }
    int getAnnouncementCount() const { return m_announcementCount; }

    /// An announcement of a part of the canvas (R10-8: typing - its start, the character at the
    /// caret, the count of the selected characters; a notice, which appears): one event per turn of
    /// the event loop, as the announcement of the selection (more requests and a change of the
    /// selection or of the mode in one turn are one event: the last requested text, else the mode,
    /// else the selection); an empty text announces the selection.
    void announce(const QString& text);

    /// Stage E6.5: the holder of the accessible objects of the canvas (the contract of
    /// pdfappeditcontentaccessibleobjects.h: the objects of the page as accessible children of the view); a child of
    /// the view, never nullptr between the constructor and the destructor of the view. Out of line: the holder is
    /// only declared here.
    PDFAppEditContentAccessibleObjects* getAccessibleObjects() const;

    /// The holder asks for a turn of the announcements and of the accessible events (onAnnouncementQueued) from the
    /// event loop; nothing for a retired view. Nobody else calls it.
    void requestAccessibleTurn();

Q_SIGNALS:
    /// The zoom or the visible part changed
    void viewChanged();

protected:
    virtual void retire() override;

    virtual bool event(QEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QMouseEvent* event) override;
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void keyReleaseEvent(QKeyEvent* event) override;
    virtual void focusInEvent(QFocusEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;
    virtual void contextMenuEvent(QContextMenuEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;
    virtual void scrollContentsBy(int dx, int dy) override;
    virtual bool focusNextPrevChild(bool next) override;
    virtual void dragEnterEvent(QDragEnterEvent* event) override;
    virtual void dragMoveEvent(QDragMoveEvent* event) override;
    virtual void dropEvent(QDropEvent* event) override;

private:
    /// The zoom and the center of a page, kept until the tool closes
    struct PageView
    {
        qreal zoom = 1.0;
        QPointF center;
    };

    void applyTransform();
    qreal getDeviceScale() const;
    PageRotation getRotation() const;
    void fit(bool isWidth, bool isHeight);

    /// The fit of a page, which has no view of its own yet: done when the paper is known, and once more when the view is
    /// shown (a view, which is not shown yet, has no real size: the layout of the tool gives it one at the show)
    void fitPendingPage();

    void loadCommandKeys();
    bool isCanvasKey(const QKeyEvent* event) const;

    /// The key of a tool entry or the canvas key of an action entry of the registry: the tool's own keys win over the
    /// Canvas-scope shortcuts of the application on its canvas (R6-6: P is Preview, not view.fitPage)
    bool isRegistryKey(const QKeyEvent* event) const;

    void updateCursor(const QPointF& scenePoint);
    void schedulePreview();
    void requestPreview();

    /// The scroll range: the rectangle of the scene grown by half of the viewport on every side (any point of the page
    /// can be brought to the center) and by the overlays at the top and at the bottom of the screen (item 5)
    void updateSceneRectangle();

    void onSceneRectChanged(const QRectF& rectangle);
    void onSelectionChanged();
    void onAnnouncementQueued();
    void queueAnnouncement();

    /// The mode of the canvas as a key (the active tool, Preview, the levels of the isolation): a change of it is
    /// announced (contract 9, item 3); the first key read is only remembered
    QString getModeKey() const;
    void checkModeChange();
    void onActiveToolChanged(const QString& toolId);

    /// The accessible description of the view follows the selection, the tool and the isolation (contract 9, item 3)
    QString updateDescription();

    /// The point of the context menu opened by the keyboard (Shift+F10, the menu key): the middle of the selection on
    /// the screen, the middle of the view without a visible selection (viewport coordinates)
    QPoint getKeyboardMenuPoint() const;

    void onPageChanged();
    void onContainerChanged();
    void onPreviewActiveChanged(bool isActive);
    void onPreviewImageChanged();
    void onOptionChanged(const QString& name);
    void onToolStateChanged();

    QPointer<PDFAppEditContentContext> m_context;
    PDFAppEditContentScene* m_scene = nullptr;      ///< A child
    PDFAppEditContentAccessibleObjects* m_accessibleObjects = nullptr;     ///< A child (stage E6.5); deleted at the start of the destructor
    QTimer* m_previewTimer = nullptr;               ///< A child
    std::map<PDFInteger, PageView> m_pageViews;
    PDFInteger m_shownPage = -1;
    qreal m_zoom = 1.0;
    bool m_isFitPending = true;                     ///< The page is fitted when its paper is known and the view is shown
    bool m_isPanning = false;
    bool m_isTypingGesture = false;     ///< A press inside of the typing item: its moves and its release go to the item
    QPoint m_panPosition;
    std::vector<std::pair<QKeySequence, QString>> m_commandKeys;   ///< Canvas-scope shortcuts of the application -> the command
    bool m_isCommandKeysLoaded = false;
    int m_overlayTop = 0;                           ///< Pixels of the overlays over the top edge (setOverlayMargins)
    int m_overlayBottom = 0;                        ///< Pixels of the overlays over the bottom edge
    int m_rulerLeading = 0;                         ///< Pixels of the ruler strip over the leading edge (setRulerMargins)
    int m_rulerTop = 0;                             ///< Pixels of the ruler strip over the top edge
    bool m_isAnnouncementQueued = false;
    bool m_isSelectionAnnounced = false;            ///< The selection changed (or announce asked for it) in this turn
    bool m_isSelectionChanged = false;              ///< The selection changed in this turn (stage E6.5: its events)
    bool m_isModeAnnounced = false;                 ///< The mode changed in this turn
    QString m_requestedAnnouncement;                ///< announce (empty: the selection)
    QString m_announcementText;
    int m_announcementCount = 0;
    QString m_modeKey;                              ///< getModeKey of the last check
    bool m_isModeKnown = false;                     ///< m_modeKey was read once
};

/// The canvas page of the tool (PDFDocumentToolGUI::createCanvasPage): the view, the widgets of
/// the canvas widget entries of the registry around it (rulers, the bar of the group), the label
/// of the mode at the top left and the place of the notice at the bottom edge (zadani_gui.md
/// 4.15 "overlays over the view"; the order from the top: ruler, bar, mode label).
///
/// The canvas registers itself at the context (PDFAppEditContentContext::setCanvas) in its
/// constructor. The notice widget is made by P14 and given by setNoticeWidget: the canvas only
/// places it (bottom edge, the width of the view minus the margins, wrapped text) and enlarges
/// the scroll range of the view by the height of the overlays.
///
/// Threads and ownership: a part (see PDFAppEditContentView); it owns the view and the widgets
/// of the entries (children). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentCanvas : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppEditContentCanvas(PDFAppEditContentContext* context, QWidget* parent);
    virtual ~PDFAppEditContentCanvas() override;

    /// The view and its scene: nullptr only in the skeleton (the stub canvas has none) - a
    /// caller checks them anyway, because the canvas itself may be gone
    PDFAppEditContentView* getView() const;
    PDFAppEditContentScene* getScene() const;

    /// The widget shown at the bottom edge over the view (the notice of P14); the canvas takes
    /// it as its child and retires the previous one; nullptr = none
    void setNoticeWidget(QWidget* widget);
    QWidget* getNoticeWidget() const;

    /// The label of the mode at the top left (the mode label of the active tool; hidden for an
    /// empty text)
    QString getModeLabelText() const;

    /// The name of the icon of the label of the mode (PDFAppEditContentTool::getModeIconName); empty = none
    QString getModeLabelIconName() const;

    // ---- P11 (the canvas and its tests) ----

    /// The margin of the overlays from the edges of the view (pixels)
    static constexpr int OVERLAY_MARGIN = 12;

    /// The widget of a canvas widget entry (nullptr = none)
    QWidget* getEntryWidget(const QString& entryId) const;

    /// Stage E3: the rulers of the canvas widget entries of the places TopRuler, LeftRuler and RulerCorner (the
    /// first entry of each place; nullptr = none registered). The canvas places them over the edges of the view
    /// (PDFAppEditContentCanvasWidgetEntry::Place) at every layout of the overlays.
    QWidget* getTopRuler() const { return m_topRuler.data(); }
    QWidget* getLeftRuler() const { return m_leftRuler.data(); }
    QWidget* getRulerCorner() const { return m_rulerCorner.data(); }

protected:
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    /// Places the overlays over the view: the bar of the group, the mode label, the floating panels, the notice
    void layoutOverlays();
    void onToolStateChanged();

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<QWidget> m_noticeWidget;
    PDFAppEditContentView* m_view = nullptr;        ///< A child
    QWidget* m_modeLabel = nullptr;                 ///< A child
    std::vector<std::pair<QString, QPointer<QWidget>>> m_entryWidgets;     ///< The widgets of the entries by their identifiers
    std::vector<QPointer<QWidget>> m_topBars;
    std::vector<QPointer<QWidget>> m_floatingPanels;
    QPointer<QWidget> m_topRuler;                   ///< Stage E3: the ruler over the top edge of the view (a child)
    QPointer<QWidget> m_leftRuler;                  ///< ... over its leading edge
    QPointer<QWidget> m_rulerCorner;                ///< ... the square, where they meet
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTVIEW_H
