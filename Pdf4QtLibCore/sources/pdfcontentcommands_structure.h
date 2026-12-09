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

#ifndef PDFCONTENTCOMMANDS_STRUCTURE_H
#define PDFCONTENTCOMMANDS_STRUCTURE_H

#include "pdfcontentcommands.h"
#include "pdfcontentstructure.h"
#include "pdfglobal.h"

#include <QByteArray>
#include <QCoreApplication>

#include <vector>

namespace pdf
{

// Edit Content, stage E5 (tagging), package P51. Plan: zadani_jadro.md 4.5 (the commands TagContent, Untag,
// MarkArtifact, AddTag, DeleteTag, MoveTag, SetTagProperties), 4.12; zadani.md 12.7, 12.8. A command file of the core
// over pdfcontentcommandengine.h. THE SKELETON K5 wrote the declarations, the contracts below and bodies, which
// create no command (every factory returns nullptr, no JSON type is registered); P51 writes the bodies.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON types
// are registered by the static registration of the .cpp. The standard: ISO 32000-2:2017 - every clause named below
// was read in the file.
//
// =====================================================================================================================
// CONTRACT 1 - A STRUCTURE COMMAND IN THE UNDO STACK
// =====================================================================================================================
//
//  - Every command of this file is a model command of the engine (PDFContentModelCommand, as the commands of the
//    layers of E4): created from values only, computed and applied in the thread of the session by
//    PDFContentEditSession::execute - WITHOUT a canvas, a selection, a widget or the GUI thread (zadani.md 12.7; the
//    rows scriptWithoutGui of the test program run every command from a JSON script in a session nobody shows).
//  - The structure model is read when the command needs it: PDFContentCommandWork::getStructure loads it in the
//    thread of the session (as a page command of E0 does for the consistency table); a model, which cannot be read,
//    refuses the command: "The tags of the document cannot be read." (A /StructTreeRoot, which is no dictionary,
//    refuses the commands of this file only: the commands of stage E0 treat such a document as one without tags.)
//  - The command changes the model ONLY by an ordered list of PDFContentStructureChange (the edits of stage E5:
//    CreateRoot, AddElement, RemoveElement, MoveElement, SetElementProperties, AttachContent, AssignKey; and those of
//    E0: RemoveSequence, SplitSequence ...), each given to PDFContentCommandWork::addStructureEdit in the order they
//    happen. A new element gets its number from PDFContentCommandWork::allocateStructureElementId (the numbers are
//    indices: the number of the elements + those added by this command before).
//  - The engine applies the list ONCE, in finish(): PDFContentStructureModel::applied(changes, &difference,
//    &errorText). A list, which cannot be applied (a change refused by the model: an element, which does not exist, a
//    cycle, a bound), refuses the WHOLE command with that text: no container is changed, the model stays the same
//    object, the counter of the node identifiers is set back (the row refusedEditLeavesEverything of K5).
//  - A command, which changes a page container AND the model (TagContent, Untag, MarkArtifact, DeleteTag with
//    content on loaded pages), does both in ONE step of the undo stack: the difference of each container and the
//    difference of the model are parts of one PDFContentModelCommand; PDFContentChange names the containers, the
//    nodes and isStructureChanged = true.
//  - Undo: the command keeps the PDFContentStructureDifference of its first apply and the differences of its
//    containers; undo is PDFContentStructureModel::reverted(difference), redo reapplied(difference) - the model is
//    never computed again. THE SAME as the layers of E4: a model command, never merged with its neighbor, the JSON
//    form, the change reported by PDFContentChange. WHAT DIFFERS: a layer command keeps both whole layers models
//    (they are small); a structure command keeps a difference (a model of 10^6 elements would otherwise be held
//    twice per step), and the versions of the model before and after are those of the difference
//    (getVersionBefore / getVersionAfter), so the views know, which model they show.
//  - The cost (zadani.md 12.7 asks to name it): applied copies the model once per command (the vector of the
//    elements) - O(elements) time for every structure command, whatever it changes. Accepted for this stage; a
//    script of very many structure commands over a very large structure is slow, not wrong (a finding for stage E6).
//  - What the writer gets: the snapshot of the session holds the model, when it is modified (PDFContentEditSnapshot::
//    structure); the document writer writes it in its step (5) by PDFStructureTreeWriter::write (contract 6,
//    pdfstructuretreewriter.h) after the content of the pages.
//  - Pages, which are not loaded: a structure command never loads a container and never needs the content of a page,
//    which is not loaded (contract 4 says what that means for DeleteTag).
//  - The facts of a run: the commands tell the session what they did (getMovedTags, getChangedTags,
//    getArtifactObjects below); the session counts over the applied commands, an undone command not (as
//    PDFContentEditSnapshot::objectsMovedToLayers of E4): PDFContentEditSnapshot::tagsMoved, tagsChanged,
//    objectsMarkedAsArtifacts; the added and removed tags are counted from the model
//    (PDFContentStructureModel::getAddedAndRemovedElementCounts). An element added in the session counts as added
//    only (not as moved or changed); one removed in the session as removed only.
//  - Bounds: PDFContentCommand::MAXIMUM_NODES_OF_COMMAND nodes and as many elements and as many edits of one command
//    (PDFContentCommandWork::addStructureEdit refuses the next one: "The change names more than ... object(s).");
//    the walks of the model by PDFContentStructureModel::MAXIMUM_DEPTH with one visited set.
//  Test rows (UnitTestsContentStructure): undoRedoTagContent (the content stream and the model after undo equal the
//  originals - PDFContentStructureModel::isEqual -, after redo those after the command), undoRedoEach (one row per
//  command), noMerge (two SetTagProperties of the same element are two steps), scriptWithoutGui (each of the seven
//  commands from JSON in a session without any view), refusedEditLeavesEverything, structureNotReadable (a document,
//  whose /StructTreeRoot is not a dictionary: the reading issue refuses the command with the text above).
//
// =====================================================================================================================
// CONTRACT 2 - TAG CONTENT (JSON "tag": "ids", and "tag": "<element>" [, "index": n] or "tagType": "<name>")
// =====================================================================================================================
//
//  - In: nodes (distinct, of ONE container, which is a loaded PAGE and not read-only), and either an existing
//    element of the model (createTagContent(nodes, element, position)) or the type of a NEW element
//    (createTagContent(nodes, type): 1 ... PDFContentStructureModel::MAXIMUM_TYPE_LENGTH bytes, a regular name).
//  - Written into the content stream (ISO 32000-2, 14.7.5.2; 14.6.2): "/<S> << /MCID n >> BDC ... EMC" with an
//    INLINE property list (14.6.2: allowed, when every value is a direct object - an integer is). <S> is /S of the
//    element AS WRITTEN, before /RoleMap (14.7.5.2: the tag "should be the same as the structure type of the
//    associated structure element" - the structure type of the element is its /S; a reader maps it by the same role
//    map). In the tree: a MarkedContent node with tag = <S>, mcid = n.
//  - The new MCID (14.7.5.2: "uniquely identifies the marked-content sequence within its content stream"):
//    PDFContentStructureModel::allocateMarkedContentId(key, largest) with largest = the largest MCID used in the
//    content of the page (PDFContentCommandWork::getLargestMarkedContentId) and, for a second sequence of the same
//    command, the largest allocated before; it is above every MCID of the content AND at least the length of the
//    array of the page in /ParentTree. Range 0 ... PDFContentStructureModel::MAXIMUM_MARKED_CONTENT_ID; none free:
//    refused "The page has no free number for a marked content."
//  - The child of the element (Table 355, /K; AttachContent): the integer n, when /Pg of the element is this page;
//    an element WITHOUT /Pg gets this page as its /Pg and the integer; else a marked-content reference
//    << /Type /MCR /Pg <page> /MCID n >> (Table 357; no /Stm: the sequence is in the content of the page).
//    ParentTree[k][n] = the element (14.7.5.4), the array of the page grown by nulls up to n.
//  - A page without /StructParents (Table 359): AssignKey with k = PDFContentStructureModel::getNextParentTreeKey()
//    before the first AttachContent; the container gets the key (PDFContentContainer::Data::structuralParentKey, by
//    the editor of the container), the writer writes /StructParents k into the page and /ParentTreeNextKey k + 1.
//    A page, whose key the session assigned by an earlier command, has it already (getStructuralParentKey(page)).
//    The next key is above every key in use - of the parent tree, /ParentTreeNextKey, /StructParents of every page
//    object and /StructParent of their annotations (one pass over the page dictionaries at the reading, also for a
//    document without /StructTreeRoot, whose pages kept their keys; 14.7.5.4: one key per page). AttachContent for a
//    key another page (or content stream) carries is refused; a key more pages carry makes their content not regular
//    (pdfcontentstructure.h, isContentRegular).
//  - A document without /StructTreeRoot (an empty model): CreateRoot, then AddElement of ONE element of the type
//    Document under the root (14.8.4.3, NOTE 1; "tag:new1"), then the element of the command under it. The writer
//    (contract 6) writes the root with /Type /StructTreeRoot, /K, /ParentTree, /ParentTreeNextKey (Table 354), and
//    /MarkInfo << /Marked true >> into the catalog (Table 353, 14.8.1), /Version /1.4 when the document is older
//    (7.7.2, Table 29: MarkInfo is PDF 1.4). An existing /MarkInfo with /Marked false: /Marked becomes true by the
//    first tagging command of the session, the other keys stay. A model with a root and without a Document
//    element is left as it is (the new element goes under the root).
//  - Where a NEW element is put (the plan leaves it open): by the content, so that the tree order follows the page -
//      (0) the first run in the MIDDLE of a regular sequence S of an element E (the nearest sequence above the run,
//          an artifact between them passed; content of S before and after the run): INSIDE E, right behind the
//          content item of S - the split puts the rest of S behind it, so /K of E is [first part, new element, rest]
//          and the depth-first order reads the page in its order (14.8.2.5.1; the decision of the coordinator for
//          R28-4). A run at the beginning or at the end of S is placed by (1);
//      (1) right AFTER the element E of the nearest regular sequence BEFORE the first run in the order of the
//          content of the page (as its next sibling, under the parent of E);
//      (2) else right BEFORE the element of the nearest regular sequence AFTER the last run;
//      (3) else (the page has no tagged content) among the children of the Document element (of the root, when
//          there is none): before the first child, whose first content in the depth-first order (one visited set,
//          depth MAXIMUM_DEPTH; every element is visited at most once) is on a later
//          page than this one, else behind the last child. A child without content is passed over.
//    "Regular": PDFContentStructureModel::isContentRegular. /Pg of the new element is the page.
//  - Where the content is put in an EXISTING element: at \p position among its children, when it is given (0 ...
//    their number); with -1: right after its last content item of this page, which stands before the first run in
//    the content, else right before its first content item of this page, which stands after it, else behind its
//    last child. More sequences of one command follow each other there in the order of the content.
//  - More nodes at once - the selection is normalized as AssignLayer does (pdfcontentcommands_layers.h, contract 5):
//    a node, whose ancestor is selected too, is dropped; per parent every maximal run of selected siblings (a state
//    run or a clipping path between two selected siblings belongs to the run) gets ONE sequence with its own MCID;
//    a selection, which is not adjacent or has more parents, is NOT refused - its runs become more content items of
//    the SAME element in the order of the content. Nothing is reordered (BDC ... EMC scope neither the graphics
//    state nor the clipping path). Two runs inside of ONE sequence: the second one stands in the rest, which the
//    split of the first one gave a new MCID of the same element; the command knows that MCID as regular (the same
//    holds for Untag and MarkArtifact).
//  - A run, which is ALL the content of its parent (state runs aside), where the parent is a marked content WITHOUT
//    an MCID, which is no artifact: the sequence goes OUTSIDE of that marked content (the run climbs to it, and on,
//    while the same holds) - so a layer wrapper of E4 and a /Span with /ActualText stay INSIDE of the tagged
//    sequence (8.11.3.2: "the optional content markers should be nested inside the other marked-content"; the same
//    answer AssignLayer gave). A run, which is only a part of such a marked content: of an OC wrapper - the wrapper
//    is split as AssignLayer splits it (PDFContentCommandWork::insertMarkedContentLike), the sequence stands
//    between the parts with its own OC wrapper inside; of a Span or any other marked content with a property list -
//    refused: "The object is a part of a marked text (%1); tag the whole marked text." (%1 = the tag name).
//  - A run inside of a tagged sequence (the nearest marked content with an MCID above it):
//      the run is all its content      -> RETAGGED without a new MCID (zadani_jadro.md 4.12): the child leaves the
//                                         old element (RemoveSequence without the removal of the wrap) and is
//                                         attached to the new one (AttachContent of the same MCID); the tag name of
//                                         the BDC operator becomes /S of the new element. Same element: refused as
//                                         unchanged.
//      at its beginning or its end     -> the run leaves the sequence and gets its own (a new MCID); the old one
//                                         keeps its MCID.
//      in its middle                   -> SplitSequence (E0): the old sequence ends before the run, the rest
//                                         behind it gets a new MCID attached to the same old element right after
//                                         the original child; the run gets its own.
//      deeper (below a group of the sequence: sequence > q ... Q > node) -> refused: "The object is inside of a
//                                         group, which is a part of tagged content; tag the whole group."
//    A selected node, which CONTAINS tagged sequences (a group with sequences inside): refused "The selection
//    contains tagged content; select the tagged objects themselves." (14.7.5.1.1: structural sequences do not nest).
//    A selected node, which contains an artifact and is no sequence itself (a group, a text object): refused "The
//    selection contains an artifact; select the artifact or the objects themselves." (14.8.2.2.1; R28-10).
//  - An artifact, which becomes tagged: as a tagged sequence above - the Artifact marked content is replaced (the
//    run is all of it; /ActualText, /Alt, /E, /Lang of its property list are kept in the new one - Table 363, last
//    paragraph), left (its edge) or split (its middle: the rest gets a marked content like the original, without
//    /BBox - contract 3). A whole artifact (or the whole content of one), which stands inside of a sequence S (a
//    line number in a paragraph), first leaves S exactly as a run of plain content does (edge, middle); when it is
//    all the content of S, S is retagged as a whole and the artifact is released into it (its replacement texts in a
//    /Span << ... >> BDC around its content, else its marked content is dissolved); TagContent into the element of
//    S releases it into S the same way. After any command no sequence stands in a sequence and no artifact in tagged
//    content, which the command made (row nestingAfterEveryCommand). When a group, a text object or a marked content
//    of no layer (a marked text) lies between such an artifact and S, it cannot leave S: MarkArtifact and Untag change
//    it where it stands; TagContent into the element of S releases it where it stands (nothing is nested); any other
//    TagContent is refused with a text, which names the obstacle by its kind ("The artifact is inside of a group /
//    a text object / a marked text (%1), which is a part of tagged content; untag the artifact, then tag the whole
//    group / text object / marked text."; row artifactInsideGroupOfSequence).
//  - A sequence with an MCID, which gives no element (an orphan, contract 7): as content not tagged; when the run
//    is all of it, its wrap is reused with a NEW MCID (the old number is not trusted).
//  - Whole nodes only: a TextShow is refused ("Only a whole text object can be tagged."), a marked content inside
//    of BT ... ET, which is a sequence already, is a node of its own and may be retagged; a StateRun, a clipping
//    path or an Opaque node selected alone, a node the content does not close: refused as AssignLayer refuses them.
//  - Refused with a text: a container, which is no page ("Content inside of a form or a pattern cannot be tagged.";
//    14.7.5.2 - a form painted more than once must not contain sequences, and a reference into a form needs /Stm);
//    nodes of more containers; a use of a form or an image, whose XObject has /StructParents or /StructParent ("The
//    form is tagged by its own content; it cannot be tagged as a whole." for a form with /StructParents, "The object
//    is tagged already by a reference from the tags of the document; it cannot be tagged again." for /StructParent -
//    one look into the dictionary of the XObject, nothing deeper); a sequence, whose MCID is not regular and is selected only in part; an element, which
//    does not exist, is removed or is the root (content cannot be a child of the root: 14.7.2, Table 354 /K holds
//    structure elements only); a type, which is not a valid name.
//  - A locked or hidden node: the core knows no lock; the GUI gives PDFAppEditContentContext::getChangeableSelection.
//  - The editor enforces NO rule of nesting of the standard types (Annex L): any element may hold any content.
//  - Undo: contract 1. PDFContentStructureCommands::getAddedTag names the new element (the tab selects it).
//  Test rows (the content compared token by token, the model by its functions; "E" = an element P of the page):
//    tagNewInEmptyDocument     no /StructTreeRoot, "0 0 1 1 re f", type P: content "/P << /MCID 0 >> BDC 0 0 1 1 re f
//                              EMC"; the model: root > Document ("tag:new1") > P ("tag:new2", /Pg the page, one
//                              integer child 0); the key of the page 0, next key 1, ParentTree[0] = [P].
//    tagNewAfterPrevious       "/P << /MCID 0 >> BDC a EMC b" (a, b paths), tag b as H1: "... EMC /H1 << /MCID 1 >>
//                              BDC b EMC"; H1 is the next sibling of the element of the MCID 0.
//    tagNewBeforeNext          "a /P << /MCID 0 >> BDC b EMC", tag a: the new element right before that of b.
//    tagNewByPage              no tagged content on the page 2 of 3, the Document has children with content on the
//                              pages 1 and 3: the new element between them.
//    tagMcidAboveParentTree    the array of the page in /ParentTree has 5 items, the content uses the MCID 1 only:
//                              the new MCID is 5.
//    tagTwoRuns                a, x, b with a and b selected: two sequences MCID n, n + 1, two integer children of
//                              ONE new element, in this order.
//    tagRunWithStateRun        a, a state run, b selected a and b: one sequence around all three.
//    tagIntoExisting           into E, which has the MCID 0 before the run: the child right after the 0.
//    tagIntoExistingOtherPage  /Pg of E is the page 1, the run is on the page 2: the child is << /Type /MCR /Pg
//                              <page 2> /MCID n >>.
//    tagElementWithoutPage     E without /Pg: it gets /Pg and an integer child.
//    tagPageWithoutKey         a page without /StructParents in a tagged document with the next key 7: the key 7,
//                              the next key 8, ParentTree[7] = [E].
//    tagRetagWhole             the whole sequence of the MCID 3 of E to a new H2: the content "/H2 << /MCID 3 >> BDC
//                              ... EMC" (the MCID stays), E has no child any more and stays.
//    tagEdgeOfSequence         the last node of a sequence of two: "/P << /MCID 0 >> BDC a EMC /H1 << /MCID 1 >> BDC
//                              b EMC".
//    tagMiddleOfSequence       a b c in the MCID 0 of E, tag b: "/P << /MCID 0 >> BDC a EMC /H1 << /MCID 1 >> BDC b
//                              EMC /P << /MCID 2 >> BDC c EMC"; E has the children 0, H1, 2 in this order (rule
//                              (0)), the reading order 0 1 2.
//    tagInsideLayer            "/OC /MC0 BDC a EMC", tag a: "/P << /MCID 0 >> BDC /OC /MC0 BDC a EMC EMC".
//    tagPartOfLayer            "/OC /MC0 BDC a b EMC", tag b: "/OC /MC0 BDC a EMC /P << /MCID 0 >> BDC /OC /MC0 BDC b
//                              EMC EMC".
//    tagPartOfSpanRefused, tagInsideGroupOfSequenceRefused, tagGroupWithSequencesRefused, tagTextShowRefused,
//    tagFormContentRefused, tagTaggedFormUseRefused, tagRootRefused, tagRemovedElementRefused, tagBadTypeRefused
//                              each: the text above, the content and the model unchanged.
//    tagArtifact               "/Artifact BMC a EMC", tag a as P: "/P << /MCID 0 >> BDC a EMC".
//    tagOrphan                 a sequence with an MCID 4 without an element: retagged with a new MCID.
//    tagNoFreeMcid             (the model given a page array of the length MAXIMUM_MARKED_CONTENT_ID + 1 by a
//                              test seam of the allocation, not by a giant array) refused.
//  Mutations to name: the tag name after /RoleMap; the MCID from the content only (tagMcidAboveParentTree); a new
//  MCID for a retag (tagRetagWhole); the split without the new MCID of the rest (tagMiddleOfSequence); the sequence
//  inside of the layer wrapper (tagInsideLayer); the place (1) dropped (tagNewAfterPrevious).
//
// =====================================================================================================================
// CONTRACT 3 - UNTAG AND MARK ARTIFACT (JSON "untag": "ids"; "mark_artifact": "ids" [, "artifact": "<Type>"
//              [, "subtype": "<Subtype>"]])
// =====================================================================================================================
//
//  - In: nodes as TagContent (one loaded page, normalized into runs the same way). MarkArtifact also a type and a
//    subtype (names; both may be empty).
//  - MarkArtifact writes (14.8.2.2.2, the first method; Table 363): a generic artifact "/Artifact BMC ... EMC";
//    with a type "/Artifact << /Type /<Type> >> BDC ... EMC", with a subtype "/Artifact << /Type /Pagination
//    /Subtype /<Subtype> >> BDC ... EMC" - an INLINE property list (14.6.2; names are direct objects). The types
//    offered: Pagination, Layout, Page, Background; the subtypes (only with Pagination, Table 363) Header, Footer,
//    Watermark, PageNum, LineNum, Redaction, Bates (PDFContentStructureTypes::getArtifactTypes / getArtifactSubtypes).
//    A subtype with another type than Pagination, a type or a subtype, which is not a regular name of at most
//    MAXIMUM_TYPE_LENGTH bytes: refused "The type of the artifact is not valid." A type the list does not have is
//    refused the same way (Table 363: /Type "shall be one of the names Pagination, Layout, Page or Background"),
//    unless every selected node is in an artifact of that type already (the GUI offers the type an artifact of the
//    document has). A whole sequence, which becomes an artifact, keeps /ActualText, /Alt, /E, /Lang of its property
//    list (Table 363, last paragraph). A whole artifact inside of a sequence leaves it first (contract 2).
//  - /BBox (Table 363: optional) is never written for a new artifact (the editor marks existing objects and writes
//    no geometry it would have to keep true after every move) and is DROPPED from each part of an artifact
//    the editor splits (the box of the whole is true for no part). /Attached is no key of Table 363 of ISO
//    32000-2:2017 (PDF 1.7 had it): never written; kept untouched in a property list the editor does not change.
//    An artifact with a property list NAMED in /Properties, which the command changes (its type): the new list is
//    written inline, the resource stays.
//  - The nodes are wrapped where they stand; the run climbs out of a layer wrapper or a Span it is all the content
//    of, exactly as in contract 2 (the artifact is outside, the layer inside).
//  - A run inside of a tagged sequence: all its content -> the sequence becomes the artifact (RemoveSequence: the
//    child of the element and ParentTree[k][n] go, the wrap is replaced by the Artifact one); its edge -> it leaves
//    the sequence; its middle -> SplitSequence, the run between the two parts. The element, which loses its last
//    child, STAYS (as in E0; the tab shows it empty; Remove Tag is the user's step).
//  - A run, which is an artifact already: MarkArtifact changes its type and subtype (the property list is written
//    new, /BBox kept, when the whole artifact is the run); the same type and subtype: refused as unchanged.
//  - Untag: a run in a tagged sequence or in an artifact leaves it as above (all its content: the wrap is
//    dissolved - PDFContentCommandWork::dissolveMarkedContent, the state runs inside stay at their place) and
//    stands bare; a node, which is not tagged and no artifact, is skipped; all skipped: refused as unchanged
//    ("The objects are not tagged.").
//  - "Mixed" (the GUI): the row Artifacts has artifacts of more types - the combo shows Mixed; choosing a type runs
//    ONE MarkArtifact over all the objects given. The core has no "mixed".
//  - Refused as TagContent refuses: no page, more containers, a TextShow, a node inside of a group of a sequence,
//    a node, which contains tagged sequences (MarkArtifact; Untag of such a node is refused the same way).
//  - Undo: contract 1. PDFContentStructureCommands::getArtifactObjects names the objects of the runs.
//  Test rows:
//    artifactGeneric           a -> "/Artifact BMC a EMC".
//    artifactTyped             Pagination, Footer -> "/Artifact << /Type /Pagination /Subtype /Footer >> BDC a EMC".
//    artifactSubtypeNeedsPagination  Layout with Footer: refused.
//    artifactWholeSequence     the whole MCID 0 of E: "/Artifact BMC a EMC", E without a child, ParentTree[k][0] null.
//    artifactMiddleOfSequence  a b c in the MCID 0: "/P << /MCID 0 >> BDC a EMC /Artifact BMC b EMC /P << /MCID 1 >>
//                              BDC c EMC", E has the children 0, 1.
//    artifactRetyped           "/Artifact << /Type /Layout /BBox [0 0 1 1] >> BDC a EMC" to Page: "/Artifact << /Type
//                              /Page /BBox [0 0 1 1] >> BDC a EMC".
//    artifactSplitDropsBox     the same artifact with a b c, untag b: both parts "/Artifact << /Type /Layout >> BDC".
//    artifactInsideLayer       "/OC /MC0 BDC a EMC" -> "/Artifact BMC /OC /MC0 BDC a EMC EMC".
//    untagWhole                "/P << /MCID 0 >> BDC a EMC" -> "a"; E without a child; ParentTree[k][0] null.
//    untagEdge, untagMiddle    as the rows of TagContent, the run bare.
//    untagArtifact             "/Artifact BMC a EMC" -> "a".
//    untagNothing              a bare node: refused as unchanged.
//  Mutations to name: /BBox kept on a split; the element removed with its last child; a named property list.
//
// =====================================================================================================================
// CONTRACT 4 - ADD TAG, DELETE TAG, MOVE TAG, SET TAG PROPERTIES
// =====================================================================================================================
//
//  AddTag (JSON "add_tag": "parent": "<element>", "tagType": "<name>" [, "index": n]). A new EMPTY element (14.8.4.2:
//    "Structure elements can be empty.") of the type under \p parent at \p position (-1 = behind the last
//    child). Keys the writer gives it: /Type /StructElem, /S, /P (Table 355); no /Pg, no /K, no /ID. A parent "root"
//    in an empty model creates the root (CreateRoot) and puts the element directly under it - AddTag never adds a
//    Document element by itself (the type is the user's: the first action of the empty state adds "Document").
//    Refused: a parent, which does not exist or is removed; a position out of 0 ... the number of the children; a
//    type, which is no valid name; depth above MAXIMUM_DEPTH.
//  DeleteTag (JSON "delete_tag": "tags": [ "<element>" ... ], "mode": "content" | "children" | "subtree"; the mode
//    is optional, "content" is the default). The modes are PDFContentStructureChange::Removal:
//      "content"  DetachContent - the button Remove Tag of the GUI (the decision of the coordinator of 2026-12-07:
//                 no question): the child elements go to the parent at the place of the element, in their order;
//                 the content items directly in the element are not tagged any more.
//      "children" MoveChildrenToParent - every child, the content items too, goes to the parent.
//      "subtree"  RemoveSubtree - the element with everything below it; all its content is not tagged any more.
//    More elements: each is removed in the order of the list; an element, whose ancestor is in the list too, is
//    removed as its own step for "content" and "children" (the result does not depend on the order) and dropped
//    from the list for "subtree".
//    Content, which is not tagged any more: on a LOADED page the wrap of its sequence is dissolved (as Untag), on a
//    page, which is NOT loaded, nothing of the content is touched - ParentTree[k][n] becomes null and the sequence
//    stays in the content with an MCID nobody owns (valid: 14.7.5.4 - the parent tree is how a reader finds the
//    element, a null gives none; contract 7 shows it as not tagged). So no structure command needs the content of
//    a page, which is not loaded.
//    A content item, which goes to the parent: an integer child stays an integer, when /Pg of the parent is /Pg
//    of the removed element; a parent without /Pg gets that /Pg; else it becomes << /Type /MCR /Pg ... /MCID n >>.
//    ParentTree[k][n] names the parent. An /OBJR child (Table 358) goes to the parent with its entry of the parent
//    tree (the /StructParent key of the object stays, the entry names the parent) in the modes "content" and
//    "children"; "subtree" with an /OBJR below: refused "The tag holds an annotation or a form field; remove the
//    tag only, not its subtree." (the editor does not untag an object). A foreign child (pdfcontentstructure.h) is
//    moved as it is.
//    The removed element: the writer takes it out of /K of its parent and makes its object null (contract 6); its
//    entry of /IDTree goes; every
//    /Headers of the model, which names its /ID, loses that item (contract 5).
//    Refused: the root ("The root of the tags cannot be removed."); an element, which does not exist or is removed.
//    The only child of the root (a Document) CAN be removed: its children become children of the root.
//  MoveTag (JSON "move_tag": "tags": [ "<element>" ... ], "parent": "<element>", "index": n). The elements (an
//    element, whose ancestor is in the list too, is dropped; the rest in the order of the tree) become children of
//    \p parent at \p position among its children as they are WITHOUT the moved ones, following each other. The
//    order of the children is the reading order (14.8.2.5.1) - a move changes nothing in any content stream.
//    Written: /P of each moved element and /K of the old and the new parent. THE PLAN SAYS "integer children become
//    /MCR, when /Pg then differs": checked - /Pg of a moved element is its own key and does not change by a move,
//    so its integer children stay integers and NO entry of /ParentTree changes (the entries name the element, not
//    its parent). The sentence holds only where a content item changes its ELEMENT (DeleteTag above, TagContent).
//    Refused: into itself or into its own descendant ("A tag cannot be moved into itself."); the root moved; a
//    parent, which does not exist or is removed; depth above MAXIMUM_DEPTH after the move; the same place: refused
//    as unchanged. An element shared by two parents in a hostile file (the model keeps one parent - the first
//    found; the other names it as a foreign child): the move changes the parent the model knows, the foreign
//    reference of the other is left as it is.
//  SetTagProperties (JSON "set_tag_properties": "tags": [ "<element>" ... ] and at least one of "type", "title",
//    "alt", "actualText", "expanded", "lang", "scope", "rowSpan", "colSpan", "headers"). Sets the members of
//    PDFContentStructureProperties, which have a value, at every element of the list (one step).
//      /S: the type as written; the namespace follows the new type (/NS of the standard structure namespace of PDF
//          2.0 for a type only PDF 2.0 defines, else none - pdfcontentstructuretypes.h, "The namespace"; an element
//          of another namespace can get a standard type only) and standardType is computed again (/RoleMap without
//          /NS, /RoleMapNS with it). The BDC tag names of its
//          sequences on LOADED pages are rewritten to the new /S (14.7.5.2 "should"); on other pages they stay.
//      /T, /Alt, /ActualText, /E, /Lang: text strings (7.9.2.2), written by PDFObjectFactory::createTextString -
//          PDFDocEncoding, when every character has a code there, else UTF-16BE with the byte order mark (UTF-8
//          of PDF 2.0 is never written: a reader of PDF 1.7 does not know it). An EMPTY text removes the key. At
//          most PDFContentStructureModel::MAXIMUM_TEXT_LENGTH characters. /Lang is not checked against BCP 47.
//      /ActualText of an ELEMENT is the key of the element (Table 355); the /Span << /ActualText >> BDC of the
//          content (the text commands of E2) is another thing and is never touched by this command.
//      The table attributes: contract 5.
//    Refused: the root; an element, which does not exist or is removed; a type, which is no valid name; a text too
//    long; every value equal to what the elements have: refused as unchanged.
//  Test rows: addEmpty (under E at 0: E's first child, /S the type, no /Pg), addToEmptyModel (root created, the
//    element its child, "tag:new1"), addBadPosition, addTooDeep (a chain of MAXIMUM_DEPTH elements); deleteContent
//    (E with the children [MCID 0, F, MCID 1] under D at the index 2: D gets F at the index 2; the content of the
//    loaded page has no wrap of 0 and 1), deleteChildren (D gets [0, F, 1] there; the integers stay, /Pg equal),
//    deleteChildrenOtherPage (/Pg differs: MCR children), deleteSubtree, deleteSubtreeWithObjectReference (refused),
//    deleteUnloadedPage (the content stream of the page is byte-identical after the write, ParentTree null),
//    deleteRoot (refused), deleteDocumentElement, deleteWithIdentifier (the /IDTree entry goes), deleteHeaderCell
//    (contract 5); moveWithinParent (children [A, B, C], C to 0: [C, A, B]), moveToOtherParent (/P new, both /K),
//    moveKeepsParentTree (the parent tree of the model equal before and after), moveIntoDescendant (refused),
//    moveSamePlace (unchanged), moveTwo (A and C under X at 0: [A, C, ...]), moveSharedElement; setType (P to H1:
//    the loaded page reads "/H1 << /MCID 0 >> BDC"), setTypeRoleMapped (a type of the role map: standardType
//    follows), setTextsPdfDoc ("Figure 1" -> (Figure 1)), setTextsUnicode (U+010D -> FEFF 010D ...), setEmptyRemoves,
//    setTooLong, setUnchanged, setTwoElements (one step).
//  Mutations to name: MCR conversion on a move; the parent tree touched by a move; UTF-8 written; an empty text
//    written as an empty string; the descendant check dropped (moveIntoDescendant must fail, not hang - the visited
//    set); the wrap left on a loaded page by "content".
//
// =====================================================================================================================
// CONTRACT 5 - THE TABLE ATTRIBUTES (zadani.md 12.8; ISO 32000-2, 14.8.5.7, Table 384; 14.7.6)
// =====================================================================================================================
//
//  - Read (PDFContentStructureModel::getTableAttributes): the attribute objects of the element are the value of /A
//    (Table 355) - a dictionary, a stream (its dictionary), or an array of them, where an integer AFTER an object
//    is its revision number (14.7.6.3) and is skipped; at most MAXIMUM_ATTRIBUTE_OBJECTS items are read. Only
//    objects with /O /Table count (Table 376); an attribute object owned through a namespace (/O /NSO with /NS,
//    Table 360) is not read. A later object of the array wins over an earlier one for the same
//    key (14.7.6.1). Then the classes: /C (a name or an array of names, with revision numbers the same way)
//    through /ClassMap of the root (a name -> an attribute object or an array of them); a value of /A wins over a
//    value of a class (14.7.6.2). The value in effect and its source (Element, Class, Default) are reported per
//    key. Defaults (Table 384): RowSpan 1, ColSpan 1, no Headers, no Scope.
//  - The keys: /Scope (a name Row, Column, Both; TH only), /RowSpan, /ColSpan (integers), /Headers (an array of
//    byte strings, each the /ID of a TH), /Short (PDF 2.0, a text string: kept, not edited in this stage). /Summary
//    is no key of Table 384 of ISO 32000-2:2017 (PDF 1.7 had it): kept, never written or edited.
//  - "The same table": the nearest ancestor of the element, whose standardType is Table (after /RoleMap); the climb
//    is bounded by MAXIMUM_DEPTH. The header cells offered (getTableHeaderCells): the elements of the standardType
//    TH, whose nearest Table ancestor is that table (a cell of a nested table belongs to the nested table), in the
//    depth-first order, at most MAXIMUM_TABLE_CELLS elements visited.
//  - Write (SetElementProperties with scope / rowSpan / columnSpan / headers): ONLY the attribute object with
//    /O /Table directly in /A of the element is changed; it is created (and /A becomes an array, when it held
//    another object; a revision number of another object stays with it), when there is none. A value equal to the
//    default REMOVES the key; an attribute object left with /O alone is removed, an /A left empty is removed. An
//    attribute object, which is an INDIRECT object (it may be shared by more elements) or a stream: the changed
//    copy is written as a direct dictionary in /A of this element, the shared object is not touched. A value,
//    which comes from a class, is overridden by the value of /A (also the default: then the key is written with the
//    default value, because removing it would give the value of the class back).
//  - /Headers: every header cell named must be a TH of the same table. A header cell without /ID gets one: the
//    byte string "pdf4qt-th-<n>", n = 1, 2 ... the first, which no element of the model has
//    (getElementByIdentifier; the removed ones do not count) and which is no key of /IDTree of the document (an entry
//    may name an element the model does not read) - unique among the elements
//    (Table 355: /ID "shall be unique among all elements in the document's structure hierarchy"); the writer adds
//    the entry to /IDTree (contract 6) and never re-points an entry, which names another object. An item of /Headers of the document, which names no element, is kept and
//    reported with element -1 (the card shows it as not valid); setting the headers writes the list given.
//  - DeleteTag of a TH with an /ID: every /Headers of the model (in an attribute object of /A of any element; one
//    pass over the elements) loses the items equal to that /ID - by the write rule above (a list left empty removes
//    the key). Headers, which come from a class, are not cleaned (the class map is never changed): named in the
//    report as a known limit.
//  - Refused: scope for an element, which is no TH ("The scope can be set for a header cell only."); spans or
//    headers for one, which is no TH or TD ("The table attributes can be set for a table cell only."); a span out of
//    1 ... MAXIMUM_SPAN; more than MAXIMUM_HEADERS headers; a header, which is no TH of the same table ("The header
//    cell is not a part of the same table."); a cell outside of any table.
//  Test rows: tableReadDictionary, tableReadArrayWithRevisions ([ a 0 b 2 ]: b wins), tableReadStream,
//    tableReadClass (/C /c1 with /ClassMap: source Class), tableElementWinsOverClass, tableNearestTable (nested
//    tables), tableHeaderCells (the order, the nested table left out), tableSetSpan (RowSpan 2: /A << /O /Table
//    /RowSpan 2 >>), tableSetDefaultRemoves (back to 1: no /A), tableSetKeepsOtherOwner (/A [ << /O /Layout ... >>
//    << /O /Table ... >> ]), tableSetSharedObject (the indirect object unchanged, a direct copy in /A),
//    tableSetOverClass, tableHeadersGiveIdentifier ("pdf4qt-th-1", the entry of /IDTree; a second cell
//    "pdf4qt-th-2"; with "pdf4qt-th-1" the /ID of another element: "pdf4qt-th-2" first), tableHeadersUnknownKept,
//    tableDeleteHeaderCell, tableScopeNeedsHeader, tableSpanBounds, tableHeaderOfOtherTable.
//  Mutations to name: the first object of the array wins; the class wins; the shared object changed in place; the
//    default written instead of removed; the identifier not checked against the other elements.
//
// =====================================================================================================================
// CONTRACT 11 - JSON AND THE IDENTIFIERS OF THE ELEMENTS (zadani_jadro.md 4.5; the core side only)
// =====================================================================================================================
//
//  - An element in a script: PDFContentStructureModel::getElementText / parseElementText (final bodies of K5):
//    "root"; "tag:<object number>" ("tag:<object number>:<generation>") - the object of the element in the
//    document, the same after every reload of the same file; "tag:new<k>" for an element added in the session (k in
//    the order of adding), until the document is written - after the write and the reload it has an object number
//    (a script, which goes on, lists again; the same rule as "layer:new<k>").
//  - The commands (PDFContentCommandFactory::TYPE_TAG ... TYPE_SET_TAG_PROPERTIES; the keys are KEY_* below; "ids"
//    names nodes as every node command does):
//      { "type": "tag", "ids": [...], "tag": "<element>", "index": n }      (index optional)
//      { "type": "tag", "ids": [...], "tagType": "<name>" }                 (exactly one of "tag" and "tagType")
//      { "type": "untag", "ids": [...] }
//      { "type": "mark_artifact", "ids": [...], "artifact": "<Type>", "subtype": "<Subtype>" }   (both optional)
//      { "type": "add_tag", "parent": "<element>", "tagType": "<name>", "index": n }             (index optional)
//      { "type": "delete_tag", "tags": [ "<element>" ... ], "mode": "content" | "children" | "subtree" }
//      { "type": "move_tag", "tags": [ "<element>" ... ], "parent": "<element>", "index": n }
//      { "type": "set_tag_properties", "tags": [ "<element>" ... ], "tagType": "<name>", "title": "<text>",
//        "alt": "<text>", "actualText": "<text>", "expanded": "<text>", "lang": "<text>", "scope": "none" | "row" |
//        "column" | "both", "rowSpan": n, "colSpan": n, "headers": [ "<element>" ... ] }
//    The key of the structure type is "tagType" ("type" is the type of the command). An unknown key, a missing
//    one, a wrong kind of a value: the errors of PDFContentCommandJson::checkKeys with the path, as every command.
//    toJson of a command gives exactly this form back (the row jsonRoundTrip: fromJson(toJson(c)) equals c).
//  - What "list" reports of the structure (PDFContentJson, the listing of a page): the key "tag" of an object,
//    which is in a regular sequence, is { "element": "<element>", "type": "<S>", "mcid": n }; of an object in an
//    artifact { "artifact": true, "artifactType": "<Type>", "subtype": "<Subtype>" } (the two names only when
//    given); an object not tagged has no "tag" (PDFContentTagging::getTagOfNode decides, contract 7). The page
//    carries "structure": { "key": k, "readingOrder": [ "<element>" ... ] } - the items of PDFContentTaggedPage in
//    their order - when the document has a structure. The tree of the elements is NOT listed by the page listing;
//    a listing of the whole tree is a matter of stage E6 (closed).
//    AS BUILT (P51; the skeleton wrote here, that the key "tag" of stage E0 was a string - it was an object of a
//    marked content node already: "name", "origin", "mcid", "artifact", "actualText"): the keys above are ADDED -
//    a marked content node keeps the keys of stage E0, every node of a page inside of a regular sequence or of an
//    artifact (the marked content itself too) gets the keys above, with "origin": "document" beside a name of the
//    document; "structure" has "key" only for a page with /StructParents and "truncated": true, when the reading
//    order is not listed whole. The exact form is the head comment of PDFContentJson::writePage (pdfcontentjson.h);
//    the rows are listTagOfObject and listReadingOrder of UnitTestsContentStructure (no row of stage E0 changed).
//  Test rows: elementText (K5: "root", "tag:12", "tag:12:3", "tag:new1", "tag:new2"; parse of each gives the
//    element back; "tag:12:0", "tag:0", "tag:new0", "tag:x", "layer:12", "" give -1; a removed element gives -1),
//    jsonRoundTrip (each of the seven), jsonErrors (both "tag" and "tagType"; none of them; an unknown mode; a
//    header, which is no element), listTagOfObject, listReadingOrder, scriptWithoutGui (contract 1).

/// The commands of the structure (the contracts 1 - 5 and 11 in the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentStructureCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentStructureCommands)

public:
    PDFContentStructureCommands() = delete;

