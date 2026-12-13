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

#ifndef PDFAPPEDITCONTENTSCENE_H
#define PDFAPPEDITCONTENTSCENE_H

#include "pdfappglobal.h"
#include "pdfappeditcontentitems.h"
#include "pdfappeditcontentregistry.h"
#include "pdfcms.h"
#include "pdfcontentcommands.h"
#include "pdfcontentdisplay.h"
#include "pdfcontenteditsession.h"
#include "pdfdeferreddeletion.h"

#include <QGraphicsScene>
#include <QPainterPath>
#include <QPointer>
#include <QTransform>

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentDecodeJob;
class PDFAppEditContentDecodeLink;
class PDFAppEditContentFormItem;
class PDFAppEditContentItem;
class PDFAppEditContentSelectionItem;

// Edit Content, stage E1, package P11 (canvas); fix package FX2. Plan: zadani_gui.md 4.14 ("scene
// items and lifetime"), 4.15 (scene, layers, hit test), 4.24 (performance); zadani.md 9.3.

/// The scene of the canvas: one page. The coordinates of the scene are the default user space of
/// the page (the origin at the bottom left, y up; the view flips and rotates). The paper is the
/// crop box; content outside of it is drawn on the gray area around (not clipped), so that it can
/// be selected.
///
/// - The items of the content are built from the edited page container by the item entries of
///   the registry, in the order of the content stream; a form use draws the container of its form
///   (when the session has it loaded) under its matrix - every use its own items, all forms of the
///   page together under one budget of items (FORM_ITEM_BUDGET, R6-1; a use beyond it keeps the
///   outline of its box), built breadth first, so the outer levels come first.
/// - **An item is never deleted inside of event processing.** A removed or replaced item is
///   hidden and moved to a list, which a queued slot of the scene empties (deleteRetiredItems);
///   the destructor of the scene deletes the rest.
/// - Tools, the selection and the cards hold node identifiers; findItem is the way to an item,
///   at the moment of use.
/// - The permanent items: the paper, the selection item, the item of the tool preview (it calls
///   PDFAppEditContentTool::paint of the active tool, it covers getPreviewRectangle of the tool),
///   the overlays of the registry (the annotation underlay, grid, guides, markers). They are
///   created with the scene and never replaced.
/// - Items accept no events; the scene does not use the selection of QGraphicsScene. The one
///   exception is the typing item of stage E2 (PDFAppEditContentTypingItem, beginTyping): the only
///   item with the focus of the scene, its keys and its mouse come from the view.
/// - The scene follows the context and the session itself: pageChanged / containerChanged,
///   containerLoaded, modelChanged (only the nodes of the change are rebuilt), editorStateChanged
///   (one walk per turn of the event loop for any number of changes, R6-2), sessionReplaced (the
///   new session of PDFAppEditContentContext::reloadDocument), the selection, the options of the
///   display, the theme (PDFDeferredDeletion::connect; a change of the theme or of the device pixel
///   ratio drops the caches of the items).
/// - Work in workers (PDFExecutionPolicy::startTask on the global pool, at most
///   MAXIMUM_RUNNING_JOBS of the scene at once, the others wait in the scene): the pictures of the
///   images (one per image object and size step, shared by its uses, within a budget of pixels -
///   R6-5), the shadings, the patterns of the paths (per item and zoom step), the picture of the
///   annotations. A result of a canceled, replaced or retired request is dropped.
/// - The scene rectangle is the paper and the content (bounded to the paper grown by
///   CONTENT_REACH page sizes, R6-22), without a margin: the view adds the margins of the overlays.
///
/// Threads and ownership: a QObject, a child of the view (PDFAppEditContentView) - a part: it
/// dies with the canvas, possibly before the context. GUI thread. It owns its items. The context
/// is held by a QPointer and checked. The hook retire() stops the queued work and emits nothing;
/// the items are deleted by the destructor.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentScene : public QGraphicsScene, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QGraphicsScene;

