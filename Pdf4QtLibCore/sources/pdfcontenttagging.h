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

#ifndef PDFCONTENTTAGGING_H
#define PDFCONTENTTAGGING_H

#include "pdfcontentnode.h"
#include "pdfcontentstructure.h"
#include "pdfglobal.h"

#include <QByteArray>

#include <memory>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFOperationControl;

// Edit Content, stage E5 (tagging), package P51 (the skeleton K5 wrote the declarations and bodies, which answer
// "not tagged" / an empty page). Plan: zadani_jadro.md 4.12; zadani_gui.md 4.18, 4.19; zadani.md 2.9. What the
// structure is for ONE container of content: the tag of a node, and the three lists the tab Structure, the cards and
// the numbers of the reading order show. It is the ONE definition of them (as "the objects of a layer" of
// pdfcontentlayers.h is for the layers): the counts of the rows Artifacts and Not tagged, the list "Content of the
// tag", the outline on the canvas, Select on Page and the numbers all come from here.
//
// =====================================================================================================================
// CONTRACT 7 - THE TAG OF A NODE, THE CONTENT OF A PAGE FOR THE STRUCTURE, THE READING ORDER
// =====================================================================================================================
//
// In: an immutable container (PDFContentContainerPointer of the session - a page; for a form or a pattern cell the
// answer is "everything not tagged, isPage false", see "Not a page") and an immutable structure model (may be nullptr:
// the document has no structure or it is not loaded - then nothing is tagged by an element, artifacts are still
// artifacts). Both are values, which never change: any thread (the job of the tab Structure calls classify so).
//
// An OBJECT is what pdfcontentlayers.h calls a painting node: a Path with a painting operator other than n, a
// TextObject, an Image (also an inline image), a Shading, a use of a form. Nothing else is an object (a group, a
// marked content, a state run, a clipping path, an Opaque node, a TextShow).
//
// The tag of a node (getTagOfNode): the NEAREST ancestor-or-self of the node, which is a marked content and
//   (a) has the tag Artifact (PDFContentNode::Data::isArtifact; ISO 32000-2:2017, 14.8.2.2.2, the first method), or
//   (b) has an MCID (Data::mcid has a value; 14.7.5.2, a marked-content sequence as a content item),
// decides - the nearest, because 14.7.5.1.1 lets no structural sequence nest in another one, and an artifact inside
// of a tagged sequence (a line number inside of a paragraph) is no real content of it. Climb bounded by
// PDFContentContainer::MAXIMUM_DEPTH.
//   (a) -> Kind::Artifact, with /Type and /Subtype of its property list (names; empty, when it has none or no list;
//          a property list named in /Properties is resolved by the builder into Data::properties already).
//   (b) -> the element E = model->getElementOfMarkedContent(container key, mcid):
//            E >= 0 and model->isContentRegular(key, mcid) -> Kind::Tagged, element E;
//            else                                          -> Kind::NotTagged with isOrphan true (an MCID, which the
//                                                             /ParentTree gives no element, or gives two: 14.7.5.4;
//                                                             a sequence nobody owns is not tagged for the editor;
//                                                             TagContent gives it a new MCID, contract 2).
//   neither -> Kind::NotTagged (14.8.2.2.2: "Any content that is not included in the structure tree is an artifact
//          even when not enclosed in a marked-content sequence" - the editor still shows it apart, as content the
//          author has not decided about; the row "Not tagged").
// A TextObject, which is not inside of (a) or (b) itself, but holds marked contents of (a) / (b) between BT and ET
// (14.6.1 allows it), is ONE object with the tag of each of its shows: it is listed once in every list one of its
// TextShows belongs to (so the sum of the three counts can exceed the number of objects of the page - by such text
// objects only), and getTagOfNode of the text object itself answers by its FIRST show in content order.
//
// The content of a page for the structure (classify -> PDFContentTaggedPage, immutable):
//   items       the READING ORDER of the page: one item per ELEMENT, which has at least one regular sequence in this
//               container, ordered by the position of its first such MCID in model->getReadingOrder(key) (the
//               depth-first walk of the structure tree, 14.8.2.5.1: "Logical content order ... shall be defined by a
//               depth-first traversal of the document's logical structure hierarchy"; the children of an element in
//               the order of /K). number = 1, 2, 3 ... in that order. An item holds the sequences of the element in
//               this container (the marked content nodes, in the order of getReadingOrder) and its objects (in the
//               order of the content, each once). An element with content on more pages has an item on each of them
//               with the sequences of that page only; an element without content on the page has no item (its
//               descendants may have). An MCID of getReadingOrder, which the content does not have, is skipped (no
//               number is left out: the numbers are consecutive).
//               Why an element and not a sequence: a drag of a number onto another number is MoveTag of an ELEMENT
//               (the decision of the coordinator of 2026-12-07; contract 10) - a number per sequence would move
//               two numbers by one drag.
//   artifacts   the marked contents of (a), which have at least one object, in the order of the content, each with
//               its type, subtype and objects. Artifacts have NO number and are no part of the reading order.
//   notTagged   the objects of Kind::NotTagged in the order of the content (orphans among them). No number.
//   isComplete  false: a bound below was reached; the lists hold what was found until then and the GUI says so (the
//               counts are then "at least").
// What a list does NOT hold: nodes of a locked or hidden layer are held all the same (the core knows no lock; the
// GUI filters what it selects by PDFAppEditContentContext::getChangeableSelection).
//
// The content of an element (getNodesOfElement): the objects of the sequences of the element in this container;
// with withDescendants also those of every element below it (one visited set, depth PDFContentStructureModel::
// MAXIMUM_DEPTH - a /K, which is a cycle, ends at the visited element). It is what the canvas outlines for a selected
// tag and what Select on Page selects (the decision of the coordinator: the element AND its descendants).
// getNodesOfElements answers the same for a set of elements (several selected tags) by ONE walk of the container -
// the union, in the order of the content, each object once; getContainerWalkCount counts the walks for a test.
//
// Not a page: a structural sequence may be in a form XObject only under the rules of 14.7.5.2 (the form painted
// once, its own /StructParents); the editor tags the content of a PAGE only (contract 2) - for a form or a pattern
// cell classify gives isPage false, every object notTagged, no item (existing marks inside of a form are kept and not
// interpreted). The key of a page is PDFContentContainer::getStructuralParentKey(); a page without /StructParents
// (key -1) has no tagged content, artifacts are found all the same.
//
// Bounds: one walk of the tree of the container with an explicit stack (the depth is bounded by the builder:
// PDFContentContainer::MAXIMUM_DEPTH; the nodes by the container itself); the entries of all lists together by
// PDFContentTaggedPage::MAXIMUM_LISTED_OBJECTS (isComplete false beyond); a control cancels (nullptr).
// PDFContentTagging::MAXIMUM_DIRECT_NODES: a container with more nodes is not classified in the thread of the
// session by classifyLoaded (nullptr) - the GUI classifies it in its job (the same rule and number as
// PDFContentLayers::MAXIMUM_DIRECT_COUNT_NODES).
// Threads and ownership: static functions over immutable values; classify and getNodesOfElement in any thread;
// classifyLoaded and getTagOfNode(session ...) in the thread of the session. The result is immutable and shared
// (PDFContentTaggedPagePointer); it holds no pointer into the container or the model, only ids, and names the versions
// it was computed from (containerVersion, structureVersion) - the answer holds while both are the same.
// Undo: nothing to take back - a pure reading.
//
// Test rows (UnitTestsContentStructure, P51; content given as a stream, the expected lists by hand):
//   tagOfNodePlain            "0 0 1 1 re f": NotTagged, isOrphan false, sequence not valid.
//   tagOfNodeSequence         "/P << /MCID 0 >> BDC 0 0 1 1 re f EMC", ParentTree[key][0] = element 2: Tagged, element 2,
//                             mcid 0, sequence = the marked content.
//   tagOfNodeNearest          "/P << /MCID 0 >> BDC /Artifact BMC 0 0 1 1 re f EMC 2 0 1 1 re f EMC": the first path
//                             Artifact, the second Tagged (the nearest decides).
//   tagOfNodeInsideGroup      "/P << /MCID 0 >> BDC q 0 0 1 1 re f Q EMC": the path Tagged (the climb passes the group).
//   tagOfNodeOrphan           an MCID 5 without an entry of the parent tree: NotTagged, isOrphan true, mcid 5.
//   tagOfNodeDuplicate        the MCID 0 twice in the content (isContentRegular false): both NotTagged, isOrphan true.
//   tagOfArtifactTyped        "/Artifact << /Type /Pagination /Subtype /Footer >> BDC ... EMC": Artifact, type
//                             "Pagination", subtype "Footer"; "/Artifact BMC ... EMC": both empty.
//   tagOfArtifactNamedList    "/Artifact /PL0 BDC" with /Properties << /PL0 << /Type /Layout >> >>: type "Layout".
//   tagWithoutModel           model nullptr: a sequence with an MCID is NotTagged with isOrphan true, an artifact is
//                             an Artifact.
//   classifyOrder             content order MCID 1, MCID 0 (elements B, A), structure order A, B: items [A (number
//                             1), B (number 2)] - the order of the structure, not of the content.
//   classifyTwoSequences      the element A with MCID 0 and MCID 2, B with MCID 1 between them in the tree order A, B:
//                             items [A {0, 2}, B {1}], numbers 1, 2.
//   classifyNested            P (MCID 0) with a child Span (MCID 1): items [P, Span], numbers 1, 2.
//   classifyOtherPage         an element with content on the pages 1 and 2: the item of the page 1 holds only its
//                             sequence of the page 1.
//   classifyMissingMcid       getReadingOrder has the MCID 3, the content does not: no item for it, the numbers stay
//                             consecutive.
//   classifyArtifactsAndRest  two artifacts and one bare path: artifacts 2 (content order), notTagged 1, items 0.
//   classifyEmptyArtifact     "/Artifact BMC EMC": not listed (no object).
//   classifyTextObjectMixed   "BT /P << /MCID 0 >> BDC (a) Tj EMC (b) Tj ET": the text object in the item of the MCID
//                             0 AND in notTagged; getTagOfNode of the text object: Tagged (the first show).
//   classifyForm              the container of a form: isPage false, all objects notTagged, no item.
//   classifyBound             (with a lowered bound given to the helper, not with a giant page) isComplete false and
//                             exactly the bound of entries.
//   classifyCanceled          a canceled control: nullptr.
//   nodesOfElement            an element with a child element: without descendants its own objects, with them both;
//                             an element in a cycle of /K is visited once.
//   nodesOfElements           [paragraph, span, paragraph] with descendants: {a, b} in the order of the content, ONE
//                             walk of the container (getContainerWalkCount + 1); [span, div] without: {b}; an unknown
//                             element adds nothing; an empty set: nothing and no walk.
// Mutations to name in the report: "the nearest decides" turned into "the outermost decides" (tagOfNodeNearest); the
// order of the content instead of getReadingOrder (classifyOrder); isContentRegular not asked (tagOfNodeDuplicate).
// The visited set of getNodesOfElement(s) dropped is no mutation a row can kill: the walk does reach an element twice -
// when one given element lies below another given one -, but the visited set is also the result set, so without it
// only the cost changes (the subtree of such an element is walked again), never the result; a /K cycle or a second
// parent never reaches the walk (the reader and every edit keep one parent per element).

