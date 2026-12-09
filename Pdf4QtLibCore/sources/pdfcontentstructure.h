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

#ifndef PDFCONTENTSTRUCTURE_H
#define PDFCONTENTSTRUCTURE_H

#include "pdfglobal.h"
#include "pdfobject.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFOperationControl;

// Edit Content, stage E0, package P04 (structure: reading and consistency). Plan: zadani_jadro.md
// 4.12; zadani.md KE.17, KE.25, RE-12; zadani_overeni.md 6.1, 6.2. The existing PDFStructureTree is
// not used: it reads the integer children of /K and keeps the nulls of /ParentTree since 2026-11-25
// (SECURITY_TODO.md item 66), but it is a move-only tree for reading, without the raw entries, the
// kind of a parent tree entry and the way a marked content was written, which a writer needs.

// Threads and ownership of the plain types of this header (PDFContentStructureChild,
// PDFContentStructureElement, PDFContentParentTreeItem, PDFContentStructureChange): values owned
// by their model or by the caller; their objects are owned PDFObject values and references (never
// a pointer into the document). Copied freely, also between threads.

/// Identifier of a structure element in the model: the index of the element in the model (stable
/// for the life of the model and of the models made from it); -1 = none, 0 = the structure tree root
using PDFContentStructureElementId = PDFInteger;

/// A child of a structure element (ISO 32000-2, 14.7.2, Table 355, /K; 14.7.5)
struct PDFContentStructureChild
{
    enum class Kind
    {
        Element,                ///< A structure element: \p element
        MarkedContent,          ///< An integer MCID of the page /Pg of the element: \p mcid
        MarkedContentReference, ///< /MCR: \p mcid, \p page, \p stream, \p streamOwner (Table 357)
        ObjectReference         ///< /OBJR: \p object, \p page (Table 358)
    };

    Kind kind = Kind::Element;
    PDFContentStructureElementId element = -1;
    PDFInteger mcid = -1;
    PDFObjectReference page;        ///< /Pg of the child (not valid: the page of the element)
    PDFObjectReference stream;      ///< /Stm of an /MCR
    PDFObjectReference streamOwner; ///< /StmOwn of an /MCR
    PDFObjectReference object;      ///< /Obj of an /OBJR
};

/// A structure element
struct PDFContentStructureElement
{
    PDFContentStructureElementId id = -1;
    PDFContentStructureElementId parent = -1;   ///< -1 for the root
    PDFObjectReference reference;               ///< The object of the document; not valid for an element created by the editor
    QByteArray type;                            ///< /S as written
    QByteArray standardType;                    ///< /S mapped through /RoleMap (the same, when it is not mapped); an element with /NS: mapped through /RoleMapNS of its namespace (ISO 32000-2, 14.8.6.2), empty, when the mapping does not end in a standard structure namespace (another namespace - MathML too -, a circle, an /NS of no namespace dictionary)
    std::optional<QString> title;               ///< /T
    std::optional<QString> alternateText;       ///< /Alt
    std::optional<QString> actualText;          ///< /ActualText
    std::optional<QString> expandedText;        ///< /E
    std::optional<QString> language;            ///< /Lang
    std::optional<QByteArray> elementId;        ///< /ID
    PDFObjectReference page;                    ///< /Pg
    PDFObject otherEntries;                     ///< A dictionary of every other key as it is (/A, /C, /R, /Ref, /NS, unknown keys): written back unchanged; an /NS, which is a reference to nothing (null, 7.3.10), is no entry (7.3.7)
    std::vector<PDFContentStructureChild> children;
    bool isModified = false;                    ///< Changed by the editor: written
    bool hasNewNamespace = false;               ///< Stage E5: /NS names the namespace dictionary of PDF 2.0 (http://iso.org/pdf2/ssn), which the writer creates - the document has none, which /NS could name; otherEntries has no /NS then
    bool isRemoved = false;                     ///< Stage E5: removed by the editor (PDFContentStructureChange::Action::RemoveElement). The identifiers are indices, so the element keeps its place in the model: without a parent, without children, of no element a child; every query and every view skips it. The writer makes its object the null object.
};

/// Stage E5: a namespace dictionary of the document (ISO 32000-2, 14.7.4.2, Table 356), as the model reads it: an
/// indirect object (/NS of an element "shall be" an indirect reference, Table 355)
struct PDFContentStructureNamespace
{
    QString name;                                                                   ///< /NS (a text string); empty, when it has none
    std::map<QByteArray, std::pair<QByteArray, PDFObjectReference>> roleMap;        ///< /RoleMapNS: a type -> a type and its namespace (an invalid reference: the default standard structure namespace)

    bool operator==(const PDFContentStructureNamespace&) const = default;
};

/// Stage E5: a header cell, which /Headers of a table cell names (ISO 32000-2, 14.8.5.7, Table 384)
struct PDFContentTableHeader
{
    PDFContentStructureElementId element = -1;  ///< The header cell; -1, when no element of the model has the identifier (the entry is kept as it is and the card shows it as not valid)
    QByteArray identifier;                      ///< /ID of the header cell, as /Headers names it; empty for a cell, which has no /ID yet (a change gives it one)

