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

#ifndef PDFCONTENTGROUPS_H
#define PDFCONTENTGROUPS_H

#include "pdfcontentcolor.h"
#include "pdfcontentnode.h"
#include "pdfglobal.h"
#include "pdfobject.h"

#include <QCoreApplication>
#include <QRectF>
#include <QString>

#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace pdf
{
class PDFContentEditSession;
class PDFDocument;
class PDFOperationControl;

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading). Plan: zadani_jadro.md 4.10 (form XObjects),
// 4.8 (transparency groups), 4.4 (R-2, R-5, R-6); zadani_gui.md 4.19 (the cards Shared content, Transparency);
// zadani.md 2.9. The declarations and the comments are the contract of the package; the bodies are in
// pdfcontentgroups.cpp, the commands in pdfcontentcommands_groups.h.
//
// =====================================================================================================================
// CONTRACT 8 - FORM XOBJECTS: THE SHARED CONTAINER, THE NUMBER OF USES, A UNIQUE COPY
// =====================================================================================================================
//
// What exists since stage E0 and is not changed: the content of a form XObject is ONE container of the session
// (PDFContentContainerKey::createForm(reference)), shared by all its uses - a use is a FormUse node, which names the
// form by PDFContentNode::Data::xobject. The space of the container is the form space (ISO 32000-2, 8.10.1: at Do the
// form matrix /Matrix is concatenated with the current transformation matrix, then /BBox clips); its resources are
// its own /Resources, or - a form without them - those of the caller the session built it for
// (PDFContentEditSession::getBuildPlace). Its initial state is the state at the place of the FIRST use the session met
// (a form inherits the graphics state of its Do): a property the form does not set itself is "Inherited"
// (PDFContentSymbolicState::isInherited) - its value is known for that one use only, so rule R-2 treats it as unknown
// and bakes it, and a card shows the label Inherited.
//
// "Edit all N uses" is the shared container edited as it is: every command inside changes the one container, every
// loaded page, which uses the form, draws the new version at once (PDFContentEditSession::getDirtyPages names them),
// a page loaded later builds its use over the same container, and the write writes the form once. Nothing is added
// for it in the core.
//
// The number of uses N (the card Shared content, the tag of the isolation bar, the row of the tab Objects; the same
// rule counts the objects, which use a tiling pattern - contract 11 in pdfcontentcommands_groups.h):
//   N = (the uses in the LOADED containers: the FormUse nodes of the form - for a pattern the Path and TextObject
//        nodes, whose fill or stroke is the pattern - counted exactly, PDFContentSharedContent::getUses)
//     + (the owners NOT loaded, which name the object in their resources: one each).
//   An owner is what PDFResourceWalk reports for all pages: a page, a form XObject, a tiling pattern, an annotation
//   appearance stream, a glyph procedure of a Type 3 font, the group of a soft mask - each once (a form used by two
//   pages is one owner), /XObject of its resources for a form, /Pattern for a pattern. The owners, which are no
//   containers of the editor (appearance streams, Type 3 glyphs, soft mask groups), always count as not loaded: a
//   change of the shared content changes them too, and the card must not say "1 use" for a form an annotation draws.
//   So N is exact, when every owner is loaded, and a lower bound otherwise (a page not loaded, which draws the form
//   twice, counts once); PDFContentSharedUses::isExact says which, and the GUI writes "N" or "at least N" (the frames
//   show the exact form only). The pages: of a loaded container its page (PDFContentEditSession::getFormPath), of an
//   owner PDFResourceWalkResult::getPageIndices.
//   The owners come from ONE background job per session (PDFContentSharedContent::collectOwners; QtConcurrent::run by
//   the GUI service of package P43, the document of PDFContentEditSession::getDocumentWithReplacedObjects, a
//   PDFOperationControl; it reads only that immutable document). It is started when the tool opens, and again when
//   the table of replaced objects changes. Until its result is there, N counts the loaded containers only and
//   isExact is false. Bounds: those of PDFResourceWalk, and PDFContentSharedOwners::MAXIMUM_ENTRIES pairs
//   (object, owner) - beyond it the result is not complete and every N is a lower bound.
//   A form or a pattern, which is a new object of the session, has no owner in the document: its N is exact.
//
// MakeFormUnique (JSON "make_form_unique": "id" = the FormUse node):
//  - In: one FormUse node of a loaded container, which is not read-only.
//  - Out: a NEW form object of the session (PDFContentEditSession::addNewObject) and the node naming it: Data::xobject
//    = the provisional reference, the node modified - as ReplaceImage of stage E3 gives an image node another XObject.
//    The stream writer writes "/<name> Do" with a NEW name of the /XObject resources of the container
//    (PDFContentResources::addObject(XObject, "Fm", reference)); the old name stays for the other uses of that
//    container (an entry nothing uses any more is dropped by the stream writer as for every resource). Nothing else of
//    the use changes: its place, its matrix, its state, its override, its layer wrapper and its tag.
//  - The copy = the stream dictionary of the form as the session sees it (PDFContentEditSession::getObject: a replaced
//    dictionary included), every key copied BY VALUE - so every reference stays that reference: /Resources (the
//    resources by reference; a direct resource dictionary is copied as a direct value, the objects it names are
//    shared), /Group (the copy is a transparency group, when the original is), /OC (the copy is in the same layer by
//    its dictionary), /Metadata, /Matrix, /BBox, /Ref, /OPI, /Name; the forms it uses (nested forms) stay shared:
//    ONLY THIS LEVEL becomes unique. NOT copied: /StructParents and /StructParent (ISO 32000-2, 14.7.5.4: they are
//    the keys of the parent tree for the content of this very object - a copy with the same key would claim the same
//    structure elements twice), /PieceInfo and /LastModified (private data of an application about the original).
//    The stream data: the same bytes with the same /Filter and /DecodeParms, when the form has no /StructParents.
//  - No MCID in the copy. When the form has /StructParents (its content has marked-content sequences of the
//    structure), the content of the copy is written anew from the loaded container of the form with every BDC of
//    a tagged sequence (PDFContentNode::Data::mcid) changed: a property list, whose only key is /MCID, becomes no
//    property list - "/P << /MCID 3 >> BDC" is written as "/P BMC"; a property list with other keys keeps them as
//    a direct dictionary - "/Span << /MCID 4 /ActualText (x) >> BDC" is written as "/Span << /ActualText (x) >> BDC",
//    also when the original named it through /Properties. Every other byte of the content is the original
//    (PDFContentOperationList: the operations, which are not touched, are copied by their bytes); the new stream holds
//    the decoded content (its encoding is the choice of the writer). The structure model is NOT changed: the original
//    form keeps its sequences and its place in the parent tree; the copy is content without structure (an artifact for
//    a reader of the structure - the card says nothing about it in this stage).
//  - Refused with a text: the node is no use of a form ("The object is not a form XObject."); the container of the
//    form has changes, which are not applied ("The content of the form was changed. Apply or undo the changes inside
//    of it before this use gets its own copy." - the copy is made from the stream of the document, it would lose
//    them); a form with /StructParents, whose container is not loaded, is read-only or has an Opaque node ("The form
//    has tagged content, which cannot be read whole; a copy would break the structure of the document."); the stream
//    of the form cannot be read; a copy above PDFContentEditSession::MAXIMUM_REPLACED_OBJECT_SIZE bytes of data.
//  - After the command the container of the copy is loaded by the session (execute requests the forms of new
//    objects) and is READ-ONLY UNTIL THE CHANGES ARE APPLIED - the rule of every form, which is a new object of the
//    session (PDFContentIssue::Kind::PastedForm; the document writer writes no container of a provisional key in this
//    stage). The card Shared content then shows no radio buttons (the copy has one use), "Enter Group" works (the
//    content is shown) and a note of the package says that the copy can be edited after the changes are applied.
//  - Undo: the difference of the container; the new object is dropped, when the undone command leaves the undo stack
//    (PDFContentCommand::getNewObjects). Never merged. Text: "Make Use Unique".
//
// Thread: PDFContentSharedContent::collectOwners - any thread (the document only); everything else the thread of the
// session.
//
// Test rows (UnitTestsContentGroups; documents written by the test):
//   usesLoaded              page 1 draws the form twice, page 2 once, both loaded: N = 3, exact, pages 1 and 2.
//   usesNotLoaded           only page 1 loaded, the owners collected: N = 2 + 1 = 3, not exact, pages 1 and 2; before
//                           the owners arrive: N = 2, not exact, page 1.
//   usesSharedOwner         the form is drawn by a form G, which pages 2 and 3 draw (nothing loaded but page 1, which
//                           does not use it): N = 1 (the owner G once), pages 2 and 3.
//   usesAppearance          an annotation appearance stream draws the form and page 1 (loaded) once: N = 2, not exact.
//   usesOwnersCycle         a form, which names itself in its resources: collectOwners ends; it is one owner of
//                           itself.
//   usesNewObject           a form pasted in this session, used twice on page 1: N = 2, exact.
//   uniqueCopiesKeys        a form << /Type /XObject /Subtype /Form /BBox [0 0 10 10] /Matrix [1 0 0 1 5 5] /Resources
//                           7 0 R /Group << /S /Transparency >> /OC 8 0 R /PieceInfo << >> /LastModified (D:2026)
//                           /Filter /FlateDecode /Length n >> (no /StructParents): the copy has /Type, /Subtype, /BBox,
//                           /Matrix, /Resources 7 0 R, /Group, /OC 8 0 R and the same encoded bytes with /Filter; no
//                           /PieceInfo, no /LastModified.
//   uniqueStripsTags        a form with /StructParents 3 and the content "/P << /MCID 0 >> BDC 0 0 1 1 re f EMC /Span
//                           << /MCID 1 /ActualText (x) >> BDC 2 0 1 1 re f EMC /OC /MC0 BDC 4 0 1 1 re f EMC": the copy
//                           has no /StructParents and the decoded content "/P BMC 0 0 1 1 re f EMC /Span <<
//                           /ActualText (x) >> BDC 2 0 1 1 re f EMC /OC /MC0 BDC 4 0 1 1 re f EMC"; the structure model
//                           of the session is the same object as before.
//   uniqueUse               the page "q 1 0 0 1 10 10 cm /Fm0 Do Q /Fm0 Do", the first use: "q 1 0 0 1 10 10 cm /Fm1 Do
//                           Q /Fm0 Do" with /Fm1 the new object and /Fm0 the old one; a page with one use only:
//                           /XObject has the new entry and no /Fm0 any more.
//   uniqueNested            the form draws another form H: the copy names the same H.
//   uniqueRefusals          an image node; a form, whose container has an unapplied change; a form with
//                           /StructParents and an Opaque node: the model unchanged, the texts above.
//   uniqueReadOnlyAfter     after the command the container of the copy is loaded and read-only with the issue
//                           PastedForm; a Delete inside is refused; after the write and a new session it is editable.
//   uniqueWritten           the written document: the page draws the new form, the old form is unchanged, both
//                           render as before (the same bitmap of the page as before the command).
//   uniqueUndoRedoJson      apply, revert, apply; toJson, fromJson, execute on a fresh session.
// Mutations to name: /StructParents copied; the MCID kept in the copy; the old form changed instead of a copy; the
// nested form copied too; the resources copied as new objects; the other use of the page renamed too; an owner
// counted once per page.
//
// =====================================================================================================================
// CONTRACT 9 - A TRANSPARENCY GROUP
// =====================================================================================================================
//
// A transparency group of the editor is a form XObject with /Group << /S /Transparency ... >> (ISO 32000-2, 11.6.6,
// the table of the entries of a transparency group attributes dictionary; PDF 1.7, Table 7.13). The tab Objects and
// the card Selection call its use "Transparency group" (PDFContentTransparencyGroups::isGroup). A form without /Group
// is a plain form: it has no group rows, and it is not made a group by a check box (a form with a group dictionary is
// composited as a whole, a form without one object by object - "both unchecked" would not be the plain form). The
// group of a PAGE (/Group of the page object) is never read here and never touched.
//
// SetTransparencyGroup (JSON "set_transparency_group": "id" = the use, "isolated", "knockout", "space"):
//  - In: one FormUse node, whose form is a transparency group; any of: isolated, knockout, the blending space (a
//    PDFContentColorSpace, or "none").
//  - Out: the stream of the form with a changed dictionary, given to PDFContentCommandWork::replaceObject at the
//    reference of the form (a stream by a stream: the data are the same object; refused above
//    MAXIMUM_REPLACED_OBJECT_SIZE with the text of replaceObject). /Group is written as a DIRECT dictionary (an
//    indirect /Group object is read, its keys are copied, and the form names the direct copy - the old object may be
//    shared by other forms and is not changed): /S /Transparency, /I and /K written explicitly as booleans (both,
//    whenever the command writes the dictionary), /CS as below; every other key of the old dictionary kept.
//  - The blending space /CS (ISO 32000-2, 11.6.6): a device space by its name (/DeviceGray, /DeviceRGB, /DeviceCMYK),
//    or a CalGray, CalRGB or ICCBased space of the document by reference (PDFContentColorSpace::isBlendSpace; the
//    list: PDFContentColorSpaces::list - the groups "Device" and "Profiles in the document" without Lab). Not allowed:
//    Lab, Indexed, Separation, DeviceN, Pattern ("A transparency group cannot blend in this color space."), and an
//    ICCBased space, whose profile is no profile of gray, RGB or CMYK data: 11.3.4 and 11.6.6 exclude the
//    "lightness-chromaticity ICCBased colour spaces" (L*a*b*, L*u*v*, HSV, ...). isBlendSpace answers by the
//    signature of the data color space the resolver of the spaces noted (PDFContentColorSpace::profileSpace: the
//    bytes 16 - 19 of the header of the profile; 'GRAY', 'RGB ' and 'CMYK' are taken), so the list of the card
//    offers no other profile; the COMMAND does not trust the value it is given (a plain value of its caller) and
//    reads the signature of the profile itself (a profile, which cannot be read, is refused). /CS is
//    kept only for an ISOLATED group (11.6.6: a group, which is not isolated, blends in the space of its parent): a
//    command, which sets isolated false, removes /CS; a space for a group, which is not isolated (after the
//    command), is refused ("Only an isolated group has a blending space of its own."); "none" removes /CS (the group
//    inherits the space of its parent). The combo of the card is disabled, while Isolated is unchecked.
//  - A /CS, which is REQUIRED, is never taken away (11.6.6, the entry CS: "this entry shall be present ... for any
//    transparency group XObject that has no parent group or page from which to inherit - in particular, one that is
//    the value of the G entry in a soft-mask dictionary of subtype Luminosity"): a command, which would remove the
//    /CS of a form (isolated false, or the space "none"), is REFUSED, when the form is the /G of a luminosity soft
//    mask of the document - "The form is also the group of a luminosity soft mask, which needs a blending space of
//    its own: the space cannot be removed. Give this use its own copy of the form first." Refused and not silently
//    kept: "/I false with a /CS" is what the user did not ask for, and the copy of MakeFormUnique (contract 8) is
//    the group of no mask and takes the change. The command finds the masks by one pass over the dictionaries of
//    the document (the direct dictionaries down to 6 levels, at most 16 000 000 entries), only when a /CS would be
//    removed; a form, which is a new object of the session, is the group of no mask. Beyond that budget the answer
//    is NOT KNOWN, and the command refuses with a text of its own, which does not say, that the form is such a group
//    (R22-12): "The document is too large to find out, whether the form is also the group of a luminosity soft
//    mask, which needs its blending space: the space cannot be removed. Give this use its own copy of the form
//    first." (No test row: a document of that size cannot be made in a test.)
//  - The group is shared by the uses of the form: the card says the number (contract 8).
//  - A form, which is a new object of the session (a group made by MakeTransparencyGroup before the write), is
//    changed the same way (replaceObject accepts a new object).
//  - Refused as unchanged, when the dictionary would be equal. Undo: the replaced object. Never merged (the engine
//    merges no command, which replaces an object). Text: "Change Transparency Group".
//  - The canvas of the editor draws a group with simple opacity (the note of the card); the loaded containers need no
//    new version.
//
// MakeTransparencyGroup (JSON "make_transparency_group": "ids"): a new group of the selection.
//  - In: nodes (distinct) of ONE container, which is loaded and not read-only, all children of ONE parent, forming
//    ONE RUN of siblings: between the first and the last selected node only selected nodes and state runs may
//    stand. Refused otherwise - "The objects of a transparency group must follow each other in the content: another
//    object stands between them. Select it too, or change the order first." - because the group stands at ONE place
//    of the order and an object between would get in front of or behind all of them (R-3; the Group command of E0
//    is the model of the refusals: "Only objects of one parent can be grouped.", and its two texts about a clipping
//    path are used word by word - a selected node, which sets a clipping path for the nodes behind it, and a clipping
//    path between the selected nodes).
//  - Refused too: a node, which is or contains a marked-content sequence of the structure (Data::mcid) - "Tagged
//    content cannot be moved into a transparency group: the form would need structure entries of its own. Select
//    the objects inside of one tag, or remove the tag first." (a form with tagged sequences needs /StructParents and
//    a new array of the parent tree; E0 keeps the structure consistent by never moving an MCID into another content
//    stream, and this stage keeps that). Nodes INSIDE of one tagged sequence are allowed: the use stands inside of
//    the sequence, and the content of a form drawn inside of a marked-content sequence belongs to that sequence as
//    a whole (ISO 32000-2, 14.7.5.2) - no /StructParents, no change of the structure. Also refused: an Opaque node,
//    a node the content does not close, a node inside of a text object, more than MAXIMUM_NODES_OF_COMMAND nodes.
//  - A layer wrapper (/OC), which is selected, moves into the form with its nodes (its property list is added to the
//    /Properties resources of the form); a run inside of a layer wrapper leaves the use inside of that wrapper.
//  - Out: a new form object of the session and ONE FormUse node at the place of the run (the selected nodes are
//    removed from the container; the state runs of the run stay in the container, in their order, directly behind
//    the use: what they set for the nodes behind the run is still set - R-3).
//      The form:  << /Type /XObject /Subtype /Form /BBox [x0 y0 x1 y1] /Group << /S /Transparency /I false /K k >>
//                 /Resources << ... >> >> - no /Matrix (the identity), no /CS. Not isolated, and k = THE /K OF THE
//                 GROUP OF THE CONTAINER (R22-4): the /Group of the page of a page content, the /Group of the form
//                 of a form content (/S /Transparency and /K true; no group, and a pattern cell: false). ISO
//                 32000-2, 11.4.4, NOTE 5: a group, which is not isolated and has the same knockout attribute as its
//                 parent, with the opacity 1 and the blend mode Normal, paints what its objects painted one by one
//                 in the parent - in a knockout parent the objects of a group with /K false would be composited
//                 with each other, which they were not (11.4.6) -, so the page looks the same after the command;
//                 the user then sets the rows.
//      The space: the form space = the DEFAULT SPACE OF THE CONTAINER. The use is drawn with the current
//                 transformation matrix equal to the identity in that space - "q M^-1 cm /Fm Do Q" in the content,
//                 with M the matrix in effect at the place (the stream writer writes it from the override of the
//                 use, as it writes a pasted node at an absolute matrix).
//      The state of the use, IN A PAGE: the default graphics state of a page for every property the state of its
//                 place sets otherwise (the override of the use resets them, as AddPath of E3 starts a new path from
//                 the default state - the alpha 1, the blend mode Normal and no soft mask among them, since the
//                 state at Do is applied to the group as a whole, 11.6.6).
//      The state of the use, IN A FORM OR A PATTERN CELL (R22-3; ISO 32000-2, 8.10.1: such a content begins with
//                 the graphics state of its Do, which the editor knows for the FIRST use only): the use keeps the
//                 state of its place - nothing is reset to a value of the first use, so the group form inherits
//                 through its own Do what the moved objects inherited, for every use of the container. Only the
//                 stroking / nonstroking alpha, the blend mode and the soft mask of the place, which the CONTAINER
//                 sets itself, are reset by the wrap of the use to 1 / Normal / None (they would be applied to the
//                 group as a whole, 11.6.6; each object sets its own inside of the group). When the place INHERITS
//                 one of them with another value than 1 / Normal / None (at the first use), it can neither be reset
//                 (its value is not known per use) nor given to the objects, and the command is refused: "The
//                 objects take their transparency from the place, where their form is used: a transparency group of
//                 them would not look the same." An inherited 1 / Normal / None is accepted (the first use looks
//                 the same; a use under another alpha paints the group as a whole there).
//      The children: written into the form with their matrices in the space of the container (their current
//                 transformation matrix under their overrides) and with their state BAKED against the state the
//                 container begins with (R-2: every property, which differs from it, is set explicitly; in a form
//                 a property the object inherits from the use is left unset, a property the container sets itself
//                 is set explicitly also when it equals the value of the first use) -
//                 PDFContentFragment::createFormContent. Patterns: the pattern space of a pattern used in a form is
//                 the form space times the pattern matrix (ISO 32000-2, 8.7.2), and the form space is the default
//                 space of the container, so a pattern keeps its matrix and NO copy by R-5 is made at the creation;
//                 a later move of the use moves the patterns with it by itself. Soft masks (R-6): a mask baked into
//                 a child keeps its absolute matrix of the container (PDFContentStateValue::matrix), which is the
//                 same matrix in the form space.
//      /Resources: a direct dictionary of the form with the resources its content uses, every object BY REFERENCE
//                 (fonts, XObjects, color spaces, ExtGStates the stream writer makes, patterns, shadings, property
//                 lists), under the names the stream writer gives them. A name is taken from where the container
//                 takes it (fix wave E4, R23-1; ISO 32000-2, 7.8.3, Table 93; NOTES.txt 7.8.3): from its own
//                 /Resources, and for a form or a pattern cell WITHOUT /Resources of its own from the resources of
//                 the content drawing it, else of its page; a container with /Resources of its own uses them alone.
//                 A moved use of a form, a tiling pattern or a Type 3 font without /Resources of its own took its
//                 names from the container too: then the group gets every entry the container is read with.
//                 The group keeps a name taken so BY VALUE, while the container takes it from each place drawing it
//                 (R25-3): every place (PDFResourceWalk over the pages of the document of the session; the owners with
//                 resources of their own drawing the container, also through content without resources, and the pages
//                 under them for a name such an owner lacks) must give each taken name the same object, else the
//                 command is refused - "The form has no resources of its own and the places, which draw it, give its
//                 objects different resources: a transparency group of them would change the look of another
//                 place."; the walk at its limit: "The form has no resources of its own and the document has too many
//                 nested resources to find every place, which draws it: a transparency group of its objects cannot be
//                 made." (row makeGroupInFormSharedContexts).
//      /BBox:     the union of PDFContentContainer::getDrawnBoundingBox of the moved nodes (the space of the
//                 container), grown on every side by the margin m = the largest of, per node: a path, which is
//                 stroked (also a text stroked by its rendering mode) - w x s x j / 2, with w the line width, s the
//                 largest scale of its matrix (the square root of the larger eigenvalue of A^T x A of its linear
//                 part A) and j = the miter limit for the miter join (not below the square root of 2), else the
//                 square root of 2 (a round or bevel join, a projecting cap); a text object - its largest font size
//                 x s (one em: the glyph outlines beyond their advance); every other node 0. A box narrower or
//                 lower than 1 unit is grown to 1 unit around its center. The numbers are rounded outward to 2
//                 decimals.
//  - Also refused: nodes, which paint nothing (no box) - "The objects paint nothing: a transparency group of them
//    would be empty."
//  - How it is made (R22-5): the content and the resources of the form are those of
//    PDFContentFragment::createFormContent for the run - BY REFERENCE: no scratch document, no copy of a resource
//    object, so none of the limits and texts of a copy (the 10 000 objects, the 256 top objects, "... cannot be
//    copied at once."); the limits are the size of the content (MAXIMUM_REPLACED_OBJECT_SIZE: "The changed object is
//    too large."), MAXIMUM_NODES_OF_COMMAND and those of the engine. A refusal of the engine or of the stream writer
//    without a text of its own reads "The objects cannot be moved into a transparency group." In a page the use is a
//    FormUse node of the default state of the container (its initial state), put to its place by
//    PDFContentCommandWork::placeNode with an empty override; in a form it is a FormUse node of the state of its
//    place with the override above (the matrix, the reset transparency). The wrap is written also at a place of
//    the default state ("q /Fm1 Do Q"; the name is the prefix Fm and the smallest free positive number, as every
//    name of stage E0).
//  - After the command the container of the new form is read-only until the changes are applied (contract 8).
//    The rows of SetTransparencyGroup work for it at once.
//  - Undo: the difference of the container; the new object dropped with the command. Never merged. Text: "Make
//    Transparency Group". The use is the added node the views select.
//  - The place of the action in the GUI: PDFAppEditContentActionIds::MAKE_TRANSPARENCY_GROUP - a row of the context
//    menu of an object and of the card Arrange, beside Group and Make Clipping Group.
//
// Test rows (UnitTestsContentGroups):
//   groupIsGroup            a form with /Group << /S /Transparency >>: isGroup; without /Group, and with /Group << /S
//                           /Foo >>: not.
//   groupSetIsolated        /Group << /S /Transparency >>, isolated true: << /S /Transparency /I true /K false >>;
//                           the stream data and every other key of the form are the same objects.
//   groupSetSpace           isolated true and the space DeviceCMYK: /CS /DeviceCMYK; an ICCBased space 8 0 R of the
//                           document: /CS 8 0 R; then isolated false: /I false and no /CS.
//   groupSpaceRefusals      Lab, Indexed, Separation, DeviceN as the space; a space for a group, which is not
//                           isolated: the texts above, the model unchanged.
//   groupIndirectDictionary /Group 9 0 R shared by two forms: after the command the form has a direct /Group, 9 0 obj
//                           is not replaced, the other form is unchanged.
//   groupKeepsKeys          /Group << /S /Transparency /I true /Foo 1 >>, knockout true: /Foo 1 is still there.
//   groupUnchanged          isolated false for a group without /I: the dictionary gets /I false /K false - a change
//                           (explicit keys); the same command again: refused as unchanged.
//   makeGroupWritten        "1 0 0 rg 0 0 10 10 re f 0 0 1 rg 5 5 10 10 re f", both paths (the state run "0 0 1 rg"
//                           between them belongs to the run and stays behind the use; "1 0 0 rg" stands in front of
//                           the run and stays there): the page content is "1 0 0 rg q 0 g /Fm1 Do Q 0 0 1 rg" - the
//                           fill color at the place of the use is red, so the wrap of the use resets it to the default
//                           "0 g" (ISO 32000-2, 8.4.1: the initial fill color is black in DeviceGray); the form has
//                           /BBox [0 0 15 15], /Group << /S /Transparency /I false /K false >>, no /Matrix, and the
//                           content "q 1 0 0 rg 0 0 10 10 re f Q q 0 0 1 rg 5 5 10 10 re f Q" (each child baked: its
//                           color set inside of its own wrap).
//   makeGroupDefaultPlace   "0 0 10 10 re f 5 5 10 10 re f" (the state of the place is the default): the page content
//                           is "q /Fm1 Do Q" - the wrap has no operator but Do; the children have no color operator.
//   makeGroupUnderMatrix    "2 0 0 2 10 20 cm 0 0 5 5 re f" (the path is (10, 20) - (20, 30) in the space of the
//                           page): the use is written with the inverse matrix "0.5 0 0 0.5 -5 -10 cm" in its wrap, the
//                           form has /BBox [10 20 20 30] and the path under "2 0 0 2 10 20 cm" inside.
//   makeGroupStrokeMargin   "2 w 0 0 10 10 re S" (the miter join, the default miter limit 10, the scale 1): m = 2 x 10
//                           / 2 = 10, /BBox [-10 -10 20 20]; with "1 j" (a round join): m = 2 x 1.4142 / 2 = 1.4142,
//                           /BBox [-1.42 -1.42 11.42 11.42] (rounded outward).
//   makeGroupStateAtPlace   "0.5 g /GS0 gs 0 0 10 10 re f" with /GS0 << /ca 0.5 >>: the wrap of the use sets "0 g" and
//                           an ExtGState << /ca 1 >> before Do; the child has "0.5 g" and << /ca 0.5 >> inside of the
//                           form.
//   makeGroupSameLook       the page rendered before and after the command is the same bitmap (two overlapping
//                           paths, one with the blend mode Multiply and the opacity 0.6; a pattern fill; a soft mask)
//                           - the bake, the matrices, the pattern and the mask; its painter composites no isolated and
//                           no knockout group, so /I and /K are the rows below (R22-13).
//   makeGroupInFormInherited  a form "0 0 10 10 re f 5 5 10 10 re f" used under "1 0 0 rg" and under "0 0 1 rg": the
//                           form content is "q /Fm1 Do Q", the group content has no color operator (both uses keep
//                           their color); with "0.5 g" in front of the second path: only that child sets "0.5 g".
//   makeGroupInFormExplicit a form "0 g 0 0 10 10 re f 0.5 g 5 5 10 10 re f" used under "1 0 0 rg": the first child
//                           sets "0 g" explicitly, although black is no change against the default state.
//   makeGroupInFormTransparency  a form "/GS0 gs 0 0 10 10 re f" with /GS0 << /ca 0.5 >>: the wrap of the use sets
//                           << /ca 1 >> and nothing else, the child sets << /ca 0.5 >> in the group; the same alpha
//                           set at the USE of the form (inherited): refused with the text.
//   makeGroupKnockoutParent the container is a form with /Group << /S /Transparency /K true >>: the new group has
//                           /I false /K true; a /Group without /K and no /Group: /K false; the same for the /Group
//                           of a page (a knockout one, one without /K).
//   makeGroupManyResourceObjects  a form, which names 10 001 images, moved into a group: accepted, the session has
//                           one new object, the /Resources of the group name the form by reference.
//   makeGroupInFormSharedContexts  a form without /Resources drawn by two pages, /Im0 a dark image on one and a light
//                           one on the other: MakeTransparencyGroup of the image refused with the text above, the
//                           session unchanged (without the check the document is written and page 2 shows the image
//                           of page 1); /Im0 the same image on both pages: the group is made, its /Im0 is that image.
//   makeGroupComposited     rendered by PDFTransparencyRenderer, the same picture before and after: (1) in a form,
//                           which is a group, a square with Multiply and the opacity 0.6 over the backdrop of that
//                           group - (0, 0.4, 0) over green; (2) in a knockout form a square of the opacity 0.5 over
//                           another one - the overlap is (0.5, 0.5, 1), blue over the white page, not over the red
//                           square (11.4.6). Part 1 cannot fail on /I: that renderer reads "isolated" of the parent.
//   formContentByReference  PDFContentFragment::createFormContent: an image and a path with a pattern under a
//                           matrix - the content, the resources by reference, the session unchanged, the bytes
//                           behind the last operation of the page not in the content.
//   makeGroupNotAdjacent    the first and the third of three paths: refused with the text; the first, a state run and
//                           the second path: accepted, the state run stands behind the use.
//   makeGroupTagged         a tagged sequence selected: refused with the text; two paths inside of one sequence: the
//                           use stands inside of the sequence, the structure model is the same object.
//   makeGroupLayer          a layer wrapper selected with a path: the form content has "/OC /MC0 BDC ... EMC" and its
//                           /Properties names the group.
//   makeGroupClipRefusals   the two texts of the Group command of E0 about clipping paths.
//   makeGroupReadOnlyAfter  the container of the new form is read-only; SetTransparencyGroup of it is accepted.
//   makeGroupUndoRedoJson   apply, revert (the page content is what it was), apply; toJson, fromJson.
// Mutations to name: /I true by default; /CS left for a group, which is not isolated; the use drawn without M^-1; the
// state of the place not reset at the use; a child not baked (its color inherited from the Do); the margin of the
// stroke left out; a pattern copied by R-5 at the creation; the indirect /Group object changed; /K false in a
// knockout parent; a property inherited in a form baked into the group; a property the form sets itself not baked;
// the transparency of the place in a form not reset at the use, and an inherited one not refused; the bytes behind
// the last operation written into the group; the resources of the group not limited to the names of its content.

