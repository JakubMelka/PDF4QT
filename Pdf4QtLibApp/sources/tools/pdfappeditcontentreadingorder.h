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

#ifndef PDFAPPEDITCONTENTREADINGORDER_H
#define PDFAPPEDITCONTENTREADINGORDER_H

#include "pdfappglobal.h"
#include "pdfcontentcommands.h"
#include "pdfcontentstructure.h"
#include "pdfdeferreddeletion.h"

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <vector>

namespace pdf
{
class PDFAppEditContentContext;
class PDFAppEditContentRegistry;
class PDFAppEditContentStructureService;

// Edit Content, stage E5, package P52b (the reading order on the canvas). Plan: zadani_gui.md 4.18, 4.19; the frame
// -structure-reading-order (texts and measures in pe5_figma_texts.md, section 3); the decisions of the coordinator of
// 2026-12-07 in pe5_packages.md. Core: pdfcontenttagging.h (contract 7: the items of the reading order of a page).
// THE SKELETON K5 wrote this text and a registration, which registers nothing; P52b writes the classes into this
// header and its .cpp (a header with Q_OBJECT ends its .cpp with #include "moc_pdfappeditcontentreadingorder.cpp").
//
// =====================================================================================================================
// CONTRACT 10 - THE NUMBERS OF THE READING ORDER ON THE CANVAS
// =====================================================================================================================
//
// The state: PDFAppEditContentOptions::SHOW_READING_ORDER (a stored parameter of the tool since stage E1,
// PDFDocumentToolContent::PARAMETER_SHOW_READING_ORDER; default false - so the tool may OPEN with the reading order
// on: the service then asks for the model at its creation). The button of the tab
// Structure and View > Reading Order are the ONE checkable action VIEW_READING_ORDER, which this file registers.
//
// What this file registers (PDFAppEditContentReadingOrder::registerParts):
//  (1) the service PDFAppEditContentServiceIds::READING_ORDER (a QObject child of the context, PDFRetirable): the
//      numbered items of the shown page with their boxes, kept between two paints.
//      - The items are PDFContentTaggedPage::items of PDFAppEditContentStructureService::getPageContentOf(context):
//        ONE number per ELEMENT with content on the page, 1, 2, 3 ... in the depth-first order of the structure
//        tree (contract 7). Artifacts and content, which is not tagged, have no number.
//      - The box of an item: the union of PDFAppEditContentGeometryHelper::getNodeBoundingBox of its objects (the
//        boxes the frame of the selection uses - the content as it is drawn now), in the space of the page. An
//        item without a box (all its objects without geometry) has no number on the canvas; it keeps its number
//        (the next item does not take it).
//      - Recomputed from the event loop (one queued slot) after pageContentChanged of the structure service (or,
//        without it, after modelChanged, structureLoaded, containerChanged, pageChanged, sessionReplaced), and when
//        the option goes on; never while painting, never per paint. While the option is off nothing is computed.
//      - Shown only when the option is on, Preview is off, the edited container is the PAGE (no isolation level
//        of a form or of a pattern cell) and the content of the page is known.
//      - Bound: at most MAXIMUM_NUMBERS items get a box and a number (the first ones in the reading order); a page
//        with more says so in the status text (" · the first 5 000 numbers are shown"). The count of the card is
//        exact all the same.
//      - It turns on the model: when the option goes on, the service asks PDFAppEditContentStructureService::
//        ensureModel (when P52a's service is there; else PDFContentEditSession::requestStructure itself).
//  (2) the overlay entry "reading-order" of the layer Markers (PDFAppEditContentOverlayEntry; a plain QGraphicsItem,
//      which reads the service through a QPointer of the context when it paints and accepts NO events):
//      - the outline of every item: 1 px (cosmetic) in the accent color at 50 % opacity, no fill, no handles;
//      - the badge of its number: the accent fill, radius 4, padding 2 / 5, the number in the on-accent color
//        (Medium 11), 24 px LEFT of the outline with the tops aligned (sizes in pixels of the screen at every
//        zoom: ItemIgnoresTransformations or the inverse scale at paint); when the badge would leave the page on
//        the left, it stands INSIDE of the outline at its top left corner;
//      - badges may overlap (no layout pass); they are painted in the order of the numbers, a later one above;
//      - colors only from the theme tokens (CLAUDE.md), the painter state by PDFPainterStateGuard;
//      - PREVIEW AND EVERY WRITTEN PICTURE NEVER SHOW THEM: the overlay paints nothing while
//        PDFAppEditContentContext::isPreviewActive (and the service holds no items then); the numbers are no
//        content - no command, no node, nothing a write or a rendering of the page reads. The overlay paints only
//        into the view of the canvas (a QGraphicsScene::render of another caller - the thumbnails, a print - gets
//        nothing: the item checks that the painted widget is the viewport of the canvas view).
//  (3) the card entry PDFAppEditContentCardIds::READING_ORDER: isShown while the option is on, the selection of
//      content objects and the structure selection are empty and Preview is off; isExclusive true. Its widget: a
//      head card in the form of the card Selection ("Reading order" and the note of the frame) and the card On
//      this page with three key value rows - In the reading order (the number of items), Artifacts (the objects of
//      the artifacts), Not tagged (the objects not tagged); "..." while the content of the page is not known.
//      isChangingModel false (a card of the display).
//  (4) the action VIEW_READING_ORDER (checkable; the menu View, the button of the tab Structure asks
//      PDFAppEditContentContext::triggerAction): toggles the option; isChecked reads it.
//  (5) the status text of the frame while the option is on and nothing is selected (setPartStatusText, part id
//      "reading-order").
//
// The drag of a number (the tool Select; P52b is the ONE owner of pdfappeditcontenttools.* in this stage):
//   - A press of the left button on a badge (PDFAppEditContentReadingOrder service: the item at a point of the
//     view; asked BEFORE the hit test of the objects, only while the numbers are shown and the editing is allowed)
//     starts the gesture "number"; a move beyond QApplication::startDragDistance shows the dragged badge under the
//     cursor (the overlay, told by the service) and marks the badge under the cursor as the target; Esc and a
//     release outside of any badge cancel; a change of the model, of the page or of the session during the gesture
//     cancels it.
//   - A release over the badge of another item T (the dragged one is D) is ONE MoveTag, queued by
//     PDFAppEditContentContext::requestExecute (from the event loop): the element of D becomes a sibling of the
//     element of T - right BEFORE it, when D stands after T in the reading order (a drag upwards), right AFTER it,
//     when D stands before T (a drag downwards) - so in the plain case of siblings D TAKES THE NUMBER OF T
//     (createMoveTag({element of D}, parent of the element of T, the index of T's element among the children of its
//     parent as they are without D, + 1 for a drag downwards)). The parent may change. A refusal of the core (D's
//     element is an ancestor of T's: "A tag cannot be moved into itself.") is shown as every refusal.
//     (The decision of the coordinator says "before the target"; kept for a drag upwards. For a drag downwards
//     "before" would give D the number of T - 1 and no drag could make an item the last one - K5 decided "after".)
//   - A click on a badge without a move sets PDFAppEditContentStructureSelection::createElements({element}) - the
//     card Tag then stands instead of the card of the reading order.
//   - Nothing of the content moves: MoveTag changes the structure only (contract 4); the numbers are computed
//     again from the new model.
//  Lifetime: the service is a child of the context; the overlay holds the context by QPointer and is deleted by
//  the scene; the gesture of the tool holds element ids and item numbers, never pointers; no lambda; emit last.
//  Bounds: MAXIMUM_NUMBERS; one pass over the items; no walk of a container here (PDFContentTaggedPage only).
//  Test rows (UnitTestsAppToolContentTag): orderNumbersFollowTree (content order B, A, tree order A, B: the badge 1
//  stands at the box of A), orderOneNumberPerElement (an element with two sequences: one outline around both, one
//  number), orderNoNumberForArtifactAndUntagged, orderBadgePlace (24 px left of the outline at zoom 100 % and 400 %;
//  at the page edge inside), orderHiddenInPreview (no item of the service, the overlay paints nothing: a grab of
//  the view has no accent pixel at the place of the badge), orderNotWritten (Apply with the option on: the content
//  streams of the pages are byte-identical to an Apply with the option off), orderNotInIsolation, orderBound (a seam
//  lowers MAXIMUM_NUMBERS: exactly that many badges, the status text), orderRecomputedAfterMoveTag, orderOffComputes
//  Nothing, orderCardShownAlone, orderCardCounts (10 / 4 / 0 for a fixture like the frame), orderActionToggles
//  (the option and isChecked; the action is ONE for the menu and the button), orderDragUp (5 onto 2: the element of 5
//  right before that of 2), orderDragDown (2 onto 5: right after), orderDragIntoOwnChildRefused, orderDragCanceled
//  ByEsc, orderDragCanceledByModelChange, orderClickSelectsTag. Lifetime scenarios (apptoolpageslifetime_content_tag
//  .cpp): contentreadingorderretire, contentreadingorderdragretire (the tool closed in the middle of the gesture).
//  After the reviews (R26, R27): a double click on a badge opens no object under it (orderDoubleClickOnBadge); the
//  number of a badge by PDFAppLocale (orderNumberTextLocale); the status text of a drag names the place (after / before
//  the tag of the target), not a number (orderDragStatusText).

/// The registration of the reading order on the canvas (contract 10 in the head of this file)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentReadingOrder
{
public:
    PDFAppEditContentReadingOrder() = delete;

    /// The most items of a page, which get a number on the canvas
    static constexpr int MAXIMUM_NUMBERS = 5000;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

/// The service of the reading order (PDFAppEditContentServiceIds::READING_ORDER; contract 10, (1) and the drag of a
/// number): the numbered items of the shown page with their boxes, the counts of the card On this page, the hit test
/// of a badge and the state of the drag of a number. The overlay, the card and the tool Select read it; nobody but
/// the files of P52b (pdfappeditcontentreadingorder.cpp, the tool Select of pdfappeditcontenttools.cpp) uses it.
///
/// Threads and ownership: a QObject of the GUI thread, a child of the context (PDFAppEditContentServiceEntry); a
/// part holds it by QPointer or finds it at the moment of use (find). It holds the context by QPointer; its
/// connections to the session are made again at sessionReplaced. changed is emitted last, from the event loop (the
/// one queued slot of the recomputation) or at the end of a function of the drag. Its hook retire() drops the queued
/// recomputation and the drag and takes its status text away; it emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentReadingOrderService : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// An item of the reading order with a number on the canvas
    struct Item
    {
        PDFInteger number = 0;                          ///< 1, 2, 3 ... (PDFContentTaggedItem::number)
        PDFContentStructureElementId element = -1;
        QRectF box;                                     ///< The union of the boxes of its objects in the default space of the page; null = no number on the canvas
    };

    /// The part id of the status text of the reading order (PDFAppEditContentContext::setPartStatusText)
    static constexpr const char* STATUS_PART = "reading-order";

    /// The sizes of a badge in pixels of the view (the frame -structure-reading-order: radius 4, padding 2 / 5, 24 px
    /// left of the outline)
    static constexpr qreal BADGE_OFFSET = 24.0;
    static constexpr qreal BADGE_PADDING_X = 5.0;
    static constexpr qreal BADGE_PADDING_Y = 2.0;
    static constexpr qreal BADGE_RADIUS = 4.0;

    explicit PDFAppEditContentReadingOrderService(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentReadingOrderService() override;

    /// The service of the context; nullptr without one
    static PDFAppEditContentReadingOrderService* find(const PDFAppEditContentContext* context);

    /// The option PDFAppEditContentOptions::SHOW_READING_ORDER is on
    bool isOn() const;

    /// The numbers are shown on the canvas now: the option is on, Preview is off, the edited container is the page
    /// (no level of the isolation) and the content of the page is known
    bool isShown() const { return m_isShown; }

    /// The content of the page is known (the card shows the counts; else "...")
    bool isContentKnown() const { return m_isContentKnown; }

    /// The items with a number on the canvas, in the reading order: at most getMaximumNumbers of them (the first
    /// ones); empty while isShown is false
    const std::vector<Item>& getItems() const { return m_items; }

    /// The counts of the card On this page (exact, also above the bound of the numbers): the items of the reading
    /// order, the objects of the artifacts, the objects not tagged
    size_t getItemCount() const { return m_itemCount; }
    size_t getArtifactCount() const { return m_artifactCount; }
    size_t getNotTaggedCount() const { return m_notTaggedCount; }

    /// The page has more items than getMaximumNumbers (the status text says so)
    bool isBounded() const { return m_itemCount > m_items.size(); }

    /// The most items, which get a number (PDFAppEditContentReadingOrder::MAXIMUM_NUMBERS; a test lowers it by
    /// setMaximumNumbers, a hook of this class - not a switch of a library)
    int getMaximumNumbers() const { return m_maximumNumbers; }
    void setMaximumNumbers(int maximumNumbers);

    // ---- geometry (pixels of the viewport of the canvas view) ----

    /// The box of the badge of a number: \p outline is the outline of the item in the viewport, \p pageLeft the left
    /// edge of the page there; the badge stands BADGE_OFFSET px left of the outline with the tops aligned, or INSIDE
    /// of the outline at its top left corner, when it would leave the page on the left
    static QRectF getBadgeRectangle(const QRectF& outline, qreal pageLeft, PDFInteger number);

    /// The text of a badge: the number by PDFAppLocale::formatNumber (the digits and the grouping of the locale of the
    /// user interface, as the card On this page; R26-7)
    static QString getNumberText(PDFInteger number);

    /// The outline and the badge of the item of \p index through the matrix of the page to the viewport; null
    /// rectangles for an item without a box
    QRectF getOutlineRectangle(size_t index, const QTransform& pageToView) const;
    QRectF getBadgeRectangle(size_t index, const QTransform& pageToView) const;

    /// The index of the item, whose badge is at the point of the viewport of the canvas view (the one painted last,
    /// the highest number, wins); -1 for none and while the numbers are not shown
    int getItemAt(const QPointF& viewPoint) const;

    // ---- the drag of a number (the tool Select) ----

    /// The left button went down on the badge of \p index (the gesture is pending; nothing is drawn yet)
    void pressNumber(size_t index);

    /// The pointer moved beyond the drag distance / on: the dragged badge follows it, the badge under it is the target
    void moveDrag(const QPointF& viewPoint);

    /// A click without a move: the element of the pressed item becomes the structure selection. The last call.
    void clickNumber();

    /// The release: over the badge of another item ONE MoveTag is requested (PDFAppEditContentContext::
    /// requestExecute); else nothing. The drag ends. The last call.
    void finishDrag();

    /// Ends the gesture without a command (Esc, a change of the model, of the page or of the session, the tool
    /// deactivated)
    void cancelDrag();

    /// The gesture: the pressed item (-1: none), whether it is dragged, the point of the viewport, the target (-1)
    int getPressedIndex() const { return m_pressedIndex; }
    bool isDragging() const { return m_isDragging; }
    const QPointF& getDragPoint() const { return m_dragPoint; }
    int getDragTarget() const { return m_dragTarget; }

    /// The status text of the tool Select during the drag of a number; empty without one. Over a target it names the
    /// place finishDrag uses - after / before the tag of the target - and no number (R27-6: a tag with numbered child
    /// tags takes more numbers)
    QString getDragStatusText() const;

    /// Where MoveTag puts the element \p dragged dropped onto the item of the element \p target (contract 10): a
    /// sibling of \p target right BEFORE it for a drag upwards (\p isDownwards false), right AFTER it for a drag
    /// downwards, \p position counted among the children of the parent as they are WITHOUT \p dragged.
    /// \returns false for the same element, an element the model does not have, the root, and a target without a parent
    static bool getMovePlace(const PDFContentStructureModel& model,
                             PDFContentStructureElementId dragged,
                             PDFContentStructureElementId target,
                             bool isDownwards,
                             PDFContentStructureElementId* parent,
                             PDFInteger* position);

Q_SIGNALS:
    /// The items, the counts, the state of the drag or isShown changed
    void changed();

protected:
    virtual void retire() override;

private:
    void scheduleRecompute();
    void onQueuedRecompute();
    void onOptionChanged(const QString& name);
    void onSessionReplaced();
    void connectSession();
    void onModelChanged(const PDFContentChange& change);
    void onSelectionChanged();
    void recompute();
    void ensureModel();
    void updateStatusText();
    QRectF getPageRectangle(const QTransform& pageToView) const;

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentStructureService> m_structureService;
    std::vector<Item> m_items;
    size_t m_itemCount = 0;
    size_t m_artifactCount = 0;
    size_t m_notTaggedCount = 0;
    int m_maximumNumbers = 0;
    bool m_isShown = false;
    bool m_isContentKnown = false;
    bool m_isRecomputeQueued = false;
    QRectF m_pageBox;                   ///< The crop box of the shown page (the left edge of the badges)
    int m_pressedIndex = -1;
    bool m_isDragging = false;
    QPointF m_dragPoint;
    int m_dragTarget = -1;
    QString m_statusText;               ///< The text set last (setPartStatusText only on a change)
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTREADINGORDER_H