/// The tag of a node (contract 7)
struct PDFContentNodeTag
{
    enum class Kind
    {
        NotTagged,  ///< No element and no artifact
        Tagged,     ///< Inside of a regular marked-content sequence of an element
        Artifact    ///< Inside of a marked content of the tag Artifact
    };

    Kind kind = Kind::NotTagged;
    PDFContentNodeId sequence;                      ///< The marked content, which decides; not valid for a bare node
    PDFInteger mcid = -1;                           ///< Tagged, or NotTagged with isOrphan: the MCID of the sequence
    PDFContentStructureElementId element = -1;      ///< Tagged: the element of the model
    bool isOrphan = false;                          ///< NotTagged: the node is in a sequence with an MCID, which gives no (or no single) element
    QByteArray artifactType;                        ///< Artifact: /Type of the property list (empty: none)
    QByteArray artifactSubtype;                     ///< Artifact: /Subtype (empty: none)

    bool operator==(const PDFContentNodeTag&) const = default;
};

/// An item of the reading order of a page: an element with content on the page (contract 7)
struct PDFContentTaggedItem
{
    PDFInteger number = 0;                          ///< 1, 2, 3 ... in the reading order of the page
    PDFContentStructureElementId element = -1;
    std::vector<PDFContentNodeId> sequences;        ///< Its marked contents in this container, in the reading order
    std::vector<PDFInteger> mcids;                  ///< The MCID of each of sequences
    std::vector<PDFContentNodeId> objects;          ///< Its objects in the order of the content, each once
};

