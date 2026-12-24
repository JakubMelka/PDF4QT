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

#ifndef PDFAPPEDITCONTENTPANELS_STRUCTURE_H
#define PDFAPPEDITCONTENTPANELS_STRUCTURE_H

#include "pdfappeditcontentcontext.h"
#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"
#include "pdfcontentstructure.h"
#include "pdfcontenttagging.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"

#include <QAbstractItemModel>
#include <QByteArray>
#include <QFutureWatcher>
#include <QKeySequence>
#include <QMenu>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QToolButton>
#include <QWidget>

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

class QAction;
class QEvent;
class QHideEvent;
class QMimeData;
class QShowEvent;

namespace pdf
{
class PDFAppEditContentRegistry;
class PDFAppEditContentStructureItemModel;
class PDFAppEditContentStructureTabState;
class PDFAppHeaderText;
class PDFContentEditSession;
class PDFTreeView;
struct PDFContentChange;

// Edit Content, stage E5, package P52a (the tab Structure). Plan: zadani_gui.md 4.18 (Structure); zadani.md 2.9; the
// frames -structure, -structure-move, -structure-tag-selection (the left panel), -structure-artifact,
// -structure-reading-order (the left panel) - texts and measures in pe5_figma_texts.md, the decisions of the
// coordinator of 2026-12-07 in pe5_packages.md ("The frames against the plan"). Core: pdfcontentstructure.h (the
// model), pdfcontenttagging.h (contract 7), pdfcontentcommands_structure.h (contracts 1 - 5), pdfcontentstructuretypes.h.
// THE SKELETON K5 wrote this text and a registration, which registers nothing; P52a writes the classes into this
// header and its .cpp (a header with Q_OBJECT ends its .cpp with #include "moc_pdfappeditcontentpanels_structure.cpp").
//
// =====================================================================================================================
// CONTRACT 8 - THE TAB STRUCTURE
// =====================================================================================================================
//
// What this file registers (PDFAppEditContentStructurePanel::registerParts), in this order:
//  (1) the service PDFAppEditContentServiceIds::STRUCTURE - a class derived from PDFAppEditContentStructureService
//      (pdfappeditcontentcontext.h says what the cards and the numbers ask of it) and PDFRetirable:
//      - it is the ONE caller of PDFContentEditSession::requestStructure in the GUI (ensureModel: when the tab is
//        shown for the first time, when PDFAppEditContentOptions::SHOW_READING_ORDER goes on, when a part asks; again
//        after sessionReplaced, when it was asked before); structureLoaded -> modelAvailableChanged from the event
//        loop;
//      - the classified content of the shown container (getPageContent): PDFContentTagging::classifyLoaded in the
//        GUI thread for a container of at most PDFContentTagging::MAXIMUM_DIRECT_NODES nodes, else ONE job
//        (QtConcurrent::run, CLAUDE.md "one asynchronous job") of PDFContentTagging::classify - its inputs are the
//        immutable PDFContentContainerPointer and PDFContentStructureModelPointer of that moment and a
//        PDFOperationControl of the service (the class of P42, PDFAppEditContentLayersJobControl, is the model: an
//        atomic flag), nothing else; the job never touches the session, the context or a widget. The result comes
//        back through the QFutureWatcher of the service (a queued call into the GUI thread); the service takes it
//        only when the versions it names (PDFContentTaggedPage::containerVersion, structureVersion) are still those
//        of the session, else it starts the job again. Invalidated (and computed again FROM THE EVENT LOOP, one
//        queued slot, never inside of the slot of the signal) by modelChanged, structureLoaded, containerChanged,
//        pageChanged, sessionReplaced. A retire cancels the job and does not wait for it; a job, which ends later,
//        is dropped with its watcher.
//      - The hand-off of such a job is the pattern arch/checks.md names as a known TSan report, which is no race
//        (the task built in the caller, run in the pool): NO suppression is added; the two ends get
//        PDFThreadAnnotations::happensBefore / happensAfter as the job of the layers has them.
//  (2) the tab PDFAppEditContentTabEntry::TAB_STRUCTURE (order 400; the state object of the tab holds the item model,
//      the panel is built again by the shell and keeps nothing):
//      - THE ITEM MODEL is a QAbstractItemModel over ONE immutable PDFContentStructureModelPointer (the snapshot;
//        the model object of the session at the moment of the last rebuild) - it never reads the session while Qt
//        asks it for data. A row of an element shows PDFContentStructureTypes::getElementText(type, standardType) and
//        its title or the beginning of its text as the frames show; internalId of an index is the element id + 1.
//        The top level: the children of the root (the root itself is no row), then the row Artifacts and the row
//        Not tagged with their counts of the shown page (PDFContentTaggedPage::artifacts' objects, notTagged; "at
//        least", when isComplete is false). The two rows expand to read-only rows of their objects, at most
//        PDFAppEditContentObjectsModel::MAXIMUM_FORM_ROWS (1000) each, then one row "... and N more" (the decision
//        of the coordinator); a click on an object row selects the object on the canvas.
//      - A change of the structure (modelChanged with isStructureChanged, structureLoaded, sessionReplaced): the
//        item model is rebuilt from the event loop by beginResetModel / endResetModel with the new snapshot; the
//        expanded elements (kept as a set of element ids in the state object, not in the view) and the selection
//        (PDFAppEditContentContext::getStructureSelection - the context has dropped what is gone) are put back
//        after the reset. So after a command and after Undo the tree shows the same branches open.
//      - THIS PAGE / WHOLE DOCUMENT (PDFAppEditContentOptions::STRUCTURE_SCOPE, the segmented control of the frame):
//        "page" shows the elements, which have content on the shown page (an item of PDFContentTaggedPage), with all
//        their ancestors - computed from getPageContent and the parents of the snapshot (a climb per item, bounded
//        by PDFContentStructureModel::MAXIMUM_DEPTH, one visited set for the whole filter); "document" shows every
//        element. The rows Artifacts and Not tagged are of the shown page in both.
//      - LARGE TREES: the item model is lazy by nature (rowCount and index read the children of ONE element of the
//        snapshot), so nothing is built per element in advance. Above 500 000 elements (zadani_gui.md 4.18) the
//        filter "page" is still computed from the items of the page only; "document" shows the tree level by level
//        (canFetchMore / fetchMore in blocks of 1000 children per parent), expandAll is disabled, and the text
//        search of the tab, when the frame has one, runs in the ONE job above over the immutable snapshot.
//      - THE SELECTION: the selection of the tree IS PDFAppEditContentContext::getStructureSelection. The tab sets it
//        from the event loop (PDFAppItemViewSignalRelay or a queued slot, which reads the selection of the view
//        again - CLAUDE.md, item views), and follows structureSelectionChanged by selecting the rows; a flag of the
//        tab ("the view is being set by the context") stops the loop between the two. A selection of content
//        objects on the canvas clears the structure selection (the context does) and the tab then shows the row of
//        the element of the selected object as CURRENT without selecting it (PDFContentTagging::getTagOfNode of the
//        key object; in "page" scope the row is there by definition) - never by setStructureSelection, which would
//        clear the selection of the objects. A click on the row Not tagged selects its changeable objects
//        (PDFAppEditContentSelection::setNodes); a click on the row Artifacts sets
//        PDFAppEditContentStructureSelection::createArtifacts().
//      - DRAG AND DROP. A drag of tag rows carries the MIME type PDFAppEditContentStructurePanel::TAGS_MIME_TYPE
//        (the element ids of the dragged rows and PDFContentStructureModel::getVersion of the snapshot they are of:
//        a drop is taken only from a drag, whose source is the view of this tab, and only while the model of the
//        session still has that version - a drag of another window or of an older model is refused). A drop of it
//        onto / between tag rows is MoveTag
//        (parent = the row dropped onto, or the parent of the gap; index = the gap among the children as they are
//        without the moved rows). A drop of content objects (PDFAppEditContentView::NODES_MIME_TYPE, from the
//        canvas - the move of the tool Select becomes a drag over the tree: PDFAppEditContentTabEntry::
//        isNodesDropTargetAt of this tab's entry answers true over the tree - and from the tab Objects) onto a tag
//        row is TagContent of the changeable selection into THAT element (createTagContent(nodes, element, -1)); a
//        drop onto the row Artifacts is MarkArtifact (generic); onto the row Not tagged Untag.
//        dropMimeData ONLY records the request and returns FALSE; the command is created and executed by a queued
//        slot from the event loop (PDFAppEditContentContext::requestExecute), which checks again that the session,
//        the elements and the nodes still exist (CLAUDE.md, item views; zadani_overeni.md chapter 8 names the
//        mutation "dropMimeData executes the command itself" - the lifetime scenario contentstructuredropretire
//        must fail under ASan with it). While a drag is over a row, the row is drawn as the drop target and the
//        status text of the frame -structure-move is set (setPartStatusText with isShownOverTools).
//      - THE CONTEXT MENU of a tag row is PDFAppEditContentMenuIds::TAG_ROW (requestContextMenu from the event
//        loop): New Tag > (TAG_NEW with the choices of the types), Remove Tag (TAG_REMOVE, registered by P52b),
//        Select on Page (TAG_SELECT_ON_PAGE, P52b). P52a registers TAG_NEW; a row of an action, which is not
//        registered, is not shown (the menus of the tool are built from the entries).
//      - THE EMPTY STATE (a document without a structure, the frame decision of 2026-12-07): the text and ONE
//        button - the first action is TAG_NEW with the type Document (AddTag under the root, which creates the root).
//        Content can be tagged without it too (TagContent creates the root and a Document, contract 2).
//      - THE BUTTON OF THE READING ORDER in the head of the tab toggles PDFAppEditContentOptions::
//        SHOW_READING_ORDER by the action VIEW_READING_ORDER (P52b registers it) - one state with View > Reading Order.
//      - The status text of the tab (one function, setPartStatusText("structure", ...)): the frames -structure
//        (a selected tag), -structure-artifact, -structure-move; computed again at every change of the structure
//        selection, the model, the page, the session and when the tab is built.
//      - The tab builds its rows only while it is shown (a change while it is hidden marks it).
//  Lifetime (CLAUDE.md): the service and the state object are children of the context; the panel holds the context
//  and the state by QPointer and connects by PDFDeferredDeletion::connect; every slot of the view reacts from the
//  event loop; no lambda (member slots), no nested event loop; emit last.
//  Bounds: named above (1000 object rows, 500 000 elements, blocks of 1000, MAXIMUM_DEPTH climbs with one visited
//  set); the tab never walks a container itself (PDFContentTaggedPage is the only source of what is on the page).
//  Test rows (UnitTestsAppToolContentStructure): tabShowsTree (root > Document > [H1, P]: two rows under one),
//  tabPageScope (an element of another page is not shown, its ancestor with content here is), tabDocumentScope,
//  tabArtifactsAndNotTaggedCounts, tabObjectRowsBounded (1001 untagged objects: 1000 rows + "... and 1 more"),
//  tabSelectionToContext, tabContextToSelection, tabSelectionNoLoop (one structureSelectionChanged per click),
//  tabCanvasSelectionMarksRow (the structure selection stays empty), tabKeepsExpandedAfterCommand,
//  tabKeepsExpandedAfterUndo, tabDropTagsMovesFromEventLoop (dropMimeData returns false, the model is unchanged until
//  the events are processed, then MoveTag has run), tabDropObjectsTags, tabCanvasMoveBecomesDrag (a move of the tool
//  Select, which reaches the tree, starts the drag of the objects: the one line of K5 in pdfappeditcontenttools.cpp,
//  which no row of K5 proves), tabSelectionDropsRemovedElement (the selected tag removed by Undo of AddTag: the
//  context drops it - PDFAppEditContentContext::onSessionModelChanged, which K5 could not prove without a command of
//  the structure), tabDropOnArtifacts, tabDropIntoDescendantRefused
//  (the refusal text of the core in the status bar), tabEmptyState, tabNewTag, tabServiceRequestsModelOnce,
//  tabJobForLargePage (a container above the bound: getPageContent nullptr until the job delivers; a seam lowers
//  the bound), tabJobRestartsAfterChange, tabLevelByLevel (a seam lowers the 500 000). Lifetime scenarios
//  (apptoolpageslifetime_content_structure.cpp): contentstructuretabretire, contentstructuredropretire,
//  contentstructurejobretire, contentstructurereloaddocument.
//
//  How the package filled the places the contract left open:
//  - The tab states are created before the services: the service gives itself to the state in its constructor
//    (PDFAppEditContentStructureTabState::attachService). The service classifies only after ensureModel; before
//    that PDFAppEditContentStructureService::getPageContentOf classifies in place (row servicePageContentOfRegistered).
//  - The row of the tag of a selected object is MARKED (IsMarkedRole, drawn as a selected row), the view selection
//    stays empty; the row Not tagged and the object rows are not selectable - a click (the relay, from the event
//    loop) selects their changeable objects.
//  - The echo of the rows the tab selected from the context is known by the set it selected last (one click, one
//    structureSelectionChanged: tabSelectionNoLoop).
//  - A drop of tags between the rows: the position among ALL children of the parent (content items too) without the
//    moved elements, before the next shown child (This page shows a part of the children): getMovePlace, tabMovePlace.
//    The drop line is the drop indicator of the view (frame -structure-move); a drop of objects fills the row.
//  - New Tag > More Types...: a popup menu of the service (popup(), owned by the service), whose row triggers TAG_NEW
//    with the type from the event loop. The button of the reading order triggers VIEW_READING_ORDER; without that
//    entry it sets the option itself.
//  - Rows besides those above: tabMovePlace, tabDragStatusText, servicePageContentOfRegistered.
//
//  After the reviews of the stage (R26, R27):
//  - This page also shows, with their ancestors, the PINNED elements: the elements of the structure selection and the
//    elements, which appeared with the last model (New Tag, Add a Document Tag, an Undo of a removal), until the
//    structure selection moves to other rows (a selection, which is cleared by a selection of objects, keeps them: the
//    new Document stays a row to drop objects onto) - rows tabNewTagThisPage, tabEmptyStateThisPage,
//    tabUndoRemovalThisPage.
//  - While the job of a container above the bound runs for a new model, the rows keep the classified content of the
//    last snapshot of the same container (tabJobKeepsRows).
//  - The row Not tagged is hidden, when the shown page is known and has no such object (frames -structure-reading-order,
//    -structure-move, -structure-artifact); a document without tags keeps it (tabNotTaggedHiddenAtZero). A Table
//    without a title shows "N rows · N columns" (TR of the table and of THead / TBody / TFoot; the most cells of a row;
//    tabTableSummary).
//  - The keys of the tree (no frame; the decision of the coordinator): Delete = Remove Tag of the selected tags;
//    Enter / Return activates a row as a click does; Alt+Up / Alt+Down move the selected tags one place among their
//    siblings, Alt+Shift+Left out of their parent (to the place after it), Alt+Shift+Right into the tag above them as
//    its last children - one MoveTag each, from the event loop; a move, which is not possible, says why in the status
//    bar (KEY_STATUS_PART). Alt+Left / Alt+Right are Back / Forward of the application, so the two moves across the
//    levels take Shift as well. The keys act only while the tree has the focus (QComboBox opens its list by Alt+Down,
//    so they are no shortcuts of the whole tool); the dialog Keyboard shortcuts lists them (PDFAppEditContentTabEntry::getKeyGroup) -
//    rows tabKeysMoveTag, tabKeysDeleteAndEnter, tabKeyRowsListed.
//  - The tag count of the subtitle is counted once per model (tabSubtitleCountedOnce).

/// The cancellation of the job of the classification: shared by the service and the job (any thread)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureJobControl : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return m_isCanceled.load(); }
    void cancel() { m_isCanceled.store(true); }

private:
    std::atomic_bool m_isCanceled = false;
};