    bool operator==(const PDFContentTableHeader&) const = default;
};

/// Stage E5: the table attributes of a structure element as they are in effect (ISO 32000-2, 14.8.5.7, Table 384;
/// the contract: pdfcontentcommands_structure.h, contract 5). A plain value.
struct PDFContentTableAttributes
{
    enum class Scope
    {
        None,       ///< No /Scope (the reader assumes one by the place of the cell, Table 384)
        Row,
        Column,
        Both
    };

    /// Where a value in effect comes from
    enum class Source
    {
        Default,    ///< No attribute object gives it: the default of Table 384
        Element,    ///< An attribute object of /A of the element (it wins over a class, 14.7.6.2)
        Class       ///< An attribute object of a class of /C through /ClassMap of the root
    };

    bool isCell = false;                        ///< The standard type of the element (after /RoleMap) is TH or TD: the attributes can be edited
    bool isHeaderCell = false;                  ///< The standard type is TH: /Scope can be edited
    PDFContentStructureElementId table = -1;    ///< "The same table": the nearest ancestor, whose standard type is Table; -1 = none
    Scope scope = Scope::None;
    PDFInteger rowSpan = 1;
    PDFInteger columnSpan = 1;
    std::vector<PDFContentTableHeader> headers; ///< In the order of /Headers
    Source scopeSource = Source::Default;
    Source rowSpanSource = Source::Default;
    Source columnSpanSource = Source::Default;
    Source headersSource = Source::Default;

    bool operator==(const PDFContentTableAttributes&) const = default;
};

/// Stage E5: what PDFContentStructureChange::Action::SetElementProperties sets. A member without a value is left as it
/// is. A plain value (pdfcontentcommands_structure.h, contracts 4 and 5).
struct PDFContentStructureProperties
{
    std::optional<QByteArray> type;                             ///< /S as it is written (never empty)
    std::optional<QString> title;                               ///< /T; an empty text removes the key
    std::optional<QString> alternateText;                       ///< /Alt; an empty text removes the key
    std::optional<QString> actualText;                          ///< /ActualText; an empty text removes the key
    std::optional<QString> expandedText;                        ///< /E; an empty text removes the key
    std::optional<QString> language;                            ///< /Lang; an empty text removes the key
    std::optional<PDFContentTableAttributes::Scope> scope;      ///< /Scope of the attribute object of the owner Table; None removes the key
    std::optional<PDFInteger> rowSpan;                          ///< /RowSpan; 1 (the default) removes the key
    std::optional<PDFInteger> columnSpan;                       ///< /ColSpan; 1 (the default) removes the key
    std::optional<std::vector<PDFContentTableHeader>> headers;  ///< /Headers; an empty list removes the key

    bool isEmpty() const { return !type && !title && !alternateText && !actualText && !expandedText && !language && !scope && !rowSpan && !columnSpan && !headers; }
    bool isTableChanged() const { return scope || rowSpan || columnSpan || headers; }
    bool operator==(const PDFContentStructureProperties&) const = default;
};

/// One item of the parent tree (ISO 32000-2, 14.7.5.4)
struct PDFContentParentTreeItem
{
    enum class Kind
    {
        MarkedContentArray, ///< A page or a content stream with /StructParents: \p elements indexed by MCID, -1 for null
        Element,            ///< An object with /StructParent: \p elements has one item
        Foreign             ///< Something else (not an array, not a reference to an element of the model): \p raw is written back unchanged
    };

    Kind kind = Kind::Foreign;
    std::vector<PDFContentStructureElementId> elements;
    PDFObject raw;              ///< The original value (kept for Foreign; for the others the original, kept also after the item is changed - isModified tells)
    bool isModified = false;
};

/// What an edit of the content does to the structure (the consistency table of zadani_jadro.md
/// 4.12). Produced by the model, applied to the model and to the container by the command.
struct PDFContentStructureChange
{
    enum class Action
    {
        None,               ///< Nothing changes in the structure
        RemoveSequence,     ///< The last content of a sequence is gone: the wrap is removed, the child of the element removed, ParentTree[key][mcid] = null; the element stays, also without children. A key, which more pages carry: ParentTree[key] stays, only the content items of the page \p page (the engine sets it) go - an integer child of an element with /Pg \p page, a marked-content reference with /Pg \p page and without /Stm (a reference with /Stm is of a form or an appearance stream, Table 357)
        Untag,              ///< A node leaves its sequence: it is not tagged any more
        SplitSequence,      ///< A node in the middle of a sequence gets another marking: the rest behind it gets a new MCID attached to the same element right after the original child
        KeepWithWrap,       ///< An order command moves the only content of a sequence with its wrap: the MCID stays
        Refused,            ///< The edit is refused (\p text says why)

        // ---- Stage E5: the edits of the structure commands (the whole contract: pdfcontentcommands_structure.h,
        //      contract 1). Each is applied only by PDFContentStructureModel::applied with an error text, in the
        //      order of the list; a change, which cannot be applied, refuses the whole list. The members each one
        //      reads are named; every other member is ignored. ----

