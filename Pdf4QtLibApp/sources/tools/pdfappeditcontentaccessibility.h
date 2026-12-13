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

#ifndef PDFAPPEDITCONTENTACCESSIBILITY_H
#define PDFAPPEDITCONTENTACCESSIBILITY_H

#include "pdfappglobal.h"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

class QWidget;

namespace pdf
{

// =====================================================================================================================
// CONTRACT 9 (stage E6, package P62c) - the accessibility pass of the tool Edit Content
// =====================================================================================================================
//
// GUI_overhaul/edit_tool/zadani_gui.md 4.23 (by tools.md 9.7), with the coordinator's decisions of 2026-12-10 on
// the frames (pe6_packages.md, items 16 - 20). A screen reader does not see the items of a QGraphicsScene; the tool
// is therefore usable through what a reader does see. Item by item: what exists (K6 read the code on 2026-12-10),
// what is missing, the row, which proves the item (UnitTestsAppToolContentAccessibility).
//
//   1 The tree Objects is the accessible list of the content.
//     Exists: the tree of the left panel (pdfappeditcontentpanels_objects.cpp), a QTreeView with a model - Qt gives
//     it the role, the rows and their texts. Missing to check: an accessible name of the tree itself and of the trees
//     Layers and Tags, the text of a row for an object without a text (an image, a path) - the row must say the kind,
//     not be empty -, the states of a row (locked, hidden) as text and not only as an icon.
//     Rows: treeObjectsHasName, treeRowOfEveryKindHasText, treeRowTellsLockedAndHidden.
//   2 F6 / Shift+F6 between the regions: the bar of the tools -> the left panel -> the canvas -> the right panel.
//     Exists: the actions editContentNextRegion / editContentPreviousRegion (pdfappeditcontentkeyboard.cpp), the row
//     "Next pane" of the list of keys. STAYS as it works today (decision 16). Missing to check: the order with a
//     hidden panel (a hidden region is skipped), that the focus lands on a widget, which shows it, and that typing a
//     text does not lose F6.
//     Rows: regionOrder, regionOrderSkipsHiddenPanel, regionFocusIsVisible.
//   3 The canvas has an accessible name and a description of the selection; a change of the selection and of the
//     mode is told by an accessibility event AND by the text of the status bar.
//     Exists: the name "Page canvas" and the description "The objects of the page; Tab selects the next object"
//     (pdfappeditcontentview.cpp), QAccessibleAnnouncementEvent of a changed selection (Qt 6.8 and newer; the
//     counters of the view for the tests). Missing: the DESCRIPTION does not tell the selection (it is a constant
//     text) - it becomes getSelectionDescription below, updated with the selection; the change of the MODE (the
//     active tool, the isolation of a form / group / pattern cell, typing started and ended, Preview on and off) is
//     not announced; whether every such change has its text in the status bar.
//     Rows: canvasDescriptionTellsSelection, selectionChangeAnnounced, modeChangeAnnounced (one data row per mode),
//     statusBarTellsModeAndSelection.
//   4 Everything on the canvas apart from drawing a new shape works by the keyboard; a new text can be started by a
//     key.
//     Exists: Tab / Shift+Tab over the objects, the arrows move, Enter edits the selected object, Delete, the keys of
//     the list (PDFAppEditContentKeyTable::getRows). Decisions 17 - 19: Enter on a selected object edits it AS TODAY;
//     with the tool Text active and NOTHING selected, Enter starts a line in the middle of the visible part of the
//     page (new); nothing a frame draws changes. Missing to check: every action of the context menu of the canvas
//     and of the handles has a key or a menu row reachable by the keyboard (resize and rotate by a key: the list of
//     keys says, which; what has none is reported, not invented).
//     Rows: keyboardSelectsMovesDeletes, enterEditsSelectedObject, enterStartsTextInTheMiddle,
//     everyCanvasActionReachableByKeyboard (walks the actions of the registry: each has a shortcut or is in a menu).
//   5 The focus frame of the canvas is drawn by the item of the selection, when the canvas has the keyboard focus.
//     Exists: pdfappeditcontentselection.cpp (PDFWidgetStyle::isFocusRingVisible). The frame (decision 16): 2 px of
//     the token border/focus, 1 px outside of the selection; without a selection around the visible part of the
//     page. Missing to check: the measure and the token against the code, the frame after a click of the mouse (not
//     shown), after Tab (shown).
//     Rows: focusRingAfterKeyboard, focusRingNotAfterMouse, focusRingMeasure (pixels of a rendered view: 2 px of the
//     token color at 1 px from the selection rectangle; no violet pixel).
//   6 Every icon button has an accessible name.
//     Rule (decision 20): a button with a tooltip of a frame takes the tooltip (without its shortcut); a button
//     without one takes the text of its action (the menu row, the name of the tab); NOTHING gets a name invented
//     apart from them - a button with neither is reported. The tooltip of Clipping Path: the frame wins.
//     Exists: names set by hand at a few places of pdfapptoolgui_content.cpp. Missing: one walk, which names every
//     button - applyButtonNames below, called when the GUI of the tool and each card is built.
//     Rows: everyIconButtonHasName (walks the whole GUI of the tool with every card and panel shown once; the list
//     of buttons without a name is empty), buttonNameIsTooltipWithoutShortcut, buttonNameFromAction.
//   7 Typing: the rectangle of the cursor for a magnifier and for input methods.
//     Exists: Qt::ImCursorRectangle of the text editing (pdfappeditcontenttextedit.cpp). Missing to check: the
//     rectangle in the coordinates of the widget after zoom, scroll and in a rotated text; Qt::ImEnabled only while
//     typing; an update (QInputMethod::update) with every move of the cursor.
//     Rows: cursorRectangleFollowsZoomAndScroll, cursorRectangleOfRotatedText, inputMethodOnlyWhileTyping.
//   8 The panels and cards: the order of Tab follows the order on the screen; a label is the buddy of its field;
//     a color swatch tells its color as text; a notice (the complex page, a read-only page) is read, when it appears.
//     Rows: cardTabOrder (one data row per card), fieldsHaveLabels, swatchTellsColor, noticeAnnounced.
//
// What the pass does NOT do: no new widget, no change of a text or a measure a frame draws, no accessibility of the
// tables of a document (the list of deferred work), no high contrast theme. A defect outside of the files of the
// package is reported to the coordinator.
//
// Lifetime: an announcement is sent to the view, which lives; a queued one (a selection changed inside of a command)
// has the view as its context object and is dropped with it (the scenarios of
// apptoolpageslifetime_content_accessibility.cpp: the tab closed while an announcement is queued, the tool closed
// while typing with an input method active).

class PDFAppEditContentContext;

/// The accessibility of the tool Edit Content, which is not a property of one widget (contract 9 above)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentAccessibility
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentAccessibility)

