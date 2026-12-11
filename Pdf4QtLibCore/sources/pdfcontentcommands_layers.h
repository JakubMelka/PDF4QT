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

#ifndef PDFCONTENTCOMMANDS_LAYERS_H
#define PDFCONTENTCOMMANDS_LAYERS_H

#include "pdfcontentcommands.h"
#include "pdfcontentlayers.h"
#include "pdfglobal.h"

#include <QCoreApplication>
#include <QString>

#include <set>
#include <vector>

namespace pdf
{

// Edit Content, stage E4, package P42 (layers). Plan: zadani_jadro.md 4.5 (the commands AddLayer, RenameLayer,
// SetLayerProperties, ReorderLayer, DeleteLayer, AssignLayer), 4.11, 4.12; zadani.md QE.5, 12.2. A command file of the
// core over pdfcontentcommandengine.h.
//
// This header is public and installed: it must not include pdfcontentcommandengine.h (the .cpp does). The JSON types
// are registered by the static registration of the .cpp. The declarations and the comments are the contract of the
// package; the bodies are in pdfcontentcommands_layers.cpp.
//
// Every command here is a model command (pdfcontentlayers.h, contract 4, "How a layer command joins the undo stack"):
// undo, redo and the JSON form as every model command; never merged. In a script a layer is named by
// PDFContentLayersModel::getLayerText ("layer:12", "layer:new1", "none").
//
// The commands of the model alone (no node, no page; each: the model by a function with..., the objects by
// PDFOptionalContentWriter::write, replaceObject, setLayers):
//   AddLayer            JSON { "type": "add_layer", "name": "<text>" }. The group dictionary is a new object of the
//                       session (PDFContentCommand::getNewObjects names it: an undone AddLayer, which leaves the undo
//                       stack, drops it). Text of undo: "New Layer".
//   RenameLayer         JSON { "type": "rename_layer", "layer": "<layer>", "name": "<text>" }.
//   SetLayerProperties  JSON { "type": "set_layer_properties", "layer": "<layer>", "on": bool, "print": "on" | "off" |
//                       "unset", "export": the same, "locked": bool } - every key but "type" and "layer" optional, at
//                       least one.
//   ReorderLayer        JSON { "type": "reorder_layer", "layer": "<layer>", "parent": "<layer>" | "none", "index": n }.
//   Each is refused as unchanged, when the model after equals the model before for that layer and for the order.
//
// =====================================================================================================================
// CONTRACT 5 - ASSIGN LAYER (JSON "assign_layer": "ids", "layer")
// =====================================================================================================================
//
//  - In: nodes (distinct, of ONE container, which is loaded and not read-only) and a layer of the model, or "none".
//  - Written (ISO 32000-2, 8.11.3.2, optional content in content streams; 14.6 marked content): "/OC /<name> BDC ...
//    EMC" with <name> a name of the /Properties resources of the container, whose value is the reference of the group
//    (PDFContentResources::addObject(Properties, "MC", reference): the name the group has there already, else a new
//    one). In the model: a MarkedContent node with tag "OC", properties = the reference, optionalContent = the
//    reference.
//  - The nodes are wrapped WHERE THEY STAND: nothing is reordered (BDC ... EMC scope neither the graphics state nor
//    the clipping path, so a wrapper around a run of siblings changes no painting - R-1, R-3 need nothing).
//    The selection is first normalized: a selected node, whose ancestor is selected too, is dropped (the ancestor
//    carries it). Then, per parent, every maximal run of selected siblings - a state run or a clipping path, which
//    stands between two selected siblings, belongs to the run (it would otherwise split one layer run into two) -
//    gets ONE wrapper at the place of the run. A selection, which is not adjacent or has more parents, is NOT refused:
//    it gets one wrapper per run.
//  - Neighbors of the same layer share a wrapper: when the run stands directly beside a wrapper of the same group
//    (a sibling marked content with the same optionalContent, with nothing or only state runs between), the run is
//    moved to the end (the beginning) of that wrapper instead of getting a new one; two wrappers of the same group,
//    which become neighbors so, are not merged by this command.
//  - A node, which is in a layer already (PDFContentLayers::getLayerOfNode with a wrapper), is MOVED, never nested by
//    this command: when the run is all the content of its wrapper (state runs aside), the wrapper itself is changed -
//    its properties and optionalContent become the new group (or the wrapper is dissolved for "none":
//    PDFContentCommandWork::dissolveMarkedContent, the state runs inside stay at their place, R-3); when the wrapper
//    has other content, it is SPLIT at the run: the content before the run stays in the wrapper, the content after it
//    goes into a new wrapper like the original (PDFContentCommandWork::insertMarkedContentLike), and the run stands
//    between them in its new wrapper (or bare for "none"). The nearest wrapper only: a node inside of two nested layer
//    wrappers leaves the inner one and stays inside of the outer one. A node, whose nearest wrapper is ABOVE its
//    direct parent (wrapper > group q ... Q > path), is refused ("The object is inside of a group, which is in a layer;
//    move the whole group to the layer."): the wrapper cannot be split between the node and the rest of the group
//    without splitting the group (ISO 32000-2, 8.4.2: q ... Q scopes the graphics state and the clipping path), and a
//    wrapper of the new layer inside of the group would add the layer, not move the node (8.11.2.1: nested optional
//    content belongs to every group around it). The whole group is moved instead.
//  - "none": removes the nearest layer wrapper as above; a node without a layer is skipped; refused as unchanged, when
//    no node has a layer.
//  - Tagged content (a marked content with an MCID, zadani_jadro.md 4.12): the structure is never changed by this
//    command and no MCID moves. The layer goes INSIDE of a tagged sequence (fix wave E4, R22-11; ISO 32000-2, 8.11.3.2:
//    "the optional content markers should be nested inside the other marked-content"): a selected sequence without a
//    layer gets the wrapper around all its children (/P << /MCID 3 >> BDC /OC ... BDC ... EMC EMC), selected children
//    of a sequence are wrapped inside of it (the sequence keeps all its content). A sequence, which is in a layer by a
//    wrapper outside of it (a document of another producer; 14.6 allows that nesting too), is moved as any node: that
//    wrapper is changed or split. The reading order of E0 is that of the sequences, which do not move. (The layer of
//    the selected sequence itself, PDFContentLayers::getLayerOfNode, stays "none": its content is in the layer.)
//  - A reorder keeps the layer of a node: PDFContentCommandFactory::ReorderMode::KeepLayerAndTag of E0 does it
//    (the Copy command makes the layer wrap of a copy); FollowParent takes the layer of the new parent. Not changed.
//  - Refused with a text: nodes of more containers ("The objects moved to a layer must be on the page or in one form.";
//    R21-10); a node, whose layer is a membership dictionary ("The object is
//    shown by a visibility rule of the document (a membership dictionary); it cannot be moved to a layer.") or the /OC
//    of its XObject ("The image or form is assigned to a layer by its own dictionary; it cannot be moved to a layer
//    here."); a node inside of a text object (a TextShow: the layer is of the whole text object); a node, which the
//    content does not close, an Opaque node, a StateRun or a clipping path selected alone; a layer, which does not
//    exist or was deleted; the model not loaded; refused as unchanged, when every node is in that layer already.
//  - Bounds: PDFContentCommand::MAXIMUM_NODES_OF_COMMAND; the walks to an ancestor by PDFContentContainer::
//    MAXIMUM_DEPTH.
//  - Undo: the difference of the container, as every model command. The layers model is not changed by this command
//    (isLayersChanged false); the views learn the new layers of the nodes from the changed nodes.
//  - The objects moved (fix wave E4, FX28; the fact Layers of the frame -done, "1 object moved"): the command keeps the
//    nodes it moved to another layer (PDFContentLayerCommands::getMovedObjects); the session counts them over the
//    applied commands, an object moved twice once, an undone command not (PDFContentEditSnapshot::objectsMovedToLayers).
//
// Test rows (UnitTestsContentLayers; the written content compared token by token, the /Properties resources read back):
//   assignOne               "0 0 1 1 re f 2 0 1 1 re f", the first path to A: "/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re
//                           f" and /Properties << /MC0 A >>.
//   assignRun               "0 0 1 1 re f 0.5 g 2 0 1 1 re f 4 0 1 1 re f", the first and the second path: one wrapper
//                           around "0 0 1 1 re f 0.5 g 2 0 1 1 re f"; the third path is still gray (0.5 g leaks out of
//                           the wrapper as before).
//   assignNotAdjacent       the first and the third path of three: two wrappers of the same /MC0, the second path
//                           between them bare; the order of the three paths is unchanged.
//   assignTwoParents        a path of the page and a path inside of a group q ... Q: two wrappers, one inside of the
//                           group.
//   assignJoinsNeighbor     "/OC /MC0 BDC 0 0 1 1 re f EMC 2 0 1 1 re f", the second path to A: one wrapper around both.
//   assignMovesWrapper      "/OC /MC0 BDC 0 0 1 1 re f EMC" (A), the path to B: "/OC /MC1 BDC 0 0 1 1 re f EMC" with
//                           /MC1 B - one wrapper, not two nested.
//   assignSplitsWrapper     "/OC /MC0 BDC a b c EMC" (three paths), b to B: "/OC /MC0 BDC a EMC /OC /MC1 BDC b EMC /OC
//                           /MC0 BDC c EMC".
//   assignNone              "/OC /MC0 BDC 0.5 g 0 0 1 1 re f EMC": "0.5 g 0 0 1 1 re f" (the state run stays); b of
//                           the split row to none: "/OC /MC0 BDC a EMC b /OC /MC0 BDC c EMC".
//   assignNested            "/OC /MC0 BDC /OC /MC1 BDC a EMC EMC", a to none: "/OC /MC0 BDC a EMC".
//   assignTaggedSequence    "/P << /MCID 0 >> BDC 0.5 g a b EMC", the sequence to A: "/P << /MCID 0 >> BDC /OC /MC0 BDC
//                           0.5 g a b EMC EMC"; the structure model is the same object as before; "/OC /MC0 BDC /P <<
//                           /MCID 0 >> BDC a EMC EMC", the sequence to B: "/OC /MC1 BDC /P ... EMC EMC".
//   assignTaggedInside      "/P << /MCID 0 >> BDC a b EMC", b to A: "/P << /MCID 0 >> BDC a /OC /MC0 BDC b EMC EMC".
//   assignClipInside        "a q 0 0 5 5 re W n b Q c" - a and c selected: two wrappers (the group between them is not
//                           selected); a, the group and c selected: one wrapper around all three.
//   assignRefusals          a node under an OCMD; an image, whose XObject has /OC; a TextShow; an Opaque node; nodes of
//                           two pages; a deleted layer; the model not loaded; a path inside of a group inside of a
//                           wrapper: the model unchanged, the texts above.
//   assignUnchanged         a path of A assigned to A: refused as unchanged; a bare path to none: refused as unchanged.
//   assignReorderKeeps      a path of A brought to the front (KeepLayerAndTag): it is in a wrapper of A at its new
//                           place.
//   assignUndoRedoJson      apply, revert, apply; toJson, fromJson, execute on a fresh session ("layer:new1" after an
//                           add_layer of the same script).
// Mutations to name: the nodes of a run moved together to the place of the first run; a new wrapper nested into the
// old one; the wrapper not split (the neighbors change their layer too); the state run dropped by "none"; the MCID
// sequence wrapped from outside for a selected sequence (R22-11); a new /Properties name for a group, which has one.
//
// =====================================================================================================================
// CONTRACT 6 - DELETE LAYER (JSON "delete_layer": "layer", "content": "keep" | "delete")
// =====================================================================================================================
//
// What "deleted" means in the file. The object of the group becomes a membership dictionary without groups,
// << /Type /OCMD >>, AT THE SAME REFERENCE (PDFOptionalContentWriter::createNeutralMembership; ISO 32000-2, 8.11.2.2: a
// membership dictionary, whose /OCGs is not present, has no effect on the visibility of its content). So everything
// of the document, which names the group where a group OR a membership dictionary may stand, stays valid without
// being rewritten: every property list of /Properties of every page, form and pattern (the wrappers "/OC /name BDC" of
// content the editor never opened), and /OC of every XObject and annotation. Their content is always visible. This
// is the reason for the tombstone: no content stream and no large stream dictionary has to be rewritten to keep a
// file valid, and nothing of the document has to be found by following references.
// The places, which need a GROUP, are cleaned (PDFOptionalContentWriter, contract 7): /OCGs, /D and /Configs of
// /OCProperties, /OCGs of the membership dictionaries and /State of the SetOCGState actions.
//
// The uses are found by ONE FLAT PASS over the indirect objects of the document (PDFContentLayerCounter::
// collectUsage; any thread, the document is immutable):
//   - every indirect object of the storage is visited once, in the order of the object numbers; inside of it the
//     direct arrays and dictionaries (and the dictionary of a stream) are walked to the depth
//     MAXIMUM_DIRECT_DEPTH, NO reference is followed. So an action is found wherever it is reached from - the catalog
//     (/OpenAction, /AA), the outline, annotations (/A, /AA), pages (/AA), form fields (/AA) and every /Next chain -
//     without a walk of those graphs: a dictionary of the file is a part of exactly one indirect object. A cycle
//     (a /Next chain, which returns to its beginning) and a node shared by two paths cannot be met twice by
//     construction; the "visited set" of the pass is the set of the object numbers, each taken once.
//   - a dictionary with /Type /OCMD: the groups of /OCGs (a reference, a direct array, or ONE reference to an array)
//     are uses to clean; its /VE (ISO 32000-2, 8.11.2.2: nested arrays of /And, /Or, /Not with groups) is walked with
//     one PDFObjectWalk for all the expressions of the pass (references inside of an expression ARE followed here:
//     depth PDFContentLayersModel::MAXIMUM_ORDER_DEPTH, one visited set - a sub-array, which contains itself or is
//     shared by two expressions, is read once): every group met is USED IN AN EXPRESSION.
//   - a dictionary with /S /SetOCGState: the groups of /State (a direct array, or one reference to an array).
//   - the object, which holds such a dictionary, must be replaceable (a dictionary, or a stream not above
//     PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE); else it is a blocked object of the group.
//   - bounds: the nodes of the pass by PDFObjectWalk::DEFAULT_MAXIMUM_NODES, the entries by
//     PDFContentLayerUsage::MAXIMUM_ENTRIES, the depth above; beyond any of them the usage is not complete.
//   - then the pages: PDFResourceWalk over all pages (its own visited set and depth limit: a form shared by two pages
//     is one owner), an owner (a page, a form, a tiling pattern) USES a group, when /Properties of its resources has
//     the group as a value or /XObject of its resources has an XObject, whose /OC is the group; pageCount of the
//     group is the number of the pages, which are or reach such an owner (PDFResourceWalkResult::getPageIndices). The
//     content of annotation appearances and of glyph procedures of Type 3 fonts is not counted and is never edited.
//   The dialog "Delete Layer..." (zadani.md 12.2) shows pageCount; the GUI starts collectUsage in a worker, when the
//   dialog opens, and gives the result to the command. A command without a usage (a script, a test), or with a usage
//   of another revision of the replaced objects, collects it itself in apply, in the thread of the session.
//
// The command:
//  - In: a layer of the model, the content mode, the usage (may be nullptr).
//  - Refused with a text, the model unchanged:
//      the layer is used in an expression: "The layer “%1” is used by a visibility expression of the document
//        (object %2) and cannot be deleted." with the object number of the first PDFContentLayerUsage::Uses::
//        expressionOwners;
//      a blocked object: "The layer “%1” is used at a place of the document, which the editor cannot change (object
//        %2)."; %1 is the name of the layer quoted by PDFContentJson::quoteForMessage (control and format
//        characters removed, at most 32 characters);
//      the usage is not complete: "The document uses its layers at too many places to delete one safely.";
//      the order is not complete (pdfcontentlayers.h); the layer does not exist; the model is not loaded;
//      what replaceObject refuses (MAXIMUM_REPLACED_OBJECTS).
//  - Out, in this order: (1) the model = withDeletedLayer; (2) the objects of PDFOptionalContentWriter::write and
//    writeDeletedUses -> replaceObject; (3) the LOADED containers (not read-only), in the order of their keys:
//      KeepContent    every wrapper of the layer is dissolved (PDFContentCommandWork::dissolveMarkedContent: its
//                     content and its state runs stay at their place); an Image or a use of a form, whose XObject
//                     names the layer by /OC, is left as it is (the /OC now names the tombstone).
//      DeleteContent  the content of the layer is "the objects of a layer" of contract 4 (PDFContentLayers::
//                     getContentOfLayer; the same objects the tab Layers counts and marks) - the content inside of ANY
//                     wrapper of the layer, every ancestor, not the nearest one (fix wave E4, R22-2; ISO 32000-2,
//                     8.11.2.1: content nested in optional content of more groups is visible only when all of them are
//                     on, so it belongs to each), and the content under a membership dictionary, which cannot be
//                     visible without the layer (fix wave E4, R23-2, decision 5; 8.11.2.2, Table 97: no /VE and /P
//                     /AllOn with the layer in /OCGs, or /P /AnyOn - the default - whose only group outside of the
//                     layers deleted in the session is the layer, or none of whose groups is outside of them; the
//                     content of /AnyOff, /AllOff and of /AnyOn with another group stays, the dictionary is cleaned as
//                     contract 7 says). R25-4, ONE rule for a loaded page, a page never loaded and either order of the
//                     commands: a membership dictionary is read as the document the session was opened with has it
//                     (not the session's copy, out of which every deletion cleans its group) and EVERY layer deleted
//                     in the session counts as gone, whatever its mode (Table 97: a reference to a deleted object is
//                     ignored) - so /AnyOn [A B] with B deleted with "Keep Content" and A with "Delete Content" loses
//                     its content in either order: a DeleteLayer (of either mode) also removes, for every layer deleted
//                     with its content by an EARLIER command, the content its own deletion has just made belong to that
//                     layer (no wrapper dissolved, nothing else). Every painting object inside of such a wrapper (also inside of nested groups
//                     and of a wrapper of another layer inside of it) and every Image / form use of an XObject with
//                     /OC of the layer (or of such a membership dictionary) is deleted as the
//                     Delete command deletes it (PDFContentCommandWork::removeNode: R-3 residual state, the consistency
//                     of the structure of zadani_jadro.md 4.12 - a tagged sequence, which loses its last content,
//                     leaves the structure). A wrapper of the layer inside of BT ... ET (14.6.1 allows it): each show
//                     inside of it becomes "[n] TJ" with the same move (9.4.3, Table 107; ' keeps T*, " keeps Tw Tc
//                     T*), so the text after it stays where it was (8.11.3.1: the text position is updated also for
//                     hidden content); a show of an unknown width refuses the command ("A part of a text of the layer
//                     has no known width, so it cannot be deleted without moving the rest of the text."). Then every
//                     wrapper of the layer is dissolved (what is left in it: state runs, clipping paths - they apply
//                     also to hidden content, 8.11.3.1 - and emptied wrappers of other layers). ONE place does this for
//                     a container (the command and createRemoveLayerContent of the run).
//    A read-only container (a form created in this session, a container with an issue, which forbids editing) is
//    left alone: its wrappers name the tombstone.
//  - The pages the editor has NOT opened (and a container loaded after the command):
//      KeepContent    nothing is rewritten. Their wrappers stay with a property list, which names the tombstone:
//                     valid, always visible. (The plan said "the wrappers go"; they go from the loaded containers
//                     only - a deliberate difference, written into the stage report.)
//      DeleteContent  the run of the tool removes the content AFTER the main write (PDFDocumentToolContent, package
//                     P42 owns pdfdocumenttool_content.* in this stage): for every layer of
//                     PDFContentLayersModel::getDeletedLayers with DeleteContent it takes the written document, finds
//                     the owners, which still name the reference of the layer (PDFResourceWalk as above), and rewrites
//                     them through the tree builder and the stream writer in batches of DELETE_BATCH_PAGES pages: a
//                     scratch session of the written document (the membership dictionaries and the property lists are
//                     read in the document of the run, because the main write cleaned the deleted groups out of them,
//                     with every layer deleted in the session as gone - the rule of the loaded containers above),
//                     loadContainer of the pages of the batch and of the
//                     forms and tiling-pattern cells they reach (PDFResourceWalk of the batch; the cells and the forms
//                     inside of them in rounds, at most PDFContentEditSession::MAXIMUM_CONTAINER_NESTING), one
//                     createRemoveLayerContent per container (the same change as the command's DeleteContent),
//                     createSnapshot, PDFContentDocumentWriter::write with the pages the user skipped and the pages
//                     with an error skipped; the next batch works on the document of the previous one. One batch is
//                     in memory at a time.
//                       A page, which cannot be rewritten (its container does not load, the change is refused, the
//                       writer reports an error of the page), and EVERY page of the batch, which reaches a container
//                       that keeps content of the layer (a form or a cell, which names the layer and does not load, a
//                       read-only or refused container, a changed form the writer leaves out because a skipped page
//                       uses it too - PDFContentWriteResult::skippedContainers; R22-7) is an ERROR OF THE WRITE of
//                       that page with the text "The
//                       content of the deleted layer \"%1\" could not be removed from page %2; it stays there and is
//                       always visible." - shown by the dialog of the apply errors (-apply-error) with the errors of
//                       the main write; "Skip Page N" keeps that page as the main write made it, "Back to Editing"
//                       discards the run. Content inside of an Opaque node is not found and stays (no error: the
//                       editor never claims to edit an Opaque node).
//                       Progress: one step per page of the batches, after the steps of the main write. Cancellation:
//                       the control is asked between the pages; a canceled run produces no document (as every
//                       canceled run of the tool).
//                     A container loaded in the editor after the command and before the write shows the objects of
//                     such a layer as hidden and locked: PDFContentEditSession::isNodeHidden and isNodeLocked answer
//                     true for a node, whose layer wrapper names a layer deleted with DeleteContent (the hook of the
//                     session; no load filter). Such a container is not changed by the session, so it is one of the
//                     "not opened" pages for the run.
//  - Undo before the write: an ordinary undo step - the model, the replaced objects and the loaded containers return;
//    nothing of the document was touched. After the write the document is a new one and the session is replaced.
//  - Text of undo: "Delete Layer". JSON as above; a script names no usage.
//
// Test rows (UnitTestsContentLayers; documents written by the test; the objects after the command read through
// PDFContentEditSession::getObject, the written document read back):
//   deleteKeepLoaded        page 1 "/OC /MC0 BDC 0.5 g 0 0 1 1 re f EMC 2 0 1 1 re f" (A), keep: the content is "0.5 g
//                           0 0 1 1 re f 2 0 1 1 re f"; the object A is << /Type /OCMD >>; the model has no A.
//   deleteContentLoaded     the same page, delete: the content is "0.5 g 2 0 1 1 re f" (the residual state run keeps
//                           the second path gray) - by hand: the path is removed, its leak 0.5 g stays.
//   deleteKeepNotLoaded     page 2 (never loaded) has a wrapper of A: after the write its content stream is byte for
//                           byte the original, its /Properties still names the reference of A, and that object is
//                           << /Type /OCMD >> in the written document; a renderer of the written document draws the
//                           content of the wrapper (visible) although A was /OFF before.
//   deleteContentNotLoaded  the same with delete, through the run of the tool: the content stream of page 2 has lost
//                           the path of the wrapper and kept the rest; the fact of the result counts it.
//   deleteContentSharedForm a form with a wrapper of A used by pages 2 and 3 (none loaded): pageCount of A is 2; after
//                           the run the form stream was rewritten ONCE (one new stream object or one changed object)
//                           and both pages draw it without the content of A.
//   deleteContentXObject    an image XObject with /OC A used on page 2: delete removes its Do; keep leaves it and it
//                           is drawn.
//   deleteContentPageError  page 2 has an unbalanced content, which the tree builder refuses: the run reports the
//                           error of page 2 with the text above; with "Skip Page 2" the document is written and page 2
//                           is what the main write made.
//   deleteContentNested     "/OC /MC0 BDC a /OC /MC1 BDC b /Im1 Do EMC EMC c /OC /MC1 BDC d EMC", delete A: "/OC /MC1
//                           BDC EMC c /OC /MC1 BDC d EMC".
//   deleteContentInText     "BT /F1 12 Tf /OC /MC0 BDC (secret) Tj EMC (public) Tj ET" (Helvetica): "[-2723] TJ"
//                           instead of the show; ' -> "T* [-2723] TJ"; "1 2 (secret) \"" -> "1 Tw 2 Tc T* [-3723] TJ";
//                           a text object inside of A is deleted whole; undo gives the show back.
//   deleteContentNestedNotLoaded  the same through the run of the tool on a page never loaded.
//   deleteContentMembership the membership dictionaries M1 [A], M2 [A B] /AllOn, the direct MD /OCGs A, an image of /OC
//                           M1 (removed with A), M3 [A B] and M4 [A] /AnyOff (kept); then B: the content of M3 (now
//                           without a group outside of the deleted ones) goes too.
//   deleteContentMembershipNotLoaded  the same through the run of the tool on a page never loaded.
//   deleteContentAnyOnOrder M3 [A B]: B deleted with "Keep Content" and A with "Delete Content", in both orders: the
//                           content of M3 goes on the loaded page and, by the run, on the page never loaded (R25-4).
//   writeParentCycle        the walk up /Parent of the writer (R25-6): a root /Pages node in a /Parent cycle, no
//                           /Resources anywhere, AssignLayer: the page is written with the new /Properties entry alone.
//   deleteDirectMembershipSharedParent  two pages inherit one /Pages node with the direct /MC0 [A B] /AllOn (R25-6):
//                           DeleteLayer A (keep): both written pages have /MC0 [B] /AllOn.
//   deleteContentSharedFormError  a form F with A drawn by page 2 (read-only, with content of A of its own) and page
//                           3: errors of pages 2 and 3; "Skip Page 2": the error of page 3; pages 2 and 3 skipped: F
//                           unchanged.
//   deleteContentPatternCell the cell of a tiling pattern with a wrapper of A on a page never loaded: removed.
//   deleteContentBatches    DELETE_BATCH_PAGES + 2 pages with a wrapper of A: all are rewritten (two batches).
//   deleteContentCanceled   the control canceled after the first page of the batches: no document.
//   deleteLoadedLater       delete with DeleteContent, then page 2 is loaded: isNodeHidden and isNodeLocked are true for
//                           the wrapper of A and the path inside, false for the rest; with KeepContent both are false.
//   deleteRefusedExpression << /Type /OCMD /VE [/And A [/Not B]] >> in the document: deleting A and deleting B are
//                           refused with the text and the object number; C is deleted.
//   deleteExpressionCycle   20 0 obj [/Or A 20 0 R] as /VE: the pass ends, A is used in an expression.
//   deleteExpressionShared  two membership dictionaries with /VE 21 0 R: A is used in an expression; the first owner is
//                           named.
//   deleteActionChainCycle  two SetOCGState actions, each the /Next of the other, both with A in /State: both objects
//                           are cleaned once; the pass ends.
//   deleteActionPlaces      the action as /OpenAction of the catalog (direct), as /A of an outline item, as /A of a
//                           link annotation, as /AA /O of a page and as /AA of a form field: each is cleaned.
//   deleteBlockedObject     25 0 obj [ << /S /SetOCGState /State [/OFF A] >> ] (an array object holding the action):
//                           refused with the text of the blocked object.
//   deleteUsageStale        a usage collected before another command replaced an object: the command collects again
//                           (the result is that of a command without a usage).
//   deleteUsageBound        a usage with isComplete false: refused.
//   deleteNewLayer          a layer created in this session and deleted: its object is the neutral membership, the
//                           lists of /OCProperties do not name it; after the write the document has no group for it.
//   deleteUndoRedoJson      apply, revert (the model, the objects and the page content are what they were), apply;
//                           toJson, fromJson, execute on a fresh session.
//   deleteWithStructure     a tagged sequence with all its content in A, delete: the sequence leaves the structure as
//                           after Delete; and one write with a tag change and a new layer: /OCProperties and
//                           /StructTreeRoot of the written catalog are both there (the replaced catalog and the
//                           structure step of the document writer compose).
// Mutations to name: the group removed from /OCGs without the tombstone (the object left a group); /OFF not cleaned
// in /Configs; the /VE check left out; a reference followed in the flat pass (the cycle row does not end or counts
// twice); the form rewritten once per page; the page error swallowed; isNodeLocked not answering for a container
// loaded later; the batch reading the document of the session instead of the written one.

/// The commands of the layers (see the head of this file)
class PDF4QTLIBCORESHARED_EXPORT PDFContentLayerCommands
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentLayerCommands)