        CreateRoot,             ///< The model is empty (a document without /StructTreeRoot): it gets its root, \p element = 0, without an object of the document, and the next key of the parent tree 0. Refused for a model, which is not empty.
        AddElement,             ///< A new element \p element (it must be the number of the elements of the model at that moment: PDFContentCommandWork::allocateStructureElementId) of the type \p type (/S as written) under \p parent at \p position among its children (0 ... their number; -1 = behind the last one), with /Pg \p page (may be not valid). No object of the document; isModified.
        RemoveElement,          ///< The element \p element (never the root) leaves the tree. \p removal says what becomes of what it holds (PDFContentStructureChange::Removal).
        MoveElement,            ///< The element \p element with its subtree becomes a child of \p parent at \p position among the children of \p parent as they are WITHOUT the moved element (0 ... their number; -1 = behind the last one). Its /Pg and its children stay as they are; no item of the parent tree changes.
        SetElementProperties,   ///< The members of \p properties, which have a value, are set at \p element
        AttachContent,          ///< The marked content (\p structuralParentKey, \p mcid) of the page \p page becomes a content item of \p element at \p position among its children (as AddElement): an integer child, when /Pg of the element is \p page (an element without /Pg gets \p page as its /Pg), else a marked-content reference with /Pg \p page; ParentTree[key][mcid] = the element (the array grows by nulls). Refused, when an element owns the content already.
        AssignKey               ///< The page \p page, which has no /StructParents, gets the key \p structuralParentKey, which must be getNextParentTreeKey() of that moment: the next key grows by one and the parent tree gets an empty array for the key
    };

    /// Stage E5, RemoveElement: what becomes of the children of the removed element
    enum class Removal
    {
        MoveChildrenToParent,   ///< Every child (elements, content items, object references) goes to the parent of the element at its place, in their order: an integer child becomes a marked-content reference, when /Pg of the parent is not /Pg of the removed element (a parent without /Pg gets that /Pg instead); the items of the parent tree of the content name the parent
        DetachContent,          ///< The child elements go to the parent as above; the content items, which were directly in the element, belong to no element any more (ParentTree[key][mcid] = null, as RemoveSequence); an object reference goes to the parent (an object cannot be untagged by the editor)
        RemoveSubtree           ///< The element and every element below it are removed, and every content item of the subtree belongs to no element any more; object references below it: refused
    };

    Action action = Action::None;
    PDFInteger structuralParentKey = -1;    ///< The key of the page (/StructParents)
    PDFInteger mcid = -1;                   ///< The MCID the action is about
    PDFInteger newMcid = -1;                ///< SplitSequence: the MCID of the rest
    PDFContentStructureElementId element = -1;
    QString text;                           ///< Refused: translated reason

    // Stage E5 (see the actions)
    PDFContentStructureElementId parent = -1;
    PDFInteger position = -1;
    QByteArray type;
    PDFObjectReference page;
    Removal removal = Removal::MoveChildrenToParent;
    PDFContentStructureProperties properties;
};

class PDFContentStructureModel;
class PDFContentStructureDifference;
struct PDFContentStructureIdentifierIndex;
using PDFContentStructureModelPointer = std::shared_ptr<const PDFContentStructureModel>;

/// The structure tree of a document as the editor needs it: every child of /K including the
/// integer MCIDs, the parent tree with its nulls and its foreign items. Read from the raw objects
/// by two walks, of the elements and of the nodes of the parent tree (each with one visited set for
/// its whole walk, a depth limit, iterative): an element shared by two parents appears once, a
/// cycle ends.
///
/// Threads and ownership: immutable (a change gives a new model, which shares nothing mutable with
/// the old one); held by shared pointers of the session, of undo and of snapshots; read by any
/// thread. It owns its objects as PDFObject values and holds no pointer into the document.
class PDF4QTLIBCORESHARED_EXPORT PDFContentStructureModel
{
public:
    /// Limits (zadani_overeni.md 6.2)
    static constexpr int MAXIMUM_DEPTH = 256;                           ///< Of the elements
    static constexpr int MAXIMUM_NUMBER_TREE_DEPTH = 32;                ///< Of /ParentTree
    static constexpr PDFInteger MAXIMUM_MARKED_CONTENT_ID = 2147483647; ///< An MCID outside of 0 ... this is a reading issue

    PDFContentStructureModel() = default;

    /// Reads the structure of a document. A document without /StructTreeRoot gives an empty
    /// model (isEmpty), which is valid.
    /// \param document The document
    /// \param control Cancellation, may be nullptr (a canceled read returns nullptr)
    static PDFContentStructureModelPointer read(const PDFDocument* document, const PDFOperationControl* control);

    /// The document has no structure tree
    bool isEmpty() const;

    /// The elements; the element 0 is the structure tree root, when the model is not empty
    const std::vector<PDFContentStructureElement>& getElements() const;

    /// The element of an identifier, nullptr when there is none
    const PDFContentStructureElement* getElement(PDFContentStructureElementId id) const;