/// An artifact of a page (contract 7)
struct PDFContentTaggedArtifact
{
    PDFContentNodeId sequence;                      ///< The marked content of the tag Artifact
    QByteArray type;                                ///< /Type (empty: a generic artifact or none given)
    QByteArray subtype;                             ///< /Subtype (empty: none)
    std::vector<PDFContentNodeId> objects;          ///< Its objects in the order of the content
};

/// The content of one container for the structure (contract 7). Immutable; any thread.
struct PDF4QTLIBCORESHARED_EXPORT PDFContentTaggedPage
{
    /// The most entries of all the lists together; beyond it isComplete is false
    static constexpr size_t MAXIMUM_LISTED_OBJECTS = 1000000;

    PDFContentContainerKey container;
    quint64 containerVersion = 0;                   ///< PDFContentContainer::getVersion of the tree classified
    quint64 structureVersion = 0;                   ///< PDFContentStructureModel::getVersion of the model (0: none)
    bool isPage = false;                            ///< False: a form or a pattern cell (nothing is tagged there)
    PDFInteger structuralParentKey = -1;            ///< Of the page; -1: none
    std::vector<PDFContentTaggedItem> items;        ///< The reading order
    std::vector<PDFContentTaggedArtifact> artifacts;///< In the order of the content
    std::vector<PDFContentNodeId> notTagged;        ///< Objects, in the order of the content
    bool isComplete = true;