/// The owners of the document, which name a form XObject or a pattern in their resources (contract 8, "The number of
/// uses"). Immutable.
struct PDFContentSharedOwners
{
    /// The most pairs (object, owner); beyond it isComplete is false
    static constexpr size_t MAXIMUM_ENTRIES = 1000000;

    /// An owner
    struct Owner
    {
        PDFContentContainerKey container;       ///< The owner as a container of the editor (a page, a form, a pattern cell); not valid for an owner, which is none (an appearance stream, a Type 3 glyph, a soft mask group)
        PDFObjectReference reference;           ///< The owner object, when it is an indirect object
        std::vector<PDFInteger> pages;          ///< The pages, which are or reach the owner, ascending
    };

    std::map<PDFObjectReference, std::vector<Owner>> owners;    ///< By the form or the pattern
    quint64 replacedObjectsRevision = 0;                        ///< The revision of the document it was collected from
    bool isComplete = true;
};

using PDFContentSharedOwnersPointer = std::shared_ptr<const PDFContentSharedOwners>;

/// The uses of a form XObject or of a pattern
struct PDFContentSharedUses
{
    PDFInteger count = 0;               ///< N
    bool isExact = false;               ///< Every owner is a loaded container
    std::vector<PDFInteger> pages;      ///< The pages, which show the content, ascending
};