    /// The parent tree: key (/StructParents, /StructParent) -> item
    const std::map<PDFInteger, PDFContentParentTreeItem>& getParentTree() const;

    /// /ParentTreeNextKey, or one above the largest key, when it is missing or too small; also above every
    /// /StructParents of a page object and /StructParent of an annotation of a page (stage E5: a page, which gets a
    /// key, never takes one another object of the document carries - also in a document without a structure tree,
    /// whose pages kept their keys)
    PDFInteger getNextParentTreeKey() const;

    /// The element of marked content: ParentTree[structuralParentKey][mcid]; -1, when the key or
    /// the MCID is not there or the item is null. The index is the MCID itself, nulls included.
    PDFContentStructureElementId getElementOfMarkedContent(PDFInteger structuralParentKey, PDFInteger mcid) const;

    /// The MCIDs of a page key in use: by the parent tree array (also its null items count as
    /// used indices up to its length) - a new MCID is above all of them and above \p usedInContent
    PDFInteger allocateMarkedContentId(PDFInteger structuralParentKey, PDFInteger largestUsedInContent) const;

    /// Problems of the reading (duplicate or invalid MCIDs, cycles cut, limits): texts for the GUI
    const std::vector<QString>& getIssues() const;

    /// The reading order of a page: its MCIDs in the order of the structure tree (depth first)
    std::vector<PDFInteger> getReadingOrder(PDFInteger structuralParentKey) const;

    // ---- consistency (zadani_jadro.md 4.12, table "Konzistence od E0") ----

    /// The content of a sequence is deleted.
    /// \param structuralParentKey The key of the page
    /// \param mcid The sequence
    /// \param isSequenceEmptyAfterwards No content stays in the sequence
    PDFContentStructureChange getChangeForDelete(PDFInteger structuralParentKey, PDFInteger mcid, bool isSequenceEmptyAfterwards) const;

    /// A node is moved out of its sequence by a drag in the tree (it becomes untagged); in the
    /// middle of the sequence the sequence is split
    PDFContentStructureChange getChangeForMoveOut(PDFInteger structuralParentKey, PDFInteger mcid, bool isOnlyContent, bool isInMiddle, PDFInteger largestUsedInContent) const;

    /// An order or alignment command moves a node of a sequence: the tag stays (the only content
    /// moves with its wrap, otherwise the sequence is split and the node gets a new MCID of the
    /// same element)
    PDFContentStructureChange getChangeForReorder(PDFInteger structuralParentKey, PDFInteger mcid, bool isOnlyContent, PDFInteger largestUsedInContent) const;

    /// The model after the changes, applied in their order (the original is not touched): one
    /// new model for all changes of a command (Clear Page changes every sequence of a page), so
    /// the model is copied once
    PDFContentStructureModelPointer applied(const std::vector<PDFContentStructureChange>& changes) const;

    /// The model after the changes, as applied(changes); \p difference (may be nullptr) gets
    /// what the changes touched, before and after, so that an undo step keeps the difference and
    /// not the two models (zadani_jadro.md 4.5).
    PDFContentStructureModelPointer applied(const std::vector<PDFContentStructureChange>& changes, PDFContentStructureDifference* difference) const;

    /// The model before the changes of \p difference, made from this model, which is the model
    /// after them (or a model equal to it in the parts the difference does not hold). The result
    /// is equal to the model before (isEqual), isModified and the foreign children included.
    /// \returns nullptr, when the difference cannot be of this model (another count of elements)
    PDFContentStructureModelPointer reverted(const PDFContentStructureDifference& difference) const;

    /// The model after the changes of \p difference, made from this model, which is the model
    /// before them (redo without the changes; the same as applied of the changes).
    /// \returns nullptr, when the difference cannot be of this model (another count of elements)
    PDFContentStructureModelPointer reapplied(const PDFContentStructureDifference& difference) const;

    /// The two models are equal in everything the queries, the consistency functions and the
    /// writer read (the elements, the parent tree, the foreign children and items, the irregular
    /// content, the identifiers in use, isModified, the issues and the source fingerprint)
    bool isEqual(const PDFContentStructureModel& other) const;

    /// This model without the changes of the tagged content of some keys (a page, which the
    /// writer leaves out): the difference of \p original and this model is taken apart. The items
    /// of the parent tree of the keys, and every element, whose changed children are all marked
    /// content of the keys, are as in \p original; every other change stays. An element with
    /// changed children of the keys and of other keys (a paragraph across a page break) is taken
    /// apart child by child: the removed children of the keys come back at their places, the
    /// parts of splits of the keys go, the changes of the other keys stay, in the order of /K.
    /// \param original The model read from the document now (the same source fingerprint)
    /// \param structuralParentKeys The keys (/StructParents) of the contents, which are not written
    /// \param[out] errorText Why the changes cannot be separated (may be nullptr)
    /// \returns nullptr, when they cannot: an element with changes of one of the keys has a
    ///          change, whose content is not known (a child without a known page, a changed entry
    ///          of the element), foreign children together with changes of another key, or a part
    ///          of a split of another key, whose place among the children of the keys is not known
    ///          (its original was removed, and children of the keys lie between the children it
    ///          can come from); or the two models have another count of elements
    PDFContentStructureModelPointer withoutChangesOfKeys(const PDFContentStructureModel& original, const std::set<PDFInteger>& structuralParentKeys, QString* errorText) const;