    /// The item of an element; nullptr, when the element has no content in the container
    const PDFContentTaggedItem* getItem(PDFContentStructureElementId element) const;

    /// The objects of all artifacts (the row Artifacts of the tab; Select on Page of the card Artifact), in the order
    /// of the content
    std::vector<PDFContentNodeId> getArtifactObjects() const;
};

using PDFContentTaggedPagePointer = std::shared_ptr<const PDFContentTaggedPage>;

/// The structure of the content of the loaded containers (contract 7 in the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentTagging
{
public:
    PDFContentTagging() = delete;

    /// A container with more nodes than this is never classified in the thread of the session (classifyLoaded
    /// returns nullptr; the GUI classifies it by classify in its job)
    static constexpr size_t MAXIMUM_DIRECT_NODES = 20000;

    /// The tag of a node of an immutable container; NotTagged for an unknown node and a null container.
    /// \param model The structure model (may be nullptr)
    static PDFContentNodeTag getTagOfNode(const PDFContentContainer* container, const PDFContentStructureModel* model, PDFContentNodeId node);

    /// Classifies an immutable container in ONE walk (any thread).
    /// \param container The container (PDFContentEditSession::getContainer)
    /// \param model The structure model (may be nullptr)
    /// \param control Cancellation (may be nullptr)
    /// \returns nullptr for a null container and for a cancellation
    static PDFContentTaggedPagePointer classify(PDFContentContainerPointer container, PDFContentStructureModelPointer model, const PDFOperationControl* control);

    /// classify with a lower bound of the lists: at most \p maximumListedObjects objects in all the lists together
    /// (never more than PDFContentTaggedPage::MAXIMUM_LISTED_OBJECTS); the walk ends at the first object beyond
    /// it and isComplete is false. A caller, which shows the beginning of a long page, asks so.
    static PDFContentTaggedPagePointer classify(PDFContentContainerPointer container,
                                                PDFContentStructureModelPointer model,
                                                const PDFOperationControl* control,
                                                size_t maximumListedObjects);

    /// classify of a loaded container with the structure model of the session, in the thread of the session.
    /// \returns nullptr for a container, which is not loaded, and for one with more than MAXIMUM_DIRECT_NODES nodes
    static PDFContentTaggedPagePointer classifyLoaded(const PDFContentEditSession* session, const PDFContentContainerKey& container);

    /// The objects of the sequences of an element in a container, in the order of the content, each once.
    /// \param withDescendants Also the objects of every element below it
    static std::vector<PDFContentNodeId> getNodesOfElement(const PDFContentContainer* container,
                                                           const PDFContentStructureModel* model,
                                                           PDFContentStructureElementId element,
                                                           bool withDescendants);

    /// The objects of the sequences of SEVERAL elements in a container (the union of getNodesOfElement of each), in
    /// the order of the content, each once - by ONE walk of the container for all of them. An element the model does
    /// not have (or has removed) adds nothing; an element given twice, or one below another given element, counts
    /// once. The walk of the elements below them has one visited set for all of them and the depth bound
    /// PDFContentStructureModel::MAXIMUM_DEPTH; its elements are bounded by the elements of the model.
    /// \param withDescendants Also the objects of every element below each of them
    static std::vector<PDFContentNodeId> getNodesOfElements(const PDFContentContainer* container,
                                                            const PDFContentStructureModel* model,
                                                            const std::vector<PDFContentStructureElementId>& elements,
                                                            bool withDescendants);

    /// The number of walks of a container (classify, getNodesOfElement, getNodesOfElements) made in this process
    /// so far, from any thread. A test seam: a row counts the walks an action costs (the difference of two calls).
    static quint64 getContainerWalkCount();
};

}   // namespace pdf

#endif // PDFCONTENTTAGGING_H