    // The keys of the JSON form (with the common keys of PDFContentCommandJson)
    static constexpr const char* KEY_TAG = "tag";
    static constexpr const char* KEY_TAGS = "tags";
    static constexpr const char* KEY_TAG_TYPE = "tagType";
    static constexpr const char* KEY_PARENT = "parent";
    static constexpr const char* KEY_INDEX = "index";
    static constexpr const char* KEY_MODE = "mode";
    static constexpr const char* KEY_ARTIFACT = "artifact";
    static constexpr const char* KEY_SUBTYPE = "subtype";
    static constexpr const char* KEY_TITLE = "title";
    static constexpr const char* KEY_ALTERNATE_TEXT = "alt";
    static constexpr const char* KEY_ACTUAL_TEXT = "actualText";
    static constexpr const char* KEY_EXPANDED_TEXT = "expanded";
    static constexpr const char* KEY_LANGUAGE = "lang";
    static constexpr const char* KEY_SCOPE = "scope";
    static constexpr const char* KEY_ROW_SPAN = "rowSpan";
    static constexpr const char* KEY_COLUMN_SPAN = "colSpan";
    static constexpr const char* KEY_HEADERS = "headers";

    /// TagContent into a NEW element of a type (contract 2). nullptr for an empty list of nodes.
    static PDFContentCommandPointer createTagContent(std::vector<PDFContentNodeReference> nodes, QByteArray type);