public:
    PDFAppEditContentAccessibility() = delete;

    /// The accessible name of an icon button by the rule of item 6: the \p toolTip without its shortcut, else the
    /// \p actionText without the marks of a menu (the mnemonic, the ellipsis); empty, when both are empty
    static QString getButtonName(const QString& toolTip, const QString& actionText);

    /// Names every button below \p root, which shows no text and has no accessible name yet
    /// \returns the object names (or the class names) of the buttons, which got none: neither a tooltip nor an action
    static QStringList applyButtonNames(QWidget* root);

    /// The description of the selection for the canvas (item 3): the count and the kinds of the selected objects,
    /// the edited container, the active tool
    static QString getSelectionDescription(const PDFAppEditContentContext* context);

    /// Stage E6.5 (the contract of pdfappeditcontentaccessibleobjects.h, 4.2): the sentence, which ends the accessible
    /// description of the canvas on a complex page - its accessible children are the selected objects only (the
    /// owner's decision 4), the tree of the tab Objects has them all
    static QString getComplexPageSentence();

    /// The accessible description of the canvas: getSelectionDescription and, while the scene of the context shows a
    /// complex page (PDFAppEditContentScene::isComplexPage), one space and getComplexPageSentence. The announcements
    /// of the selection and of the mode stay getSelectionDescription (the sentence is not read with every change).
    static QString getCanvasDescription(const PDFAppEditContentContext* context);

    /// The same, from the description of the selection the caller has made already (\p selectionDescription is
    /// getSelectionDescription(context)): the view makes it once per turn for the description and the announcement
    static QString getCanvasDescription(const PDFAppEditContentContext* context, const QString& selectionDescription);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTACCESSIBILITY_H
