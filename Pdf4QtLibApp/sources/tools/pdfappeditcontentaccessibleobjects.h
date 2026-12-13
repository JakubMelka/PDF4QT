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

#ifndef PDFAPPEDITCONTENTACCESSIBLEOBJECTS_H
#define PDFAPPEDITCONTENTACCESSIBLEOBJECTS_H

#include "pdfappglobal.h"
#include "pdfcontentcommands.h"
#include "pdfcontentnode.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QtGlobal>

#include <memory>
#include <vector>

namespace pdf
{

// =====================================================================================================================
// CONTRACT - the objects of the page as accessible children of the canvas of the tool Edit Content
// =====================================================================================================================
//
// Design: GUI_overhaul/edit_tool/e6_pristupnost_navrh.md with the owner's decisions of 2026-12-10 and 2026-12-12. The
// canvas (PDFAppEditContentView, object name editContentView) has an accessible interface of its own, which shows
// the objects of the page as its children. A client is a screen reader or a program, which drives the GUI through the
// bridge of the platform (UI Automation, AT-SPI); a test is a client too - it asks the QAccessibleInterface directly.
// "A turn" is one run of the queued slot of the view (PDFAppEditContentView::onAnnouncementQueued), from the event
// loop. "Active" is QAccessible::isActive(). Everything below runs in the GUI thread.
//
// The words of this contract: an OBJECT is a node of the kinds TextObject, Path, Image, Shading and FormUse (a group, a
// marked content and unknown content are never objects). The KEY OBJECT is PDFAppEditContentSelection::getKeyNode. An
// object is LOCKED, when PDFAppEditContentScene::getLockingNode of it is valid (the object or a group around it is
// locked). The editing is ALLOWED, when PDFAppEditContentContext::isEditingAllowed (not in Preview, not during a run).
// The canvas is LIVE, when the view exists, is not retired (PDFDeferredDeletion::isRetired) and its context exists.
//
// ---------------------------------------------------------------------------------------------------------------------
// 1 THE LIST
// ---------------------------------------------------------------------------------------------------------------------
//
// 1.1 The children of the canvas are, in this order: the objects of the list (indices 0 .. n - 1, each with the role
//     ListItem), then the widgets Qt's own interface of a scroll area gives after the viewport - the container of the
//     horizontal scroll bar when that scroll bar is visible, the container of the vertical one when it is visible, the
//     corner widget when it is visible (their interfaces are Qt's, their roles are not ListItem). The viewport is NOT
//     a child any more: the objects stand in its place. A row counts the objects as the leading children with the role
//     ListItem.
// 1.2 The list of the objects: PDFAppEditContentScene::getObjectLeaves - the objects inside of the edited root
//     (PDFAppEditContentContext::getEditedRoot) at any depth, in the order of the content, each once: exactly the
//     objects of PDFAppEditContentScene::getSelectableLeaves (what Tab walks and a click selects) and, at their places
//     in the order of the content, the locked objects (decision 2; the objects inside of a locked group too). An object
//     hidden in the editor is in the list (it can be selected). A clipping path is in the list only while View >
//     Clipping paths shows it. Unknown content (Opaque) is never in the list.
// 1.3 By the state of the tool:
//       a page                      the objects of the page
//       inside of a group           the objects inside of the group (the edited root is the group; the container is
//                                   the same, so the identifiers of 2 are the same as on the page)
//       inside of a form or of a    the objects of the form or of the cell (another container: other identifiers); the
//       pattern cell                dimmed page around is not listed
//       Preview, a run              the same list as without them; every object has the state disabled (3.6)
//       no page shown, the          no object (only the scroll bars of 1.1)
//       container not loaded or
//       failed, an empty page
//       a complex page              1.4
// 1.4 A complex page (PDFAppEditContentScene::isComplexPage; decision 4): the list is the SELECTED objects only - the
//     nodes of PDFAppEditContentSelection::getNodes in the order of their selection, which are objects of the list of
//     1.2 (PDFAppEditContentScene::isObjectLeaf), the first MAXIMUM_COMPLEX_CHILDREN (2 000) of them. The 2 001st
//     selected object is no child: it has no index, selectedItemCount does not count it, an interface made for it
//     earlier is not valid. The page is not walked for this list.
// 1.5 The list is computed when a client asks (childCount, child, indexOfChild, childAt, focusChild, the selection
//     interface, isValid of a child) or a turn needs it (6), never by a signal. It is kept with its key - the
//     generation (2.3), the edited root, the version of its container (PDFContentContainer::getVersion), View >
//     Clipping paths, the complex page and, on a complex page, the number of the changes of the selection - and
//     computed again only when the key differs or the list was forgotten. The seam getListBuildCount counts the
//     computations. (2026-12-12, fix of RX1-2) The slots of the holder forget the list of now (a flag; nothing is
//     computed there and nothing without a client): its slots of pageChanged, containerChanged, sessionReplaced,
//     modelChanged, editorStateChanged and of View > Clipping paths, and on a complex page its slot of the change of
//     the selection. They run after the slots of the scene (the holder is made after the scene), so a list read
//     inside of an earlier slot of the same emission - computed from a scene, which had not synchronized yet, and
//     stored under the key of now - is computed again at the next read. The told list of 6.4 is not forgotten by it.
//     (2026-12-12, fix of RX3 point 4) When the list, which such a slot forgets, is the told list itself (told under
//     the key of now - a client read it inside of the earlier slot while no list was told), the told list is SUSPECT:
//     the next active turn compares the lists themselves, not only their keys (6.4).
//
// ---------------------------------------------------------------------------------------------------------------------
// 2 THE IDENTITY
// ---------------------------------------------------------------------------------------------------------------------
//
// 2.1 The identity of a child is its generation, its container and its node (PDFContentNodeReference). For one
//     identity the canvas gives one interface (the same pointer, the same QAccessible::Id) as long as the identity is
//     valid and the interface was not deleted (7.3).
// 2.2 The identifier (text(QAccessible::Identifier); the AutomationId of UI Automation, the accessible id of AT-SPI)
//     is getIdentifier of the node: "editContentObject-<container>-<node>", where <node> is PDFContentNodeId::value in
//     decimal and <container> is
//       page<i>         a page: <i> is the index of the page, the first page is page0
//       form<n>         a form XObject: <n> is the object number of its stream; with a generation number other than 0
//                       form<n>g<g> (form12g1)
//       pattern<n>      a pattern cell: <n> is the object number of the pattern; pattern<n>g<g> as above
//     "editContentObject-page0-57", "editContentObject-form12-8", "editContentObject-pattern15-4". A node made by a
//     command has a number from 4294967296 up (PDFContentEditSession::FIRST_SESSION_NODE_ID). A group entered on a
//     page changes nothing: its objects keep "page<i>" and their numbers. The identifier does not carry the
//     generation: after Apply Changes the same text may name another object.
// 2.3 The generation is a number of the canvas (getGeneration), 1 at the start, raised by one by
//     PDFAppEditContentContext::sessionReplaced (reloadDocument: a new version of the document numbers its nodes again).
//     A child of an older generation is never valid again. (2026-12-12, fix of RX1 mutation 1360: the retire of the
//     view does not raise it any more - the canvas is not live from step 1 of the retire, so no child is valid
//     anyway; 7.6.)
// 2.4 What ends an identity (a child, whose identity ended, is not valid at once; its interface is deleted in the
//     next turn - 7.3):
//       a command changes the object (a move, a color, a text)       stays (the same interface)
//       undo, redo of such a command                                 stays
//       the object is deleted by a command                           ends; an undo brings the same identifier back
//                                                                    with a new interface
//       Preview on and off, a run                                    stays
//       a group entered or left                                      stays for the objects inside of the group; ends
//                                                                    for the others while the group is entered (they
//                                                                    are not in the list) - the same identifiers come
//                                                                    back with new interfaces
//       a form or a pattern cell entered or left, another page       ends for the objects of the container, which is
//                                                                    not edited any more; the same identifiers come
//                                                                    back with new interfaces
//       View > Clipping paths off                                    ends for the clipping paths
//       Apply Changes / a new version of the document                ends for all (2.3)
//       (sessionReplaced)
//       a complex page: the object leaves the selection              ends (1.4)
//       the view retired or deleted, the tool closed                 ends for all
//     (2026-12-12, RX1 section "The contract") "Ends" means: not valid at the next question; the interface is deleted
//     in the next turn. A delete and its undo with no turn between (a macro, the assistant) leave the same interface,
//     valid again (2.1, 7.4) - the identifier comes back with a new interface only when a turn ran between.
//
// ---------------------------------------------------------------------------------------------------------------------
// 3 ONE CHILD (a valid one; an invalid one: 7.4)
// ---------------------------------------------------------------------------------------------------------------------
//
// 3.1 role() is QAccessible::ListItem (decision 3). object() is nullptr. window() is the window handle of the window
//     of the view. parent() is the interface of the canvas; the canvas's indexOfChild of it is its index in the list.
//     childCount() is 0, child(i) nullptr, childAt nullptr, focusChild nullptr, relations empty, indexOfChild -1.
// 3.2 text(QAccessible::Name) is PDFAppEditContentObjectsModel::getRowTexts(context, node).name - the text of the row
//     of the tab Objects of the same node, by the same function: "Path Rectangle", "Text “AB”" (the quotes are U+201C
//     and U+201D), "Image 2 × 2 px", "Form XObject Fm1", "Shading Sh1". The text of a text object in it is the bounded
//     text of the row (PDFAppEditContentObjectsModel::MAXIMUM_TEXT_LENGTH = 256 characters read, white space
//     collapsed); nothing else is taken out of it or put into it here. (2026-12-12, fix of RX2 section 5 "Missing")
//     Every other text of the document in the name - the name of a layer (also from the layers model), of a resource,
//     a tag - is bounded by the one source the same way: its first 256 UTF-16 code units, one less when the cut would
//     split a surrogate pair (PDFAppEditContentObjectsModel::getRowTexts); the row and the child change together.
// 3.3 text(QAccessible::Description) is getRowTexts(context, node).description - the accessible description of the
//     row: the words New (or the tag of a tagged sequence of one object), Clipping, Locked, Hidden, joined by " · "
//     (PDFComponentPainter::getDetailSeparator); empty, when none holds. "Locked" tells the lock of the node itself (as
//     the row does): an object inside of a locked group has the state of 3.6 without this word.
// 3.4 text(QAccessible::Identifier) is 2.2. text(QAccessible::Value) is the whole text of a text object (3.9), empty
//     for another object. Every other text (Help, Accelerator, ...) is empty. setText does nothing for every text.
// 3.5 rect() is the rectangle of the object on the screen: PDFAppEditContentGeometryHelper::getPageBoundingBox(context,
//     node) (the box of the object in the default space of the page, through the isolation path) mapped by
//     QGraphicsView::viewportTransform (the zoom, the flip of y, /Rotate, the scroll position); of its bounding
//     rectangle each of the four edges is rounded to the nearest pixel (qRound), a width or a height of 0 becomes 1 (a
//     horizontal line is 1 pixel high); then moved by viewport()->mapToGlobal(QPoint(0, 0)). Logical pixels of the
//     screen, as every QAccessibleInterface::rect (the bridge converts to device pixels). The rectangle is whole also
//     when the object lies outside of the visible part (the state offscreen tells it). An object without a box
//     (getPageBoundingBox is null) gives QRect().
// 3.6 state() - only these bits are ever set:
//       selectable, focusable   the object is not locked
//       readOnly                the object is locked
//       selected                PDFAppEditContentSelection::contains(node)
//       focused                 the view has the keyboard focus and the node is the key object
//       disabled                the editing is not allowed (Preview, a run)
//       offscreen               rect() does not intersect the rectangle of the viewport on the screen, or the view is
//                               not visible, or the object has no box
//       invisible               the view is not visible (QWidget::isVisible)
//     Never: checkable, checked, editable, multiLine, expandable. An object hidden in the editor is not invisible (the
//     canvas draws its outline and it can be selected; "Hidden" is in 3.3). readOnly is the lock only: a text object,
//     which is not locked, is typed in by the keyboard, and the bridge of UI Automation sends the caret events only for
//     an element, which is not read only.
// 3.7 The actions (interface_cast(ActionInterface); 5 says how they run). actionNames() is, in this order,
//     { pressAction(), setFocusAction(), showMenuAction() } while the object is not locked and the editing is allowed;
//     empty otherwise. No toggle action (the object is not checkable).
//       pressAction        Enter of the tool Select on this object: the tool Select becomes active, the object is
//                          selected alone, the canvas gets the focus, then Enter - typing in a text, the nodes of a
//                          path, the inside of a form use, the crop of an image, whatever Enter does for the kind
//       setFocusAction     the object is selected alone and the canvas gets the keyboard focus; (2026-12-12, fix of
//                          RX2-3) an object, which is selected already, becomes the key object and the selection stays
//                          (PDFAppEditContentSelection::setKeyNode - a click on an object of a multiple selection).
//                          SetFocus of UI Automation (qwindowsuiamainprovider.cpp:831-846, QWindowsUiaMainProvider::
//                          SetFocus) and GrabFocus of AT-SPI (atspiadaptor.cpp:2000-2007) call this action: a reader,
//                          which moves the system focus with its cursor, makes the object the key object
//       showMenuAction     the object is selected alone, unless it is selected already (the selection stays then); the
//                          canvas gets the focus; the context menu of the selection opens
//                          (PDFAppEditContentContext::requestContextMenu(PDFAppEditContentMenuIds::CONTEXT, point))
//                          at the middle of the part of rect(), which lies in the viewport - at the middle of the
//                          viewport, when no part does (as Shift+F10)
//     keyBindingsForAction: pressAction { QKeySequence(Qt::Key_Return).toString(QKeySequence::NativeText) },
//     showMenuAction { QKeySequence(Qt::SHIFT | Qt::Key_F10).toString(QKeySequence::NativeText) }, an empty list for
//     every other name. doAction of a name, which is not in actionNames() now, does nothing and records nothing.
// 3.8 interface_cast: ActionInterface for every child; TextInterface only for a text object; nullptr for every other
//     interface (no value, no editable text, no selection interface of its own).
// 3.9 The text interface of a text object (decision 6: read only). THE TEXT is PDFContentTextModel::create(container,
//     node).getText() - the Unicode values of the glyphs in the order of the content, U+FFFD for a glyph without a
//     Unicode value, one U+0020 for a gap of the width of a space, one U+000A between two lines - cut to its first
//     MAXIMUM_TEXT_LENGTH (65 536) UTF-16 code units, one less when the cut would split a surrogate pair. Offsets are
//     UTF-16 code units of THE TEXT. Nothing is removed from the text and nothing is interpreted: a control or a
//     direction character of the document reaches the client as data, as it reaches the row of the tab Objects (the
//     row only collapses white space; the text interface does not, its offsets are positions).
//       text(start, end)        THE TEXT from start to end (exclusive); empty for start > end, start < 0 or
//                               end > characterCount()
//       characterCount()        the length of THE TEXT
//       cursorPosition()        while the user types in this object (PDFAppEditContentScene::getTypingNode): the offset
//                               of the caret of PDFAppEditContentTextEditor - the number of the code units of THE TEXT,
//                               which belong to an item in front of the caret (PDFContentTextModel::getTextItems), one
//                               more when the caret stands at the start of the next line (isCaretAtLineStart) and the
//                               code unit there is the U+000A of the line end. 0 otherwise.
//       selectionCount()        1 while the user types in this object and characters are selected, else 0
//       selection(0, s, e)      the offsets (as cursorPosition) of the smaller and of the larger of the caret and the
//                               anchor; *s = *e = 0 for another index or without selected characters. Added
//                               2026-12-12 (no row of item 9 depends on it): a range, which begins at the start of a
//                               line, begins behind the U+000A of the line end, and a range, which ends at the end of
//                               a line, ends in front of it - whatever isCaretAtLineStart says. (2026-12-12, RX2
//                               section 5) So at a line start the caret (cursorPosition: behind the U+000A when
//                               isCaretAtLineStart) and an end of the told range can differ by one: a
//                               TextSelectionChanged may carry a caret one behind the end of its range.
//       characterRect(offset)   the box of the item of the code unit (PDFContentTextModel::getItemQuad) mapped to the
//                               screen as 3.5 (object space -> container by PDFContentTextModel::getMatrix, -> page by
//                               the isolation path, -> screen); QRect() for an offset out of range of THE TEXT. Given
//                               with and without typing. (2026-12-12, fix of RX2-1) The U+000A of a line end is the
//                               caret line at the end of its line - PDFContentTextModel::getCaretLine(the item of the
//                               U+000A, false), from the descent to the ascent of the last item of the line at its
//                               end - mapped the same way: a width of 0 made 1 pixel by the least size of 3.5 (UI
//                               Automation unites characterRect of the first and of the last code unit of a line,
//                               which includes the U+000A: qwindowsuiatextrangeprovider.cpp:210-228)
//       offsetAtPoint(point)    (2026-12-12, fix of RX2-8) the offset of the first code unit of the item under the
//                               point, which is not the U+000A of a line end (that code unit has the item of the first
//                               glyph of the next line) (PDFContentTextModel::getItemAt - inside of its quad; the point of the screen
//                               mapped back through the chain of characterRect); -1 for a point outside of rect(),
//                               when no item is under the point (between the glyphs, between the lines) and for an
//                               item behind the bound of THE TEXT. Read only: nothing is recorded. (Before: -1 always,
//                               which UI Automation's RangeFromPoint answers as UIA_E_ELEMENTNOTAVAILABLE.)
//       attributes(o, s, e)     an empty string, *s = 0, *e = characterCount()
//       textBeforeOffset, textAtOffset, textAfterOffset   Qt's defaults over text() and characterCount()
//       scrollToSubstring       a request of 5: the view scrolls so that the object is visible (the whole object, not
//                               the substring)
//       setCursorPosition, addSelection, removeSelection, setSelection   do nothing and record nothing
//
// ---------------------------------------------------------------------------------------------------------------------
// 4 THE CANVAS
// ---------------------------------------------------------------------------------------------------------------------
//
// 4.1 The interface of the view derives from QAccessibleWidgetV2: role() is QAccessible::List; the name ("Page
//     canvas"), the rectangle, the states and the actions (Qt's setFocus of a widget, which takes the focus) are Qt's
//     for the widget. state() adds multiSelectable and extSelectable. (2026-12-12, fix of RX2-7) The identifier text
//     is empty (QAccessibleWidget::text(Identifier) is QWidget::accessibleIdentifier, which the view does not set); a
//     bridge builds its id from the object names of the ancestors (QAccessibleBridgeUtils::accessibleId,
//     qaccessiblebridgeutils.cpp:74-93: "...editContentCanvas.editContentView"), as for every other control of the
//     tool. The identifiers of the children are not scoped by it.
// 4.2 The description is the accessible description of the widget, which the view keeps current:
//     PDFAppEditContentAccessibility::getCanvasDescription - the sentences of stage E6 (getSelectionDescription: "No
//     object selected. Select tool.") and, on a complex page, after one space the sentence
//     getComplexPageSentence, verbatim:
//         Only the selected objects are listed here; the Objects tab lists every object.
//     The announcements of stage E6 do not carry this sentence.
// 4.3 childCount(), child(index), indexOfChild(interface): the children of 1.1. child of an index out of range is
//     nullptr; indexOfChild of a child, which is not valid or not of this canvas, is -1. child(index) creates the
//     interface of that object, when it has none (7.1); childCount creates none.
// 4.4 childAt(x, y) (a point of the screen), in this order: nullptr when the canvas is not live or the view is not
//     visible; the scroll bar container or the corner of 1.1, which contains the point; nullptr for a point outside
//     of the viewport; while the user types, the child of the typed text for a point inside of it
//     (PDFAppEditContentTypingItem::isTypingHit); else the topmost object under the point, which is in the list -
//     the first node of PDFAppEditContentScene::getNodesAt(the point of the scene, HIT_TOLERANCE (6) pixels of the
//     screen, locked objects included), by the shape of the objects; nullptr, when there is none (also in Preview,
//     where the canvas shows a picture and nothing is hit).
// 4.5 focusChild(): the child of the key object, when the view has the keyboard focus and the key object is in the
//     list; else what QAccessibleWidget::focusChild gives (the canvas itself, while it has the focus). (2026-12-12,
//     fix of RX2-4) The child it answers becomes the focus object of 6.6 - a bridge tells it to the client as the
//     focused element (UI Automation asks focusChild at the Focus event of the view, which Qt sends itself at a
//     focus-in: qwindowsuiamainprovider.cpp:69-80); besides the told list (6.4) the only state a read writes.
//     (2026-12-12, fix of RX3-4) Only the child focusChild answers between a focus-in of the view and the next turn:
//     Qt sends the FocusIn of the widget before its Focus event (qapplication.cpp:1546-1549, then qwidget.cpp:
//     6636-6642). A read at another time - the window's focusChild asks the canvas at every question for the focus
//     of the window (qaccessiblewidget.cpp:291-295; GetFocus, HasKeyboardFocus of UI Automation) - notes nothing, so
//     a client, which polls the focus between Tab and the turn, does not take the Focus event of the new key object
//     away.
// 4.6 The selection interface (interface_cast(SelectionInterface)); "selected children" are the objects of the list,
//     which PDFAppEditContentSelection contains (a selected group is no child and is not counted):
//       selectedItemCount()     the number of the selected children
//       selectedItems()         the selected children in the order of the list (their interfaces are created)
//       selectedItem(i)         the i-th of selectedItems(); nullptr out of range
//       isSelected(child)       the child is a valid child of this canvas and selected
//       select(child)           a request of 5 "add the object to the selection"; refused for a locked object
//       unselect(child)         a request of 5 "remove the object from the selection"
//       selectAll()             a request of 5 "select every object of getSelectableLeaves" (every child, which is not
//                               locked); (2026-12-12, fix of RX2-10) refused on a complex page (returns false, records
//                               nothing): its children are the selected objects, and the page is not walked (1.4)
//       clear()                 a request of 5 "select nothing"
//     (2026-12-12, fix of RX1-3) The selected children in the order of the list are kept with the key of the list, its
//     computation and the number of the changes of the selection: selectedItemCount, selectedItems and selectedItem
//     read them (a client, which reads them one by one, computes them once - the seam getSelectedListBuildCount counts
//     the computations); isSelected asks the selection of the valid child (a set).
//
// ---------------------------------------------------------------------------------------------------------------------
// 5 REQUESTS OF A CLIENT
// ---------------------------------------------------------------------------------------------------------------------
//
// 5.1 A call of a client only reads. The calls, which change a state - select, unselect, selectAll, clear of the
//     canvas; doAction of pressAction, setFocusAction, showMenuAction and scrollToSubstring of a child - record a
//     request and return; inside of the call nothing is selected, emitted, rebuilt, focused, opened or deleted. The
//     first recorded request queues one call of the event loop (the context object is the holder, a child of the view:
//     a view deleted meanwhile drops it), which applies every request recorded until then.
// 5.2 A call is REFUSED - nothing is recorded, select / unselect / selectAll / clear return false, doAction and
//     scrollToSubstring just return - when, checked in this order: the canvas is not live; the editing is not allowed
//     (Preview, a run; scrollToSubstring is not refused by this); for a call with a child: the child is not a valid
//     child of this canvas; for select and the three actions: the object is locked; MAXIMUM_REQUESTS (256) requests
//     wait already. A recorded request returns true (select of an object selected already too; clear of an empty
//     selection too). getPendingRequestCount is the number of the waiting requests. (2026-12-12, fix of RX1-1 =
//     RX2-2) Select of UI Automation is clear() and then select(child) in one call of the provider
//     (qwindowsuiaselectionitemprovider.cpp:40-43), offered for every child, locked or not: when select(child) is
//     refused for a child of THIS canvas (it is not valid, it is locked, or MAXIMUM_REQUESTS wait) and the request
//     recorded last is a clear, that clear is taken back - it waits as the last request, so no turn has taken it and
//     nothing was recorded after it. select still returns false. A select refused because the child belongs to
//     another canvas (or is the canvas, a scroll bar, nullptr) takes nothing back. (2026-12-12, fix of RX3-1) Why
//     that is right: UI Automation calls clear() only inside of Select, followed by select(child) of the same canvas
//     (qwindowsuiaselectionitemprovider.cpp:40-43; AddToSelection calls select alone, :85-88), so the clear at the
//     back is the half of the pair, which is refused - whatever was delivered between the two calls (the queue, not
//     the return to the event loop, decides). The take-back needs the PAIR OPEN: clear() opens it when it records;
//     every other recording, the queued call taking the queue and a drop of the queue close it; a take-back closes it.
//     A clear() refused by the bound closes it too (it begins a pair, whose clear is not in the queue), so a clear
//     recorded before it stays (a pair refused at the bound takes nothing back). An AT-SPI client, which sends
//     ClearSelection and a SelectChild, which is refused, before the turn (without waiting for the reply), loses its
//     clear too (atspiadaptor.cpp:2738-2739, :2770-2774: two D-Bus calls, both delivered before the queued call); a
//     client, which waits for each reply, does not (the queued call was posted before the reply was sent).
// 5.3 The queued call applies the requests in the order of the calls. It drops them all, when the canvas is not live.
//     (2026-12-12, fix of RX1-4) Every request carries the generation of its recording: a request of another
//     generation is skipped at its turn, and the generation is checked again after the selection was written and
//     before an action runs (a slot of PDFAppEditContentSelection::changed may replace the session) - the rest is
//     dropped then. The selection requests work on a copy of the nodes of the
//     selection: clear empties it; selectAll replaces it by getSelectableLeaves; select appends the node, unless it
//     is there; unselect removes it. The copy is written by ONE PDFAppEditContentSelection::setNodes - before the first
//     action request and at the end - and only when it differs from the selection, so clear() and select(child) of
//     one turn (Select of UI Automation) end as "only this object selected" with one emission of
//     PDFAppEditContentSelection::changed, and none when that is the selection already.
// 5.4 A request is SKIPPED (the others go on), when at its turn: its object is not in the list any more (deleted,
//     another page, the tool left the container); for select and the actions: the object is locked now. Every request
//     but scrollToSubstring is skipped, when the editing is not allowed at its turn.
// 5.5 An action request runs after the selection was written (5.3), each step guarded: when the canvas is not live any
//     more after a step (a slot closed the tool), the rest of the requests is dropped. (2026-12-12, RX3-6) "Closed"
//     is a slot, which retired or deleted the view; a close, which retires the tool from the event loop (Cancel from a
//     slot), lets the rest run on the tool until the retire, which ends what they started.
// 5.6 A request of a client goes the way of the user: the selection by PDFAppEditContentSelection, Enter by the tool
//     controller, the menu by the context. No command is executed by a request itself.
//
// ---------------------------------------------------------------------------------------------------------------------
// 6 EVENTS
// ---------------------------------------------------------------------------------------------------------------------
//
// 6.1 Every event of this contract is sent from the turn (one place), never from a slot of a signal and never from a
//     call of a client, and only while active. A turn, which is not active, sends nothing, creates no interface and
//     forgets what was told (6.3, 6.4, 6.6). It computes a list in one case only: at its end, when interfaces of
//     children exist (getLiveInterfaceCount() > 0), the list of now is computed once to delete those, whose identity
//     ended (7.3); with no such interface it computes nothing (8.1). The signals of the session, of the selection, of
//     the options and of typing only set a flag and queue the turn (the turn is queued without a client only where
//     stage E6 queues it already, when an interface of a child exists and the list may have changed, and when the
//     complex page begins or ends: the description of 4.2). (2026-12-12, RX1 / RX2 section "The contract") "Active" on
//     Windows is "a UI Automation client has asked since the start": the first WM_GETOBJECT of any program switches
//     it on and nothing switches it off (qwindowsuiaaccessibility.cpp:38-42); only AT-SPI follows the bus. So a turn,
//     which is not active, after a client is a path of Linux and of the tests; and an active turn computes the list
//     for its selection, focus and typing events although nobody asked the canvas (8.1).
// 6.2 The order of the events of one turn: the list (6.4), the selection (6.5), the names and the states (6.7), typing
//     (6.8), the focus (6.6), then the announcement of stage E6 (6.9), then the dead interfaces are deleted (7.3).
//     After every event the turn checks that the view lives; it ends, when it does not.
// 6.3 "Told" is what the events of the earlier active turns said: the told selection (the selected children of the
//     last active turn, in which the selection had changed; empty at the start and after a turn, which was not active),
//     the told list (6.4) and the focus object (6.6).
// 6.4 The list (changed 2026-12-12 after the READY line, the coordinator's ruling: the turn compares with the TOLD
//     list, not with the list computed last). The TOLD LIST is the list a client knows: none at the start and after
//     a turn, which was not active; the first list given to a client while there is none becomes the told list; after
//     that ONLY an active turn replaces it (after its comparison). (2026-12-12, fix of RX2-6) A list the holder
//     computes for its own work - the cleanup of 7.3 (also of a turn, which is not active), the selection events of
//     6.5, the focus event of 6.6, the candidates of 6.7, typing of 6.8, the requests of 5 - never becomes the told
//     list; "a list given to a client" is an answer of a method of the canvas or of a child (a handler of an event
//     of the turn is a client too). A client, which reads between a change and its turn
//     (isValid, child, childCount, ...), gets the list of now, and the told list stays. An active turn with a told
//     list compares it with the list of now: when they differ (other objects, another order, another generation), ONE
//     QAccessible::ObjectReorder on the canvas; then the list of now is the told list. So the event comes in the
//     turn after a command, undo, redo, a change of the page, of the edited root, of the session, of View > Clipping
//     paths, and on a complex page after a change of the selection - also when the client has read the new children
//     already (it then gets one event it did not need). No event for a list nobody had asked for. (The bridge of UI
//     Automation of Qt 6.11 sends nothing for it; AT-SPI reads every child again.) (2026-12-12, RX3-5) A bridge of Qt
//     asks isValid of the interface of every event it handles (qwindowsuiaaccessibility.cpp:122-123;
//     atspiadaptor.cpp:1235, :1240, :1474), so with a bridge the first event of a child makes the list told; the told
//     list stays none only while no client and no bridge read a child or the canvas (noReorderForListNobodyAsked shows
//     the holder's own reads). (2026-12-12, fix of RX3 point 4) The key decides alone only while the told list is not
//     suspect (1.5): a suspect told list is compared with the list of now by its objects, and the comparison ends the
//     suspicion (a turn, which is not active, ends it with the told list). So a client, which read an empty list inside
//     of an earlier slot of a change of the page while no list was told, gets ONE ObjectReorder in the next active turn.
// 6.5 The selection, in a turn in which PDFAppEditContentSelection::changed came: added = the selected children,
//     which are not in the told selection; removed = the told ones, which are not selected any more and are still in
//     the list. When there are at most MAXIMUM_SINGLE_EVENTS (20) of them together: QAccessible::SelectionRemove on each
//     removed child, then QAccessible::SelectionAdd on each added child, both in the order of the list. When there are
//     more: ONE QAccessible::SelectionWithin on the canvas instead. None, when nothing was added or removed. Then the
//     told selection is the selected children of now. (2026-12-12, RX2 section 5) The bound of 20 is our number, not
//     Qt's: Qt raises no invalidation event. The bridge of UI Automation of Qt 6.11 handles SelectionAdd only
//     (qwindowsuiaaccessibility.cpp:149-151): it tells no SelectionRemove and no SelectionWithin, so above 20 changes
//     a Windows client gets no selection event at all (it learns the selection by asking); AT-SPI turns each of the
//     three into SelectionChanged of the parent (atspiadaptor.cpp:1225-1262).
// 6.6 The focus (decision 5). The FOCUS OBJECT is the object of the last Focus event of a child, or (2026-12-12, fix
//     of RX2-4; RX3-4) the child focusChild answered last between a focus-in of the view and the next turn (4.5: a
//     bridge told it as the focused element); none at the start, after a turn, which was not active, and after a
//     turn, which found the view without the keyboard focus. (So F2 follows a focus-in, at which Qt's own Focus event
//     of the view told the old key object through focusChild, when the selection is cleared before the turn. No Focus
//     of the canvas is sent at every focus-in without a key object: Qt's Focus of the view says it already.)
//       F1  QAccessible::Focus on the child of the key object, when the view has the focus, the key object is in the
//           list, and the key object is not the focus object or the view got the focus since the last turn. The key
//           object becomes the focus object.
//       F2  QAccessible::Focus on the canvas, when the view has the focus, there is a focus object and the key object
//           is not valid or not in the list (the selection was cleared, a group was selected in the tab Objects).
//           There is no focus object afterwards.
//     At most one Focus event per turn. The view queues the turn, when it gets the focus (only while active).
// 6.7 Names and states of the children, whose interfaces exist. Candidates of a turn: the key object and the nodes
//     named by PDFContentChange::changedNodes and by PDFContentEditSession::editorStateChanged since the last turn, at
//     most MAXIMUM_SINGLE_EVENTS (20) nodes - when more were named, the turn has no candidates but the key object. For
//     each candidate with a valid interface, in the order they were named: QAccessible::NameChanged, when its name of
//     3.2 differs from the name the interface gave last (to a client or to an event); QAccessible::DescriptionChanged
//     the same way for 3.3; QAccessibleStateChangeEvent with readOnly, selectable and focusable, when its lock of 3.6
//     differs from the one its state() gave last. Nothing for a text or a state the interface never gave. No
//     NameChanged for the text object the user types in (6.8 tells the change; its name is compared again in the
//     first turn after typing ended). No event for disabled (Preview and a run are a change of the mode: 6.9).
//     (2026-12-12, RX2 section 5) Which of the events reach a bridge of Qt 6.11: UI Automation tells NameChanged only
//     of the focused element (qwindowsuiamainprovider.cpp:164-178), ignores DescriptionChanged and tells a state change
//     only of checked and active (:82-121) - a Windows client learns a lock or a new description by asking; AT-SPI
//     tells NameChanged and DescriptionChanged (atspiadaptor.cpp:1040, :1076) and of a state change only checked,
//     active, disabled and focused (:1264-1303) - the readOnly / selectable / focusable change reaches no bridge.
// 6.8 Typing, on the child of the typed text object, when it has an interface or the object is the key object (the
//     interface is created then). The holder keeps THE TEXT, the caret offset and the selection offsets it told last
//     for the typed object. The first turn, which finds the user typing in an object, tells the caret
//     (QAccessibleTextCursorEvent) and remembers the rest. A later turn sends, in this order: when THE TEXT differs -
//     with p the length of the common prefix, and the common suffix of the rest - QAccessibleTextInsertEvent (the old
//     part is empty), QAccessibleTextRemoveEvent (the new part is empty) or QAccessibleTextUpdateEvent, at p, with the
//     caret offset; QAccessibleTextSelectionEvent, when the selected characters differ (another range, or a range
//     began or ended) - with the offsets of the range, with the caret offset twice when the range ended; a move of the
//     caret without selected characters before and after sends none; QAccessibleTextCursorEvent, when the caret
//     offset differs. At most one of each per turn (more keys of one turn are one insertion). (2026-12-12, fix of
//     RX2-5) The difference is getTextDifference: neither the common prefix nor the common suffix ends or begins
//     inside of a surrogate pair - a prefix ending behind a high surrogate gives it back, a suffix beginning with a low
//     surrogate gives it back - so an event never carries half of a pair and its offset never points into a pair.
// 6.9 The announcement of stage E6 and decision 5. The text of the turn is chosen as in stage E6 (a text requested by
//     PDFAppEditContentView::announce, else the status text of a changed mode, else - when the selection changed - the
//     description of the selection). It is NOT announced (no QAccessibleAnnouncementEvent, getAnnouncementCount and
//     getAnnouncementText do not change), when all of these hold: the turn sent F1; exactly one object is selected; the
//     text would be the description of the selection (no requested text, no change of the mode). The cases:
//       active  the view has the focus  what the turn found                              Focus        announcement
//       no      -                       anything                                         -            as in stage E6
//       yes     yes                     one object selected, the key object is new       F1           NOT sent
//                                       (Tab, a click, a request of a client)
//       yes     yes                     more objects selected, the key object is new     F1           sent ("2 objects
//                                       (Shift + click)                                               selected. ...")
//       yes     yes                     the selection changed, the key object is the     -            sent
//                                       focus object (the other of two objects removed)
//       yes     yes                     the selection cleared, or its key object is no   F2 (when a   sent
//                                       child                                            focus object
//                                                                                        was there)
//       yes     yes                     as above and the mode changed or a part asked    F1 / F2 / -  sent (the text
//                                       for a text in the same turn                      as above     of stage E6)
//       yes     no                      the selection changed (the tab Objects)          -            sent
//       yes     yes, since this turn    the canvas got the focus, the key object is a    F1           none is due
//                                       child
//       yes     yes, since this turn    the canvas got the focus, a client was told the  F2           sent ("No object
//                                       key object by focusChild, the selection was                   selected. ...")
//                                       cleared before the turn (2026-12-12, RX2-4)
//
// ---------------------------------------------------------------------------------------------------------------------
// 7 LIFETIME
// ---------------------------------------------------------------------------------------------------------------------
//
// 7.1 The interface of the canvas is made by the factory of this file (installFactory: the first statement of the
//     constructor of the view) when Qt asks for the interface of the view; Qt's cache owns it and deletes it with the
//     view. The interface of a child is created by the holder at the first time a client asks for that object (child,
//     childAt, focusChild, selectedItems, selectedItem) or a turn sends its event, and registered
//     (QAccessible::registerAccessibleInterface): Qt's cache owns it. The seam getCreatedInterfaceCount counts the
//     created ones, getLiveInterfaceCount the registered ones, which were not deleted yet.
// 7.2 The holder (PDFAppEditContentAccessibleObjects) is a QObject, a child of the view; it keeps the table identity ->
//     QAccessible::Id. An interface of a child holds the holder by a QPointer, its identity and nothing else - never a
//     pointer to a node, to a scene item or to a container.
// 7.3 An interface of a child is deleted (QAccessible::deleteAccessibleInterface) at two places only: at the end of a
//     turn (from the event loop, the view is the context object) - every interface, whose identity is not valid then;
//     and in the destructor of the holder - all of them. Never inside of a call of a client, of a slot of a signal or
//     of a retire hook. After the deletion QAccessible::accessibleInterface(id) is nullptr. The turn is queued also
//     without a client, when an interface exists and the list may have changed, and a turn, which is not active,
//     deletes them the same way (6.1: the one list an inactive turn computes; nothing with no interface). While
//     active Qt sends QAccessible::ObjectDestroyed for each deleted interface from inside of the deletion; a handler
//     of that event may read the interface (it answers as 7.4) and the canvas, but must not make a new interface
//     there (child, childAt, focusChild, selectedItems of an object never asked before): Qt's cache holds a position
//     of its table over the event (qaccessiblecache.cpp, deleteInterface). The bridges of Qt 6.11 make none.
//     (2026-12-12, RX1 section "The contract" 3) Not only an insertion moves the entries of that table: a removal of
//     another entry does too (qhash.h). So the handler must also not delete the view or any other widget, and must not
//     ask the canvas for an interface it never asked before - also not a scroll bar child behind the objects (child(i)
//     of it calls QAccessible::queryAccessibleInterface, an insertion by Qt). (2026-12-12, fix of RX1-3) The cleanup
//     asks the list once and tests each interface against it; it walks the interfaces only when the list, its key or
//     its computation or the created interfaces are not those of the last cleanup (the seam getCleanupWalkCount counts
//     the walks).
// 7.4 isValid() of a child: the canvas is live, the generation of the child is the generation of the canvas and its
//     node is in the list of now. Every method of a child, which is not valid, touches nothing and returns:
//       isValid false; object, window, parent, child, childAt, focusChild nullptr; childCount 0; indexOfChild -1;
//       relations empty; text of every kind an empty string; setText nothing; rect QRect(); role ListItem; state only
//       the bit invalid; interface_cast nullptr for every interface; actionNames and keyBindingsForAction empty;
//       doAction nothing; of the text interface: text empty, characterCount 0, cursorPosition 0, selectionCount 0,
//       selection *s = *e = 0, characterRect QRect(), offsetAtPoint -1, attributes empty with *s = *e = 0,
//       scrollToSubstring and the setters nothing.
// 7.5 The canvas, when it is not live (the view retired, the context gone, the view inside of its destructor): the
//     list is empty - childCount, child, indexOfChild count only the scroll bars of 1.1; childAt and focusChild give
//     nullptr; selectedItemCount 0, selectedItems empty, selectedItem nullptr, isSelected false; select, unselect,
//     selectAll, clear return false. The rest is Qt's for the widget. (2026-12-12, RX1-5) A view, which is hidden but
//     live (another tab of the window is shown, the view is not retired), keeps listing its objects (a client, which
//     holds the canvas over a change of the tab, keeps valid children; each has the states invisible and offscreen,
//     3.6). One Navigate of UI Automation on such a canvas asks every child for its state, looking for one, which is
//     not invisible (qwindowsuiamainprovider.cpp:759-767): an interface for each object of the list - bounded by the
//     complex page (1.4; 11).
// 7.6 What the holder does: on sessionReplaced the generation is raised and the waiting requests are dropped; on a
//     change of the page, of the edited root, of the model, of the options: a flag (6.1, 1.5); in its destructor: the
//     canvas is not live from its first statement, then every interface of a child is deleted. (2026-12-12, fix of RX1
//     mutation 1360) Nothing on the retire of the view: the canvas is not live from step 1 of
//     PDFDeferredDeletion::retire (every child is not valid, every call of a client is refused), step 8 removes the
//     posted calls of the holder, a child of the view, and the event gate drops later ones
//     (pdfdeferreddeletion.h:239-276) - the hook, which raised the generation and dropped the requests there, did
//     nothing any behavior could see and is gone. The queued call of the requests checks that the canvas is live: the
//     context may be gone before the view (no retire of the view between).
//
// ---------------------------------------------------------------------------------------------------------------------
// 8 COST
// ---------------------------------------------------------------------------------------------------------------------
//
// 8.1 While not active and while no client has asked the canvas: no interface of a child exists
//     (getCreatedInterfaceCount is 0), no list is computed (getListBuildCount is 0), no event is built; the slots of
//     the holder set flags. With a client: one walk of getObjectLeaves per change of the key of 1.5 and per signal,
//     which forgot the list (1.5), when somebody reads it afterwards; an interface per object the client asks for;
//     the events bounded by 6. (2026-12-12) "With a client" on Windows is "since any UI Automation client asked" (6.1):
//     an active turn after a change of the selection computes the list for its events and creates up to
//     MAXIMUM_SINGLE_EVENTS interfaces, although nobody asked the canvas - bounded by one walk per change. Per turn
//     without a change: no walk of the interfaces (7.3) and no walk of the page. The selected children are computed
//     once per change of the selection or of the list (4.6). The texts of the last four text objects asked are kept
//     (3.9), each for the version of its container; a text is built whole by the text model of the core
//     (PDFContentTextModel::create, getText, getTextItems: one size_t per code unit) and then cut to
//     MAXIMUM_TEXT_LENGTH - the core has no way to build it only up to the bound - once per identity and version.
//     (2026-12-12, fix of RX3-7) The text is built from the container also while the user types (each key changes
//     the version: one build per key while a client reads - the editor pays the same per key); the model of the text
//     editor is never read, because it is not of the version of the container after a change of another node.
//     (2026-12-12, fix of RX3-8) What is kept: four kept texts, each with the whole text model of its object (every
//     item with its quad - the core cannot build a model up to a bound); the text and the item of each code unit are
//     kept with the size of the bound (squeezed after the cut), not with the capacity of the whole text.
// 8.2 The seams (PDFAppEditContentView::getAccessibleObjects gives the holder): getGeneration,
//     getCreatedInterfaceCount, getLiveInterfaceCount, getListBuildCount, getPendingRequestCount; (2026-12-12)
//     getCleanupWalkCount (7.3), getSelectedListBuildCount (4.6), getTextBuildCount (3.9); the static
//     getTextDifference (6.8).
//
// ---------------------------------------------------------------------------------------------------------------------
// 9 THE ROWS of UnitTestsAppToolContentAccessibleObjects
// ---------------------------------------------------------------------------------------------------------------------
//
// Documents (the helpers of the test source build them): B, the basic page [0 0 200 200] - in the order of the
// content the red rectangle 10 10 50 50 ("1 0 0 rg 10 10 50 50 re f"), the text "AB" of the Type 3 font (20 pt at 20
// 120), the image 2 x 2 at 120 120 (20 x 20 points, inside of q ... Q); F, the full document - B and a blue path 150 10
// 20 20 in the layer Marks, a green path 70 70 20 20 tagged P, a use of the form Fm1 (a blue square 0 0 10 10) at 100
// 60, the shading Sh1 inside of the clip 150 150 40 40. The objects of B are named R (index 0), T (1), I (2). The
// objects of F in the order of the content: R, T, I, the layer path, the tagged path, the form use, the shading (7);
// with View > Clipping paths the clipping path stands before the shading (8). "Active" rows switch
// QAccessible::setActive(true) and catch the events by QAccessible::installUpdateHandler; "a turn" is waited for by
// processing the events. "px = pt" is the helper setPixelPerPoint (one pixel is one point, the point 100 100 of the
// page in the middle of the view). The mutation (M) numbers are 1300 - 1399; each must make its row fail.
//
//   The list and the canvas
//   identifierText                    getIdentifier: page index 0 node 57 "editContentObject-page0-57"; page index 11
//                                     node 4294967296 "editContentObject-page11-4294967296"; form (12, 0) node 8
//                                     "editContentObject-form12-8"; form (12, 1) "editContentObject-form12g1-8";
//                                     pattern (15, 0) node 4 "editContentObject-pattern15-4"; a reference, which is
//                                     not valid: an empty string. M1300: the page number from 1.
//   canvasListsObjects                B: role List, name "Page canvas", 3 leading ListItem children in the order R, T,
//                                     I (by their identifiers), the children behind them are no ListItem. M1301: no
//                                     object children.
//   childBasics                       B, child T: role ListItem, object() nullptr, parent() the canvas, the canvas's
//                                     indexOfChild 1, childCount 0, child(0) nullptr, window() the window handle of
//                                     the view; child(1) twice is the same pointer. M1302: indexOfChild always 0.
//   childNameIsRowText                B: the names "Path Rectangle", "Text “AB”", "Image 2 × 2 px", the descriptions
//                                     empty; R locked "Locked"; R locked and hidden "Locked · Hidden". M1303: the
//                                     name is the kind only.
//   childIdentifierIsStable           B: the identifier of R is "editContentObject-page0-<the node of R>"; the same
//                                     QAccessible::Id and the same identifier after a move of R by a command and after
//                                     its undo, after Preview on and off. F: after the form was entered and left the
//                                     identifier of R is the same, its interface is a new one (the old Id gives
//                                     nullptr). M1304: the identifier carries the index of the child instead of the
//                                     node.
//   childIdentifierOfNewObject        B: R duplicated by a command: the child of the copy has
//                                     "editContentObject-page0-<n>" with n >= 4294967296, n the node of the copy.
//                                     (M1304)
//   childRectFollowsView              B, px = pt: rect of R is 50 x 50 at viewport()->mapToGlobal(the image of the
//                                     page point (10, 60)); after the zoom was doubled 100 x 100 at the image of that
//                                     point; after a scroll of 30 pixels it moved by 30 pixels; B on a page with
//                                     /Rotate 90: 50 x 50, its top left corner the minimum of the images of the four
//                                     corners. M1305: the box without the transform of the view.
//   childRectOfLine                   B and the line "10 100 m 60 100 l S", px = pt: its rect is 50 x 1 at the image
//                                     of (10, 100). M1306: no least size.
//   childStates                       B: R selectable, focusable, not selected, not focused, not readOnly, not
//                                     disabled, not offscreen; R selected: selected; the view focused: focused, T not;
//                                     R and T selected (T the key): both selected, only T focused. M1307: selected only
//                                     for the key object.
//   childStateOffscreen               B, px = pt, the view scrolled so that R is out of the viewport: offscreen, rect
//                                     still 50 x 50. M1308: offscreen never set.
//   lockedObjectIsListedReadOnly      B, R locked: still the child 0; readOnly, not selectable, not focusable;
//                                     actionNames empty; select(R) returns false and nothing waits; doAction(press)
//                                     records nothing; selectAll selects T and I only. The page "q 1 0 0 rg 10 10 50
//                                     50 re f Q" with its group locked: the path is the child 0 with the same states,
//                                     its description is empty (no "Locked"). M1309: locked objects left out of the
//                                     list.
//   clippingPathListedOnlyWhenShown   F: 7 objects; View > Clipping paths on: 8, the 7th (index 6) is "Clipping path
//                                     Rectangle" with the description "Clipping"; off again: 7 and that child is not
//                                     valid. M1310: the option is not in the key of the list.
//   isolationListsEditedContainer     F, the form entered: 1 object "Path Rectangle" with the identifier
//                                     "editContentObject-form<the object number of the form>-<its node>"; the
//                                     children of the page asked before are not valid; left again: 7 objects. M1311:
//                                     the list of the page also inside.
//   groupIsolationKeepsInterfaces     B and a group "q 0 1 0 rg 70 10 20 20 re f 100 10 20 20 re f Q": 5 objects; the
//                                     group entered: 2 objects, the same pointers and identifiers as before; R is not
//                                     valid meanwhile. (M1311)
//   previewKeepsListDisabled          B, Preview on: 3 objects, each disabled, actionNames empty; childAt of the
//                                     middle of R nullptr; select, unselect, selectAll, clear return false and nothing
//                                     waits. Preview off: not disabled. M1312: disabled never set.
//   emptyPageHasNoObjects             an empty page: no ListItem child, selectedItemCount 0, selectedItems empty,
//                                     childAt of the middle of the viewport nullptr; selectAll returns true and the
//                                     selection stays empty after a turn.
//   complexPageListsSelection         B, PDFAppEditContentScene::setComplexPageForced(true): no object; I then R
//                                     selected: 2 objects in the order I, R; T is no child (an interface of T made
//                                     before is not valid); the description of the canvas (after the turn of that
//                                     selection) ends with the sentence of 4.2; forced off: 3 objects at once, and
//                                     after the selection was cleared (a turn) the description is without the
//                                     sentence. M1313: the whole list on a complex page.
//   complexPageListsAtMostTwoThousand a page of 2 001 squares, forced complex, all selected in the order of the
//                                     content: 2 000 objects, selectedItemCount 2 000, the last child is the 2 000th
//                                     square. M1314: no bound.
//   interfacesCreatedOnDemand         B: after childCount getCreatedInterfaceCount is 0; after child(1) it is 1 and
//                                     getLiveInterfaceCount is 1; child(1) again creates nothing. M1315: childCount
//                                     creates every interface.
//   noWorkWhenInactive                B, not active, the canvas not asked: the selection changed three times, Tab, a
//                                     move by a command, each with its turn: getCreatedInterfaceCount 0,
//                                     getListBuildCount 0. M1316: the turn computes the list without a client.
//   listIsCachedByItsKey              B: childCount ten times: getListBuildCount 1; after a move of R by a command
//                                     and one more childCount: 2; after a change of the selection: still 2. M1317:
//                                     the list computed at every call.
//   childAtHitsTopmost                B, px = pt: childAt of the middle of R is R; of a point 4 pixels outside of an
//                                     edge of R still R, 9 pixels outside nullptr; B and "0 0 1 rg 30 30 50 50 re f"
//                                     at its end: the point of the page (45, 45) gives the blue path (the topmost).
//                                     M1318: the bottom object first.
//   focusChildIsKeyObject             B, the view focused: no selection: focusChild is the canvas; T selected:
//                                     focusChild is T. M1319: focusChild always the canvas.
//   selectionInterfaceReads           B: I then R selected: selectedItemCount 2, selectedItems { R, I } (the order of
//                                     the list), selectedItem(0) R, (1) I, (2) nullptr, isSelected(R) true, (T) false;
//                                     the canvas has multiSelectable. M1320: the order of the selection.
//
//   Requests
//   clientSelectIsQueued              B: select(T) returns true; inside of the call the selection is empty and one
//                                     request waits; after a turn the selection is { T }, none waits. M1321: select
//                                     applied inside of the call.
//   clientSelectAfterClearIsOneChange B, R selected: clear() and select(T) without a turn between: after a turn the
//                                     selection is { T } and PDFAppEditContentSelection::changed came exactly once.
//                                     T selected, clear() and select(T): no changed at all. M1322: each request
//                                     written at once.
//   clientUnselect                    B, R and T selected: unselect(R): after a turn { T }. M1323: unselect ignored.
//   clientSelectAll                   B: selectAll(): after a turn the three objects in the order of the content.
//                                     M1324: selectAll ignored.
//   clientClear                       B, R selected: clear(): after a turn nothing is selected. M1325: clear ignored.
//   clientRequestOfGoneObject         B: select(I), then I deleted by a command before the turn: after the turn the
//                                     selection is empty and nothing waits. M1326: the request applied without the
//                                     check of 5.4.
//   clientRequestRefusedForForeign    B: select and unselect of the interface of the canvas itself, of a child of the
//                                     canvas, which is no object (a scroll bar, when there is one), and of nullptr
//                                     return false and nothing waits; isSelected of them is false. (M1326)
//   requestQueueIsBounded             B: 256 times select(T) return true, the 257th false; after a turn { T }. M1327:
//                                     no bound.
//   pressEditsObject                  B: doAction(pressAction) of T: inside of the call nobody types; after the turns
//                                     the selection is { T } and PDFAppEditContentScene::getTypingNode is T. M1328:
//                                     press only selects.
//   pressEntersForm                   F: pressAction of the form use: after the turns the isolation path has one
//                                     level. (M1328)
//   setFocusSelectsAndFocuses         B, the focus in another widget of the tool than the view: setFocusAction of I:
//                                     inside of the call nothing; after a turn the selection is { I } and the view has
//                                     the focus. M1329: the focus not given.
//   showMenuOpensContextMenu          B, px = pt: showMenuAction of R: after a turn the selection is { R } and
//                                     PDFAppEditContentContext::contextMenuRequested came once with
//                                     PDFAppEditContentMenuIds::CONTEXT and QRect::center() of rect() of R. M1330: the
//                                     menu at the middle of the view.
//   actionNamesAndKeys                B: actionNames of R { pressAction, setFocusAction, showMenuAction }; the key
//                                     bindings of 3.7. M1331: a toggle action offered.
//   unknownActionDoesNothing          B: doAction(toggleAction()) and doAction("x") of R: nothing waits, nothing
//                                     changes after a turn. (M1331)
//
//   Events (active rows)
//   tabSendsFocusNotAnnouncement      B, the view focused, Tab: the turn sends exactly one Focus event, of R; no
//                                     announcement event; getAnnouncementCount as before. Tab again: Focus of T, no
//                                     announcement. M1332: the announcement not dropped.
//   inactiveTabKeepsAnnouncement      B, not active, the view focused, Tab: getAnnouncementCount one more, "Path
//                                     selected. Select tool." M1333: the announcement dropped without a client.
//   multiSelectionKeepsAnnouncement   B, the view focused, R selected (a turn), T added: Focus of T and the
//                                     announcement "2 objects selected. Select tool." M1334: dropped also for more
//                                     objects.
//   selectionWithoutFocusIsAnnounced  B, the focus in another widget of the tool than the view, R selected: no Focus
//                                     event of R; the announcement "Path selected. Select tool." M1335: Focus sent
//                                     without the focus of the view.
//   requestedTextKeepsAnnouncement    B, the view focused: R selected and PDFAppEditContentView::announce("Requested
//                                     text") called in one turn: Focus of R and one announcement, "Requested text".
//                                     (M1334)
//   clearSendsFocusOfCanvas           B, the view focused, R selected (a turn), the selection cleared: one Focus
//                                     event, of the canvas; the announcement "No object selected. Select tool." M1336:
//                                     F2 not sent.
//   sameKeyObjectSendsNoFocus         B, the view focused, R then T selected together (T the key; a turn), R removed:
//                                     no Focus event; the announcement "Text selected. Select tool." M1337: Focus at
//                                     every change of the selection.
//   focusInSendsFocusOfKeyObject      B, R selected while the focus is in another widget than the view (a turn), then
//                                     the view focused: the turn sends Focus of R and no announcement (Qt itself sends
//                                     the Focus of the view at the change of the focus; that one is not counted).
//                                     M1338: the focus of the view not followed.
//   selectionEventsAddRemove          B: R selected: SelectionAdd of R only; I added: SelectionAdd of I only; R
//                                     removed: SelectionRemove of R only; T selected alone: SelectionRemove of I, then
//                                     SelectionAdd of T. No SelectionWithin. M1339: the events for the whole selection.
//   selectionEventsAboveBound         a page of 25 squares, all selected at once: exactly one SelectionWithin of the
//                                     canvas, no SelectionAdd; 20 of them selected at once on a fresh page: 20
//                                     SelectionAdd in the order of the list, no SelectionWithin. M1340: no bound.
//   commandReordersAndInvalidates     B, the children asked: I deleted by a command: at once (before a turn) the
//                                     child of I is not valid, the others are; after the turn one ObjectReorder of the
//                                     canvas came and QAccessible::accessibleInterface of the old Id is nullptr; undo:
//                                     the child 2 has the old identifier and another Id. M1341: the cleanup left out.
//   moveSendsNoReorder                B, the children asked: R moved by a command: no ObjectReorder, the same
//                                     interfaces. M1342: ObjectReorder after every command.
//   sessionReplacedInvalidates        B, the children asked: reloadDocument with a new document of the same content:
//                                     at once none of the three is valid, getGeneration is one more; after the turn
//                                     their Ids give nullptr; the new children have the same identifiers. M1343: the
//                                     generation not raised.
//   lockSendsStateAndDescription      B, the description and the state of R read, R locked: the turn sends
//                                     DescriptionChanged of R and a state change of R with readOnly, selectable and
//                                     focusable; nothing of T. M1344: no event of the lock.
//   unreadChildSendsNoNameEvents      B, child R made but no text read, R locked: no DescriptionChanged, no state
//                                     change of R. (M1344)
//
//   The text
//   textObjectHasText                 B: T has the text interface, R and I have none; text(0, 2) "AB",
//                                     characterCount 2, text(QAccessible::Value) "AB", the value of R empty;
//                                     cursorPosition 0 and selectionCount 0 without typing; text(1, 0), text(-1, 1),
//                                     text(0, 3) empty. M1345: no text interface.
//   textOfTwoLines                    the page with "BT /T3 20 Tf 20 120 Td (AB) Tj 0 -30 Td (BA) Tj ET": THE TEXT is
//                                     "AB\nBA" (U+000A), characterCount 5; characterRect(2) QRect() - changed
//                                     2026-12-12 (RX2-1): the caret line at the end of the first line (see "Rows of
//                                     the fixes" below). M1346: the line end left out.
//   caretAndSelectionWhileTyping      B, typing in T (pressAction and its turns): cursorPosition 2; Home: 0;
//                                     Shift+Right: selectionCount 1, selection(0) is 0 and 1, cursorPosition 1;
//                                     selection(1): 0 and 0. M1347: cursorPosition always 0.
//   typingSendsTextEvents             B, active, typing in T: the key A: one text insertion at 2 with "A" and one
//                                     caret event with 3; Backspace: one text removal at 2 with "A" and a caret event
//                                     with 2; Left: only a caret event with 1; no NameChanged of T in these turns.
//                                     M1348: no text events.
//   typingEndTellsNewName             B, active, the name of T read, typing, the key A, Esc: the turn after the end of
//                                     typing sends NameChanged of T; its name is "Text “ABA”". M1349: NameChanged
//                                     never sent.
//   characterRectFollowsModel         B, px = pt: characterRect(0) of T is the bounding rectangle of
//                                     PDFContentTextModel::create(container, T).getItemQuad(0) mapped by getMatrix of
//                                     that model and by the view as 3.5 (2026-12-12, RX2-14: written out by hand);
//                                     characterRect(2) QRect(). M1350: the rect of the whole object.
//   textInterfaceIsReadOnly           B, typing in T (caret 2): setCursorPosition(0), setSelection(0, 0, 1),
//                                     addSelection(0, 1), removeSelection(0), setText(QAccessible::Value, "X"): after
//                                     a turn cursorPosition 2, selectionCount 0, THE TEXT "AB", nothing waited;
//                                     offsetAtPoint -1 (changed 2026-12-12, RX2-8: 0 for the page point 25 125 in the
//                                     box of A); attributes(0) empty with 0 and 2. M1351: setCursorPosition
//                                     moves the caret.
//   scrollToSubstringIsQueued         B, px = pt, T scrolled out of the viewport: scrollToSubstring(0, 1): inside of
//                                     the call the scroll bars do not move, one request waits; after a turn T is not
//                                     offscreen. M1352: scrolled inside of the call.
//   textIsBounded                     the page with one text of 70 000 glyphs A: characterCount 65 536,
//                                     text(QAccessible::Value) has 65 536 characters; the name has at most 256
//                                     characters between its quotes. M1353: no bound of THE TEXT.
//
//   Not valid
//   invalidChildAnswersHarmless       B, the child of I and its text-less neighbors asked, T's too; I and T deleted by
//                                     a command; before a turn, through the kept pointers: every answer of 7.4 (the
//                                     text interface through the pointer T gave before). M1354: an invalid child
//                                     reads the context.
//   closedToolDeletesInterfaces       B, the Ids of the canvas and of the three children kept, the tool closed and
//                                     the events processed: QAccessible::accessibleInterface of every Id is nullptr.
//                                     M1355: the destructor of the holder deletes nothing.
//   requestAfterCloseIsDropped        B: select(T), the tool closed before the turn, the events processed: no
//                                     failure, nothing selected anywhere (the lifetime scenarios run the same under
//                                     the sweep).
//
// Notes of 2026-12-12 (after the READY line; no expected value of a row changed): every row with a client is an active
// row (a client of a bridge is always active) but noWorkWhenInactive and inactiveTabKeepsAnnouncement; "the tool
// closed" is Cancel (PDFDocumentToolShell::cancel - the tab retires the shell and the GUI with the view;
// PDFDocumentToolShell::close alone only ends the mode and leaves the parts to its caller); the key A of the typing
// rows is the character 'A' (QTest::keyClick(view, 'A'); Qt::Key_A alone types "a"); the inactive turn with
// interfaces (6.1, 7.3) is the step inactiveTurnDeletes of the lifetime scenario contentaccessibleobjects.
//
// The one-source rows (the model of the tab Objects and getRowTexts give the same texts) are AX2's own.
//
// Rows of the fixes after the reviews RX1 / RX2 (FXA, 2026-12-12; the mutations 1500 - 1599; each row's comment has
// the arithmetic). Rows whose expectation changed WITH THE CONTRACT: textOfTwoLines (3.9, RX2-1: characterRect(2) is
// the caret line at the end of the first line, 1 x 20 pixels at the image of (48, 136), no more QRect(); M1514),
// textInterfaceIsReadOnly (3.9, RX2-8: offsetAtPoint of the page point 25 125 is 0, no more -1; M1515),
// characterRectFollowsModel (RX2-14: the box by hand, A 20 .. 32 x 116 .. 136, B 32 .. 48), typingSendsTextEvents
// (RX2-14: the caret of the insertion 3 and of the removal 2), caretAndSelectionWhileTyping (RX2-14: ONE
// TextSelectionChanged 0 .. 1 after Shift+Right; the selected A replaced by a typed B: ONE TextUpdated at 0 "A" ->
// "B" with the caret 1 and ONE TextSelectionChanged 1 .. 1; M1516). (2026-12-12, RX3-2) These two rows do not kill
// M1517 (no caret set on the text events): in each of their changes Qt's own caret of the event (the insertion and
// the update: the position + the length of the inserted text, the removal: the position) is the caret of the editor;
// typingAtRepeatedCharacterTellsCaret kills it.
//   clientSelectOfLockedKeepsSelection        B, R locked, T and I selected: clear() and select(R) - false, nothing
//                                             waits; after the turn T, I, no change, no selection event. M1500 (no
//                                             take-back of the clear).
//   clientSelectRefusedByBoundTakesBackClear  B, R selected: 255 x select(I), clear(), select(T) refused by the bound
//                                             - 255 wait; after the turn R, I. M1500.
//   setFocusKeepsMultiSelection               B, focused, R, T, I selected (key I): setFocusAction of R - after the
//                                             turn R, T, I, key R, ONE Focus of R, the announcement "3 objects
//                                             selected. Select tool." M1501 (setFocus selects alone).
//   requestBeforeReloadIsDropped              B: select(T), clear(), reloadDocument - at once nothing waits; R
//                                             selected in the new session stays through the queued call. M1502 (no
//                                             drop at sessionReplaced). M1503 (no drop and no check of the generation
//                                             of a request) survives every row: 5.4 skips a request of the old session
//                                             first (the editing is not allowed while the new container loads).
//   commitReplacingSessionDropsAction         B: a slot of changed calls reloadDocument; select(R), setFocusAction of
//                                             I - I is not selected in the new session, the view has no focus. M1504
//                                             (no check of the generation between the commit and the action).
//   requestOfFreeContextIsDropped             a canvas over a free context; select(T); the context deleted, the view
//                                             not retired; the events processed: nothing waits, no object child, no
//                                             failure. M1505 (no live check of the queued call).
//   selectAllRefusedOnComplexPage             B forced complex: selectAll false, nothing waits, nothing selected.
//                                             M1506.
//   listReadInsideEmissionIsComputedAgain     two pages, a slot of pageChanged connected before the canvas reads it at
//                                             the change back to the loaded page 0 (0 objects: the scene was not
//                                             synchronized); after the events 2 objects. M1507 (no forgetting).
//   noReorderForListNobodyAsked               B, a client, which never asks the canvas: Tab selects R, a command
//                                             deletes I - no ObjectReorder. M1508 (every computed list told).
//   selectedItemsAreComputedOnce              B, I and R selected: 100 x selectedItem - one computation; a change of
//                                             the selection one more. M1509 (no cache).
//   turnWithoutChangeSkipsCleanup             B, the children asked: a turn without a change - no walk; a delete - one
//                                             walk, the interface of I gone. M1510 (no skip).
//   textsOfFourObjectsAreKept                 five texts "A": T0 .. T3 twice - 4 builds; T4 - 5; T3 - 5; T0 - 6. M1511
//                                             (one text kept).
//   focusInThenClearSendsFocusOfCanvas        B, R selected without the focus; the view focused, the client asks
//                                             focusChild at Qt's Focus of the view (R); the selection cleared before
//                                             the turn: ONE Focus of the canvas, none of a child, "No object selected.
//                                             Select tool." M1512 (focusChild noted nothing).
//   textDifferenceKeepsSurrogatePairs         getTextDifference of six pairs (plain insert, remove, replace; RX2's two
//                                             inputs; a split suffix). M1513 (no surrogate correction).
//   offsetAtPointHitsItems                    "AB\nBA", px = pt: (26, 126) 0, (40, 126) 1, (28, 96) 3, (42, 96) 4,
//                                             between the lines -1, outside -1. M1515 (-1 always).
//   rowTextsOfLongLayerName                   F with a layer name of 5 000 x: "Layer content " + 256 x in the row and
//                                             getRowTexts; Rename to 1 024 x: the same. M1518 (no bound).
//   isolationTitleOfRenamedLayer              F, the layer renamed by a command, its content entered: the title
//                                             "Renamed", the description "Editing Renamed. ...". M1519 (the name of
//                                             the document).
//   requestSkippedWhenLockedAtTurn            B: select(R), setFocusAction of T, both locked before the turn - nothing
//                                             selected, no focus. M1524 (no lock check at the turn).
//   requestSkippedInPreviewButScroll          B: select(I), Preview on, scrollToSubstring of T in Preview - nothing
//                                             selected, T not offscreen. M1525 (no check of the editing at the turn).
//   unselectOfLockedObject                    B, R and T selected, R locked: unselect(R) true, after the turn { T }.
//                                             M1526 (unselect refused for a lock).
//   showMenuKeepsSelectionAtViewportMiddle    R and T selected: showMenu of R keeps both, the menu at the middle of R;
//                                             T out of the viewport: the menu at the middle of the viewport. M1527,
//                                             M1528.
//   groupKeyObjectSendsFocusOfCanvas          the key object a group: ONE Focus of the canvas (F2). AX1's M1336.
//   selectionEventsBoundaryOfTwentyOne        21 at once, 10 removed + 11 added: ONE SelectionWithin each. M1340,
//                                             M1529 (the bound 21).
//   nameCandidatesAboveBound                  25 squares, the key square 0; 21 locked - ONE DescriptionChanged (the
//                                             key). M1530 (no bound of the candidates).
//   commandSendsNameChanged                   a command replaces A of "AB" by B: ONE NameChanged, "Text “BB”". AX1's
//                                             M1349.
//   complexPageInterfaceOfOverflowIsNotValid  2 001 squares: the child of the 2 001st made, the page forced complex and
//                                             all selected: not valid; the 2 000th valid. AX1's M1314.
//   retiredCanvasAnswersEmpty                 B, the tool canceled, before the deletion: 7.5 answers. (2026-12-12,
//                                             RX3-3) M1531 (the canvas answers while retired) is NOT killed here: the
//                                             context is retired with the view and refuses inside;
//                                             retiredCanvasOfFreeContextRefuses kills it.
//   viewportIsNoChild                         no child has the viewport as its object; indexOfChild of it -1. M1532.
//   selectOfOldGenerationRefused              after reloadDocument the old child is not valid, clear() and select are
//                                             refused (the editing waits for the container); a deleted I: clear() and
//                                             select(I) - the clear taken back. AX1's M1343, M1500.
//   childRectRoundsEdges                      a zoom with fractional edges: rect() = qRound of each edge (differs from
//                                             toAlignedRect). M1533.
//   pressWhileTypingInAnotherText             typing in T, pressAction of R: typing ends, { R }. AX1's M1328.
//   deleteAndUndoInOneTurnKeepInterface       I deleted and undone with no turn between: the same interface valid
//                                             again (2.4). No mutation of its own (2.1 with 7.4).
//   selectOfOtherCanvasChildRefused           two tools in two tabs: select of a child of the other canvas false; a
//                                             clear before it stays. AX1's M1326, M1536.
//
// Rows of the fixes after the control review RX3 (FXB, 2026-12-12; the mutations 1537 - 1560, M1517 and M1531 of FXA
// killed by rows now; each row's comment has the arithmetic):
//   boundRefusedPairKeepsEarlierClear         B, R selected: 255 x select(I), clear() (the 256th: an earlier,
//                                             foreign clear); the pair clear() - refused by the bound, false - and
//                                             select(T) - false: 256 wait; after the turn nothing is selected (the
//                                             earlier clear ran last). M1537 (the take-back ignores the open pair).
//   typingAtRepeatedCharacterTellsCaret       B, typing in T ("AB", caret 2), Home, the key A: ONE TextInserted at 1
//                                             "A" with the caret 1 (Qt's own 2); Backspace: ONE TextRemoved at 1 "A"
//                                             with the caret 0 (Qt's own 1). M1517 (no caret set on the text events).
//   retiredCanvasOfFreeContextRefuses         a canvas over a free context, a client; at aboutToBeDeleted of the view
//                                             (retire of the window, step 2: the view retired, the context not) clear()
//                                             and selectAll() return false, nothing waits (7.5). M1531 (the canvas
//                                             answers while not live).
//   focusChildReadAfterTabKeepsFocusEvent     B, the view focused, Tab (R, a turn: F1 of R); Tab selects T and the
//                                             client reads focusChild before the turn (T): the turn sends ONE Focus of
//                                             T and no announcement (6.9 "one object selected, the key object is
//                                             new"). M1538 (focusChild notes at every read).
//   scrollReplacingSessionDropsSelection      B, px = pt, T out of the viewport; a slot of viewChanged calls
//                                             reloadDocument once; select(R) and scrollToSubstring of T: after the
//                                             turn and the load nothing is selected in the new session. M1539 (no
//                                             check of the generation after the scroll).
//   listReadWithoutToldListIsReordered        two pages over a free context, a client, which asked nothing; a slot of
//                                             pageChanged connected before the canvas reads it at the change back to
//                                             the loaded page 0 (0 objects become the told list); after the events ONE
//                                             ObjectReorder of the canvas and 2 objects. M1540 (the told list never
//                                             suspect).
//
// ---------------------------------------------------------------------------------------------------------------------
// 10 THE LIFETIME SCENARIOS (UnitTestsAppToolPagesLifetime, apptoolpageslifetime_content_accessibility.cpp)
// ---------------------------------------------------------------------------------------------------------------------
//
// Each step is a client with accessibility active (switched on and off inside of the step). A client keeps a child
// over a return to the event loop only by its QAccessible::Id and asks QAccessible::accessibleInterface(id) again; it
// may use a pointer only until the next processing of events. The sweep closes the tab, the window and the tool
// inside of every event of every step. A step fails, when an Id of an object, which is gone, still gives a valid
// interface after a turn, when a kept Id of a live object gives nullptr, or when the tool does something inside of a
// call of a client; a memory error is found by ASan.
//   contentaccessibleobjects          the client reads every child (every method of 3) and keeps the Ids; a command
//                                     deletes an object and its undo brings it back; the same after the client left
//                                     (a turn, which is not active, deletes the interface); a form is entered and left;
//                                     Preview on and off; the page is changed; reloadDocument (Apply: a new session)
//                                     with the Ids kept; the tool is canceled with the interfaces registered (the
//                                     holder deletes them: every Id gives nullptr) and opened again.
//   contentaccessibleobjectsrequests  the client records select, clear, selectAll, unselect, the three actions and
//                                     scrollToSubstring and reads before the turn; a slot of
//                                     PDFAppEditContentSelection::changed cancels the tool inside of the turn of the
//                                     requests; a request is recorded and the tool is canceled before its turn.
//   contentaccessibleobjectstyping    the client asks child, rect, state, the text interface and childAt while the
//                                     user types (after every key) and while a drag of an object runs (between the
//                                     press, the moves and the release); the typed text is deleted by undo while its
//                                     interface is kept.
// (2026-12-12, the fixes of RX1-6 and E5 of FXA) contentaccessibleobjects has six more steps: requestAtEvent (a reaction
// of the client records select(T) at the SelectionAdd of R - applied in the next queued call: R and T selected),
// reloadAtEvent (a reaction calls reloadDocument at the first SelectionAdd: the generation one more, the old children
// gone, five new ones), complexPageReads (a forced complex page, the selection changes while the client reads: the
// child of the object, which left the selection, is gone after the turn), closeAtSelectionAdd, closeAtDescription,
// closeAtAnnouncement (a reaction cancels the tool at that event of the turn - R and T selected at once: nothing of the
// turn is sent after the close: no announcement, no selection / list / description event of the canvas, no event of a
// child, no deletion of a child by a turn; the mutations 1520 - 1523 of the checks after the events). The handler of
// the client reads the canvas (readCanvasWithoutChildren) also at ObjectDestroyed of a child (7.3). cancelInsideTurn
// asserts 5.5: the selection was written once ({ T }), pressAction did not run (no { R }), no popup is open, nobody
// types after the close. actionRequests starts from an empty selection (3.7 after RX2-3: setFocusAction of a selected
// object keeps the selection). (2026-12-12, RX3-6, FXB) cancelInsideTurn sees a close, which deletes the view inside
// of the click of Cancel - so it was in every run of the step (a probe: the discovery run and every replay); a close,
// which retires the tool from the event loop, is not a case of the lifetime set (5.5).
//
// ---------------------------------------------------------------------------------------------------------------------
// 11 WHAT A CLIENT CANNOT DO (nobody tests it)
// ---------------------------------------------------------------------------------------------------------------------
//
// Drag by the mouse (the fields of the card Position and size move and resize; the arrows move by 1 pt, with Shift by
// 10 pt); draw a new shape (decision 7); pull a guide out of a ruler; drop an object onto a row of a layer (Move to
// Layer of the context menu does it); set the text of a text object (no editable text interface; setText and SetValue
// of UI Automation do nothing - the text is typed by the keys after pressAction); move the caret or select characters
// through the text interface; reach a group, a marked content or unknown content as a
// child (the tree of the tab Objects has them); reach the objects of a complex page, which are not selected; get an
// event for the state disabled of a child, or a name event for a child it never asked the name of.
//
// (2026-12-12, the fixes of RX1 / RX2) The offset at a point IS given now (3.9, offsetAtPoint; -1 between the glyphs
// and outside of the object). What the patterns of UI Automation tell, which the contract keeps (the owner's decision
// 2: readOnly is the lock only): the Value pattern says "not read only" for every child, which is not locked
// (get_IsReadOnly is state().readOnly), although SetValue changes nothing and answers S_OK; Invoke and SetFocus answer
// S_OK on a locked child and in Preview and do nothing (actionNames is empty there, doAction records nothing). A
// client of a canvas, which is hidden but live, may make an interface for every object by one Navigate (7.5; at most
// the bound of the complex page). The limits named by these fixes: MAXIMUM_REQUESTS waiting requests (5.2, also the
// bound of the take-back of a clear), four kept texts, each with the whole text model of its object (3.9, 8.1; the
// text given to a client and kept is MAXIMUM_TEXT_LENGTH code units at most, the model is not bounded),
// MAXIMUM_SINGLE_EVENTS single events (6.5, 6.7), MAXIMUM_COMPLEX_CHILDREN children of a complex page (1.4), and
// PDFAppEditContentObjectsModel::MAXIMUM_TEXT_LENGTH code units of every text of the document in a name (3.2).

class PDFAppEditContentAccessibleCanvas;
class PDFAppEditContentAccessibleObject;
class PDFAppEditContentAccessibleObjectsData;
class PDFAppEditContentContext;
class PDFAppEditContentView;

/// The holder of the accessible objects of the canvas (the contract above; 7.2): the list of the objects with its
/// key, the table identity -> interface, the requests of the clients and what the events told.
///
/// Threads and ownership: a QObject of the GUI thread, a child of the view (PDFAppEditContentView creates it in its
/// constructor and deletes it at the start of its destructor). It holds the view and the context by QPointer and
/// connects to the context, the session, the selection, the options and the text editor by
/// PDFDeferredDeletion::connect; its slots set flags only. It emits nothing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentAccessibleObjects : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// The objects a complex page lists at most (1.4)
    static constexpr int MAXIMUM_COMPLEX_CHILDREN = 2000;