    /// Something differs from the document the model was read from
    bool isModified() const;

    /// The number of this version of the model: every model made by the default constructor,
    /// read, applied (also of changes, which change nothing) or withoutChangesOfKeys (when it
    /// leaves something out) gets a new number (unique in the process, never 0); reverted and
    /// reapplied give the model they make the number of the version it reproduces
    /// (PDFContentStructureDifference::getVersionBefore / getVersionAfter), a copy keeps the
    /// number. Two models with the same number have the same content, also when they are two
    /// objects: a command tells by it, whether the model is the one it was applied to (as by
    /// PDFContentContainer::getVersion). isEqual does not compare it.
    quint64 getVersion() const { return m_version; }

    /// A hash of everything read() took from the document (the value of /StructTreeRoot of the
    /// catalog, the objects of the elements and of the items of /K, the nodes and values of
    /// /ParentTree, /StructParents of the pages and streams named by the children). It is kept
    /// unchanged by applied, reverted and reapplied: the writer compares it with
    /// computeSourceFingerprint of the document it writes into, so a model read from another
    /// state of the document is refused, also in its modified parts.
    const QByteArray& getSourceFingerprint() const;

    /// The fingerprint read() would give the model of \p document now. A bounded walk with one
    /// visited set (the depth limits of the reading, PDFObjectWalk::DEFAULT_MAXIMUM_NODES objects).
    /// \param document The document (nullptr: the fingerprint of a model without a document)
    /// \param control Cancellation, may be nullptr (a canceled computation returns an empty array)
    static QByteArray computeSourceFingerprint(const PDFDocument* document, const PDFOperationControl* control);

    // ---- Stage E5: the structure commands (the contracts: pdfcontentcommands_structure.h) ----
    //
    // The skeleton of the stage declares these functions; their bodies in pdfcontentstructure.cpp are placeholders,
    // which package P51 replaces: applied with an error text refuses every list with an action of stage E5 ("The
    // tags of the document cannot be changed in this version."), the queries answer "nothing" as written at each.

    /// Limits of stage E5 (zadani_overeni.md 6.2)
    static constexpr int MAXIMUM_TYPE_LENGTH = 127;             ///< Bytes of a structure type (/S) the editor writes: the limit of a name of PDF 1.7 (PDF Reference 1.7, Appendix C; ISO 32000-2 names no limit, the readers of older files still have it)
    static constexpr int MAXIMUM_TEXT_LENGTH = 65536;           ///< Characters of /T, /Alt, /ActualText, /E, /Lang (PDFContentJson::MAXIMUM_TEXT_LENGTH)
    static constexpr PDFInteger MAXIMUM_SPAN = 1000;            ///< /RowSpan and /ColSpan: 1 ... this
    static constexpr size_t MAXIMUM_HEADERS = 1000;             ///< Items of /Headers of one cell
    static constexpr size_t MAXIMUM_ATTRIBUTE_OBJECTS = 1000;   ///< Items of /A and of /C of one element and of one class, which are read
    static constexpr size_t MAXIMUM_TABLE_CELLS = 100000;       ///< Elements of one table, which getTableHeaderCells visits

    /// The model after the changes, as applied(changes, difference), for a list with the actions of stage E5: the
    /// changes are applied in their order (a removal of stage E0 before a later change of stage E5 is done before it),
    /// and the list is refused as a whole, when one of them cannot be applied - an element, which does not exist or
    /// is removed, a place out of range, a move of an element into itself or below itself, an element deeper than
    /// MAXIMUM_DEPTH, a content an element owns already, an incomplete model (a limit stopped its reading), a limit
    /// above. The actions of stage E0 keep what applied(changes, difference) does with them.
    /// \param[out] difference What the changes touched (may be nullptr); the new and the removed elements are in it,
    ///             so reverted gives a model with the old number of elements and reapplied the new one
    /// \param[out] errorText The translated reason of a refusal (never nullptr)
    /// \returns nullptr with \p errorText, when the list is refused; the model is not touched then
    PDFContentStructureModelPointer applied(const std::vector<PDFContentStructureChange>& changes, PDFContentStructureDifference* difference, QString* errorText) const;

    /// No limit stopped the reading of the model and /StructTreeRoot of the catalog is readable: its structure can be
    /// changed by the structure commands. An incomplete model refuses every change (what would be written would lose
    /// the part, which was not read). A model, whose /StructTreeRoot is present and no dictionary (a reference to
    /// nothing), is empty and not complete for the structure commands only: the commands of stage E0 treat it as a
    /// document without tags (as before stage E5).
    bool isComplete() const { return m_isComplete && !m_isRootUnreadable; }

    /// The marked content is a regular content item: one element lists it once and the parent tree names that
    /// element. False for a content, which no element owns, for one the items of /K and the parent tree disagree
    /// about, and for every content of a key, which more than one page carries (it can be neither retagged nor
    /// split).
    bool isContentRegular(PDFInteger structuralParentKey, PDFInteger mcid) const;

