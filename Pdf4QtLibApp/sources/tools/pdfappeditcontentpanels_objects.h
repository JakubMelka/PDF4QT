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

#ifndef PDFAPPEDITCONTENTPANELS_OBJECTS_H
#define PDFAPPEDITCONTENTPANELS_OBJECTS_H

#include "pdfappglobal.h"
#include "pdfcontentcommands.h"
#include "pdfdeferreddeletion.h"

#include <QAbstractItemModel>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class QTimer;
class QToolButton;
class QItemSelection;

namespace pdf
{

class PDFAppEditContentContext;
class PDFAppEditContentRegistry;
class PDFAppHeaderText;
class PDFAppParagraph;
class PDFContentEditSession;
class PDFContentLayersModel;
class PDFDocument;
class PDFLineEdit;
class PDFTreeView;

// Edit Content, stage E1, package P12 (tabs Objects and Pages). Plan: zadani_gui.md 4.18
// (Objects), 4.23 (the tree is the accessible list of the content), 4.24 (complex page).

/// The tree of the objects of the edited root (the tab Objects; the state object of its tab
/// entry, PDFAppEditContentContext::getTabState(PDFAppEditContentTabEntry::TAB_OBJECTS)).
///
/// - The rows are the children of PDFAppEditContentContext::getEditedRoot in the order of the
///   content stream (the first row is painted first). Mapping (zadani_gui.md 4.18): a StateRun
///   has no row; a Group with a clipping path is a Clipping group; a text or a path with a
///   clipping effect has the clipping badge; a MarkedContent with a layer is Layer content, with
///   an MCID Tagged content; the TextShow nodes of a TextObject have no rows.
/// - The model follows the context (pageChanged, containerChanged) and the session
///   (containerLoaded, modelChanged, editorStateChanged) by PDFDeferredDeletion::connect and
///   changes its rows from the event loop, never inside of a signal of a view.
/// - The model never changes the content itself: setData of the toggle roles sets the lock /
///   hidden state of the session (no command); dropMimeData only queues a Reorder command
///   (PDFAppEditContentContext::requestExecute) and **returns false**, so the view moves no row -
///   the rows change when modelChanged comes.
/// - It holds node identifiers (the internal id of an index is a number of the model), never
///   pointers to nodes.
///
/// Rows of P12 beyond the mapping above (frames edit-content-v2, -objects-nested): a tagged
/// MarkedContent (an MCID), whose only object is one node, has no row of its own - the node is
/// the row and shows the tag of the sequence as its badge ("P", "H1"); the node in the tree is
/// then the "place" of the row (getPlaceId). A MarkedPoint is Marked content. Rows inside of a
/// TextObject are none (the text is one row).
///
/// Updates: a command, an undo, a redo changes the rows incrementally (rows removed, inserted
/// and moved, dataChanged of the changed rows; subtrees, whose nodes did not change, are not
/// compared); more than LARGE_CHANGE rows removed, inserted or moved, another page, another
/// edited root and a change of the filter reset the model; more than LARGE_CHANGE changed rows
/// (a Transform of many objects) are told by one dataChanged of the range of each parent. The
/// lock and the hidden flag (editorStateChanged of one node) are one dataChanged of the row
/// each, up to LARGE_CHANGE rows in one turn of the event loop; above it, and for a batch of the
/// session (editorStateChanged of the container: setNodesLocked / setNodesHidden), one
/// dataChanged of the rows of each parent from the event loop. The kind and the description of a row are computed once per node
/// object (a node, which a command did not change, keeps them over versions). After
/// PDFAppEditContentContext::sessionReplaced the model is connected to the new session.
/// Bounds (hostile input): the walk over the tree visits every node once and stops at
/// PDFContentContainer::MAXIMUM_DEPTH + 2 levels; the text of a row is read up to
/// MAXIMUM_TEXT_LENGTH characters, its lines are counted over all its glyphs once per node.
///
/// Stage E4, P44 - the content of a form under the row of its use (zadani_gui.md 4.18, 4.19): the row
/// of a use of a form (also of a transparency group) has a chevron, when the container of the form is
/// loaded and has rows; expanded, it lists the objects of the form as the tab lists them inside of
/// the level (the same kinds, descriptions and icons; groups with their own chevrons). These rows are
/// READ-ONLY: their indices carry serials of their own (never a serial of a row of the edited
/// container), so getNode, flags, setData, mimeData and the drops see no node; they are not
/// selectable, not dragged, never dropped into and have no toggles (IsFormContentRole tells the
/// delegate to dim them). The rows exist only while their use is expanded (the expanded state of the
/// model: isIndexExpanded / setIndexExpanded; the view's expanded / collapsed only record it, the rows
/// follow from the event loop); hasChildren tells the chevron without building them, so painting
/// never builds rows or loads a container (the session loads the forms of a page with the page). A
/// use of a form nested in a form is listed in the same way, its rows exist only while it is
/// expanded. Updates: a new version of a listed form (a command inside it, undo, redo), a use which
/// names another form now, a collapse - the rows of that use are built again from the event loop; a
/// load or a change of a form, whose use is not expanded, is one dataChanged of the use row (its
/// chevron). Bounds: at most MAXIMUM_FORM_ROWS rows per expanded use, past it one row
/// "… and N more"; the levels under the use row stop at the depth of the tab
/// (PDFContentContainer::MAXIMUM_DEPTH + 2), nested forms at
/// PDFContentEditSession::MAXIMUM_CONTAINER_NESTING; one chain of the containers of the walk (the
/// levels of the isolation, the edited container, the forms above a row): a use of a form on the
/// chain (a form which draws itself) has no chevron. The filter matches the rows of the edited
/// container only; the rows of a form are shown under a matching, expanded use.
///
/// Threads and ownership: a child of the context (it lives as long as the tool), GUI thread. The
/// panels (parts) hold it by a QPointer.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentObjectsModel : public QAbstractItemModel
{
    Q_OBJECT

private:
    using BaseClass = QAbstractItemModel;

public:
    /// Roles besides those of PDFComponentRoles the delegate of the row reads
    enum Role
    {
        NodeIdRole = Qt::UserRole + 4000,   ///< quint64: PDFContentNodeId::value
        KindTextRole,                       ///< QString: translated kind ("Text", "Path", "Clipping group", ...)
        DescriptionRole,                    ///< QString: the text of a text, the size of an image, ...
        BadgeRole,                          ///< QString: the tag of the structure ("H1"), or "New" for content created in this session
        IsNewRole,                          ///< bool
        IsLockedRole,                       ///< bool; setData toggles it (PDFContentEditSession::setNodeLocked)
        IsHiddenRole,                       ///< bool; setData toggles it (PDFContentEditSession::setNodeHidden)
        IsClippingRole,                     ///< bool: the node sets a clipping path
        IsSelectableRole,                   ///< bool: false for Unknown content (Opaque)
        IsFormContentRole                   ///< bool: a read-only row of the content of a form under the row of its use (P44)
    };

    /// Kinds of rows a filter may keep (zadani_gui.md 4.18: the filter button of the header)
    enum class FilterKind
    {
        Text = 0x01,
        Path = 0x02,
        Image = 0x04,
        Shading = 0x08,
        Form = 0x10,
        Group = 0x20,
        Other = 0x40
    };
    Q_DECLARE_FLAGS(FilterKinds, FilterKind)

    /// A command, which changes more rows than this, resets the model (the view would take
    /// longer for the single signals than for a reset)
    static constexpr int LARGE_CHANGE = 200;

    /// The text of a text row is read up to this number of characters
    static constexpr int MAXIMUM_TEXT_LENGTH = 256;

    /// The MIME type of dragged rows (the container key, its version and the node identifiers)
    static constexpr const char* MIME_TYPE = "application/x-pdf4qt-content-rows";

    /// The rows of the content of a form listed under one expanded use (the tab itself lists every row
    /// of the edited container; the rows of a form are built again after every change of the form)
    static constexpr int MAXIMUM_FORM_ROWS = 1000;

    explicit PDFAppEditContentObjectsModel(PDFAppEditContentContext* context, QObject* parent);
    virtual ~PDFAppEditContentObjectsModel() override;

    virtual QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
    virtual QModelIndex parent(const QModelIndex& child) const override;
    virtual int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual bool hasChildren(const QModelIndex& parent = QModelIndex()) const override;
    virtual int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    virtual QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    virtual bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    virtual Qt::ItemFlags flags(const QModelIndex& index) const override;
    virtual Qt::DropActions supportedDropActions() const override;
    virtual QStringList mimeTypes() const override;
    virtual QMimeData* mimeData(const QModelIndexList& indexes) const override;
    virtual bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override;
    virtual bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

    /// The node of the row (not valid for an index, which is not valid) and the row of a node
    /// (not valid, when the node has no row: filtered out, a state run, another container)
    PDFContentNodeReference getNode(const QModelIndex& index) const;
    QModelIndex getIndex(const PDFContentNodeReference& node) const;

    /// The filter of the rows: a text contained in the kind or in the description (case
    /// insensitive; empty = none) and the kinds kept (all by default). A group stays, when a row
    /// inside of it stays.
    void setFilter(const QString& text, FilterKinds kinds);
    const QString& getFilterText() const { return m_filterText; }
    FilterKinds getFilterKinds() const { return m_filterKinds; }
    bool isFiltered() const;

    /// The counts of the header "Page 3 - 20 objects - 1 new": every row without the filter,
    /// the clipping paths and the children of collapsed groups included
    int getObjectCount() const;
    int getNewObjectCount() const;

    // ---- P12's own functions (the panel, the menus and the tests of P12)

    /// The rows, which match the filter themselves (the header "2 of 41,820 objects match");
    /// 0 without a filter
    int getMatchCount() const { return m_matchCount; }

    /// The container the rows show (nullptr before the first one)
    const PDFContentContainerPointer& getContainer() const { return m_container; }

    /// The expanded rows of the tree by their nodes: the panel (a part) restores them after it was
    /// built again and after a reset of the model
    bool isNodeExpanded(const PDFContentNodeReference& node) const { return m_expanded.count(node) > 0; }
    void setNodeExpanded(const PDFContentNodeReference& node, bool isExpanded);

    // ---- Stage E4, P44: the read-only rows of the content of a form under the row of its use

    /// A row of the content of a form under the row of its use (read-only, no node of the edited container)
    bool isFormContent(const QModelIndex& index) const;

    /// The use of a form in the edited container, under whose row the form row \p index lies; not valid for
    /// another index
    PDFContentNodeReference getFormUse(const QModelIndex& index) const;

    /// The expanded state of any row: a row of a node by isNodeExpanded, a form row by its path from its use.
    /// Setting it only records it; the rows of a use follow from the event loop.
    bool isIndexExpanded(const QModelIndex& index) const;
    void setIndexExpanded(const QModelIndex& index, bool isExpanded);

    /// The filter field of the panel is shown (the filter button of the header)
    bool isFilterShown() const { return m_isFilterShown; }
    void setFilterShown(bool isShown) { m_isFilterShown = isShown; }

    /// The node, which has the row of the child \p child of a node: nullptr for a StateRun and a
    /// TextShow (no row), the only object of a tagged MarkedContent (the tagged sequence of one
    /// object has no row of its own), else the child itself
    static const PDFContentNode* getRowNodeOfChild(const PDFContentNode& child);

    /// The node, which stands for the row of \p nodeId among the children of its parent in the
    /// tree: the tagged MarkedContent of a node without a row of its own, else the node itself
    static PDFContentNodeId getPlaceId(const PDFContentContainer& container, PDFContentNodeId nodeId);

    /// Rows of the node are the rows of its children (a Group, a MarkedContent; the Root)
    static bool hasChildRows(const PDFContentNode& node);

    /// The translated kind of a row node ("Clipping group") and its description; the document
    /// is read for the name of a layer, the size of an image and a transparency group (nullptr:
    /// none of them)
    static QString getKindText(const PDFContentNode& node, const PDFDocument* document);
    static QString getDescription(const PDFContentNode& node, const PDFDocument* document);

    /// The two texts an assistive technology reads of a row (getRowTexts)
    struct RowTexts
    {
        QString name;           ///< The text of the row (Qt::DisplayRole, Qt::AccessibleTextRole)
        QString description;    ///< Its accessible description (Qt::AccessibleDescriptionRole)
    };

    /// THE ONE SOURCE of the name and of the description of the row of a node (stage E6.5): the rows of this model
    /// and the accessible children of the canvas (pdfappeditcontentaccessibleobjects.h, 3.2 and 3.3) give the same
    /// two texts for the same node, because both read them here.
    ///
    /// - name: the kind and the description of the node joined by one space - getKindText, then getDescription, the
    ///   kind alone for an empty description; a layer content is described by the name of its layer in the layers
    ///   model of the session (a rename is a command: the document keeps the old name until the write), else by
    ///   getDescription. "Path Rectangle", "Path 3 segments", "Text “AB”" (the text of a text object up to
    ///   MAXIMUM_TEXT_LENGTH characters read, white space collapsed, between U+201C and U+201D), "Text Paragraph · 2
    ///   lines", "Image 2 × 2 px", "Form XObject Fm1", "Shading Sh1", "Clipping path Rectangle", "Layer content
    ///   Marks", "Group 2 objects". Every other description taken from the document (the name of a layer, of a
    ///   resource, a tag; 2026-12-12, fix of RX2 section 5 "Missing") is bounded the same way: its first
    ///   MAXIMUM_TEXT_LENGTH UTF-16 code units, one less when the cut would split a surrogate pair.
    /// - description: the words, which hold, in this order, joined by PDFComponentPainter::getDetailSeparator
    ///   (" · "): the badge of the row - "New" for a node made in this session (its number is at least
    ///   PDFContentEditSession::FIRST_SESSION_NODE_ID), else the tag of the tagged sequence, whose only object the node
    ///   is ("P"; getPlaceId) -, "Clipping" (PDFContentNode::hasClipEffect), "Locked"
    ///   (PDFContentEditSession::isNodeLocked of the node itself), "Hidden" (isNodeHidden of the node itself). Empty,
    ///   when none holds. "New · Locked", "P", "Clipping", "Locked · Hidden".
    ///
    /// The node is read from the current version of its container of the session of \p context (the page, a form, a
    /// pattern cell). Both texts are empty for no context, a container, which is not loaded, and an unknown node.
    /// The rule is in the private parts getRowParts, getRowName, getRowBadge and getRowDescription, through which the
    /// rows of this model read their texts too. Nothing is cached here and nothing changes. GUI thread. Cost: the node (a text object: its glyphs up to the
    /// bound of the row; its lines once).
    static RowTexts getRowTexts(const PDFAppEditContentContext* context, const PDFContentNodeReference& node);

    /// The description part of the name of a row (the text behind the kind: "Rectangle", "Marks" - a layer by the
    /// layers model of \p session, "Fm1", bounded as getRowTexts says) of a node of a version of a container of
    /// \p session; empty for no session. The names of the levels of the isolation read it (2026-12-12, fix of RX2-11).
    static QString getRowDetail(const PDFContentNode& node, const PDFContentEditSession* session);

    // ---- One source of truth of the kind and of the counts, which the row and the card
    //      Selection both show (R7-10)

    /// A Group, one of whose children (state runs aside) sets a clipping path
    /// (PDFContentNode::hasClipEffect: a clipping path, a path with W / W*, a text of the
    /// rendering mode 4 - 7); the clip holds for what follows it up to the Q
    static bool isClippingGroup(const PDFContentNode& node);

    /// A MarkedContent of optional content: /OC BDC (ISO 32000-2, 14.11.3.2), also when its
    /// OCG cannot be resolved
    static bool isLayerContent(const PDFContentNode& node);

    /// The drawn segments of a Path (ISO 32000-2, 8.5.2): every l / c / v / y and every h, which
    /// draws a line back to the start of its subpath (an h at the start point draws nothing); m
    /// draws nothing. A closed triangle "m l l h" = 3, a rectangle "re" = 4. 0 for another kind.
    static int getSegmentCount(const PDFContentNode& node);

    /// The lines of a text object by the rule of the core (PDFContentDisplay::getText,
    /// splitLines): the next glyph is on the line of the previous one, when its text space is
    /// the text space of the previous one moved along the writing direction (|dy| <= 0.001 |Tfs|
    /// for a horizontal font, |dx| for a vertical one, no rotation); computed from the text items
    /// without laying out the glyphs. 0 for another kind or a text without glyphs. Cost: the
    /// glyphs of the text object (one matrix inversion each).
    static int getLineCount(const PDFContentNode& textObject);

    /// The objects of a Group / MarkedContent as the tree has them: its children with a row
    /// (getRowNodeOfChild)
    static int getChildRowCount(const PDFContentNode& node);

    // ---- P12's own functions (tests)

    /// The kind and the description of the rows are computed once per node of a version (a
    /// node, which a command did not change, keeps them); the number of the computations
    int getTextComputationCount() const { return m_textComputationCount; }

    /// The texts of the rows are computed again (a change of the language: the panel calls it)
    void clearTextCache();

Q_SIGNALS:
    /// The counts of the header may have changed
    void countsChanged();

    /// The rows follow the model of the session again (after a command, a page, a filter): the
    /// panel selects the rows of the selection again
    void refreshed();

private:
    /// A row: the node is its key in m_entries
    struct Entry
    {
        quint64 placeId = 0;                ///< The node among the children of the parent node (getPlaceId)
        quint64 parentId = 0;               ///< The row of the parent (the root entry for a top row)
        quintptr serial = 0;                ///< The internal id of its indices
        std::vector<quint64> children;      ///< The rows of the children in their order
        mutable int row = 0;                ///< The row in the parent (valid, when the parent is not in m_dirtyParents)
    };

    using EntryMap = std::unordered_map<quint64, Entry>;

    /// The rows of a container
    struct Tree
    {
        EntryMap entries;
        quint64 rootId = 0;
        int objectCount = 0;
        int newObjectCount = 0;
        int matchCount = 0;
    };

    /// The texts of a row node; valid while the container has this node object (the pointer is
    /// held: a node of the cache is never freed and its address never reused meanwhile)
    struct TextEntry
    {
        PDFContentNodePointer node;
        QString kind;           ///< RowParts::kind
        QString description;    ///< RowParts::detail
    };

    /// The counts of countChanges: rows removed, inserted and moved (a reset above
    /// LARGE_CHANGE), and kept rows, whose node changed (one dataChanged each up to LARGE_CHANGE,
    /// one dataChanged of the range of each parent above it)
    struct ChangeCount
    {
        int structure = 0;
        int data = 0;
    };

    /// A read-only row of the content of a form (P44). Its key in m_formRows is the internal id of its index - a serial
    /// of m_nextSerial, never one of m_serialToNode.
    struct FormRow
    {
        quintptr parent = 0;                    ///< The internal id of the parent index: a row of m_entries (the use) or a form row
        quint64 useId = 0;                      ///< The use row of the edited container, under which the row lies
        PDFContentContainerPointer container;   ///< The version of the container the node is of (held: the node stays readable)
        quint64 nodeId = 0;                     ///< The node of the row; 0 for the row "… and N more"
        quint64 placeId = 0;                    ///< The node among the children of its parent (getPlaceId)
        int hiddenCount = 0;                    ///< The row "… and N more": the rows, which are not listed
        int row = 0;                            ///< The row in the parent (the rows of a parent are built at once)
        std::vector<quintptr> children;         ///< The rows of a group, the rows of a listed use of a form
        std::vector<quint64> path;              ///< The nodes from the use row to this one (the key of its expanded state)
        PDFContentContainerPointer listed;      ///< A use of a form: the version of the form, whose rows are its children
    };

    /// The rows of the content of the form of an expanded use row of the edited container
    struct UseListing
    {
        PDFContentContainerPointer container;   ///< The version of the form the rows show
        std::vector<quintptr> rows;
    };

    /// The state of one build of the rows of a form (buildUseRows)
    struct FormBuild
    {
        PDFContentNodeReference use;                    ///< The use row of the edited container
        int budget = MAXIMUM_FORM_ROWS;                 ///< The rows, which may still be listed
        int hiddenCount = 0;                            ///< The rows past the bound
        std::vector<PDFContentContainerKey>* chain = nullptr;   ///< The containers of the walk above the rows (one set, pushed and popped)
    };

    using FormRowKey = std::pair<PDFContentNodeReference, std::vector<quint64>>;

    void onPageChanged();
    void onContainerChanged();
    void onContainerLoaded(const pdf::PDFContentContainerKey& key);
    void onModelChanged(const pdf::PDFContentChange& change);
    void onEditorStateChanged(const pdf::PDFContentNodeReference& node);
    void onSessionReplaced();
    void onQueuedRefresh();
    void onQueuedStateRefresh();

    /// The connections to the session of the context (the constructor, sessionReplaced)
    void connectSession();

    /// The kind and the description of the row node \p id of \p container (cached; computed by getRowParts)
    const TextEntry& getTexts(const PDFContentContainer& container, quint64 id) const;

    // ---- The rule of the one source (getRowTexts) in its parts, each over one given version of a container. getRowTexts
    //      reads the current version of the session; the rows of this model read the version they show (a row of the
    //      edited container: m_container, its kind and detail cached by getTexts; a read-only row of a form: the version
    //      the row holds). No other place builds these texts.

    /// The kind and the detail of a row node: the detail is the name of the layer in \p layers for a layer content,
    /// whose layer the model has (a rename is a command: the document keeps the old name until the write), else
    /// getDescription
    struct RowParts
    {
        QString kind;           ///< getKindText (KindTextRole)
        QString detail;         ///< The description of the row (DescriptionRole)
    };
    static RowParts getRowParts(const PDFContentNode& node, const PDFDocument* document, const PDFContentLayersModel* layers);

    /// A detail of a row taken from the document, bounded as the text of a text object: its first MAXIMUM_TEXT_LENGTH
    /// UTF-16 code units, one less when the cut would split a surrogate pair
    static QString getBoundedDetail(const QString& detail);

    /// The name of a row: the kind and the detail joined by one space, the kind alone for an empty detail
    static QString getRowName(const QString& kind, const QString& detail);

    /// The badge of a row node of \p container: "New" for a node made in this session, else the tag of the tagged
    /// sequence, whose only object the node is (getPlaceId), else empty (BadgeRole)
    static QString getRowBadge(const PDFContentContainer& container, const PDFContentNode& node);

    /// The accessible description of a row: the badge, "Clipping", "Locked", "Hidden" - those, which hold, in this
    /// order, joined by PDFComponentPainter::getDetailSeparator. \p isLocked and \p isHidden are the states of the node
    /// itself in the session (a read-only row of a form shows neither: false)
    static QString getRowDescription(const PDFContentContainer& container, const PDFContentNode& node, bool isLocked, bool isHidden);

    /// Drops the texts of the nodes, which the current container does not have any more
    void pruneTextCache();

    /// Queues the refresh of the rows (one for more signals)
    void queueRefresh();

    /// The rows follow the context now (a reset or the incremental changes)
    void refresh(bool isReset);

    Tree buildTree(const PDFContentContainerPointer& container, PDFContentNodeId rootId) const;
    bool buildRows(Tree& tree, const PDFContentContainer& container, const PDFContentNode& node, quint64 rowId, int depth, std::vector<quint64>* keptChildren) const;
    bool isMatched(const PDFContentContainer& container, const PDFContentNode& node) const;

    void resetTo(Tree tree, PDFContentContainerPointer container, const PDFContentNodeReference& root);
    void countChanges(const Tree& tree, quint64 parentId, const PDFContentContainer* oldContainer, const PDFContentContainer& newContainer, ChangeCount* count) const;
    void removeMissing(const Tree& tree, quint64 parentId, const PDFContentContainer* oldContainer, const PDFContentContainer& newContainer);
    void insertAndMove(const Tree& tree, quint64 parentId, const PDFContentContainer* oldContainer, const PDFContentContainer& newContainer);
    void insertSubtree(const Tree& tree, quint64 id, quint64 parentId, std::vector<quint64>* siblings, size_t position);
    void removeSubtree(quint64 id);
    bool isSameNode(quint64 id, const PDFContentContainer* oldContainer, const PDFContentContainer& newContainer) const;

    quint64 getNodeId(const QModelIndex& index) const;
    QModelIndex createParentIndex(quint64 id) const;
    int getRow(quint64 id) const;
    const PDFContentNode* getRowNode(const QModelIndex& index) const;
    const PDFDocument* getDocument() const;
    std::vector<PDFContentNodeId> decodeNodes(const QMimeData* data) const;

    // P44: the rows of the content of the forms
    const FormRow* getFormRow(const QModelIndex& index) const;
    QModelIndex createFormIndex(quintptr serial) const;
    QVariant getFormRowData(const FormRow& formRow, int role) const;
    QString getFormRowDescription(const PDFContentNode& node) const;
    bool isFormRowExpanded(quint64 useId, const std::vector<quint64>& path) const;
    std::vector<PDFContentContainerKey> getBaseChain() const;
    std::vector<PDFContentContainerKey> getChainOf(quintptr serial) const;
    PDFContentContainerPointer getListableForm(const PDFContentNode& use, const std::vector<PDFContentContainerKey>& chain, int depth) const;
    std::vector<quintptr> buildUseRows(quintptr parentSerial, quint64 useId, const std::vector<quint64>& path, const PDFContentContainerPointer& form,
                                       std::vector<PDFContentContainerKey>* chain);
    void addFormRows(FormBuild& build, quintptr parentSerial, const PDFContentContainerPointer& container, const PDFContentNode& node, const std::vector<quint64>& parentPath,
                     int depth, std::vector<quintptr>* rows);
    void dropFormRows(const std::vector<quintptr>& rows);
    void dropUseListing(quint64 useId);
    bool areListedFormsCurrent(const std::vector<quintptr>& rows) const;
    void buildListingsOfReset();
    void syncFormRows();
    void syncNestedRows(const std::vector<quintptr>& rows);
    void queueFormSync();
    void onQueuedFormSync();

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFContentEditSession> m_session;  ///< The session the model is connected to
    QString m_filterText;
    FilterKinds m_filterKinds = FilterKinds(0x7F);

    PDFContentContainerPointer m_container;     ///< The version the rows show
    PDFContentNodeReference m_root;             ///< The edited root of the rows
    EntryMap m_entries;
    std::unordered_map<quintptr, quint64> m_serialToNode;
    quintptr m_nextSerial = 1;
    mutable std::unordered_set<quint64> m_dirtyParents;
    std::set<PDFContentNodeReference> m_expanded;
    mutable std::unordered_map<quint64, TextEntry> m_textCache;
    mutable std::shared_ptr<const PDFContentLayersModel> m_textCacheLayers;    ///< The layers model the cached texts name the layers by
    mutable int m_textComputationCount = 0;
    int m_objectCount = 0;
    int m_newObjectCount = 0;
    int m_matchCount = 0;
    int m_stateChangeCount = 0;                 ///< The rows told by editorStateChanged in this turn of the event loop
    bool m_isFilterShown = false;
    bool m_isRefreshQueued = false;
    bool m_isResetQueued = false;
    bool m_isStateRefreshQueued = false;
    bool m_isBulkDataChange = false;            ///< The refresh tells the changed rows of a parent by one range
    std::unordered_map<quint64, UseListing> m_useListings;     ///< The rows of the forms of the expanded use rows (by their node ids)
    std::unordered_map<quintptr, FormRow> m_formRows;          ///< The rows of the forms by the internal ids of their indices
    std::set<FormRowKey> m_expandedFormRows;                    ///< The expanded form rows: the use row and the path
    std::set<PDFContentContainerKey> m_touchedForms;           ///< Forms loaded or changed since the last sync (the chevrons of their uses)
    bool m_isFormSyncQueued = false;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(PDFAppEditContentObjectsModel::FilterKinds)

/// The panel of the tab Objects (zadani_gui.md 4.18): the header with the counts and the filter
/// button, the tree. Selection of the tree <-> PDFAppEditContentSelection through
/// PDFAppItemViewSignalRelay; the context menu by PDFAppEditContentContext::requestContextMenu(
/// PDFAppEditContentMenuIds::CONTEXT, ...); keys of the tree: Delete calls
/// PDFAppEditContentContext::triggerAction(PDFAppEditContentActionIds::DELETE_SELECTION) (the
/// one owner of what is deleted; the same entry answers the application command edit.delete),
/// Enter starts the editor tool of the object,
/// F2 nothing.
///
/// The read-only rows of a form (P44): a click selects the object of their use row (the current row
/// stays on the form row, the tree shows the use row selected); a double click and Enter enter the form
/// of that use (requestIsolation, as ENTER_GROUP of the selected use); no context menu; a press on such
/// a row turns the drag of the tree off until the release (Qt would drag the selected use row from it).
///
/// Threads and ownership: a part - created by the tab entry for the left panel, built again
/// after a change of the language, deleted by the shell or with the view of the document. It
/// keeps no state: the model, the filter (in the model) and the selection live in the context;
/// the expanded rows are restored from the model by node identifiers kept in the model. GUI
/// thread; the hook retire() closes its popups.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentObjectsPanel : public QWidget, public PDFRetirable
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAppEditContentObjectsPanel(PDFAppEditContentContext* context, PDFAppEditContentObjectsModel* model, QWidget* parent);
    virtual ~PDFAppEditContentObjectsPanel() override;

    /// The entries of this file for the registry (the tab Objects)
    static void registerParts(PDFAppEditContentRegistry* registry);

    // ---- P12's own functions (tests)

    PDFTreeView* getTree() const;
    PDFLineEdit* getFilterField() const;
    QToolButton* getFilterButton() const;
    PDFAppHeaderText* getSubtitle() const;

    /// The time, after which a typed filter text is given to the model
    static constexpr int FILTER_DELAY = 250;

    /// The work of the last change of the selection by the tree (R7-3): the rows and the
    /// selected nodes read, and the comparisons of the sets of nodes - O(n log n) in the rows
    quint64 getLastTreeSelectionWork() const { return m_treeSelectionWork; }

protected:
    virtual void retire() override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;
    virtual void changeEvent(QEvent* event) override;

private:
    void updateTexts();
    void updateEnabled();
    void syncTreeFromSelection();
    void restoreExpanded(const QModelIndex& parent);
    void activate(const QModelIndex& index);

    void onCountsChanged();
    void onRefreshed();
    void onSelectionChanged();
    void onTreeSelectionChanged();
    void onTreeActivated(const QModelIndex& index);
    void onEnterKey();
    void onContextMenuRequested(const QPoint& position);
    void onFilterTextEdited(const QString& text);
    void onFilterTimeout();
    void onFilterButtonClicked();
    void onExpanded(const QModelIndex& index);
    void onCollapsed(const QModelIndex& index);
    void onModelReset();
    void onRowsInserted(const QModelIndex& parent, int first, int last);

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentObjectsModel> m_model;
    QPointer<PDFTreeView> m_tree;
    QPointer<PDFAppHeaderText> m_title;
    QPointer<PDFAppHeaderText> m_subtitle;
    QPointer<QToolButton> m_filterButton;
    QPointer<PDFLineEdit> m_filterField;
    QPointer<PDFAppParagraph> m_hint;
    QPointer<QTimer> m_filterTimer;
    quint64 m_treeSelectionWork = 0;
    bool m_isSyncing = false;
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTPANELS_OBJECTS_H