    /// The single events of one kind of change in one turn (6.5, 6.7); the limit of UI Automation for the
    /// invalidation of a selection (20 items) is the model
    static constexpr int MAXIMUM_SINGLE_EVENTS = 20;

    /// The requests of the clients, which may wait for one turn (5.2)
    static constexpr int MAXIMUM_REQUESTS = 256;

    /// The UTF-16 code units of the text of a text object given to a client (3.9)
    static constexpr int MAXIMUM_TEXT_LENGTH = 65536;

    /// The tolerance of childAt in pixels of the screen (4.4; the tolerance of a click of the tool Select)
    static constexpr int HIT_TOLERANCE = 6;

    explicit PDFAppEditContentAccessibleObjects(PDFAppEditContentView* view, PDFAppEditContentContext* context);
    virtual ~PDFAppEditContentAccessibleObjects() override;

    /// Installs the factory of the interface of the canvas once for the application (7.1); nothing in a Qt built
    /// without accessibility
    static void installFactory();

    /// The identifier of the child of a node (2.2); empty for a reference, which is not valid
    static QString getIdentifier(const PDFContentNodeReference& node);

    /// The difference of two texts as one change (6.8): the change begins at \p position (a UTF-16 offset); \p removed
    /// is the part of the text before, \p inserted the part of the text now, which replace each other there
    struct TextDifference
    {
        int position = 0;
        QString removed;
        QString inserted;
    };