    /// /StructParents of a page: of a page with content items in the model, or of a page, which got its key by
    /// AssignKey; -1 for any other object (the container of a loaded page knows its key itself:
    /// PDFContentContainer::getStructuralParentKey)
    PDFInteger getStructuralParentKey(PDFObjectReference page) const;

    /// The pages, which got their key by AssignKey (the writer gives each its /StructParents): page -> key
    const std::map<PDFObjectReference, PDFInteger>& getAssignedKeys() const { return m_assignedKeys; }

    /// The element of an element identifier (/ID); -1, when no element of the model has it. The first element in
    /// the order of the model wins for an identifier used twice (a damaged document).
    PDFContentStructureElementId getElementByIdentifier(const QByteArray& identifier) const;

    /// The table attributes in effect of an element (contract 5 of pdfcontentcommands_structure.h): from /A (a
    /// dictionary, a stream or an array with revision numbers) and from the classes of /C through /ClassMap; an
    /// element, which is no cell, has isCell false and the defaults. The placeholder answers the defaults.
    PDFContentTableAttributes getTableAttributes(PDFContentStructureElementId element) const;

    /// The header cells of a table for the choice of /Headers: the elements below \p table, whose standard type is
    /// TH and whose nearest ancestor of the standard type Table is \p table, in the order of the tree (depth
    /// first). Bounded by MAXIMUM_TABLE_CELLS visited elements and MAXIMUM_DEPTH. Empty for an element, which is no
    /// table. The placeholder answers none.
    std::vector<PDFContentStructureElementId> getTableHeaderCells(PDFContentStructureElementId table) const;

    /// The numbers of the elements, which the editor has added (no object of the document, not removed; the root
    /// is not counted) and which it has removed (an object of the document, removed) - the fact Structure of a run
    std::pair<PDFInteger, PDFInteger> getAddedAndRemovedElementCounts() const;

    /// The name of an element in a script and in the listing (contract 11, pdfcontentcommands_structure.h): "root"
    /// for the structure tree root (the element 0); "tag:<object number>" for an element of the document
    /// ("tag:<object number>:<generation>" for a generation other than 0) - stable across a reload of the same
    /// document; "tag:new<k>" for an element the editor has added, k = 1, 2 ... in the order they were added
    /// (the elements without an object of the document, the root aside, counted by their identifiers; a removed
    /// one keeps its number). An empty text for an identifier, which names no element.
    QString getElementText(PDFContentStructureElementId element) const;

    /// The element a text of getElementText names; -1 for a text, which names none (also a removed element). A
    /// name of an object, which more elements of a hostile model share, gives the one with the least identifier.
    PDFContentStructureElementId parseElementText(const QString& text) const;

    /// getElementText, parseElementText and getElementByIdentifier answer from indexes of the model (the objects,
    /// the elements without an object, the /ID of the elements), which the first of them builds - one pass over the
    /// elements per model (the model is immutable; a copy, which an edit makes, starts without them). A test seam:
    /// the number of the elements all such passes of the process have visited so far (a row compares two values).
    static quint64 getIndexedElementCount();

    /// A name the editor writes as a structure type (/S, the tag of a BDC operator) or as the type or the subtype of
    /// an artifact: 1 ... MAXIMUM_TYPE_LENGTH bytes, each a regular character of ISO 32000-2, 7.2.3 in the printable
    /// range of ASCII (0x21 ... 0x7E without the delimiters ( ) < > [ ] { } / % and without the number sign, which
    /// begins an escape of a name, 7.3.5) - a name, which every reader and writer of a content stream reads the same
    /// way.
    static bool isValidTypeName(const QByteArray& name);

    /// The table attributes of the elements were read whole (a document with more attribute objects than the
    /// reading stores has them in part: the table attributes of its elements cannot be changed)
    bool isAttributesComplete() const { return m_isAttributesComplete; }

private:
    friend class PDFContentStructureModelHelper;    ///< Reading and the changes (pdfcontentstructure.cpp)
    friend class PDFStructureTreeWriterHelper;      ///< Writing (pdfstructuretreewriter.cpp)
    friend class PDFContentStructureDifference;     ///< Its states hold the private parts of the model

    /// An item of /K the model does not read as a child (null, a wrong type, a direct structure
    /// element dictionary, a marked content or object reference with other keys than those of
    /// ISO 32000-2 Tables 357 and 358, a reference the walk refused: an element of another
    /// parent, a cycle, the depth limit). It is written back unchanged at its place, unless it
    /// names exactly one marked content of a page (a marked-content reference with other keys or
    /// a direct structure element dictionary, whose /K is one marked content): when the last
    /// content of that sequence is deleted, the reference is removed and the direct element loses
    /// its /K (as an element of the model loses its child).
    struct ForeignChild
    {
        size_t position = 0;        ///< Number of the children of the element in front of it
        PDFObject object;           ///< The item as it is
        PDFInteger key = -1;        ///< The key of the marked content the item names exactly, -1 for none
        PDFInteger mcid = -1;       ///< Its marked content identifier
        bool isElement = false;     ///< A direct structure element dictionary (not a marked-content reference)
    };