/// The job of the classification of a container above the bound (one at a time): its immutable inputs and its
/// result. The service builds it in the GUI thread, the job function writes only \p result (before its hand-off
/// back, PDFThreadAnnotations), the GUI thread reads it in the slot of the watcher.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureJob
{
public:
    PDFContentContainerPointer container;
    PDFContentStructureModelPointer model;
    std::shared_ptr<PDFAppEditContentStructureJobControl> control;
    PDFContentTaggedPagePointer result;
};

using PDFAppEditContentStructureJobPointer = std::shared_ptr<PDFAppEditContentStructureJob>;

/// The service of the structure (contract 8, part (1)): the one caller of PDFContentEditSession::requestStructure in
/// the GUI, the classified content of the shown container, the status text of the tab. GUI thread; a child of the
/// context. The tab state is created before it: the service gives itself to the state in its constructor.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureTabService : public PDFAppEditContentStructureService, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = PDFAppEditContentStructureService;

public:
    /// The part of the status text of the selected tag (frames -structure, -structure-artifact)
    static constexpr const char* STATUS_PART = "structure";

    explicit PDFAppEditContentStructureTabService(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentStructureTabService() override;

    /// The service of a context (nullptr without it)
    static PDFAppEditContentStructureTabService* find(const PDFAppEditContentContext* context);

    virtual void ensureModel() override;
    virtual PDFContentStructureModelPointer getModel() const override;
    virtual PDFContentTaggedPagePointer getPageContent() const override;

    /// The number of the requests of the structure model this service has made (tests: one request)
    int getModelRequestCount() const { return m_modelRequestCount; }

    /// The number of the jobs started, and whether one runs now (tests)
    int getJobCount() const { return m_jobCount; }
    bool isClassifying() const { return m_watcher != nullptr; }

    /// A container with more nodes than this is classified by the job, never in the GUI thread. The default is
    /// PDFContentTagging::MAXIMUM_DIRECT_NODES; a test lowers it (a seam of this class, not of the library).
    void setDirectNodesBound(size_t bound);
    size_t getDirectNodesBound() const { return m_directNodesBound; }

    /// New Tag (TAG_NEW): ONE AddTag of a new empty element of the type under the current element of the structure
    /// selection (under the root without one: in an empty model the root is created); the new element becomes the
    /// structure selection and its parent is expanded in the tab. A refusal is told by commandRefused. The last call
    /// may close the tool.
    void addTag(const QByteArray& type);

    /// More Types... of New Tag: a popup menu of every offered type (PDFContentStructureTypes::getOfferedTypes, by
    /// category with separators) at the position - popup(), never exec; a chosen row triggers TAG_NEW with the type
    /// from the event loop. One menu at a time; owned by this service.
    void showMoreTypesMenu(const QPoint& globalPosition);
    QMenu* getMoreTypesMenu() const { return m_moreTypesMenu.data(); }

    /// Computes the status text of the tab again (the selected tag, the row Artifacts) and sets it by
    /// setPartStatusText(STATUS_PART) - emits partStatusTextChanged of the context last, when it changed
    void updateStatusText();

    virtual void retire() override;

Q_SIGNALS:
    /// The model of the session or the classified content of the shown container changed (emitted from the event
    /// loop, after modelAvailableChanged and pageContentChanged): the tab builds its rows again
    void structureChanged();

private:
    void connectSession();
    void onSessionReplaced();
    void onStructureLoaded();
    void onModelChanged(const pdf::PDFContentChange& change);
    void onPageChanged();
    void onOptionsChanged(const QString& name);
    void onStructureSelectionChanged();
    void onPreviewChanged();
    void onJobFinished();
    void onMoreTypesTriggered(QAction* action);
    void onMoreTypeChosen();

    /// One update for more signals, from the event loop (never inside of the slot of a signal)
    void queueUpdate();
    void onQueuedUpdate();

    /// The job of the container and the model (a running one is canceled first; it is never waited for)
    void startJob(const PDFContentContainerPointer& container, const PDFContentStructureModelPointer& model);
    void cancelJob();

    /// The container the context shows (nullptr while it is not loaded)
    PDFContentContainerPointer getShownContainer() const;

    /// The kept content is of the shown container object and of the model of the session now
    bool isPageContentCurrent() const;

    /// The function of the job (a pooled thread): reads only the job
    static void runJob(PDFAppEditContentStructureJobPointer job);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFContentEditSession> m_session;
    bool m_isModelWanted = false;           ///< ensureModel was called: the model is asked for again after sessionReplaced, the content is classified
    bool m_isModelRequested = false;        ///< A request of the session is running
    bool m_isUpdateQueued = false;
    bool m_hadModel = false;                ///< getModel was not nullptr at the last update
    quint64 m_lastModelVersion = 0;         ///< The model the last structureChanged was of
    int m_modelRequestCount = 0;
    int m_jobCount = 0;
    size_t m_directNodesBound = PDFContentTagging::MAXIMUM_DIRECT_NODES;
    PDFContentTaggedPagePointer m_pageContent;
    std::weak_ptr<const PDFContentContainer> m_pageContainer;   ///< The container object m_pageContent is of (a reloaded session has other objects of the same versions)
    QFutureWatcher<void>* m_watcher = nullptr;
    PDFAppEditContentStructureJobPointer m_job;
    QPointer<QMenu> m_moreTypesMenu;
    QByteArray m_chosenType;
};