public:
    /// The z value of a layer is its number times this step
    static constexpr qreal LAYER_STEP = 1000000.0;

    explicit PDFAppEditContentScene(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentScene() override;

    /// The z value of the bottom of a layer
    static qreal getLayerZ(PDFAppEditContentSceneLayer layer);

    /// Builds the items of the edited page of the context again (the page, the container or the
    /// isolation path changed); the old items are retired
    void rebuild();

    /// Rebuilds only the items of the nodes of the change (zadani.md 9.3 updateNodes)
    void updateNodes(const PDFContentChange& change);

    /// The item of the node, nullptr = none (the node is not on the page, is not built yet, or
    /// its item was retired). Never keep the pointer over a return to the event loop.
    PDFAppEditContentItem* findItem(const PDFContentNodeReference& node) const;

    /// The objects under the point, the topmost first (zadani_gui.md 4.15 "hit": by shape;
    /// \p tolerance is 6 px of the screen in the units of the scene). An object is a leaf at any
    /// depth inside of the edited root - a text object, a path, an image, a shading, a form use
    /// (owner 2026-11-28: a click selects the object itself, not the group which holds it; a
    /// group is never hit, the content of a form gives its use). A locked object (the leaf or an
    /// ancestor inside of the edited root locked, getLockingNode), an opaque node and a node
    /// outside of the edited root are not returned, unless \p isLockedIncluded for the locked ones
    /// (the tool Select asks so, to show the card Locked object). Cost: the items under the point
    /// (the index of the scene) times the walk up to the edited root; the result is deduplicated
    /// by a set (R6-4).
    std::vector<PDFContentNodeReference> getNodesAt(const QPointF& scenePoint, qreal tolerance, bool isLockedIncluded) const;

    /// The objects of getSelectableLeaves, whose bounding boxes lie inside of the rectangle (the
    /// selection by a rectangle: the box of PDFAppEditContentGeometryHelper)
    std::vector<PDFContentNodeReference> getNodesIn(const QRectF& sceneRectangle) const;

    /// The objects, which a click can select, in the order of the content (the rectangle, Tab):
    /// the leaves of the edited root at any depth (text, path, image, shading, form use) without
    /// a locked one or one inside of a locked group, without an opaque node; a clipping path only
    /// while View > Clipping paths shows it (as it is hit). One walk over the subtree of the
    /// edited root, each node once; a locked group is not entered.
    std::vector<PDFContentNodeReference> getSelectableLeaves() const;

    /// The objects of the accessible list of the canvas (the contract of pdfappeditcontentaccessibleobjects.h, 1.2):
    /// the objects of getSelectableLeaves and, at their places in the order of the content, the locked ones - a locked
    /// leaf and the leaves inside of a locked group (the owner, 2026-12-10: a locked object is listed, read only).
    /// The same walk as getSelectableLeaves, which only does not stop at a lock: each node once.
    std::vector<PDFContentNodeReference> getObjectLeaves() const;

    /// \p node is one of getObjectLeaves, answered without the walk of the page (a complex page lists its selected
    /// objects only): a leaf kind of the shown container inside of the edited root, a clipping path only while View >
    /// Clipping paths shows it. The walk up is bounded by the depth of the tree.
    bool isObjectLeaf(const PDFContentNodeReference& node) const;

    /// The node, which locks \p node: the outermost locked node on the way from the child of the
    /// edited root down to the node, the node itself included (owner 2026-11-28: a locked ancestor
    /// locks the object; the locked click shows that ancestor). Not valid, when nothing on the way
    /// is locked or the node is not inside of the edited root of the shown page. The walk up is
    /// bounded by the depth of the tree.
    PDFContentNodeReference getLockingNode(const PDFContentNodeReference& node) const;

    /// The rectangle of the paper (the crop box of the page) and of the whole content in the
    /// coordinates of the scene; empty before a page is shown
    QRectF getPaperRectangle() const;
    QRectF getContentRectangle() const;

    /// Stage E4 (zadani_gui.md 4.27): the clip of the edited container in the coordinates of the scene - inside of a
    /// level of a form or of a pattern cell the content is cut to the /BBox of each such level of the isolation path
    /// (ISO 32000-2, 8.10.2 and 8.7.3.1), as the document draws it: the items are clipped, getNodesAt hits nothing
    /// outside of it and getNodesIn takes no object wholly outside of it. No value on the page and inside of groups.
    const std::optional<QPainterPath>& getContentClip() const;

    /// The item of the selection (never nullptr while the scene lives)
    PDFAppEditContentSelectionItem* getSelectionItem() const;

    /// The preview of the active tool is painted again: only the rectangle it covered and the one
    /// it covers now (PDFAppEditContentTool::getPreviewRectangle, R6-11)
    void updateToolPreview();

    /// Items retired and not deleted yet (tests: "an item is not deleted inside of an event")
    int getRetiredItemCount() const;

    // ---- P11 (the items, the tools and the view of the canvas; no other package calls these) ----

    // =================================================================================================================
    // CONTRACT 8 (stage E6, package P62b) - the performance pass
    // =================================================================================================================
    //
    // What is measured (GUI_overhaul/edit_tool/zadani_gui.md 4.23, zadani_overeni.md 6.4), on the documents the
    // harness builds itself (UnitTestsAppToolContentPerformance, no file of the disk): a page of 20 000 small paths,
    // a page of 500 000 path segments in 200 paths, a page of 5 000 text lines, a page with one form used 200 times,
    // a page with a tiling pattern of 2 000 objects in its cell, a document of 1 000 tagged pages. For each: the
    // first show of the page (load, items, first paint of the viewport), one zoom step, one scroll of a viewport,
    // a rubber band over everything, a drag of one object and of everything, a typed character, Undo of each.
    //
    // The two kinds of rows:
    //   - COUNT rows run always and assert WORK, never time: how many items were built, walked or painted by an
    //     operation (the counters of this class - getContentItemCount, getFormItemCount, getWalkCount,
    //     getStartedJobCount - and those the package adds next to them). The expected count follows from the
    //     document the row built (a drag of one object of 20 000 rebuilds 1 item, not 20 000), so a row fails,
    //     when an operation starts to do work proportional to the page instead of to the change.
    //   - MEASUREMENT rows run only with PDF4QT_CONTENT_MEASURE=<file>: they write "operation;document;milliseconds"
    //     lines (the median of 5 runs) into the file and assert NOTHING - a time depends on the machine and on the
    //     load, and a test with a time limit fails on a busy machine (CLAUDE.md: time limits scale by
    //     PDF4QT_TEST_TIMEOUT_FACTOR; here there is none). VTune is allowed for the search of a cause; its output is
    //     never a test.
    //
    // What is fixed: a cost, which grows with the page instead of with the change, in the files of the package (the
    // scene, the items, the preview, the snap and display queries of the core). The known one: R20-12 - updateNodes
    // rebuilds the whole backdrop (synchronizeBackdrop(true)), when the edited container is a pattern cell, and
    // every item (synchronize(true)) for another changed cell; only the backdrop items painted with the edited
    // pattern have to be made again. A cost in a file of another package is reported, not edited.
    // Done: updateNodes gives the changed cells to rebuildPatternUsers - the items painted with them (of the edited
    // container, of the backdrop, of the forms of both; an item of a pattern, whose cell reaches a changed cell through
    // the walk the tiles are painted with, counts as a user - R36-5, the nested cell) are made again at their places,
    // nothing else; the users come from a map kept when the items are built, the cells of the session are written once
    // per version. The version of the backdrop stays the one of the page it shows, so a later change of the page still
    // builds the backdrop again. The counters below (getItemBuildCount, getBackdropBuildCount, getFullSynchronizeCount,
    // getPatternUserVisitCount, getSessionCellWriteCount) are the work the rows of the package count.
    //
    // The limits below (COMPLEX_PAGE_OBJECTS, COMPLEX_PAGE_PATH_SEGMENTS, GESTURE_ITEM_LIMIT) STAY as they are,
    // until the measurement of the package gives a reason to move one: the package reports the measured times at
    // 0.5x, 1x and 2x of each limit and recommends; the owner decides. What the complex page turns off is listed in
    // PDFAppEditContentContext::isComplexPage and in the notice of the tool; nothing is turned off silently.
    //
    // What "fast enough" means for a row of the report (the aim of zadani_gui.md 4.23, not asserted): the first
    // show of a page under the limits within 1 s, a step of a drag within one frame of 16 ms with the outline and
    // within 50 ms with the items, a typed character within 16 ms.

    /// Limits of the complex page (zadani.md 12.1, QE.10): above them a drag shows the common
    /// outline instead of moving the items (PDFAppEditContentContext::isComplexPage reads them)
    static constexpr size_t COMPLEX_PAGE_OBJECTS = 20000;
    static constexpr size_t COMPLEX_PAGE_PATH_SEGMENTS = 500000;

    /// A drag of more items than this shows the common outline (zadani_gui.md 4.24)
    static constexpr int GESTURE_ITEM_LIMIT = 500;

    /// Most items of the contents of all form uses of the page together (R6-1)
    static constexpr size_t FORM_ITEM_BUDGET = COMPLEX_PAGE_OBJECTS;

    /// Most pixels of the decoded pictures of the images of the scene together (R6-5: 256 MB);
    /// a picture over it is not kept (the placeholder, or the smaller picture it had) - nothing
    /// is evicted, so visible pictures are never decoded again and again; another page or
    /// session drops them all
    static constexpr qint64 MAXIMUM_PICTURE_PIXELS = 64000000;

    /// Most jobs of the scene running in the pool at once (the others wait in the scene, so the
    /// pool is not filled by one page: R6-5)
    static constexpr int MAXIMUM_RUNNING_JOBS = 2;

    /// The content is bounded to the paper grown by this many sizes of the page on every side
    /// (R6-22: a coordinate of 10^12 does not make the scroll bars useless)
    static constexpr qreal CONTENT_REACH = 2.0;

    /// The context of the scene (nullptr when it is gone). Out of line: the header of the context includes the view,
    /// which includes this header, and QPointer<T>::data needs the whole type T.
    PDFAppEditContentContext* getContext() const;

    /// What the items give to the display queries of the core (the document, the color management)
    PDFContentDisplayContext getDisplayContext() const;

    /// The current version of a container of the session, nullptr = not loaded
    PDFContentContainerPointer getContainer(const PDFContentContainerKey& key) const;

    /// The options of the display (cached from PDFAppEditContentOptions)
    bool isClippingPathShown() const { return m_isClippingPathShown; }
    bool isInvisibleTextShown() const { return m_isInvisibleTextShown; }

    /// The edited page has more objects or path segments than the limits of the complex page
    bool isComplexPage() const { return m_isComplexPage; }

    /// Number of the items of the content (tests)
    int getContentItemCount() const;

    /// An image, a shading or a path with a pattern asks for its result (\p pixels: the budget of
    /// the picture, a size step of PDFAppEditContentDisplayAccess::getPixelStep): a job in a
    /// worker, the result comes back to the item by its serial and kind (a retired item is
    /// forgotten; a new request of the same item and kind replaces the old one). The images ask by
    /// getPicture instead.
    void requestDecoding(PDFAppEditContentItem* item, PDFAppEditContentDecodeKind kind, qint64 pixels);

    /// The picture of the image of \p item for \p pixels of the device (R6-5, R6-14): the largest
    /// picture the scene has for its key (any size step; nullptr = none yet). A larger size step
    /// than the one it has is decoded in a worker (one job per key), unless the picture is the
    /// whole image already or over the budget. \p isFailed: the image cannot be decoded.
    const QImage* getPicture(const PDFAppEditContentImageItem* item, qreal pixels, bool* isFailed);

    /// The scene has a picture of the key
    bool hasPicture(const PDFAppEditContentPictureKey& key) const;

    /// Number of the jobs waiting or running (tests)
    int getDecodingCount() const;

    /// Number of the jobs started since the scene was created (tests: one decoding per image object)
    int getStartedJobCount() const { return m_startedJobCount; }

    /// The pixels of the pictures kept, the budget (tests may lower it)
    qint64 getPicturePixels() const { return m_picturePixels; }
    void setPictureBudget(qint64 pixels);

    /// The items of the contents of the forms kept now, the budget (tests may lower it; the forms
    /// are built again)
    size_t getFormItemCount() const { return m_formItemCount; }
    void setFormItemBudget(size_t budget);

    /// Number of the walks over the page container (tests: R6-2)
    int getWalkCount() const { return m_walkCount; }

    /// Items of the content constructed since the scene was made, of the backdrop among them (tests: contract 8)
    int getItemBuildCount() const { return m_itemBuildCount; }
    int getBackdropBuildCount() const { return m_backdropBuildCount; }

    /// Walks, which built every item of the edited container again (synchronize of a rebuild; tests: contract 8)
    int getFullSynchronizeCount() const { return m_fullSynchronizeCount; }

    /// R36-5 (tests: contract 8): the items rebuildPatternUsers looked at (the users of the patterns it judged, never
    /// every live item) and the cells of the session written for the tiles (once per version of a changed cell)
    int getPatternUserVisitCount() const { return m_patternUserVisitCount; }
    int getSessionCellWriteCount() const { return m_sessionCellWriteCount; }

    /// Tests and the measurement of contract 8 only: the complex page forced on (true) or off (false) whatever the
    /// counts of the page are; no value = the counts decide (PDFAppEditContentContext::isComplexPage)
    void setComplexPageForced(std::optional<bool> isComplexPage);

    /// The overlay of the annotations (nullptr without its entry in the registry)
    PDFAppEditContentUnderlayItem* getUnderlayItem() const { return m_underlayItem; }

    /// The live move of a gesture of a tool (a drag of Select): the items of the nodes (with their
    /// subtrees) are drawn moved by \p transform (in the default space of the page); for more than
    /// GESTURE_ITEM_LIMIT items or a complex page only the selection item shows the moved outline
    /// (isGestureOutlineOnly). clearGestureTransform ends it.
    void setGestureTransform(const std::vector<PDFContentNodeReference>& nodes, const QTransform& transform);
    void clearGestureTransform();
    const QTransform& getGestureTransform() const { return m_gestureTransform; }
    bool isGestureActive() const { return m_isGestureActive; }
    bool isGestureOutlineOnly() const { return m_isGestureOutlineOnly; }

    /// The size of a pixel of the view in the units of the scene (1 without a view)
    qreal getPixelSize() const;

    // ---- Typing (stage E2; zadani_gui.md 4.17; the item: PDFAppEditContentTypingItem) ----

    /// The typing item of the registry (the first overlay, which is one), nullptr = none registered
    PDFAppEditContentTypingItem* getTypingItem() const { return m_typingItem; }

    /// The typing item, while typing lasts and it is the focus item of the scene (the view gives it
    /// the keys then); nullptr otherwise
    PDFAppEditContentTypingItem* getFocusedTypingItem() const;

    /// Typing in \p textObject starts: the item of the text object is hidden (also after a rebuild of
    /// its records while typing lasts), the typing item is shown and gets the focus of the scene, its
    /// typingStarted runs. Typing in another text object ends first (typingEnded). \returns false (and
    /// nothing changes) without a typing item, for a node, which is not a TextObject of the shown page
    /// container, while the editing is not allowed (Preview, a run) and for a retired scene. The
    /// keyboard focus of the window is the caller's (the view, a field of a card). Emits nothing,
    /// except typingEnded of the earlier typing (first).
    bool beginTyping(const PDFContentNodeReference& textObject);

    /// Typing ends: typingStopped of the item runs, the item loses the focus of the scene and is
    /// hidden, the item of the text object is shown again; then typingEnded is emitted (last; its
    /// slots may close the tool). Nothing, when nothing is typed in.
    void endTyping();

    /// Typing lasts, in this text object (not valid = none)
    bool isTyping() const { return m_typingNode.isValid(); }
    const PDFContentNodeReference& getTypingNode() const { return m_typingNode; }

    /// A child of the typing item, which goes (a glyph, a spacer after a command): hidden and taken
    /// from its parent at once, deleted from the event loop (never inside of event processing,
    /// zadani_gui.md 4.14). nullptr or a foreign item: nothing.
    void retireTypingChild(QGraphicsItem* child);

Q_SIGNALS:
    /// Typing ended (endTyping, or the scene itself: another page or a rebuild of the page, a new
    /// session, the text object removed by a command, Preview, the editing not allowed any more).
    /// Emitted last; for a text removed by a command typing stops at once (the item is hidden) and
    /// the signal comes from the event loop (R10-17: never inside of the emission of
    /// PDFContentEditSession::modelChanged). The controller of typing (P22) connects by PDFDeferredDeletion::connect (the
    /// scene is a part). The retire of the scene ends typing without this signal: the holder of the
    /// typing state watches the end of the scene (PDFDeferredDeletion::getNotifier, aboutToBeDeleted)
    /// or holds it by QPointer.
    void typingEnded(const pdf::PDFContentNodeReference& textObject);

protected:
    virtual void retire() override;

private:
    friend class PDFAppEditContentDecodeLink;

    /// The record of a node of the edited page container
    struct Record
    {
        std::weak_ptr<const PDFContentNode> node;   ///< Identity only (owner comparison), never locked to read
        PDFAppEditContentItem* item = nullptr;      ///< nullptr: the node has no item (a state run, a text show, a marked point)
        PDFContentNodeId parentId;
        PDFAppEditContentClipPathsPointer clipBefore;   ///< A clipping node: the chain it was given at the last walk
        PDFAppEditContentClipPathsPointer clipAfter;    ///< ... and the chain it made (kept while both stay, R6-12)
        bool hasOverride = false;
        bool isVisited = false;
    };

    /// A decoded picture of an image (R6-5)
    struct Picture
    {
        QImage image;                       ///< The largest picture decoded (null = none yet)
        qint64 step = 0;                    ///< Its size step
        std::set<quint64> serials;          ///< The items, which painted it (repainted at a new picture)
        bool isFailed = false;              ///< The image cannot be decoded
        bool isComplete = false;            ///< The picture is the whole image: no larger one exists
        bool isOverBudget = false;          ///< A larger picture did not fit the budget (asked no more)
    };

    /// A form item waiting for its content (the breadth-first build of R6-1)
    struct FormBuild
    {
        int depth = 0;
        quint64 serial = 0;

        /// The order of the build: the outer levels first
        bool operator<(const FormBuild& other) const { return depth < other.depth; }
    };

    /// The node of the page container is inside of the edited root (a descendant of it, not the root itself); \p
    /// lockingNode gets the outermost locked node on the way up from the node to the edited root (not valid: none).
    /// Up by the parents of the records, bounded by the depth of the tree.
    bool findInEditedRoot(PDFContentNodeId node, PDFContentNodeId* lockingNode) const;

    /// The one walk of getSelectableLeaves and getObjectLeaves (\p isLockedIncluded: a lock does not end a branch)
    std::vector<PDFContentNodeReference> getLeaves(bool isLockedIncluded) const;

    /// Deletes the retired items (a queued slot; never called from an event of an item)
    void deleteRetiredItems();

    /// Reconciles the items of the edited container with its version (rebuild: everything new). Stage E4 (contract
    /// 12): the edited container is the page, or the container of the innermost level of the isolation path (a form,
    /// a pattern cell) - its items are the children of the content root, which then has the matrix of the container
    /// to the page (PDFAppEditContentGeometryHelper::getContainerToPageMatrix), and the page itself is the backdrop.
    void synchronize(bool isFullRebuild);

    /// Stage E4: the backdrop - the page drawn dimmed below the items of an isolated form or pattern cell (items
    /// without records: they are not hit, not selected and not moved). Built again for another version of the page
    /// container and for \p isFullRebuild; empty while the edited container is the page.
    void synchronizeBackdrop(bool isFullRebuild);


    /// R20-12 (contract 8): the cells of the tiling patterns \p cells changed - only the items, which paint with one of
    /// them, are made again (the items of the edited container, of the backdrop and of the forms of both; each at its
    /// place: its parent, its order, its clips, its editor state). R36-5, the nested cell: the users are looked up in
    /// m_patternUsers (kept when the items are built and forgotten) - per pattern of the page, never per live item -
    /// and a pattern is judged by the walk the tiles are painted with (PDFContentDisplay::getReachedPatterns over the
    /// changed cells of getSessionCells): it is a user, when its cell reaches one of \p cells. A pattern of the session
    /// (a copy of a moved object) and a cell without resources of its own (it inherits those of the content, ISO
    /// 32000-2, 7.8.3) count as users. \returns false, when an item cannot be made again at its place (its node or its
    /// container is gone): the caller builds everything.
    bool rebuildPatternUsers(const std::set<PDFObjectReference>& cells);

    /// The pattern's tiles may change by a change of one of \p cells (rebuildPatternUsers)
    bool isPatternReaching(PDFObjectReference pattern, const std::set<PDFObjectReference>& cells, const PDFContentDisplaySessionCells& sessionCells) const;

    /// The cells the session has CHANGED (a cell only loaded is painted from the document), each written once per
    /// version of its container (PDFContentDisplay::writeSessionCell; the counter getSessionCellWriteCount); one
    /// immutable map shared by the jobs until a cell changes. GUI thread.
    PDFContentDisplaySessionCellsPointer getSessionCells();

    /// The patterns of a path item (its fill and its stroke; R36-5: m_patternUsers)
    static std::vector<PDFObjectReference> getItemPatterns(const PDFAppEditContentItem* item);

    /// Stage E4: the item of the backdrop, which draws the form edited now (the use of the innermost level through
    /// the uses of the outer levels), is hidden - its content is drawn by the items of the content root. Called
    /// after every build of the backdrop and of its forms.
    void updateBackdropEntry();

    /// Builds the items of a form container as the children of the form item (fresh); the form
    /// items of its content are added to \p queue (the next level)
    void buildForm(PDFAppEditContentFormItem* formItem, int nestingDepth, std::vector<FormBuild>* queue);

    /// Creates the item of a node by the registry (nullptr = no entry draws it)
    PDFAppEditContentItem* createItem(const PDFContentContainer& container, const PDFContentNode& node, QGraphicsItem* parentItem);

    /// The item is the root of the backdrop or lies below it
    bool isInBackdrop(const QGraphicsItem* item) const;

    /// Retires an item: hidden, forgotten (with its descendants), deleted from the event loop
    void retireItem(PDFAppEditContentItem* item);
    void forgetItemTree(QGraphicsItem* item);

    void updateOptions();
    void updatePaper();
    void updateComplexity();
    void updateSceneRectangle();
    void updateUnderlay();
    void requestMissingForms();

    /// The jobs: one more is started, or it waits (MAXIMUM_RUNNING_JOBS)
    void startJob(const std::shared_ptr<PDFAppEditContentDecodeJob>& job);
    void startWaitingJobs();
    void cancelJobs();

    /// The snapshot of the session for the new objects of a job (made once per version of the model)
    PDFContentEditSnapshotPointer getSnapshot();

    /// The pictures of the images are dropped (another page, another session)
    void clearPictures();

    /// The connections to the session of the context (the constructor, a new session)
    void connectSession();

    void onPageChanged();
    void onContainerChanged();
    void onContainerLoaded(const PDFContentContainerKey& key);
    void onModelChanged(const PDFContentChange& change);
    void onEditorStateChanged(const PDFContentNodeReference& node);
    void onEditorStateWalk();
    void onOptionChanged(const QString& name);
    void onSelectionChanged();
    void onThemeChanged();
    void onPreviewChanged();
    void onSessionReplaced();
    void onEditingAllowedChanged();
    void onDecodeFinished(const std::shared_ptr<PDFAppEditContentDecodeJob>& job);

    /// Typing ends without the signal (the caller emits typingEnded last, when this returns a valid node)
    PDFContentNodeReference stopTyping();

    /// R10-17: typingEnded of the texts removed by a command, from the event loop
    void onQueuedTypingEnds();

    /// The item of the typed text object hidden (after a walk, which may have made a new one)
    void hideTypedItem();

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFContentEditSession> m_session;      ///< The session the scene is connected to
    PDFCMSPointer m_cms;                            ///< The color management of the application (held: the display context points to it)
    QGraphicsItem* m_paperItem = nullptr;
    QGraphicsItem* m_contentRoot = nullptr;
    QGraphicsItem* m_previewItem = nullptr;
    PDFAppEditContentSelectionItem* m_selectionItem = nullptr;
    QGraphicsItem* m_toolPreviewItem = nullptr;
    PDFAppEditContentUnderlayItem* m_underlayItem = nullptr;
    PDFAppEditContentTypingItem* m_typingItem = nullptr;    ///< Permanent (an overlay), owned by the scene
    PDFContentNodeReference m_typingNode;                   ///< The text object typed in (not valid = none)
    std::vector<PDFContentNodeReference> m_queuedTypingEnds;    ///< R10-17: typingEnded queued for removed texts
    std::vector<QGraphicsItem*> m_overlays;
    PDFContentContainerKey m_containerKey;          ///< The container of the items: the edited container (the page, or the form / pattern cell of the innermost level)
    quint64 m_containerVersion = 0;                 ///< Its version the items show (0 = none)
    PDFContentContainerKey m_pageKey;               ///< Stage E4: the page shown (the pictures of the images are kept per page)
    QGraphicsItem* m_backdropRoot = nullptr;        ///< Stage E4: the parent of the items of the backdrop (below the content root)
    std::optional<QPainterPath> m_contentClip;      ///< Stage E4: getContentClip (the coordinates of the scene)
    quint64 m_backdropVersion = 0;                  ///< The version of the page container the backdrop shows (0 = no backdrop)
    mutable std::optional<QRectF> m_backdropBounds; ///< Contract 8: the bounding rectangle of the items of the backdrop (none = to be computed; reset when they change)
    quint64 m_backdropEntrySerial = 0;              ///< The serial of the item of the backdrop hidden as the edited form (0 = none)
    std::map<PDFContentNodeId, Record> m_records;
    std::vector<QGraphicsItem*> m_retiredItems;
    std::map<quint64, PDFAppEditContentItem*> m_liveItems;      ///< Serial -> item (every item of the content, forms included)
    std::set<quint64> m_formItems;                              ///< The serials of the live form items
    std::map<PDFObjectReference, std::set<quint64>> m_patternUsers;     ///< R36-5: a tiling pattern -> the serials of the live items painted with it

    /// A cell of the session written for the tiles (getSessionCells)
    struct WrittenCell
    {
        quint64 version = 0;                                    ///< The version of the container written
        std::optional<PDFContentDisplaySessionCell> cell;       ///< No value: the container is the loaded one, or the writer refused it
    };
    std::map<PDFObjectReference, WrittenCell> m_writtenCells;   ///< The pattern -> its cell as written last
    PDFContentDisplaySessionCellsPointer m_sessionCells;        ///< The changed cells of the last getSessionCells (immutable, shared by the jobs)
    int m_patternUserVisitCount = 0;
    int m_sessionCellWriteCount = 0;
    size_t m_formItemCount = 0;                                 ///< The live items inside of forms
    size_t m_formItemBudget = FORM_ITEM_BUDGET;
    std::map<std::pair<quint64, int>, std::shared_ptr<PDFAppEditContentDecodeJob>> m_itemJobs;       ///< (serial, kind) -> its job (shadings, patterns, the underlay with serial 0)
    std::map<PDFAppEditContentPictureKey, std::shared_ptr<PDFAppEditContentDecodeJob>> m_pictureJobs; ///< The decoding of a picture of an image
    std::deque<std::shared_ptr<PDFAppEditContentDecodeJob>> m_waitingJobs;
    std::map<PDFAppEditContentPictureKey, Picture> m_pictures;
    qint64 m_picturePixels = 0;
    qint64 m_pictureBudget = MAXIMUM_PICTURE_PIXELS;
    int m_runningJobCount = 0;
    int m_startedJobCount = 0;
    int m_walkCount = 0;
    int m_itemBuildCount = 0;
    int m_backdropBuildCount = 0;
    int m_fullSynchronizeCount = 0;
    std::optional<bool> m_isComplexPageForced;      ///< setComplexPageForced (tests and the measurement only)
    PDFInteger m_underlayPage = -1;                ///< The page the picture of the annotations was asked for
    PDFContentEditSnapshotPointer m_snapshot;
    std::shared_ptr<PDFAppEditContentDecodeLink> m_decodeLink;
    QRectF m_paperRectangle;
    std::vector<PDFContentNodeReference> m_gestureNodes;
    QTransform m_gestureTransform;
    std::vector<PDFAppEditContentItem*> m_gestureItems;
    bool m_isGestureActive = false;
    bool m_isGestureOutlineOnly = false;
    bool m_isClippingPathShown = false;
    bool m_isInvisibleTextShown = false;
    bool m_isComplexPage = false;
    bool m_isDeleteQueued = false;
    bool m_isEditorStateWalkQueued = false;
    bool m_isMissingItemReported = false;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTSCENE_H