public:
    PDFContentLayerCommands() = delete;

    /// The depth, to which the flat pass of the uses walks the direct arrays and dictionaries of one indirect object
    static constexpr int MAXIMUM_DIRECT_DEPTH = 64;

    /// The pages of one batch of the run, which removes the content of a deleted layer from the pages not opened
    static constexpr PDFInteger DELETE_BATCH_PAGES = 16;

    /// JSON keys (besides "type" and "ids")
    static constexpr const char* KEY_LAYER = "layer";
    static constexpr const char* KEY_NAME = "name";
    static constexpr const char* KEY_ON = "on";
    static constexpr const char* KEY_PRINT = "print";
    static constexpr const char* KEY_EXPORT = "export";
    static constexpr const char* KEY_LOCKED = "locked";
    static constexpr const char* KEY_PARENT = "parent";
    static constexpr const char* KEY_INDEX = "index";
    static constexpr const char* KEY_CONTENT = "content";

    /// AddLayer, JSON "add_layer"
    static PDFContentCommandPointer createAddLayer(QString name);

    /// RenameLayer, JSON "rename_layer"
    static PDFContentCommandPointer createRenameLayer(PDFObjectReference layer, QString name);

    /// SetLayerProperties, JSON "set_layer_properties" (a name inside of \p properties is allowed: one step for the
    /// card, which sets more values at once)
    static PDFContentCommandPointer createSetLayerProperties(PDFObjectReference layer, PDFContentLayerProperties properties);

    /// ReorderLayer, JSON "reorder_layer" (PDFContentLayersModel::withMovedLayer)
    static PDFContentCommandPointer createReorderLayer(PDFObjectReference layer, PDFObjectReference parent, PDFInteger index);

    /// DeleteLayer, JSON "delete_layer" (contract 6)
    /// \param layer The layer
    /// \param mode What happens to its content
    /// \param usage The uses of the groups of the document (may be nullptr: the command collects them)
    static PDFContentCommandPointer createDeleteLayer(PDFObjectReference layer, PDFContentLayerContentMode mode, PDFContentLayerUsagePointer usage);

    /// The run of the tool (contract 6, the pages the editor has NOT opened, DeleteContent): one command per loaded
    /// container of a scratch session, which removes the content of \p layers from \p container exactly as DeleteLayer
    /// with DeleteContent removes it from a loaded container (the layers need not be in the layers model: in the
    /// written document the reference of a deleted group is its tombstone). Not a command of a script (its type
    /// "remove_layer_content" is not registered, toJson is empty); refused as DeleteLayer refuses the change of a
    /// container. A container, which holds no content of the layers, is not changed (the command succeeds).
    /// \param original The document of the run before the main write (PDFContentLayers::getContentOfLayer: the
    ///        membership dictionaries, out of which the write cleaned the deleted groups, are read there); it must
    ///        outlive the command (the scratch session of a batch)
    /// \param goneLayers EVERY layer deleted in the session, whatever its mode (R25-4: a membership dictionary /AnyOn,
    ///        all of whose groups are among them, goes with a layer of \p layers among its groups); \p layers are a
    ///        part of it
    static PDFContentCommandPointer createRemoveLayerContent(PDFContentContainerKey container,
                                                             std::vector<PDFObjectReference> layers,
                                                             std::set<PDFObjectReference> goneLayers,
                                                             const PDFDocument* original);

    /// The loaded container holds content of one of \p layers, which DeleteContent removes (PDFContentLayers::
    /// getContentOfLayer with \p original and \p goneLayers, as createRemoveLayerContent): the run of the tool tells by
    /// it, whether a container it cannot change keeps such content
    static bool hasLayerContent(const PDFContentEditSession* session,
                                const PDFContentContainerKey& container,
                                const std::vector<PDFObjectReference>& layers,
                                const std::set<PDFObjectReference>& goneLayers,
                                const PDFDocument* original);

    /// AssignLayer, JSON "assign_layer" (contract 5)
    /// \param nodes The nodes of one container
    /// \param layer The layer; a reference, which is not valid: no layer
    static PDFContentCommandPointer createAssignLayer(std::vector<PDFContentNodeReference> nodes, PDFObjectReference layer);

    /// The reference of the layer an AddLayer command created by its last apply (for the row, which the tab Layers
    /// selects after the command); a reference, which is not valid, for a command of another kind, for a null pointer
    /// and before the first apply
    static PDFObjectReference getAddedLayer(const PDFContentCommandPointer& command);

    /// The objects an AssignLayer command moved to another layer by its last apply (the fact Layers of the run of the
    /// tool: PDFContentEditSnapshot::objectsMovedToLayers): the named nodes of the runs, whose layer changed - a node
    /// named in the layer of the command already is not moved; for a tagged sequence named without a layer its
    /// children; never a state run or a clipping path, which a run carries. An empty list for a command of another
    /// kind, for a null pointer and before the first apply.
    static std::vector<PDFContentNodeReference> getMovedObjects(const PDFContentCommandPointer& command);
};

}   // namespace pdf

#endif // PDFCONTENTCOMMANDS_LAYERS_H