/// The item model of the tree of the tab Structure (contract 8): over ONE immutable snapshot (the structure model,
/// the classified content of the shown container and that container, the document), never the session. A child of
/// the tab state. The internal id of an element row is the element id + 1; the rows Artifacts and Not tagged and
/// their object rows have ids of their own (the highest bit set). Read-only object rows, at most MAXIMUM_OBJECT_ROWS
/// per row, then one row "... and N more".
///
/// Drag and drop: element rows are dragged as TAGS_MIME_TYPE (PDFAppEditContentStructurePanel::createTagsMimeData);
/// dropMimeData ONLY records the drop and returns false - the command (MoveTag, TagContent, MarkArtifact, Untag) is
/// created and executed by a queued slot, which checks the context, the session, the version of the model and the
/// nodes again.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureItemModel : public QAbstractItemModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractItemModel;

public:
    enum Role
    {
        KindRole = Qt::UserRole + 5000,     ///< int: Kind
        ElementRole,                        ///< qlonglong: the element of an element row (-1 otherwise)
        DescriptionRole,                    ///< QString: the title or the text of an element, the count of Artifacts / Not tagged, the description of an object
        IconNameRole,                       ///< QString: the icon of the row
        IsMarkedRole,                       ///< bool: the row of the tag of the selected object (shown as current, not selected)
        IsDropTargetRole                    ///< bool: a drag of objects is over the row
    };

    enum Kind
    {
        ElementKind = 1,
        ArtifactsKind,
        NotTaggedKind,
        ObjectKind,         ///< A read-only row of an object of Artifacts or Not tagged
        MoreKind            ///< "... and N more"
    };

    /// The row of the tag of the selected object (the selection of content objects; never a selection of the tree)
    enum class Mark
    {
        None,
        Element,
        Artifacts,
        NotTagged
    };

    /// The object rows under Artifacts and under Not tagged (the bound of the form rows of the tab Objects)
    static constexpr int MAXIMUM_OBJECT_ROWS = 1000;

    /// Above this number of elements the scope Whole document loads the tree level by level (zadani_gui.md 4.18)
    static constexpr size_t LEVEL_BY_LEVEL_ELEMENTS = 500000;

    /// The rows of the children of one parent fetched at a time, level by level
    static constexpr int FETCH_BLOCK = 1000;

    /// What the rows show: immutable values of the moment of the last rebuild
    struct Snapshot
    {
        PDFContentStructureModelPointer model;  ///< nullptr: the model is not read (no row at all)
        PDFContentTaggedPagePointer page;       ///< The classified content of the shown container (nullptr: not known)
        PDFContentContainerPointer container;   ///< The container \p page is of (its objects are read for the texts)
        PDFDocumentPointer document;            ///< For the texts of the objects
        bool isPageScope = true;                ///< This page (else Whole document)
        std::set<PDFContentStructureElementId> pinned;  ///< This page: shown with their ancestors also without content on the page (PDFAppEditContentStructureTabState::getPinnedElements)
    };

    explicit PDFAppEditContentStructureItemModel(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentStructureItemModel() override;

    /// Replaces the snapshot: beginResetModel / endResetModel; the pending drop stays (it checks itself)
    void setSnapshot(Snapshot snapshot);
    const Snapshot& getSnapshot() const { return m_snapshot; }

    /// The tree is loaded level by level (Whole document above the bound of elements)
    bool isLevelByLevel() const { return m_isLevelByLevel; }

    /// The test seam of LEVEL_BY_LEVEL_ELEMENTS (taken at the next setSnapshot)
    void setLevelByLevelBound(size_t bound) { m_levelByLevelBound = bound; }

    /// The row of an element (invalid: not shown, or not fetched yet), of the rows Artifacts and Not tagged
    QModelIndex findElement(PDFContentStructureElementId element) const;
    QModelIndex getArtifactsIndex() const;
    QModelIndex getNotTaggedIndex() const;

    /// The row Not tagged is shown: the content of the page is not known, the page has such objects, or the document
    /// has no tags (frames -structure-reading-order, -structure-move, -structure-artifact hide it at 0)
    bool isNotTaggedShown() const;

    /// This page: the element has content on the shown page or is an ancestor of such an element (the pinned elements
    /// are not counted); Whole document: every element of the snapshot
    bool isShownByContent(PDFContentStructureElementId element) const;

    /// The element of an element row (-1 otherwise), the kind of a row, the object of an object row (not valid otherwise)
    PDFContentStructureElementId getElement(const QModelIndex& index) const;
    int getKind(const QModelIndex& index) const;
    PDFContentNodeId getObjectNode(const QModelIndex& index) const;

    /// The objects of the rows Artifacts and Not tagged on the shown page (of the snapshot)
    std::vector<PDFContentNodeId> getArtifactObjects() const;
    std::vector<PDFContentNodeId> getNotTaggedObjects() const;

    /// The mark of the row of the selected object (dataChanged of the old and of the new row)
    void setMark(Mark mark, PDFContentStructureElementId element);
    Mark getMark() const { return m_mark; }

    /// The row under a drag of objects (an invalid index: none)
    void setDropTarget(const QModelIndex& index);

    /// A drop is recorded and its command not run yet (tests)
    bool isDropPending() const { return m_pendingDrop.kind != PendingDrop::Kind::None; }

    /// Forgets the recorded drop (the retire of the state)
    void dropPendingDrop();

    /// The place of a drop of tags between the rows: \p row of the gap among the rows of \p parent (an element row,
    /// or the top level) -> the parent element and the position among its children without \p moved (-1: behind
    /// the last one). The rows of the scope This page are a part of the children: the gap is the place before the
    /// next shown child (behind the previous one, when it is the last gap). \returns false for a gap, which is no
    /// place of tags (under the rows Artifacts, Not tagged)
    bool getMovePlace(const QModelIndex& parent, int row, const std::vector<PDFContentStructureElementId>& moved,
                      PDFContentStructureElementId* parentElement, PDFInteger* position) const;

    virtual QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
    virtual QModelIndex parent(const QModelIndex& child) const override;
    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual bool hasChildren(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;
    virtual bool canFetchMore(const QModelIndex& parent) const override;
    virtual void fetchMore(const QModelIndex& parent) override;
    virtual Qt::DropActions supportedDropActions() const override;
    virtual Qt::DropActions supportedDragActions() const override;
    virtual QStringList mimeTypes() const override;
    virtual QMimeData* mimeData(const QModelIndexList& indexes) const override;
    virtual bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override;
    virtual bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

private:
    /// A drop recorded by dropMimeData (contract 8: the command comes from the event loop)
    struct PendingDrop
    {
        enum class Kind
        {
            None,
            MoveTags,
            TagContent,
            MarkArtifact,
            Untag
        };

        Kind kind = Kind::None;
        std::vector<PDFContentStructureElementId> elements;     ///< MoveTags: the dragged elements
        PDFContentStructureElementId target = -1;               ///< MoveTags: the new parent; TagContent: the element
        PDFInteger position = -1;                               ///< MoveTags: the place among the children of the parent
        quint64 version = 0;                                    ///< MoveTags: the model of the drag
        QPointer<PDFContentEditSession> session;                ///< The session of the drop
    };

    void onQueuedDrop();

    /// The shown child elements of an element (0: the root) in the order of /K - cached per snapshot
    const std::vector<PDFContentStructureElementId>& getChildElements(PDFContentStructureElementId parent) const;

    /// The rows of the child elements of a parent shown now (level by level: those fetched)
    int getElementRowCount(PDFContentStructureElementId parent) const;

    /// The row of an element among the shown children of its parent (-1: none)
    int getElementRow(PDFContentStructureElementId element) const;

    /// The parent element of a row of an element, of the top level (0), -1 for another index
    PDFContentStructureElementId getParentElementOf(const QModelIndex& parent) const;

    /// The row of the mark, the row of an internal id of an element or of the rows Artifacts, Not tagged
    QModelIndex getMarkIndex() const;
    QModelIndex getIndexOfId(quintptr id) const;

    QVariant getElementData(PDFContentStructureElementId element, int role) const;
    QVariant getSpecialData(quintptr id, int role) const;
    QString getElementDescription(PDFContentStructureElementId element) const;
    QString getTableSummary(const PDFContentStructureElement& table) const;
    QString getCountText(size_t count) const;
    const PDFContentNode* getSnapshotNode(PDFContentNodeId id) const;

    QPointer<PDFAppEditContentContext> m_context;
    Snapshot m_snapshot;
    std::set<PDFContentStructureElementId> m_shown;                 ///< This page: the elements with content on the page and their ancestors, and the pinned elements with theirs
    std::set<PDFContentStructureElementId> m_contentShown;          ///< This page: the elements with content on the page and their ancestors only
    std::vector<PDFContentNodeId> m_artifactObjects;
    bool m_isLevelByLevel = false;
    size_t m_levelByLevelBound = LEVEL_BY_LEVEL_ELEMENTS;
    std::map<PDFContentStructureElementId, int> m_fetched;          ///< Level by level: the rows fetched per parent
    mutable std::unordered_map<PDFContentStructureElementId, std::vector<PDFContentStructureElementId>> m_children;
    mutable std::unordered_map<PDFContentStructureElementId, int> m_rows;
    mutable std::unordered_map<quintptr, QString> m_descriptions;
    Mark m_mark = Mark::None;
    PDFContentStructureElementId m_markedElement = -1;
    quintptr m_dropTarget = 0;
    PendingDrop m_pendingDrop;
    bool m_isDropQueued = false;
};

/// The state of the tab Structure (PDFAppEditContentTabEntry::createState; a child of the context, it lives as long
/// as the tool): the item model, the expanded elements (a set of element ids, not the view), the rebuild of the rows
/// (only while a panel is shown; a change while it is hidden marks it), the mark of the row of the selected object.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureTabState : public QObject, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The keys of the expanded rows Artifacts and Not tagged in the set of the expanded elements
    static constexpr PDFContentStructureElementId ARTIFACTS_ROW = -2;
    static constexpr PDFContentStructureElementId NOT_TAGGED_ROW = -3;

    explicit PDFAppEditContentStructureTabState(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentStructureTabState() override;

    /// The state of a context (nullptr without it)
    static PDFAppEditContentStructureTabState* find(const PDFAppEditContentContext* context);

    PDFAppEditContentStructureItemModel* getItemModel() const { return m_model.data(); }

    /// The service gives itself in its constructor (it is created after the tab states)
    void attachService(PDFAppEditContentStructureTabService* service);

    /// The expanded rows (element ids; ARTIFACTS_ROW, NOT_TAGGED_ROW)
    bool isElementExpanded(PDFContentStructureElementId element) const { return m_expanded.count(element) > 0; }
    void setElementExpanded(PDFContentStructureElementId element, bool isExpanded);
    const std::set<PDFContentStructureElementId>& getExpandedElements() const { return m_expanded; }

    /// A panel of the tab is shown / hidden (the rows are built only while one is shown)
    void setShown(bool isShown);
    bool isRowsBuildPending() const { return m_isDirty; }

    /// The rows are built again from the event loop (one for more requests)
    void requestRebuild();

    /// The rows are built again now (a reset of the item model), rebuilt() follows
    void rebuild();

    /// The number of the rebuilds (tests)
    int getRebuildCount() const { return m_rebuildCount; }

    /// The test seam of PDFAppEditContentStructureItemModel::LEVEL_BY_LEVEL_ELEMENTS; the rows are built again
    void setLevelByLevelBound(size_t bound);

    /// The mark of the row of the tag of the key object of the selection of content objects (none while the
    /// structure selection is not empty)
    void updateMark();

    /// This page: the elements shown with their ancestors also without content on the page - those, which the user has
    /// just made without content on the shown page while the tab is shown (a new tag, Add a Document Tag, an Undo of a
    /// removal; a tag made by Tag as… has content there), and those of the structure selection; replaced by the elements
    /// of the next structure selection, which is not empty (R26-2); cleared, when the shown container changes (another
    /// page, a level) and by sessionReplaced; an element the model no longer has is dropped (R30-1)
    const std::set<PDFContentStructureElementId>& getPinnedElements() const { return m_pinned; }

    /// The tags of the model (its elements but the root, which are not removed) - counted once per model
    int getTagCount(const PDFContentStructureModelPointer& model);

    /// The number of the counts of getTagCount made (tests: one per model)
    int getTagCountPasses() const { return m_tagCountPasses; }

    virtual void retire() override;

Q_SIGNALS:
    /// The rows were built again: a panel puts the expanded rows and the selection back
    void rebuilt();

private:
    void onServiceChanged();
    void onOptionsChanged(const QString& name);
    void onObjectSelectionChanged();
    void onStructureSelectionChanged();
    void onSessionReplaced();
    void onQueuedRebuild();

    /// The elements of \p model, which \p previous has not or has removed, are pinned, when they have no content on the
    /// page of the pins and the tab is shown; the tags of \p model counted
    void scanModel(const PDFContentStructureModel* previous, const PDFContentStructureModelPointer& model);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentStructureTabService> m_service;
    QPointer<PDFAppEditContentStructureItemModel> m_model;
    std::set<PDFContentStructureElementId> m_expanded;
    std::set<PDFContentStructureElementId> m_pinned;
    PDFContentContainerKey m_pinnedContainer;                       ///< The shown container of the pins (another one clears them)
    PDFContentStructureModelPointer m_lastModel;                    ///< The model of the last rebuild of the shown tab (the appeared elements are found against it; none after the tab was hidden)
    std::weak_ptr<const PDFContentStructureModel> m_countedModel;   ///< The model m_tagCount is of
    int m_tagCount = 0;
    int m_tagCountPasses = 0;
    bool m_isExpandedInitialized = false;   ///< The first rows of a model with elements expand the top level
    bool m_isShown = false;
    bool m_isDirty = true;
    bool m_isRebuildQueued = false;
    int m_rebuildCount = 0;
};

/// The tab Structure (contract 8, part (2)): a part - it keeps no state, reads the tab state, the service and the
/// context. The slots of the view react from the event loop (PDFAppItemViewSignalRelay, queued slots).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructureTab : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// The part of the status text of a drag over the tree (frame -structure-move; shown over the tools)
    static constexpr const char* DRAG_STATUS_PART = "structure-drag";

    /// The part of the status text of a move by a key, which is not possible (no frame)
    static constexpr const char* KEY_STATUS_PART = "structure-key";

    /// The moves of the selected tags by the keys of the tree
    enum class KeyMove
    {
        Up,         ///< Alt+Up: before the previous sibling tag
        Down,       ///< Alt+Down: after the next sibling tag
        Out,        ///< Alt+Shift+Left: out of the parent, to the place after it
        In          ///< Alt+Shift+Right: into the previous sibling tag, as its last children
    };

    /// Ids of the keys of the tree (getKeyGroup)
    enum Key
    {
        NoKey,
        KeyRemove,
        KeyMoveUp,
        KeyMoveDown,
        KeyMoveOut,
        KeyMoveIn
    };

    /// The keys of the tree (frame-less): its handler and the group In the Structure tab of the dialog Keyboard
    /// shortcuts - Delete and the four moves
    static PDFAppToolKeyGroup getKeyGroup();

    /// The MoveTag of a key move of \p elements (one parent; their order among its children is kept): \returns false
    /// with the translated reason, when the move is not possible. \p ordered gets the elements in the order of the
    /// children of their parent; \p parent and \p position are the arguments of createMoveTag (the position among all
    /// the children of the parent without the moved elements; -1 = behind the last one). Bounded by the children of
    /// the parent and of the grandparent.
    static bool getKeyMove(const PDFContentStructureModel& model, const std::vector<PDFContentStructureElementId>& elements, KeyMove move,
                           std::vector<PDFContentStructureElementId>* ordered, PDFContentStructureElementId* parent, PDFInteger* position, QString* errorText);

    explicit PDFAppEditContentStructureTab(PDFAppEditContentContext* context, PDFAppEditContentStructureTabState* state, QWidget* parent);
    virtual ~PDFAppEditContentStructureTab() override;

    PDFTreeView* getTree() const { return m_tree.data(); }
    PDFAppHeaderText* getSubtitle() const { return m_subtitle.data(); }
    QWidget* getEmptyText() const { return m_emptyText.data(); }
    QPushButton* getEmptyButton() const { return m_emptyButton.data(); }
    QPushButton* getPageChip() const { return m_pageChip.data(); }
    QPushButton* getDocumentChip() const { return m_documentChip.data(); }
    QToolButton* getReadingOrderButton() const { return m_readingOrderButton.data(); }
    QWidget* getNote() const { return m_note.data(); }

    /// The tree of the tab Structure of \p context lies under the point of the screen (QApplication::widgetAt; the tab
    /// of another context, a hidden or a retired tab: false) - PDFAppEditContentTabEntry::isNodesDropTargetAt
    static bool isTreeAt(const PDFAppEditContentContext* context, const QPoint& globalPosition);

    /// A drag over the tree at \p position (of the viewport): the row of a drop of objects drawn as the target, the
    /// status text of the frame -structure-move (shown over the tools); \p mimeData nullptr ends it. Called by the
    /// filter of the viewport for a drag of this tool (and by the tests: a drag cannot run in a test).
    void updateDragStatus(const QMimeData* mimeData, const QPoint& position);

    virtual void retire() override;

protected:
    virtual void changeEvent(QEvent* event) override;
    virtual void showEvent(QShowEvent* event) override;
    virtual void hideEvent(QHideEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateTexts();
    void restoreView();
    void syncSelectionFromContext();

    void onRebuilt();
    void onStructureSelectionChanged();
    void onTreeSelectionChanged();
    void onTreeClicked(const QModelIndex& index);
    void onExpanded(const QModelIndex& index);
    void onCollapsed(const QModelIndex& index);
    void onContextMenuRequested(const QPoint& position);
    void onContextMenuQueued();
    void onOptionsChanged(const QString& name);
    void onPageChipClicked();
    void onDocumentChipClicked();
    void onReadingOrderClicked();
    void onEmptyButtonClicked();

    /// The drag comes from this tool (tags: from this tree; objects: the canvas or the tab Objects of this tool)
    bool isDragOfTool(const QObject* source) const;
    bool handleDragEvent(QEvent* event);

    /// The keys of the tree (ShortcutOverride accepted, the work from the event loop); \returns the key was taken
    bool handleKeyEvent(QEvent* event);
    void onQueuedKey();

    /// Runs the move of the selected tags by a key (one MoveTag) or tells why it is not possible - the last call
    void runKeyMove(KeyMove move);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentStructureTabState> m_state;
    QPointer<PDFAppEditContentStructureItemModel> m_model;
    QPointer<PDFAppHeaderText> m_title;
    QPointer<PDFAppHeaderText> m_subtitle;
    QPointer<QToolButton> m_readingOrderButton;
    QPointer<QPushButton> m_pageChip;
    QPointer<QPushButton> m_documentChip;
    QPointer<QWidget> m_emptyText;
    QPointer<QPushButton> m_emptyButton;
    QPointer<PDFTreeView> m_tree;
    QPointer<QWidget> m_note;
    std::set<PDFContentStructureElementId> m_syncedElements;    ///< The element rows the tab selected last from the context (its own echo is no selection of the user)
    bool m_isSyncedArtifacts = false;
    bool m_isSyncing = false;
    bool m_isDragStatusShown = false;
    bool m_isKeyStatusShown = false;
    int m_queuedKey = NoKey;                                    ///< The key of the tree queued for the event loop (Key)
    PDFContentStructureElementId m_contextMenuElement = -1;
    QPoint m_contextMenuPosition;
};

/// The registration of the parts of the tab Structure (contract 8 in the head of this file)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentStructurePanel
{
public:
    PDFAppEditContentStructurePanel() = delete;

    /// The MIME type of a drag of tag rows inside of the tool
    static constexpr const char* TAGS_MIME_TYPE = "application/x-pdf4qt-content-tags";

    /// The data of a drag of tag rows: the version of the model (PDFContentStructureModel::getVersion) and the
    /// element ids; decodeTagsMimeData gives them back (false for other data or a damaged one)
    static QMimeData* createTagsMimeData(quint64 version, const std::vector<PDFContentStructureElementId>& elements);
    static bool decodeTagsMimeData(const QMimeData* data, quint64* version, std::vector<PDFContentStructureElementId>* elements);

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTPANELS_STRUCTURE_H