    /// A page or a content stream and a marked content identifier
    using ContentKey = std::pair<PDFInteger, PDFInteger>;

    /// A new number of a version (one counter of the process: models are read by workers too)
    static quint64 allocateVersion();

    /// The indexes of the names of the elements (getIndexedElementCount), built at the first question under the mutex
    /// (a model is read by any thread). A copy of the holder is empty: a copy of the model is made to be changed.
    class IdentifierIndexHolder
    {
    public:
        IdentifierIndexHolder() = default;
        IdentifierIndexHolder(const IdentifierIndexHolder&) { }
        IdentifierIndexHolder& operator=(const IdentifierIndexHolder&)
        {
            std::lock_guard<std::mutex> lock(mutex);
            index.reset();
            return *this;
        }

        std::mutex mutex;
        std::shared_ptr<const PDFContentStructureIdentifierIndex> index;
    };

    /// The indexes of the names of the elements (built at the first call)
    std::shared_ptr<const PDFContentStructureIdentifierIndex> getIdentifierIndex() const;

    quint64 m_version = allocateVersion();
    std::vector<PDFContentStructureElement> m_elements;
    std::map<PDFInteger, PDFContentParentTreeItem> m_parentTree;
    PDFInteger m_nextParentTreeKey = 0;
    std::vector<QString> m_issues;
    PDFObjectReference m_structureTreeRoot;
    bool m_isModified = false;

    /// No limit stopped the reading of the elements or of the parent tree. An incomplete
    /// model refuses the changes of the structure: what it writes would lose the unread part.
    bool m_isComplete = true;

    /// Stage E5: /StructParents of every page object of the document (one pass over the page dictionaries at the
    /// reading, also without /StructTreeRoot; Table 359): page -> key. Never changed by an edit.
    std::map<PDFObjectReference, PDFInteger> m_pageKeys;

    /// Stage E5: the keys, which more than one page object carries as /StructParents (a damaged or page-duplicated
    /// document): the parent tree cannot tell, whose content its array lists. The content of such a key is not
    /// regular (isContentRegular), a split of it is refused, the removal of its sequence changes nothing in the model
    /// (an edit on one page never changes the items of the elements of another page), and no content is attached to
    /// it. Never changed by an edit.
    std::set<PDFInteger> m_sharedKeys;

    /// Stage E5: the namespace dictionaries of the document (/Namespaces of the root, and those /NS of an element or
    /// /RoleMapNS name): reference -> what the model reads of it (14.7.4.2). Never changed by an edit.
    std::map<PDFObjectReference, PDFContentStructureNamespace> m_namespaces;

    /// Stage E5: the first indirect namespace dictionary of /Namespaces, whose name is the standard structure namespace
    /// of PDF 2.0 - a new element of a type only PDF 2.0 defines names it by /NS; not valid: the writer creates one
    /// (PDFContentStructureElement::hasNewNamespace). Never changed by an edit.
    PDFObjectReference m_namespace2;

    /// Stage E5: the keys of /IDTree of the document with the prefix of the identifiers the editor gives header cells
    /// ("pdf4qt-th-"): a new identifier never takes one of them. Never changed by an edit.
    std::set<QByteArray> m_reservedIdentifiers;

    /// Stage E5: the largest key the pages carry as /StructParents and their annotations as /StructParent (-1: none);
    /// getNextParentTreeKey is above it. Never changed by an edit.
    PDFInteger m_largestUsedKey = -1;

    /// Stage E5: /StructTreeRoot of the catalog is present and is no dictionary. The model is empty; the edits of the
    /// structure commands are refused (a first tagging would replace what is there), the consistency rules of stage
    /// E0 work on it as on a document without tags (m_isComplete stays true for them).
    bool m_isRootUnreadable = false;

    /// Element -> its foreign children, in the order of /K
    std::map<PDFContentStructureElementId, std::vector<ForeignChild>> m_foreignChildren;

    /// The elements, whose /K was one object and not an array (written back the same way,
    /// while they have one child)
    std::set<PDFContentStructureElementId> m_singleChildElements;

    /// (key, index) of the items of the arrays of the parent tree, which are neither null nor
    /// an element of the model: -1 in PDFContentParentTreeItem::elements, written back from raw
    std::set<ContentKey> m_foreignParentTreeItems;

    /// A page or a content stream named by a child -> its /StructParents
    std::map<PDFObjectReference, PDFInteger> m_structuralParentKeys;

    /// (key, MCID), whose items in /K do not agree with the parent tree (a child of more
    /// elements, of another element than the parent tree says, or twice in one element; an item
    /// of the parent tree, whose element does not list it; a foreign child names it). Its
    /// deletion removes it from every element; it cannot be split (it cannot be tagged anew).
    std::set<ContentKey> m_irregularContent;

    /// Key -> the largest MCID a child of an element names for it
    std::map<PDFInteger, PDFInteger> m_largestChildContentId;