    /// TagContent into an existing element (contract 2).
    /// \param position The place among the children of the element; -1: by the content (contract 2)
    static PDFContentCommandPointer createTagContent(std::vector<PDFContentNodeReference> nodes, PDFContentStructureElementId element, PDFInteger position);

    /// Untag (contract 3)
    static PDFContentCommandPointer createUntag(std::vector<PDFContentNodeReference> nodes);

    /// MarkArtifact (contract 3); an empty type is a generic artifact
    static PDFContentCommandPointer createMarkArtifact(std::vector<PDFContentNodeReference> nodes, QByteArray type, QByteArray subtype);

    /// AddTag (contract 4). \param parent 0 (the root) in an empty model creates the root
    static PDFContentCommandPointer createAddTag(PDFContentStructureElementId parent, PDFInteger position, QByteArray type);

    /// DeleteTag (contract 4)
    static PDFContentCommandPointer createDeleteTag(std::vector<PDFContentStructureElementId> elements, PDFContentStructureChange::Removal removal);

    /// MoveTag (contract 4)
    static PDFContentCommandPointer createMoveTag(std::vector<PDFContentStructureElementId> elements, PDFContentStructureElementId parent, PDFInteger position);

    /// SetTagProperties (contracts 4 and 5)
    static PDFContentCommandPointer createSetTagProperties(std::vector<PDFContentStructureElementId> elements, PDFContentStructureProperties properties);

    /// The element an applied TagContent (into a new element) or AddTag created; -1 for another command and
    /// before the first apply
    static PDFContentStructureElementId getAddedTag(const PDFContentCommandPointer& command);

    /// The elements an applied MoveTag moved / an applied SetTagProperties changed (the facts of a run, contract 1);
    /// empty for another command
    static std::vector<PDFContentStructureElementId> getMovedTags(const PDFContentCommandPointer& command);
    static std::vector<PDFContentStructureElementId> getChangedTags(const PDFContentCommandPointer& command);

    /// The objects an applied MarkArtifact marked (the named nodes of its runs; contract 1); empty for another command
    static std::vector<PDFContentNodeReference> getArtifactObjects(const PDFContentCommandPointer& command);

    /// The type of a command in a script ("type" of its JSON form) is one of the seven structure commands: reading
    /// it needs the structure model of the session (PDFContentEditSession::loadStructure) - the run of the tool loads
    /// the model before a script with such a command (added by P51)
    static bool isStructureCommandType(const QString& type);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_STRUCTURE_H