/// The shared content of the document: forms and patterns used at more places (contract 8). Static.
class PDF4QTLIBCORESHARED_EXPORT PDFContentSharedContent
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentSharedContent)

public:
    PDFContentSharedContent() = delete;

    /// Collects the owners of every form XObject and pattern of a document (any thread; the document only).
    /// \returns nullptr for a null document and for a cancellation
    static PDFContentSharedOwnersPointer collectOwners(const PDFDocument* document, quint64 replacedObjectsRevision, const PDFOperationControl* control);

    /// The uses of a form or of a pattern (the thread of the session).
    /// \param session The session
    /// \param owners The owners of the document (may be nullptr: the loaded containers only, not exact)
    /// \param object The form XObject or the pattern
    static PDFContentSharedUses getUses(const PDFContentEditSession* session, const PDFContentSharedOwners* owners, PDFObjectReference object);
};

/// The attributes of a transparency group
struct PDFContentTransparencyGroup
{
    bool isIsolated = false;                        ///< /I
    bool isKnockout = false;                        ///< /K
    std::optional<PDFContentColorSpace> space;      ///< /CS; no value: none

    bool operator==(const PDFContentTransparencyGroup& other) const
    {
        return isIsolated == other.isIsolated && isKnockout == other.isKnockout && space.has_value() == other.space.has_value() && (!space || space->isEqual(*other.space));
    }
};

/// Reads the transparency groups (contract 9). Static; the thread of the session.
class PDF4QTLIBCORESHARED_EXPORT PDFContentTransparencyGroups
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentTransparencyGroups)

public:
    PDFContentTransparencyGroups() = delete;

    /// The form of a use is a transparency group (/Group with /S /Transparency); false for a node, which is no use of
    /// a form
    static bool isGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node);

    /// The attributes of the group of a use; no value for a node, whose form is no transparency group. A /CS, which
    /// cannot be read, gives no space.
    static std::optional<PDFContentTransparencyGroup> getGroup(const PDFContentEditSession* session, const PDFContentContainerKey& container, PDFContentNodeId node);

    /// The box of a new group of nodes (contract 9, "/BBox"): a null rectangle, when no node has a box
    static QRectF getGroupBox(const PDFContentEditSession* session, const PDFContentContainerKey& container, const std::vector<PDFContentNodeId>& nodes);
};

}   // namespace pdf

#endif // PDFCONTENTGROUPS_H