    /// computeSourceFingerprint of the document at the reading
    QByteArray m_sourceFingerprint;

    /// Stage E5: a page, which got its /StructParents by AssignKey -> the key (a part of the undo state: package
    /// P51 adds it to PDFContentStructureDifference and to isEqual)
    std::map<PDFObjectReference, PDFInteger> m_assignedKeys;

    /// Stage E5: /RoleMap of the root as it was read (a type -> the type it is mapped to; 14.7.3): the standard type
    /// of a new element and of an element, whose type is changed. Never changed by an edit.
    std::map<QByteArray, QByteArray> m_roleMap;

    /// Stage E5: /ClassMap of the root (the dictionary itself, 14.7.6.2); null for none. Never changed by an edit.
    PDFObject m_classMap;

    /// Stage E5: the objects of the document, which the attributes of the elements name by a reference and the table
    /// attributes need (the model holds no pointer into the document): an array of /A, of /C or of a class, an
    /// attribute object of the owner Table (a stream as its dictionary), and the values of its keys O, Scope, RowSpan,
    /// ColSpan, Headers and the items of Headers, when they are references. A reference, which is not here, names
    /// something the editor does not read (an attribute object of another owner): it is kept as it is. Never changed
    /// by an edit (a changed attribute object is written as a direct object of /A of its element).
    std::map<PDFObjectReference, PDFObject> m_attributeObjects;

    /// Stage E5: no limit stopped the reading of the attribute objects
    bool m_isAttributesComplete = true;

    /// Stage E5: a list with an action of stage E5 (a structure command) has changed the model. The writer then sets
    /// /Marked of /MarkInfo (pdfstructuretreewriter.h, contract 6); a model changed only by the consistency rules of
    /// stage E0 leaves /MarkInfo alone. A part of the undo state and of isEqual.
    bool m_isEdited = false;

    /// Stage E5: the indexes of the names of the elements (getIdentifierIndex); not a part of the content of the model
    mutable IdentifierIndexHolder m_identifierIndex;
};

/// What PDFContentStructureModel::applied changed: the parts of the model the changes touched,
/// as they were before and as they are after them (an element with its children and foreign
/// children, an item of the parent tree, the membership of a marked content in the private sets,
/// the largest identifier of a key, the flag isModified). Its size is proportional to the touched
/// elements and items of the parent tree, not to the model; a change, which changes nothing,
/// gives an empty difference.
///
/// Threads and ownership: a plain value owned by the caller (a command of the undo stack); copied
/// freely, also between threads. It holds no pointer into a model or a document.
class PDF4QTLIBCORESHARED_EXPORT PDFContentStructureDifference
{
public:
    /// The changes changed nothing in the model
    bool isEmpty() const;

    /// Number of the elements the changes touched (with their foreign children)
    size_t getElementCount() const;

    /// Number of the items of the parent tree the changes touched
    size_t getParentTreeItemCount() const;

    /// The numbers of the versions of the models before and after the changes
    /// (PDFContentStructureModel::getVersion; 0 for a difference, which applied did not make)
    quint64 getVersionBefore() const { return m_versionBefore; }
    quint64 getVersionAfter() const { return m_versionAfter; }

private:
    friend class PDFContentStructureModel;
    friend class PDFContentStructureModelHelper;

    using ContentKey = PDFContentStructureModel::ContentKey;
    using ForeignChildren = std::vector<PDFContentStructureModel::ForeignChild>;

    /// An element and its foreign children (std::nullopt: the element does not exist, it has no
    /// foreign children)
    struct ElementState
    {
        std::optional<PDFContentStructureElement> element;
        std::optional<ForeignChildren> foreignChildren;
    };

    /// The touched parts of one model
    struct State
    {
        size_t elementCount = 0;
        std::map<PDFContentStructureElementId, ElementState> elements;
        std::map<PDFInteger, std::optional<PDFContentParentTreeItem>> parentTree;   ///< std::nullopt: no item
        std::set<ContentKey> foreignParentTreeItems;    ///< Those of m_touchedContents, which are in the set of the model
        std::set<ContentKey> irregularContent;          ///< Those of m_touchedContents, which are in the set of the model
        std::map<PDFInteger, std::optional<PDFInteger>> largestChildContentId;      ///< std::nullopt: no entry
        std::map<PDFObjectReference, std::optional<PDFInteger>> structuralParentKeys;   ///< Stage E5: the keys of the pages, which differ (std::nullopt: no entry)
        std::map<PDFObjectReference, std::optional<PDFInteger>> assignedKeys;           ///< Stage E5: the same of the keys given by AssignKey
        PDFInteger nextParentTreeKey = 0;
        bool isModified = false;
        bool isEdited = false;      ///< Stage E5: PDFContentStructureModel::m_isEdited
    };

    State m_before;
    State m_after;
    std::set<ContentKey> m_touchedContents;     ///< (key, MCID), whose membership in a private set differs
    quint64 m_versionBefore = 0;
    quint64 m_versionAfter = 0;
};

}   // namespace pdf

#endif // PDFCONTENTSTRUCTURE_H