    /// The difference of two texts (6.8; a seam of the tests too): the common prefix and the common suffix of the rest
    /// are left out; neither of them ends or begins inside of a surrogate pair (the change then takes the whole pair)
    static TextDifference getTextDifference(const QString& before, const QString& now);

    // ---- The seams of the tests (8.2)

    quint32 getGeneration() const { return m_generation; }
    int getCreatedInterfaceCount() const { return m_createdInterfaceCount; }
    int getLiveInterfaceCount() const;
    int getListBuildCount() const { return m_listBuildCount; }
    int getPendingRequestCount() const;

    /// The walks of the cleanup over the interfaces of the children at the end of a turn (7.3, 8.1)
    int getCleanupWalkCount() const { return m_cleanupWalkCount; }

    /// The computations of the selected children in the order of the list (4.6, 8.1)
    int getSelectedListBuildCount() const { return m_selectedListBuildCount; }

    /// The texts of text objects built (3.9, 8.1: the kept ones are not built again)
    int getTextBuildCount() const { return m_textBuildCount; }

    // ---- For the view (PDFAppEditContentView; nobody else calls these)

    /// The view got (true) or lost (false) the keyboard focus. \returns a turn is wanted (6.6: only while active)
    bool viewFocusChanged(bool hasFocus);

    /// The events of a turn (6.2) but the announcement; nothing while not active. \p isSelectionChanged: the selection
    /// changed since the last turn. \returns the turn sent the Focus event of a child (F1 of 6.6). The view may be
    /// deleted by a handler of an event: the caller guards itself.
    bool sendEvents(bool isSelectionChanged);

