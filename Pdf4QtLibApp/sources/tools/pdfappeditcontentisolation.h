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

#ifndef PDFAPPEDITCONTENTISOLATION_H
#define PDFAPPEDITCONTENTISOLATION_H

#include "pdfappglobal.h"

namespace pdf
{

class PDFAppEditContentRegistry;

// Edit Content, stage E4, package P43 (forms, groups, patterns, shading). Plan: zadani_gui.md 4.15 (the bar of the
// group, the dimmed rest), 4.16 (entering and leaving a group), 4.27; zadani.md 2.9; the frames -isolation and
// -group-isolation. The declarations and the comments are the contract of the package; the body is in
// pdfappeditcontentisolation.cpp.
//
// =====================================================================================================================
// CONTRACT 12 - THE ISOLATION: EDITING INSIDE OF A FORM, A GROUP, A CLIPPING GROUP, A PATTERN CELL
// =====================================================================================================================
//
// ONE PLACE ANSWERS "THE CURRENT CONTAINER": PDFAppEditContentContext - getIsolationPath (the levels from the page to
// the innermost one), getEditedRoot (the node, whose children are edited), getContainerKey / getContainer (its
// container) - since stage E1. Every part takes the container, the edited root and the matrix to the page from
// there at the moment of use (PDFAppEditContentGeometryHelper::getContainerToPageMatrix for the matrix) and keeps
// none of them: the selection, the snap candidates, the tab Objects, the cards and every command the tools create.
// This file adds NO second source: it is the only caller of PDFAppEditContentContext::setIsolationPath.
//
// What exists since the earlier stages and is not written again (checked against the code by the skeleton):
//  - the requests: PDFAppEditContentContext::requestIsolation(node) / requestLeaveIsolation(levels) only emit
//    isolationRequested / leaveIsolationRequested; they are called by the tab Objects (the activation of a row of a
//    Group, a MarkedContent, a use of a form), by the tool Select (a double click on a use of a form; a double click
//    on the dimmed page: one level) and by the Esc step of the GUI of the tool (one level, with its hint in the
//    status bar). Enter on the canvas and in the tab goes through the same activation.
//  - the context: setPage and reloadDocument clear the path themselves; getContainer / getEditedRoot follow the path;
//    isEditingAllowed is false for a read-only container of a level.
//  - the canvas: the place PDFAppEditContentCanvasWidgetEntry::Place::TopBar for the bar; the scene dims what is not
//    inside of the edited root on the page.
//
// What this file registers:
//  - the service PDFAppEditContentServiceIds::ISOLATION: the controller. It is the one listener of
//    isolationRequested and leaveIsolationRequested (PDFDeferredDeletion::connect) and of the session signals it
//    needs (connected again at sessionReplaced).
//  - the bar above the page (a canvas widget entry of the place TopBar; shown while the path is not empty): one
//    segment per level by its name - "Page 3" first, then PDFAppEditContentIsolationLevel::title of each level (the
//    name the tab Objects shows for the entered node) -, the tag "Editing all N uses" for a level, whose content is
//    shared by more uses (PDFContentSharedContent::getUses of the form or of the pattern; no tag for a plain or
//    clipping group and for one use), the button Leave. A click on a segment leaves to that level
//    (requestLeaveIsolation(the number of the levels behind it)); Leave leaves one. The canvas scrolls further by
//    the height of the bar, so that the bar never hides the top of the page.
//  - the actions ENTER_GROUP (the one selected node, which can be entered; the button Enter Group of the card Shared
//    content), LEAVE_GROUP, EDIT_PATTERN_CELL (the cell of the fill pattern of the selected object, else of its
//    stroke pattern).
//  - the status text of a level by PDFAppEditContentContext::setPartStatusText ("Inside the form XObject "Revenue
//    chart" · the rest of the page is dimmed · Esc leaves"), taken away when the path is empty.
//
// WHAT CAN BE ENTERED, and the level it makes (PDFAppEditContentIsolationLevel { root, entry, title }):
//    a use of a form (also a transparency group)   root = the root of the container of the form, entry = the use
//    a Group (plain or clipping), a MarkedContent  root = that node (the same container), entry = not valid
//    an object with a tiling pattern               root = the root of the cell container, entry = the object
//  Not entered: a text object (typing is its editor), an image, a shading, an Opaque node, a node outside of the
//  edited root, more than PDFContentEditSession::MAXIMUM_CONTAINER_NESTING levels, a use of a form or a pattern,
//  whose container is already a level of the path (a form, which draws itself).
//  A container, which is not loaded: the controller remembers the ONE pending request, asks the session for the
//  container (PDFContentEditSession::requestContainer) and enters at containerLoaded of that key, when the request
//  is still the pending one and the node still exists; containerFailed shows the text of the failure as a notice
//  (PDFAppEditContentContext, the notices of E1) and forgets the request; any other request, a leave, a page switch
//  and sessionReplaced forget it.
//  A read-only container (a form or a cell, which is a new object of the session; a container with an issue) IS
//  entered: its content is shown, PDFAppEditContentContext::isEditingAllowed is false and the cards are disabled; the
//  status text says "... · it can be changed after the changes are applied" for a new object.
//
// THE ORDER OF AN ENTER (one function; every step is the last use of the object it calls, and the controller checks
// PDFDeferredDeletion::isRetired(this) after each step, which emits):
//    1. PDFAppEditContentContext::commitPendingEdits() - a pending field of a card is applied to the OLD selection
//       (a card never learns about levels; a value typed for an object of the left level must not land elsewhere);
//    2. a drag of the active tool (of the tool Select too) is canceled without a command, and the tool controller
//       returns to the tool Select (typing, the nodes, a crop, the shading handles end);
//    3. the selection is cleared;
//    4. PDFAppEditContentContext::setIsolationPath(the path with the new level) - it emits containerChanged, then
//       editingAllowedChanged, last.
//  THE ORDER OF A LEAVE of n levels: the steps 1 - 3, then setIsolationPath(the shorter path), and LAST the selection
//  becomes the node, through which the outermost left level was entered (its entry; for a group the group node),
//  when it still exists - the user sees what he has just left.
//  So the parts hear, in this order: the commit request, the change of the tool, the empty selection,
//  containerChanged, (the selection of the entry node). WHO TELLS A PART TO FORGET A NODE OF THE LEFT LEVEL: the
//  empty selection (every part, which follows the selection) and containerChanged (every part, which shows or indexes
//  the container: the scene, the snap service, the tab Objects, Find). No part may keep a PDFContentNodeReference
//  across containerChanged except as data it checks again against the container before it uses it; a tool with
//  a target (the nodes, the crop, the shading) is ended by step 2 before the container changes.
//
// WHAT LEAVES:
//    Esc                                  one level (the Esc step of the GUI of the tool, after typing, a drag and
//                                         a mode have taken their Esc)
//    Leave of the bar, LEAVE_GROUP        one level
//    a segment of the bar                 to that level
//    a double click on the dimmed page    one level (the tool Select)
//    a page switch                        everything (the GUI of the tool applies its rules of zadani_gui.md 4.27 and
//                                         calls setPage, which clears the path)
//    Apply / a replaced session           everything (reloadDocument clears the path; the controller forgets its
//                                         pending request at sessionReplaced)
//    Undo, Redo, any command              ONLY when a level is not valid any more: after modelChanged the controller
//                                         checks the path FROM THE EVENT LOOP (a queued call of its own slot, one
//                                         pending at a time - never inside of the slot of modelChanged: the other
//                                         listeners of the same signal must see one consistent state). A level is
//                                         valid, when its root node exists in its loaded container and - for a level
//                                         with an entry - the entry node exists and still leads to the container of
//                                         the root (the use names the form; the object still has the pattern). The
//                                         path is cut in front of the first level, which is not valid (the order of
//                                         a leave; the entry is selected only when it exists). So the Undo of the
//                                         command, which created the entered container (a paste, MakeFormUnique,
//                                         MakeTransparencyGroup), leaves it.
//  Between modelChanged and that check a part may see an edited root, whose node its container does not have any
//  more: every part treats that as "no content" (as it treats a container, which is still loading) - the rows of the
//  lifetime scenarios below prove it for the parts of E1 - E3; a part, which fails, is a finding of the package for
//  the coordinator.
//
// UNDO AND REDO NEVER ENTER A LEVEL. A step made inside of a form, undone while the user stands on the page: the
// page shows the change (the use is drawn from the new version of the shared container), the selection request of the
// step names nodes of the form - they are not of the edited root, so the selection stays empty. A step of another
// page switches the page (the GUI of the tool, since E1), which leaves every level. A step made on the page, undone
// while the user stands inside of a form of that page: the level stays, when it is still valid.
//
// Lifetime: the controller is a child of the context; the bar is a part built by the canvas and may be retired at
// any time - the controller holds it by QPointer and the bar reads the path from the context; no connection without
// a context object, no lambda, no timer; every signal of the controller's own is emitted last.
//
// Test rows (UnitTestsAppToolContentGroups; a document with a form used twice on page 1, a clipping group, a path
// with a tiling pattern, a form inside of a form):
//   enterForm               the use activated: the path has one level (the root of the form container, the use as the
//                           entry), getContainerKey is the key of the form, the selection is empty, the tool is Select;
//                           containerChanged was emitted once.
//   enterOrder              a spy on pendingEditsCommitRequested, the tool change, selectionChanged and
//                           containerChanged: they arrive in this order.
//   enterGroupAndCell       a clipping group: the level has the group as its root and no entry, the container is the
//                           page; EDIT_PATTERN_CELL: the root of the cell container, the entry is the path.
//   enterNotLoaded          a form, whose container is not loaded: the level appears after containerLoaded; a second
//                           request before it replaces the first; a page switch before it forgets it.
//   enterRefused            a text object, an image, an Opaque node, a form, which draws itself (the second level is
//                           refused): the path unchanged.
//   leaveOneLevel           two levels entered, Esc: one level left, the entry of the left level is selected.
//   leaveBySegment          three levels, the first segment: the path is empty, the entry of the first level is
//                           selected.
//   leaveCommitsPending     a value typed into a field of a card and not confirmed, then Leave: the command of the
//                           value was executed for the object inside BEFORE the path changed.
//   leaveByPageSwitch       requestPage of another page: the path is empty, the bar is hidden.
//   leaveByApply            reloadDocument: the path is empty, the pending request is forgotten.
//   undoOfCreation          a paste of a form, the form entered, Undo: the path is empty after the events are
//                           processed, nothing crashes, the selection is empty.
//   undoKeepsLevel          inside of a form a path is moved, Undo: the level stays, the path is where it was.
//   undoOutsideDoesNotEnter a step made inside, the level left, Undo: the path stays empty, the page shows the form
//                           as before the step.
//   barSegmentsAndTag       the bar of the form used twice: "Page 1", the name of the form, the tag "Editing all 2
//                           uses", Leave; of the clipping group: no tag; of a form used once: no tag.
//   readOnlyLevel           a form made unique in this session, entered: isEditingAllowed is false, a Delete is
//                           refused, the status text says why.
//   commandsUseTheLevel     inside of a form: a new rectangle of the shape tool, a paste and a typed text become
//                           children of the root of the FORM container, at the place the pointer shows (the matrix of
//                           the level); the page container is unchanged.
// Lifetime scenarios (UnitTestsAppToolPagesLifetime, apptoolpageslifetime_content_groups.cpp):
// contentisolationenterleave (enter and leave with every part alive), contentisolationrootgone (the root of the
// entered level is removed by Undo, the parts get modelChanged before the controller cuts the path),
// contentisolationretireinside (the tool is closed while a level is entered and a container is still loading).
// Mutations to name: the selection cleared after the path changed; the pending field not committed; the path checked
// inside of the slot of modelChanged; Undo entering a level; the entry not selected after a leave; a form, which
// draws itself, entered without a bound.

/// The entries of this file for the registry: the controller of the isolation, its bar and its actions
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentIsolation
{
public:
    PDFAppEditContentIsolation() = delete;

    static void registerParts(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTISOLATION_H