    /// The end of a turn: the interfaces, whose identities are not valid any more, are deleted (7.3)
    void deleteDeadInterfaces();

private:
    friend class PDFAppEditContentAccessibleCanvas;
    friend class PDFAppEditContentAccessibleObject;
    friend class PDFAppEditContentAccessibleObjectsData;

    void connectSession();
    void onSessionReplaced();
    void onListSourceChanged();
    void onModelChanged(const pdf::PDFContentChange& change);
    void onEditorStateChanged(const pdf::PDFContentNodeReference& node);
    void onOptionChanged(const QString& name);
    void onSelectionChanged();
    void onTypingStateChanged();
    void onRequestsQueued();

    QPointer<PDFAppEditContentView> m_view;
    QPointer<PDFAppEditContentContext> m_context;
    QPointer<QObject> m_session;                    ///< The session the holder is connected to
    std::unique_ptr<PDFAppEditContentAccessibleObjectsData> m_data;     ///< The list, the table, the requests, what was told (the .cpp)
    quint32 m_generation = 1;
    int m_createdInterfaceCount = 0;
    int m_listBuildCount = 0;
    int m_cleanupWalkCount = 0;
    int m_selectedListBuildCount = 0;
    int m_textBuildCount = 0;
    bool m_isDestroying = false;                    ///< The destructor runs: the canvas is not live (7.6)
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTACCESSIBLEOBJECTS_H
