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

#ifndef PDFAPPEDITCONTENTREGISTRY_H
#define PDFAPPEDITCONTENTREGISTRY_H

#include "pdfappglobal.h"
#include "pdfapptoolkeys.h"

#include <QKeySequence>
#include <QPointF>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

class QGraphicsItem;
class QMimeData;
class QObject;
class QPoint;
class QWidget;

namespace pdf
{

class PDFAppEditContentCanvas;
class PDFAppEditContentCard;
class PDFAppEditContentContext;
class PDFAppEditContentItem;
class PDFAppEditContentScene;
class PDFAppEditContentTool;
class PDFContentContainer;
class PDFContentNode;

// Edit Content, stage E1, skeleton. Plan: zadani.md 11.2 (registries of the tool), zadani_gui.md
// 4.15 (factory of the scene items), 4.16 (tools), 4.18 (left tabs), 4.19 (cards), 4.20 (menus,
// keys), 4.25. Notes: GUI_overhaul/phase2_briefs/pe1_skeleton_notes.md section 4.
//
// What the parts of the tool are made of. A package adds its own file with its entry classes (no
// lambdas) and one static function registerParts(PDFAppEditContentRegistry*) of a class of that
// file, which adds its entries; PDFAppEditContentBuiltins::registerAll calls the functions of all
// files in a fixed order. pdfappeditcontentregistry.* is changed only by the coordinator.
//
// How to write an entry (the cleanup of 2026-11-29):
// - A tool, a tab or an action derives from PDFAppEditContentDescribedToolEntry / ...TabEntry /
//   ...ActionEntry and passes its descriptor: plain data with designated initializers in the order
//   of the declaration; an omitted field is empty (no icon, no key, no menu). It overrides only the
//   behavior: createTool, isEditorOf; createState, createPanel; trigger, isVisible, isEnabled,
//   isChecked, getChoices, triggerChoice.
// - Texts: the class has Q_DECLARE_TR_FUNCTIONS(pdf::<the class>) (or Q_OBJECT), the descriptor
//   .translate = &<the class>::tr and .title = QT_TR_NOOP("...") inside its constructor or its
//   static registerAll - lupdate takes the context from the class, it is written nowhere. A text of
//   another class takes the tr of that class and QT_TRANSLATE_NOOP("pdf::<that class>", "...").
// - The const char* fields (id, title, description, iconName) are string literals or static
//   constexpr constants - never constData() of a temporary: the entry reads them as long as it lives.
// - What is no translated constant stays an override: a title of the state (Hide / Show: getTitle
//   with tr), a computed identifier (getId, as the routed commands of pdfappeditcontentkeyboard.cpp).
// - One class for several entries: a static registerAll(registry) with one
//   addAction(std::make_unique<Entry>(kind, D{ ... })) per row - the kind first and the descriptor
//   of the same thing in the same call; the class keeps only what trigger needs (never a switch in a
//   getter).
// - Write using D = PDFAppEditContentActionDescriptor; first (in the class or in registerAll), then
//   D::key(...), D::placement(...). Keep the registration order of registerParts.
// - Cards, items, overlays, canvas widgets, drops and services have only an identifier as data:
//   they derive from their entry class directly (getId and the behavior).
//
// Threads and ownership (every type of this header): the registry owns its entries
// (std::unique_ptr<const ...>); an entry is immutable, has no state of a tool session and
// lives as long as the registry. The registry of the application
// (PDFAppEditContentRegistry::getInstance) is built once, at its first use in the GUI thread,
// and only read afterwards, in the GUI thread. What an entry creates (a tool, an item, a card, a
// panel) is owned by the caller named at the create function. An entry never keeps a pointer to
// a context or to anything it has created.

/// Identifiers of the tools of the canvas (zadani_gui.md 4.16). All stages are listed, so a
/// package names the tool of another package without its header; a tool exists only when the
/// file of its package has registered it (PDFAppEditContentRegistry::findTool returns nullptr
/// otherwise and the button, the key and the menu row of the tool do not exist: "hidden, not
/// disabled").
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentToolIds
{
public:
    PDFAppEditContentToolIds() = delete;

    static constexpr const char* SELECT = "select";                     ///< E1, P11 (V)
    static constexpr const char* TEXT = "text";                         ///< E2, P22 (T)
    static constexpr const char* TEXT_EDIT = "text.edit";               ///< E2, P22: typing in a text (a mode)
    static constexpr const char* IMAGE = "image";                       ///< E3, P33 (I)
    static constexpr const char* IMAGE_CROP = "image.crop";             ///< E3, P33 (a mode)
    static constexpr const char* SHAPE_RECTANGLE = "shape.rectangle";   ///< E3, P31 (R)
    static constexpr const char* SHAPE_ROUNDED_RECTANGLE = "shape.rounded-rectangle";
    static constexpr const char* SHAPE_ELLIPSE = "shape.ellipse";       ///< E3, P31 (E)
    static constexpr const char* SHAPE_LINE = "shape.line";             ///< E3, P31 (L)
    static constexpr const char* SHAPE_HORIZONTAL_LINE = "shape.horizontal-line";
    static constexpr const char* SHAPE_VERTICAL_LINE = "shape.vertical-line";
    static constexpr const char* SHAPE_DOT = "shape.dot";
    static constexpr const char* SHAPE_CHECK_MARK = "shape.check-mark";
    static constexpr const char* SHAPE_CROSS_MARK = "shape.cross-mark";
    static constexpr const char* PEN = "pen";                           ///< E3, P31 (N)
    static constexpr const char* FREEHAND = "freehand";                 ///< E3, P31 (F)
    static constexpr const char* CLIPPING_PATH = "clipping-path";       ///< E3, P31 (C)
    static constexpr const char* NODES = "nodes";                       ///< E3, P31: editing the nodes of a path or of a clipping path (a mode)
    static constexpr const char* EYEDROPPER = "eyedropper";             ///< E3, P34 (a mode; its argument is the row "fill" / "stroke")
};

/// Identifiers of the cards of the right panel and their fixed order (zadani_gui.md 4.19: the
/// table from the top; the row "set of the cards of a path is always whole"). The order values
/// leave room between the cards; every stage is listed.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentCardIds
{
public:
    PDFAppEditContentCardIds() = delete;

    static constexpr const char* SELECTION = "selection";               ///< E1, P13: always the first
    static constexpr const char* LOCKED_OBJECT = "locked-object";       ///< E1, P13 (requested by a click on a locked object)
    static constexpr const char* TAG_ACTIONS = "tag-actions";           ///< E5, P52b: the card Actions of a selection of content objects with the buttons Tag as... and Mark as Artifact, shown while the tab Structure is the current left tab (the frame -structure-tag-selection: Selection, Actions, Layer and tag)
    static constexpr const char* GLYPH = "glyph";                       ///< E2, P22
    static constexpr const char* NODE = "node";                         ///< E3, P31
    static constexpr const char* CLIPPING = "clipping";                 ///< E3, P31
    static constexpr const char* IMAGE = "image";                       ///< E3, P33 (Image, Actions)
    static constexpr const char* PLACING = "placing";                   ///< E3, P33: the tool Image places a chosen file (the frame -image-place: Smooth when enlarged); right after Image
    static constexpr const char* CROP = "crop";                         ///< E3, P33
    static constexpr const char* SHARED_CONTENT = "shared-content";     ///< E4, P43
    static constexpr const char* SHADING = "shading";                   ///< E4, P43
    static constexpr const char* TILING_PATTERN = "tiling-pattern";     ///< E4, P43 (Tiling pattern, Actions)
    static constexpr const char* TEXT = "text";                         ///< E2, P22
    static constexpr const char* FILL_AND_STROKE = "fill-and-stroke";   ///< E1, P13 (Device spaces); E4, P41 replaces it (the same id, see addCard)
    static constexpr const char* TRANSPARENCY = "transparency";         ///< E1, P13
    static constexpr const char* PRINT_PRODUCTION = "print-production"; ///< E4, P41
    static constexpr const char* POSITION_AND_SIZE = "position-and-size";   ///< E1, P13
    static constexpr const char* LAYER_AND_TAG = "layer-and-tag";       ///< E4, P42 (the row Tag: E5, P52)
    static constexpr const char* ARRANGE = "arrange";                   ///< E1, P13: always the last of the selection
    static constexpr const char* LAYER = "layer";                       ///< E4, P42 (Layer, Content of the layer, Actions)
    static constexpr const char* TAG = "tag";                           ///< E5, P52b (Tag, Content of the tag, Actions; the group Table): shown and EXCLUSIVE (PDFAppEditContentCardEntry::isExclusive) while the structure selection of the context names elements
    static constexpr const char* ARTIFACT = "artifact";                 ///< E5, P52b (its own Selection card "Artifacts", Artifact, Actions): shown and exclusive while the structure selection is the row Artifacts
    static constexpr const char* READING_ORDER = "reading-order";       ///< E5, P52b (its own Selection card "Reading order", On this page): shown and exclusive while the reading order is on (PDFAppEditContentOptions::SHOW_READING_ORDER), nothing is selected and the structure selection is empty
    static constexpr const char* GRID_AND_UNITS = "grid-and-units";     ///< E3, P32 (nothing selected and requested)
    static constexpr const char* ANNOTATIONS = "annotations";           ///< E1, P13 (nothing selected, the underlay is on)
    static constexpr const char* PREVIEW = "preview";                   ///< E1, P13 (Preview is on)

    /// The order of the card of the identifier (from the top; 100 apart), -1 for an unknown one
    static int getOrder(const QString& cardId);
};

/// Identifiers of the menus, which are built from the action entries
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentMenuIds
{
public:
    PDFAppEditContentMenuIds() = delete;

    static constexpr const char* CONTEXT = "context";       ///< The context menu of an object on the canvas and of a row of the tab Objects (edit-content-v2-objects-context-menu)
    static constexpr const char* VIEW = "view";             ///< View of the toolbar (edit-content-v2-menus-view)
    static constexpr const char* LAYER_ROW = "layer-row";   ///< The context menu of a row of the tab Layers (E4)
    static constexpr const char* TAG_ROW = "tag-row";       ///< The context menu of a row of the tab Structure (E5)

    /// The buttons of the toolbar of the tool after the tool buttons (edit-content-v2 1647:21313:
    /// "Multiple | Find, View, Preview | Clear Page"): the GUI of the tool (P14) builds a button for
    /// every action placed here, as it builds View - a checkable entry is a toggle button (its check
    /// is isChecked), another one a push button; both call PDFAppEditContentContext::triggerAction,
    /// lose their texts first in a narrow window (PDFAppToolToolbar::NARROW_FIRST_PROPERTY) and are
    /// hidden while their entry says isVisible false. A divider between two groups. So a later stage
    /// adds a button (Find of P23) by its entry, without a change of the GUI.
    static constexpr const char* TOOLBAR = "toolbar";

    /// Groups of the context menu in their order (a divider between two groups)
    static constexpr int GROUP_CLIPBOARD = 100;     ///< Cut ... Paste in Place
    static constexpr int GROUP_ORDER = 200;         ///< Bring to Front ... Send to Back
    static constexpr int GROUP_GROUPING = 300;      ///< Group, Ungroup, Make Clipping Group
    static constexpr int GROUP_CONVERT = 400;       ///< Convert to Paths, Merge Texts, Split Text
    static constexpr int GROUP_STATE = 500;         ///< Hide, Lock
    static constexpr int GROUP_ASSIGN = 600;        ///< Move to Layer, Tag as

    /// Groups of the menu View
    static constexpr int GROUP_SHOW = 100;          ///< Rulers ... Reading order
    static constexpr int GROUP_SNAP = 200;          ///< SNAP TO: Objects, Grid and guides
    static constexpr int GROUP_SETTINGS = 300;      ///< Grid and Units..., Keyboard Shortcuts

    /// Groups of the toolbar (TOOLBAR) and the orders of the frame. The toggle Multiple (order 100)
    /// and the menu button View (order 100) are buttons of the GUI itself, not entries.
    static constexpr int GROUP_TOOLBAR_MODES = 100;     ///< Multiple (100, the GUI), Find (200, P23 in E2)
    static constexpr int GROUP_TOOLBAR_VIEW = 200;      ///< View (100, the GUI), Preview (200, P14)
    static constexpr int GROUP_TOOLBAR_PAGE = 300;      ///< Clear Page (100, P14)
};

/// Identifiers of the actions (PDFAppEditContentActionEntry), which more packages name: a card
/// button or a key starts the action of another package by its identifier
/// (PDFAppEditContentContext::triggerAction). An action exists only when the file of its package
/// has registered it. The owner of each action: pe1_skeleton_notes.md section 4.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentActionIds
{
public:
    PDFAppEditContentActionIds() = delete;

    // Stage E1, P12 (pdfappeditcontentmenus.cpp): the actions of the selection. DELETE_SELECTION is
    // the one owner of "delete the selection" (which nodes: locked, hidden, children of a selected
    // group, a node outside of the edited root): the key Delete of the tool Select (P11), the key
    // Delete of the tree Objects (P12) and the routed application command edit.delete all call
    // PDFAppEditContentContext::triggerAction(DELETE_SELECTION). (Not "DELETE": winnt.h defines a
    // macro of that name.) SELECT_ALL answers edit.selectAll.
    static constexpr const char* DELETE_SELECTION = "delete";                       ///< Answers edit.delete (getApplicationCommandIds)
    static constexpr const char* SELECT_ALL = "select-all";                         ///< Answers edit.selectAll

    // Stage E1, P12 (pdfappeditcontentmenus.cpp): context menu, the card Arrange, keys
    static constexpr const char* ORDER_BRING_TO_FRONT = "order.bring-to-front";     ///< Ctrl+Shift+]
    static constexpr const char* ORDER_BRING_FORWARD = "order.bring-forward";       ///< Ctrl+]
    static constexpr const char* ORDER_SEND_BACKWARD = "order.send-backward";       ///< Ctrl+[
    static constexpr const char* ORDER_SEND_TO_BACK = "order.send-to-back";         ///< Ctrl+Shift+[
    static constexpr const char* GROUP = "group";                                   ///< Ctrl+Alt+G (proposal of pe1_skeleton_notes.md 8.2: Ctrl+G is Go to page of the application)
    static constexpr const char* UNGROUP = "ungroup";                               ///< Ctrl+Alt+Shift+G (the same proposal)
    static constexpr const char* HIDE = "hide";                                     ///< Ctrl+Alt+H; "Hide" / "Show"
    static constexpr const char* LOCK = "lock";                                     ///< Ctrl+Alt+L; "Lock" / "Unlock"
    static constexpr const char* DUPLICATE = "duplicate";                           ///< Ctrl+Shift+D
    static constexpr const char* VIEW_CLIPPING_PATHS = "view.clipping-paths";
    static constexpr const char* VIEW_INVISIBLE_TEXT = "view.invisible-text";
    static constexpr const char* VIEW_ANNOTATIONS = "view.annotations";

    // Stage E1, P14 (pdfappeditcontentkeyboard.cpp)
    static constexpr const char* PREVIEW = "preview";                               ///< The key P of the canvas
    static constexpr const char* VIEW_KEYBOARD = "view.keyboard";                   ///< The dialog Keyboard shortcuts of the application (its command help.shortcuts has the key)
    static constexpr const char* CLEAR_PAGE = "clear-page";

    // Stage E2: P23 (clipboard, Find), P22 (text). The clipboard actions answer the application
    // commands of the same names (getApplicationCommandIds); typing (P22) answers them first for its
    // characters through the hooks of its tool (PDFAppEditContentTool::getApplicationCommandState).
    static constexpr const char* PASTE_IN_PLACE = "paste-in-place";                 ///< Answers edit.pasteInPlace (Ctrl+Shift+V of the application); the row of the context menu
    static constexpr const char* CUT = "cut";                                       ///< Answers edit.cut
    static constexpr const char* COPY = "copy";                                     ///< Answers edit.copy
    static constexpr const char* PASTE = "paste";                                   ///< Answers edit.paste
    static constexpr const char* FIND = "find";                                     ///< Answers search.find (Ctrl+F of the application); the toggle of the toolbar (PDFAppEditContentMenuIds::TOOLBAR, GROUP_TOOLBAR_MODES, order 200), the panel by a canvas widget entry of the place FloatingPanel
    static constexpr const char* CONVERT_TO_PATHS = "convert-to-paths";
    static constexpr const char* MERGE_TEXTS = "merge-texts";
    static constexpr const char* SPLIT_TEXT = "split-text";

    // The tool Select (pdfappeditcontenttools.cpp): the row of the context menu of the selection, no key
    static constexpr const char* SELECT_ENCLOSING_GROUP = "select-enclosing-group";

    // Stage E3: P31, P32
    static constexpr const char* MAKE_CLIPPING_GROUP = "make-clipping-group";
    static constexpr const char* VIEW_RULERS = "view.rulers";                       ///< Ctrl+R
    static constexpr const char* VIEW_GRID = "view.grid";                           ///< Ctrl+'
    static constexpr const char* VIEW_GUIDES = "view.guides";
    static constexpr const char* VIEW_SNAP_OBJECTS = "view.snap-objects";
    static constexpr const char* VIEW_SNAP_GRID = "view.snap-grid";                 ///< The row "Grid and guides": checked when both PDFAppEditContentOptions::SNAP_TO_GRID and SNAP_TO_GUIDES are on, sets both
    static constexpr const char* VIEW_GRID_AND_UNITS = "view.grid-and-units";

    // Stage E3, the skeleton of the stage (2026-12-01): the actions more files name - a button of a card starts
    // the action of the file of its package (PDFAppEditContentContext::triggerAction)
    static constexpr const char* RELEASE_CLIPPING = "release-clipping";             ///< P31 (pdfappeditcontenttools_clip.cpp): the button Release of the card Clipping; ReleaseClipping of the selected clipping group
    static constexpr const char* EDIT_CLIPPING_PATH = "edit-clipping-path";         ///< P31: the button Edit Clipping Path of the card Clipping; the tool NODES with the clipping path of the selected group as its target
    static constexpr const char* IMAGE_REPLACE = "image.replace";                   ///< P33 (pdfappeditcontenttools_image.cpp): Replace... of the card Image - the file dialog, then ReplaceImage
    static constexpr const char* IMAGE_CROP = "image.crop";                         ///< P33: Crop of the card Image - the tool IMAGE_CROP with the selected image as its target
    static constexpr const char* IMAGE_SAVE = "image.save";                         ///< P33: Save Image... of the card Image
    static constexpr const char* PATH_UNITE = "path.unite";                         ///< P34 (pdfappeditcontenttools_eyedropper.cpp registers the four): the row Path operations of the card Arrange; PathOperation with the key object of the selection
    static constexpr const char* PATH_SUBTRACT = "path.subtract";
    static constexpr const char* PATH_INTERSECT = "path.intersect";
    static constexpr const char* PATH_EXCLUDE = "path.exclude";

    // Stage E4: P42; stage E5: P52
    static constexpr const char* MOVE_TO_LAYER = "move-to-layer";
    static constexpr const char* TAG_AS = "tag-as";
    static constexpr const char* VIEW_READING_ORDER = "view.reading-order";

    // Stage E4, the skeleton of the stage (2026-12-05): the actions more files name - a button of a card, a row of a
    // menu or a key starts the action of the file of its package (PDFAppEditContentContext::triggerAction). Each is
    // registered by the file named; until then triggerAction of its identifier does nothing.
    static constexpr const char* COLOR_CONVERT = "color.convert";                   ///< P41 (pdfappeditcontentcards_color.cpp): Convert... of a paint row - ConvertColor of the selection into the space the row has chosen (getChoices: the targets; triggerChoice: the fill "fill:<index>" / the stroke "stroke:<index>" of PDFContentColorSpaces::list)
    static constexpr const char* ENTER_GROUP = "enter-group";                       ///< P43 (pdfappeditcontentisolation.cpp): Enter Group of the card Shared content, Enter of the canvas and of the tab Objects - PDFAppEditContentContext::requestIsolation of the one selected node, which can be entered
    static constexpr const char* LEAVE_GROUP = "leave-group";                       ///< P43: Leave of the bar of the isolation - one level (PDFAppEditContentContext::requestLeaveIsolation(1))
    static constexpr const char* FORM_MAKE_UNIQUE = "form.make-unique";             ///< P43 (pdfappeditcontentcards_groups.cpp): Make this use unique of the card Shared content - MakeFormUnique of the selected use
    static constexpr const char* MAKE_TRANSPARENCY_GROUP = "make-transparency-group";   ///< P43 (pdfappeditcontentcards_groups.cpp): a row of the context menu (GROUP_GROUPING, after Make Clipping Group) and of the card Arrange - MakeTransparencyGroup of the selection
    static constexpr const char* EDIT_PATTERN_CELL = "edit-pattern-cell";           ///< P43 (pdfappeditcontentisolation.cpp): Edit Pattern Cell of the card Tiling pattern - the isolation of the cell of the fill pattern of the selected object
    static constexpr const char* LAYER_NEW = "layer.new";                           ///< P42 (pdfappeditcontentpanels_layers.cpp): the button of the header of the tab Layers - a new row with its name edited in place; AddLayer at Enter
    static constexpr const char* LAYER_RENAME = "layer.rename";                     ///< P42: the row of the menu LAYER_ROW and F2 of the tab - the name of the selected layer edited in its row
    static constexpr const char* LAYER_DELETE = "layer.delete";                     ///< P42: Delete Layer... of the card Layer and of the menu LAYER_ROW - the dialog (PDFAppDialogAnswer), then DeleteLayer
    static constexpr const char* LAYER_SELECT_ON_PAGE = "layer.select-on-page";     ///< P42: Select on Page of the card Layer - the objects of the selected layer in the shown container become the selection

    // Stage E5, the skeleton of the stage (2026-12-07): the actions more files name. Each is registered by the file
    // named; until then triggerAction of its identifier does nothing. TAG_AS and VIEW_READING_ORDER (above) are
    // registered by P52b: TAG_AS has the choices of the menu Tag as (getChoices: the identifiers
    // PDFAppEditContentTagCards::CHOICE_* of pdfappeditcontentcards_tag.h - the short list of the types, the
    // artifact, More Types...; triggerChoice of a type runs TagContent of the changeable selection into a NEW element
    // of the type), VIEW_READING_ORDER toggles
    // PDFAppEditContentOptions::SHOW_READING_ORDER (the button of the tab Structure toggles the same option).
    static constexpr const char* MARK_ARTIFACT = "mark-artifact";                   ///< P52b (pdfappeditcontentcards_tag.cpp): Mark as Artifact of the card Actions and of the context menu - MarkArtifact of the changeable selection as a generic artifact
    static constexpr const char* UNTAG = "untag";                                   ///< P52b: the value None of the row Tag of the card Layer and tag - Untag of the changeable selection
    static constexpr const char* TAG_NEW = "tag.new";                               ///< P52a (pdfappeditcontentpanels_structure.cpp): New Tag of the menu TAG_ROW (getChoices: the types as TAG_AS without "artifact") and the first action of the empty state - AddTag under the selected element (under the root for none), the new element becomes the structure selection
    static constexpr const char* TAG_REMOVE = "tag.remove";                         ///< P52b: Remove Tag of the card Tag and of the menu TAG_ROW, Delete of the tab - DeleteTag (the mode "content") of the selected elements; no question
    static constexpr const char* TAG_SELECT_ON_PAGE = "tag.select-on-page";         ///< P52b: Select on Page of the card Tag - the objects of the selected elements and of their descendants in the shown container become the selection (PDFContentTagging::getNodesOfElement); the structure selection is then cleared by the rule of the context
    static constexpr const char* ARTIFACT_SELECT_ON_PAGE = "artifact.select-on-page";   ///< P52b: Select on Page of the card Artifact - the objects of the artifacts of the shown container become the selection
};

/// Identifiers of the services of the packages (PDFAppEditContentServiceEntry), which more files
/// name: PDFAppEditContentContext::getService. A service exists only when the file of its
/// package has registered its entry (getService returns nullptr otherwise).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentServiceIds
{
public:
    PDFAppEditContentServiceIds() = delete;

    static constexpr const char* TEXT_EDITOR = "text-editor";   ///< E2, P22 (pdfappeditcontenttextedit.cpp): typing - the edited text, the caret, the selected characters
    static constexpr const char* CLIPBOARD = "clipboard";       ///< E2, P23 (pdfappeditcontentclipboard.cpp): the state of the clipboard cached on QClipboard::dataChanged
    static constexpr const char* FIND = "find";                 ///< E2, P23 (pdfappeditcontentfind.cpp): the controller of Find and Replace (the matches, the search over all pages)
    static constexpr const char* SNAPPING = "snapping";         ///< E3, P32 (pdfappeditcontentgrid.cpp): a PDFAppEditContentSnapService (pdfappeditcontenttools.h) - the snap index of the shown container, the lines of the snap in progress, the guides of the pages (they belong to the session: not stored, no undo)
    static constexpr const char* PATTERNS = "patterns";         ///< E4, P43 (pdfappeditcontentcards_groups.cpp): a PDFAppEditContentPatternService (pdfappeditcontentcontext.h) - what a paint row of P41 asks about patterns and shadings
    static constexpr const char* ISOLATION = "isolation";       ///< E4, P43 (pdfappeditcontentisolation.cpp): the controller of the isolation (the contract in pdfappeditcontentisolation.h); nobody but its own file casts it
    static constexpr const char* LAYERS = "layers";             ///< E4, P42 (pdfappeditcontentpanels_layers.cpp): the state of the layers of the GUI, which outlives the parts - the selected layer, the background jobs of the counts and of the uses; nobody but the files of P42 casts it
    static constexpr const char* STRUCTURE = "structure";       ///< E5, P52a (pdfappeditcontentpanels_structure.cpp): a PDFAppEditContentStructureService (pdfappeditcontentcontext.h) - it asks the session for the structure model and keeps the classified content of the shown page (PDFContentTaggedPage) for the tab, the cards and the numbers of the reading order
    static constexpr const char* READING_ORDER = "reading-order";   ///< E5, P52b (pdfappeditcontentreadingorder.cpp): the boxes and the numbers of the reading order of the shown page, kept between two paints, and the hit test of a number for the tool Select; nobody but the files of P52b casts it
};

/// Where a key of the tool acts (zadani_gui.md 4.20: the three ways of the keys)
enum class PDFAppEditContentKeyScope
{
    Canvas,     ///< An unmodified key handled by the key press of the view: only while the canvas has the focus
    Tool        ///< A shortcut with a modifier: a QAction with Qt::WidgetWithChildrenShortcut on the key widget of the host (the whole tool)
};

/// A tool of the canvas: what the toolbar, the keys and the controller need to know about it
/// without creating it, and its factory. One entry per tool.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentToolEntry
{
public:
    /// Where the tool is offered
    enum class Place
    {
        Toolbar,    ///< An icon check button of the exclusive group of the toolbar
        ShapeMenu,  ///< A row of the menu Shape; the button Shape shows the shape used last
        Mode        ///< No button: the tool is entered from another tool, a card or a double click (typing, nodes, crop, eyedropper, shading)
    };

    /// The place of the menu Shape among the orders of the tool buttons (Select 100, Text 200, Image 300, Shape 400,
    /// Pen 500): the toolbar and the list of the keys
    static constexpr int SHAPE_MENU_ORDER = 400;

    PDFAppEditContentToolEntry() = default;
    virtual ~PDFAppEditContentToolEntry();

    PDFAppEditContentToolEntry(const PDFAppEditContentToolEntry&) = delete;
    PDFAppEditContentToolEntry& operator=(const PDFAppEditContentToolEntry&) = delete;

    /// Identifier (PDFAppEditContentToolIds)
    virtual QString getId() const = 0;

    virtual Place getPlace() const = 0;

    /// Order inside of its place (the toolbar: Select 100, Text 200, Image 300, Shape 400, Pen
    /// 500, Freehand 600, Clipping Path 700; the menu Shape: the order of the frame
    /// edit-content-v2-menus-shape, 100 apart)
    virtual int getOrder() const = 0;

    /// Translated title ("Select") and description of the tooltip (the table of the text
    /// "row-note-Edit Content v2 - toolbar"); the tooltip shows title, key and description
    virtual QString getTitle() const = 0;
    virtual QString getDescription() const;

    /// Name of the icon of Pdf4QtLibFluent; empty for a mode
    virtual QString getIconName() const;

    /// The unmodified key of the canvas (V, T, I, R, E, L, N, F, C); empty = none (the default)
    virtual QKeySequence getKey() const;

    /// A double click on the node, or Enter with the node selected, starts this tool with the
    /// node as its target (text -> typing, path -> nodes, image -> crop; zadani_gui.md 4.16
    /// "contextual transition"). The tool Select asks the entries in the order of the registry and
    /// takes the first one. Default: false.
    virtual bool isEditorOf(const PDFContentNode& node, const PDFContentContainer& container) const;

    /// Creates the tool. \returns the tool; the caller (PDFAppEditContentToolController) owns
    /// it and deletes it with itself, never while a function of the tool runs.
    virtual std::unique_ptr<PDFAppEditContentTool> createTool(PDFAppEditContentContext* context) const = 0;

    /// Stage E3: the cards of the right panel, while this tool is the active one (a mode shows the cards of
    /// its frame: node editing = Selection, Node, Fill and stroke, Position and size; editing a clipping path =
    /// Selection, Node, Clipping, Position and size; cropping = Selection, Crop; a creation tool = Selection,
    /// Fill and stroke, Transparency, Arrange). The identifiers of PDFAppEditContentCardIds; empty (the default) =
    /// no restriction: every card, whose entry says isShown, as before. With a list the card stack shows only the
    /// cards of the list, each still by its own PDFAppEditContentCardEntry::isShown - the list hides, it never
    /// shows. Not restricted by any list: a card requested by PDFAppEditContentContext::setCardRequested
    /// (Keyboard, Locked object, Grid and units). Preview ends every mode (the controller returns to Select), so
    /// its cards are those of Select. \p context gives the target of the tool
    /// (PDFAppEditContentToolController::getActiveToolTarget: the same tool NODES edits a path or a clipping
    /// path). Cheap and without side effects: the stack asks at every rebuild.
    virtual QStringList getCardIds(const PDFAppEditContentContext* context) const;
};

/// Layers of the scene from the bottom (zadani_gui.md 4.15); the z value of an item is its layer
/// times LAYER_STEP plus its order inside of the layer
enum class PDFAppEditContentSceneLayer
{
    Paper,          ///< The paper (crop box) on the gray area
    Underlay,       ///< The dimmed picture of the annotations and fields
    Content,        ///< The items of the nodes, in the order of the content stream
    Grid,
    Guides,
    Markers,        ///< Clipping paths, hidden objects, invisible text, reading order
    Selection,      ///< The one item of the frames and handles
    SnapLines,      ///< Stage E3, P32: the lines and the spacing labels of the snap in progress (over the selection frame, under the preview of the tool)
    ToolPreview     ///< The one item, which paints the preview of the active tool; the text edit item of stage E2
};

/// What an item entry gets to create the item of a node
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentItemArguments
{
public:
    const PDFContentContainer* container = nullptr;     ///< The container of the node; valid only during the call
    const PDFContentNode* node = nullptr;               ///< The node; valid only during the call (the item copies what it draws or co-owns it by the shared pointers of the node data)
    PDFAppEditContentScene* scene = nullptr;            ///< The scene, which will own the item
    PDFAppEditContentItem* parent = nullptr;            ///< The item of the parent node (a group, a form use), nullptr for a child of the root
};

/// The factory of the scene item of a kind of node (zadani_gui.md 4.15, the table of the items).
/// The scene asks the entries by their priority and takes the first, which says isItemOf.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentItemEntry
{
public:
    PDFAppEditContentItemEntry() = default;
    virtual ~PDFAppEditContentItemEntry();

    PDFAppEditContentItemEntry(const PDFAppEditContentItemEntry&) = delete;
    PDFAppEditContentItemEntry& operator=(const PDFAppEditContentItemEntry&) = delete;

    /// Identifier for the tests and the diagnostics ("path", "text-line", "image", "opaque")
    virtual QString getId() const = 0;

    /// Entries of a higher priority are asked first; entries of the same priority in the order of
    /// their registration. Default: 0. A later stage replaces the item of a kind by an entry of a
    /// higher priority (the shading item of P43 over the fallback picture of P11).
    virtual int getPriority() const;

    /// This entry draws the node
    virtual bool isItemOf(const PDFContentNode& node, const PDFContentContainer& container) const = 0;

    /// Creates the item (new). The scene owns it: it adds it to itself and deletes it only from
    /// the event loop (PDFAppEditContentScene). The entry must not keep the pointer. GUI thread.
    virtual PDFAppEditContentItem* createItem(const PDFAppEditContentItemArguments& arguments) const = 0;
};

/// A permanent item of the scene, which is no content: the grid, the guides, the snapping lines
/// (P32), the numbers of the reading order (P52). Created once with the scene and deleted with it;
/// it reads its state from the context when it paints and accepts no events. The one exception is a
/// PDFAppEditContentTypingItem (stage E2, pdfappeditcontentitems.h): the scene takes the first such
/// overlay as its typing item, which gets the focus and the input of typing.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentOverlayEntry
{
public:
    PDFAppEditContentOverlayEntry() = default;
    virtual ~PDFAppEditContentOverlayEntry();

    PDFAppEditContentOverlayEntry(const PDFAppEditContentOverlayEntry&) = delete;
    PDFAppEditContentOverlayEntry& operator=(const PDFAppEditContentOverlayEntry&) = delete;

    virtual QString getId() const = 0;
    virtual PDFAppEditContentSceneLayer getLayer() const = 0;

    /// Creates the item (new; not a QObject: no QGraphicsObject, zadani_gui.md 4.14). The scene
    /// owns it. The item may keep \p context only as a QPointer.
    virtual QGraphicsItem* createOverlay(PDFAppEditContentContext* context, PDFAppEditContentScene* scene) const = 0;
};

/// A widget of the canvas around the view (the rulers of P32, the bar of the group of P43).
/// The canvas creates the widgets of all entries when it is created.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentCanvasWidgetEntry
{
public:
    /// Where the canvas puts the widget (the order from the top: ruler, bar, mode label). Stage E3 (the frame
    /// -grid-rulers; coordinator 2026-12-01): the rulers are strips OVER the edges of the view - the view is
    /// not made smaller, its scroll range grows by the strips; the bar of the group, the mode label and the
    /// floating panels start below the top ruler and beside the left one. A ruler, which is hidden or whose
    /// sizeHint is empty, takes no room (the rows Rulers of the menu View hides and shows the three widgets:
    /// each of them shows and hides itself by the option, the canvas only places them and follows their
    /// Show / Hide / LayoutRequest events).
    enum class Place
    {
        TopRuler,       ///< Over the top edge of the view, as wide as the view, the height of its sizeHint (18 px)
        LeftRuler,      ///< Over the leading edge of the view, as high as the view, the width of its sizeHint (18 px)
        RulerCorner,    ///< The square in the top leading corner, where the two rulers meet (placed only while both are shown)
        TopBar,         ///< Over the top edge of the view, below the ruler (the bar of the group); hidden when its sizeHint is empty
        FloatingPanel   ///< Over the view at its top trailing corner, 12 px from both edges, its sizeHint (the panel Find and Replace of P23, the frame -text-find-replace); the widget shows and hides itself (it starts hidden), the canvas only places it and keeps it inside of the view
    };

    PDFAppEditContentCanvasWidgetEntry() = default;
    virtual ~PDFAppEditContentCanvasWidgetEntry();

    PDFAppEditContentCanvasWidgetEntry(const PDFAppEditContentCanvasWidgetEntry&) = delete;
    PDFAppEditContentCanvasWidgetEntry& operator=(const PDFAppEditContentCanvasWidgetEntry&) = delete;

    virtual QString getId() const = 0;
    virtual Place getPlace() const = 0;

    /// Creates the widget (new, a child of \p canvas: a part of the tool, which dies with the
    /// canvas and keeps no state; it holds \p context by a QPointer and connects to it by
    /// PDFDeferredDeletion::connect). GUI thread.
    virtual QWidget* createWidget(PDFAppEditContentContext* context, PDFAppEditContentCanvas* canvas) const = 0;
};

/// What the canvas takes, when something is dropped onto it from outside (zadani_gui.md 4.16:
/// a file of an image or an image = AddImage, P33; a plain text = a new text, P23). The view
/// asks the entries in the order of their registration and takes the first, which can.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentDropEntry
{
public:
    PDFAppEditContentDropEntry() = default;
    virtual ~PDFAppEditContentDropEntry();

    PDFAppEditContentDropEntry(const PDFAppEditContentDropEntry&) = delete;
    PDFAppEditContentDropEntry& operator=(const PDFAppEditContentDropEntry&) = delete;

    virtual QString getId() const = 0;

    /// The data can be dropped. Runs at every move of the pointer: no access to the file system.
    virtual bool canDrop(const QMimeData* mimeData) const = 0;

    /// Takes the drop at the point of the default space of the page. Called by the view inside of
    /// its drop event: the entry reads what it needs from \p mimeData now (the data are gone after
    /// the call) and changes the model only by PDFAppEditContentContext::requestExecute (from the
    /// event loop). \returns the drop was taken.
    virtual bool drop(PDFAppEditContentContext* context, const QMimeData* mimeData, const QPointF& pagePoint) const = 0;
};

/// A tab of the left panel (zadani_gui.md 4.18): Objects and Pages (P12), Layers (P42),
/// Structure (P52).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTabEntry
{
public:
    static constexpr const char* TAB_OBJECTS = "objects";
    static constexpr const char* TAB_PAGES = "pages";
    static constexpr const char* TAB_LAYERS = "layers";
    static constexpr const char* TAB_STRUCTURE = "structure";

    PDFAppEditContentTabEntry() = default;
    virtual ~PDFAppEditContentTabEntry();

    PDFAppEditContentTabEntry(const PDFAppEditContentTabEntry&) = delete;
    PDFAppEditContentTabEntry& operator=(const PDFAppEditContentTabEntry&) = delete;

    virtual QString getId() const = 0;

    /// Order of the tab buttons (Objects 100, Pages 200, Layers 300, Structure 400)
    virtual int getOrder() const = 0;

    /// Translated title of the tab button (its tooltip and accessible name) and its icon
    virtual QString getTitle() const = 0;
    virtual QString getIconName() const = 0;

    /// Creates the state of the tab, which lives as long as the tool (its item models): a child
    /// of \p parent (the context, which calls it once in its constructor). nullptr = the tab has
    /// no state (the default).
    virtual QObject* createState(PDFAppEditContentContext* context, QObject* parent) const;

    /// Creates the panel of the tab (new, a child of \p parent): a part, which the shell builds
    /// again after a change of the language - it keeps no state, reads everything from \p state
    /// (PDFAppEditContentContext::getTabState of this tab; nullptr without one) and from the
    /// context, both held by QPointer, connected by PDFDeferredDeletion::connect.
    virtual QWidget* createPanel(PDFAppEditContentContext* context, QObject* state, QWidget* parent) const = 0;

    /// Stage E5 (the skeleton): the place \p globalPosition is over the view of the tab, which takes a drop of
    /// content objects (PDFAppEditContentView::NODES_MIME_TYPE) - a move of the selection by the tool Select,
    /// which reaches the place, becomes a drag of its objects and ends without a command; the view of the tab then
    /// takes the drop by its own dropMimeData (PDFAppEditContentContext::isNodesDropTargetAt asks every tab entry
    /// at every mouse move of such a move; the tab Structure of P52a answers for its tree). Cheap, without side
    /// effects, GUI thread. Default: false. (The tab Layers of E4 is asked by the tool directly,
    /// PDFAppEditContentLayersTab::isTreeAt - not changed.)
    virtual bool isNodesDropTargetAt(const PDFAppEditContentContext* context, const QPoint& globalPosition) const;

    /// Stage E5 (FX32, R27-3): the keys the panel of the tab handles itself while its view has the focus - they are no
    /// shortcuts of the tool (PDFAppEditContentKeyTable) and act nowhere else; the dialog Keyboard shortcuts lists them
    /// as a group of their own (PDFAppEditContentKeyboard::getKeyGroups), unavailable while the tab is not shown.
    /// Default: none.
    virtual std::optional<PDFAppToolKeyGroup> getKeyGroup(const PDFAppEditContentContext* context) const;
};

/// A service of a package: an object, which lives as long as the tool and belongs to no tab
/// (zadani_gui.md 4.14, the children of the GUI; stage E2) - the controller of typing (P22), the
/// controller of Find and Replace and the cached state of the clipboard (P23). The parts of the
/// tool (the panels, the cards, the widgets of the canvas, the actions of the toolbar) are built
/// again by the shell and keep no state, and an entry of the registry has no state of a session
/// at all: what a package must keep between two builds of its parts, or connect for the whole
/// life of the tool (to the session, to QClipboard), is the object of a service entry.
///
/// PDFAppEditContentContext creates the object of every service entry in its constructor, in
/// the order of the registration of the entries, after the states of the tabs and before the
/// tools, and deletes the objects in its destructor in the reverse order, before the states of
/// the tabs. So a service finds in its constructor the session, the options, the selection, the
/// tool controller (without its tools: they are created right after the services and find every
/// service in their constructors), the preview, the states of the tabs and the services
/// registered before it; in its destructor all of these still exist, the tools too. A tool, a
/// state of a tab or a part, which keeps the pointer to a service, holds it by QPointer: a
/// service is gone in the destructor of a tool and of a tab state.
/// PDFAppEditContentContext::reloadDocument keeps the services (a service connected to the
/// session follows sessionReplaced, as every holder of such a connection).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentServiceEntry
{
public:
    PDFAppEditContentServiceEntry() = default;
    virtual ~PDFAppEditContentServiceEntry();

    PDFAppEditContentServiceEntry(const PDFAppEditContentServiceEntry&) = delete;
    PDFAppEditContentServiceEntry& operator=(const PDFAppEditContentServiceEntry&) = delete;

    /// Identifier (PDFAppEditContentServiceIds, or one of the package itself); unique
    virtual QString getId() const = 0;

    /// Creates the object (new, a child of \p parent: the context, which calls it once in its
    /// constructor, owns the object and deletes it; nobody else does). The object connects to
    /// the session, to the other children of the context and to anything outside of the tool by
    /// PDFDeferredDeletion::connect (senders outside of its own subtree) and holds a part only by
    /// QPointer. A PDFRetirable gets its hook retire with the retire of the context. GUI thread.
    /// nullptr = no object (PDFAppEditContentContext::getService of the identifier returns
    /// nullptr).
    virtual QObject* createService(PDFAppEditContentContext* context, QObject* parent) const = 0;
};

/// A card of the right panel (zadani_gui.md 4.19). The stack shows the cards of the entries,
/// which say isShown, in the order of getOrder.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentCardEntry
{
public:
    PDFAppEditContentCardEntry() = default;
    virtual ~PDFAppEditContentCardEntry();

    PDFAppEditContentCardEntry(const PDFAppEditContentCardEntry&) = delete;
    PDFAppEditContentCardEntry& operator=(const PDFAppEditContentCardEntry&) = delete;

    /// Identifier (PDFAppEditContentCardIds)
    virtual QString getId() const = 0;

    /// Order from the top; the default is PDFAppEditContentCardIds::getOrder of the identifier
    virtual int getOrder() const;

    /// The card is shown for the state of now: the selection, the active tool, the preview, the
    /// requested cards (PDFAppEditContentContext). Cheap and without side effects: the stack asks
    /// at every change.
    virtual bool isShown(const PDFAppEditContentContext* context) const = 0;

    /// The card changes the model by commands (R7-8): the stack disables it while
    /// PDFAppEditContentContext::isEditingAllowed is false (Preview, a run, a read-only page). A
    /// card of the display, of the selection or of the state of the session outside of undo (the
    /// Selection, Preview, Annotations and fields, Locked object, Keyboard) says false and stays
    /// usable then. Default: true.
    virtual bool isChangingModel() const;

    /// Stage E5 (the skeleton): the card stands INSTEAD of the cards of the selection. While at least one entry,
    /// which is shown, says true, the stack shows only the entries, which say true, the cards requested by the
    /// context (PDFAppEditContentContext::isCardRequested: Keyboard, Locked object, Grid and units) and the card
    /// Preview - the card Selection and the cards shown without a selection are hidden (the frames -structure,
    /// -structure-artifact, -structure-reading-order: the stack starts with the card of the tag, of the artifacts
    /// or of the reading order, which brings its own head). Asked only of a shown entry, at every rebuild; cheap
    /// and without side effects. Default: false.
    virtual bool isExclusive(const PDFAppEditContentContext* context) const;

    /// Creates the card (new, a child of \p parent). The stack owns it and retires it
    /// (PDFDeferredDeletion::retireLater) when the entry says isShown no more.
    virtual PDFAppEditContentCard* createCard(PDFAppEditContentContext* context, QWidget* parent) const = 0;
};

/// A row, which a package adds to the card of another package (stage E4): the card Layer and tag of P42 gets its row
/// Tag from P52 of stage E5 without a change of the file of P42; the card Transparency of stage E1 gets the rows of
/// a transparency group from P43. A card, which offers the place (the header of its file says so; since the skeleton
/// of stage E4 the card Transparency does), asks PDFAppEditContentRegistry::getCardRows(its identifier) when it is
/// built, creates the row of EVERY entry under its own rows, in the order of getOrder (equal orders: the order of the
/// registration), and shows each row while its entry says isShown - asked again at every update of the card
/// (PDFAppEditContentCard::updateCard: a card outlives a change of the selection). A card, which does not ask, shows
/// no row of others.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentCardRowEntry
{
public:
    PDFAppEditContentCardRowEntry() = default;
    virtual ~PDFAppEditContentCardRowEntry();

    PDFAppEditContentCardRowEntry(const PDFAppEditContentCardRowEntry&) = delete;
    PDFAppEditContentCardRowEntry& operator=(const PDFAppEditContentCardRowEntry&) = delete;

    /// Identifier of the row; unique among the rows of all cards
    virtual QString getId() const = 0;

    /// The card, which gets the row (PDFAppEditContentCardIds)
    virtual QString getCardId() const = 0;

    /// Order among the rows of other packages in that card (the rows of the card itself come first)
    virtual int getOrder() const = 0;

    /// The row is shown for the state of now (the selection): cheap and without side effects, the card asks at
    /// every update. Default: true.
    virtual bool isShown(const PDFAppEditContentContext* context) const;

    /// Creates the row (new, a child of \p parent - a widget of the card; the card owns it, hides and shows it, and it
    /// is retired with the card). Called once per card, also while isShown is false. The row keeps itself up to date:
    /// it connects to the context and to the session by PDFDeferredDeletion::connect and changes the model only by
    /// commands. nullptr = no row.
    virtual QWidget* createRow(PDFAppEditContentContext* context, QWidget* parent) const = 0;
};

/// A choice of an action with a submenu (Move to Layer > the layers; Tag as > the types)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentActionChoice
{
public:
    QString id;             ///< What triggerChoice gets
    QString title;          ///< Translated, or data (the name of a layer)
    QString iconName;
    bool isChecked = false;
    bool isEnabled = true;
    bool isSeparatorBefore = false; ///< Stage E5 (the skeleton): a separator stands above the row in the submenu (the menu Tag as of the frame -structure-tag-selection); ignored for the first row
};

/// An action of the tool: a row of a menu, a shortcut, or both (zadani_gui.md 4.20). The menus
/// (P12), the shortcuts of the key widget and the keys of the canvas (P14, P11) and the buttons of
/// the cards all start it by PDFAppEditContentContext::triggerAction, which calls trigger from
/// the event loop - never inside of QMenu::triggered, an item view signal or a key event.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentActionEntry
{
public:
    /// A key of the action
    class Key
    {
    public:
        QKeySequence sequence;
        PDFAppEditContentKeyScope scope = PDFAppEditContentKeyScope::Tool;
    };

    /// A place of the action in a menu
    class Placement
    {
    public:
        QString menuId;     ///< PDFAppEditContentMenuIds
        int group = 0;      ///< Groups are separated by dividers, ascending
        int order = 0;      ///< Inside of the group, ascending
    };

    PDFAppEditContentActionEntry() = default;
    virtual ~PDFAppEditContentActionEntry();

    PDFAppEditContentActionEntry(const PDFAppEditContentActionEntry&) = delete;
    PDFAppEditContentActionEntry& operator=(const PDFAppEditContentActionEntry&) = delete;

    /// Identifier ("order.bring-to-front", "view.rulers"); unique
    virtual QString getId() const = 0;

    /// Translated title for the state of now ("Hide" / "Show", "Lock" / "Unlock"); \p context may
    /// be nullptr (the list of the keys of a tool, which is not open: the general title)
    virtual QString getTitle(const PDFAppEditContentContext* context) const = 0;

    /// Icon of the menu row; empty = none (the default)
    virtual QString getIconName() const;

    /// Translated second line of the row of the action in a panel of the toolbar (the panel View,
    /// frame -menus-view: "Blue dashed outlines"); empty = none (the default). \p context may be
    /// nullptr, as for getTitle.
    virtual QString getDescription(const PDFAppEditContentContext* context) const;

    /// Keys of the action; none by default. A key must not be a key of the application
    /// (zadani_gui.md 4.20; the test of the key table refuses it).
    virtual std::vector<Key> getKeys() const;

    /// Places in the menus; none by default (a shortcut only). The menu TOOLBAR makes the action a
    /// button of the toolbar of the tool (PDFAppEditContentMenuIds::TOOLBAR).
    virtual std::vector<Placement> getPlacements() const;

    /// The commands of the application (PDFAppCommands: "edit.selectAll", "edit.copy",
    /// "search.find"), which this action answers while the canvas of the tool is shown
    /// (zadani_gui.md 4.20, way 2: the menu of the window, its shortcut, the status bar, MCP). The
    /// command is then the tool's: PDFAppEditContentContext::getApplicationCommandState gives the
    /// state of the command from isVisible / isEnabled of this entry, handleApplicationCommand
    /// runs trigger (queued, as triggerAction). A command answered by no entry (and not by the
    /// active tool) is not handled: the application acts as without the tool ("hidden, not
    /// disabled"). The rules (PDFAppEditContentKeyTable::checkApplicationCommands): a command is
    /// answered by one entry at most; never edit.undo, edit.redo, file.save, file.saveAs (the shell
    /// answers them); and the entry does not take a shortcut of a command it answers as its own key
    /// - a Window / Document shortcut (Ctrl+F) is delivered by the application, a Canvas one
    /// (Ctrl+C, Delete) never reaches the tool canvas and the view of the tool (P11) turns the key
    /// press into the same command (pe1_skeleton_notes.md 8.2). Default: none.
    virtual QStringList getApplicationCommandIds() const;

    /// The row is in the menu (false: an action, which does not apply to the selection at all).
    /// Default: true.
    virtual bool isVisible(const PDFAppEditContentContext* context) const;

    /// The action can run now. Default: PDFAppEditContentContext::isEditingAllowed.
    virtual bool isEnabled(const PDFAppEditContentContext* context) const;

    /// A check row (the rows of the menu View) and its state. Defaults: false.
    virtual bool isCheckable() const;
    virtual bool isChecked(const PDFAppEditContentContext* context) const;

    /// The action opens a submenu of these choices instead of running (empty = a plain action,
    /// the default)
    virtual std::vector<PDFAppEditContentActionChoice> getChoices(const PDFAppEditContentContext* context) const;

    /// Runs the action. Called from the event loop by PDFAppEditContentContext::triggerAction
    /// after isVisible and isEnabled were checked again. It changes the model only by commands
    /// (PDFAppEditContentContext::execute); it may open a dialog (open, never exec) or close the
    /// tool - the context may be retired when it returns.
    virtual void trigger(PDFAppEditContentContext* context) const = 0;

    /// Runs a choice of the submenu (the same rules); the default does nothing
    virtual void triggerChoice(PDFAppEditContentContext* context, const QString& choiceId) const;
};

// ---- entries written as data: a descriptor holds what an entry only reports (identifier, texts, icon, keys,
//      places); a base class answers the getters from it. An entry class of a package derives from the base,
//      passes its descriptor and overrides only its behavior. One class registered several times takes a table
//      of descriptors instead of a kind with a switch in every getter. The texts are source texts of QT_TR_NOOP
//      in a member function of the class, whose tr the descriptor carries (lupdate takes the context from that
//      class, the getter translates by its tr) - the context is written nowhere; translated at every call of the
//      getter.

/// The tr function of a class (Q_DECLARE_TR_FUNCTIONS or Q_OBJECT): &Class::tr
using PDFAppEditContentTranslateFunction = QString (*)(const char* sourceText, const char* disambiguation, int n);

/// What a tool entry reports (PDFAppEditContentDescribedToolEntry)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentToolDescriptor
{
public:
    const char* id = nullptr;                   ///< PDFAppEditContentToolIds
    PDFAppEditContentToolEntry::Place place = PDFAppEditContentToolEntry::Place::Toolbar;
    int order = 0;                              ///< PDFAppEditContentToolEntry::getOrder
    PDFAppEditContentTranslateFunction translate = nullptr; ///< &Class::tr of the class of the title and of the description
    const char* title = nullptr;                ///< QT_TR_NOOP("...") in a member function of that class
    const char* description = nullptr;          ///< QT_TR_NOOP("..."); nullptr = none
    const char* iconName = nullptr;             ///< nullptr = none
    QKeySequence key;                           ///< The unmodified key of the canvas; empty = none
};

/// A tool entry, whose data are a descriptor; the entry class of a package overrides createTool (and isEditorOf)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentDescribedToolEntry : public PDFAppEditContentToolEntry
{
public:
    explicit PDFAppEditContentDescribedToolEntry(PDFAppEditContentToolDescriptor descriptor);
    virtual ~PDFAppEditContentDescribedToolEntry() override;

    virtual QString getId() const override;
    virtual Place getPlace() const override;
    virtual int getOrder() const override;
    virtual QString getTitle() const override;
    virtual QString getDescription() const override;
    virtual QString getIconName() const override;
    virtual QKeySequence getKey() const override;

private:
    PDFAppEditContentToolDescriptor m_descriptor;
};

/// What a tab entry reports (PDFAppEditContentDescribedTabEntry)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentTabDescriptor
{
public:
    const char* id = nullptr;                   ///< PDFAppEditContentTabEntry::TAB_*
    int order = 0;                              ///< PDFAppEditContentTabEntry::getOrder
    PDFAppEditContentTranslateFunction translate = nullptr; ///< &Class::tr of the class of the title
    const char* title = nullptr;                ///< QT_TR_NOOP("...") in a member function of that class
    const char* iconName = nullptr;
};

/// A tab entry, whose data are a descriptor; the entry class of a package overrides createPanel (and createState)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentDescribedTabEntry : public PDFAppEditContentTabEntry
{
public:
    explicit PDFAppEditContentDescribedTabEntry(PDFAppEditContentTabDescriptor descriptor);
    virtual ~PDFAppEditContentDescribedTabEntry() override;

    virtual QString getId() const override;
    virtual int getOrder() const override;
    virtual QString getTitle() const override;
    virtual QString getIconName() const override;

private:
    PDFAppEditContentTabDescriptor m_descriptor;
};

/// What an action entry reports (PDFAppEditContentDescribedActionEntry). A title, which depends on the state
/// ("Hide" / "Show"), stays an override of getTitle (the descriptor has no title then).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentActionDescriptor
{
public:
    const char* id = nullptr;                   ///< PDFAppEditContentActionIds
    PDFAppEditContentTranslateFunction translate = nullptr; ///< &Class::tr of the class of the title and of the description
    const char* title = nullptr;                ///< QT_TR_NOOP("...") in a member function of that class
    const char* description = nullptr;          ///< QT_TR_NOOP("..."); nullptr = none
    const char* iconName = nullptr;             ///< nullptr = none
    std::vector<PDFAppEditContentActionEntry::Key> keys;
    std::vector<PDFAppEditContentActionEntry::Placement> placements;
    QStringList applicationCommandIds;          ///< PDFAppEditContentActionEntry::getApplicationCommandIds
    bool isCheckable = false;

    /// A key of the action
    static PDFAppEditContentActionEntry::Key key(QKeyCombination combination, PDFAppEditContentKeyScope scope = PDFAppEditContentKeyScope::Tool);

    /// A place of the action in a menu (PDFAppEditContentMenuIds)
    static PDFAppEditContentActionEntry::Placement placement(const char* menuId, int group, int order);
};

/// An action entry, whose data are a descriptor; the entry class of a package overrides trigger and its state
/// (isVisible, isEnabled, isChecked, getChoices, triggerChoice)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentDescribedActionEntry : public PDFAppEditContentActionEntry
{
public:
    explicit PDFAppEditContentDescribedActionEntry(PDFAppEditContentActionDescriptor descriptor);
    virtual ~PDFAppEditContentDescribedActionEntry() override;

    virtual QString getId() const override;
    virtual QString getTitle(const PDFAppEditContentContext* context) const override;
    virtual QString getIconName() const override;
    virtual QString getDescription(const PDFAppEditContentContext* context) const override;
    virtual std::vector<Key> getKeys() const override;
    virtual std::vector<Placement> getPlacements() const override;
    virtual QStringList getApplicationCommandIds() const override;
    virtual bool isCheckable() const override;

private:
    PDFAppEditContentActionDescriptor m_descriptor;
};

/// The registry of the parts of Edit Content (see the head of this file)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentRegistry
{
public:
    /// An empty registry (a test fills its own one and gives it to its context)
    PDFAppEditContentRegistry();
    ~PDFAppEditContentRegistry();

    PDFAppEditContentRegistry(const PDFAppEditContentRegistry&) = delete;
    PDFAppEditContentRegistry& operator=(const PDFAppEditContentRegistry&) = delete;

    /// The registry of the application with the entries of every package
    /// (PDFAppEditContentBuiltins::registerAll), built at the first call. GUI thread.
    static const PDFAppEditContentRegistry& getInstance();

    // ---- registration: only inside of registerParts of a package file, or by a test on its own
    //      registry. An entry with an identifier, which is registered already, replaces the older
    //      one, when \p isReplacing is true (a later stage takes a card or an action over), and is
    //      refused with a warning otherwise. \returns the entry was added.

    bool addTool(std::unique_ptr<const PDFAppEditContentToolEntry> entry, bool isReplacing = false);
    bool addItem(std::unique_ptr<const PDFAppEditContentItemEntry> entry, bool isReplacing = false);
    bool addOverlay(std::unique_ptr<const PDFAppEditContentOverlayEntry> entry, bool isReplacing = false);
    bool addCanvasWidget(std::unique_ptr<const PDFAppEditContentCanvasWidgetEntry> entry, bool isReplacing = false);
    bool addDrop(std::unique_ptr<const PDFAppEditContentDropEntry> entry, bool isReplacing = false);
    bool addTab(std::unique_ptr<const PDFAppEditContentTabEntry> entry, bool isReplacing = false);
    bool addService(std::unique_ptr<const PDFAppEditContentServiceEntry> entry, bool isReplacing = false);
    bool addCard(std::unique_ptr<const PDFAppEditContentCardEntry> entry, bool isReplacing = false);
    bool addAction(std::unique_ptr<const PDFAppEditContentActionEntry> entry, bool isReplacing = false);
    bool addCardRow(std::unique_ptr<const PDFAppEditContentCardRowEntry> entry, bool isReplacing = false);

    // ---- reading (the pointers are valid as long as the registry) ----

    /// Tools sorted by their place and order / of one place
    std::vector<const PDFAppEditContentToolEntry*> getTools() const;
    std::vector<const PDFAppEditContentToolEntry*> getTools(PDFAppEditContentToolEntry::Place place) const;
    const PDFAppEditContentToolEntry* findTool(const QString& id) const;

    /// The tool of the canvas key, nullptr = none
    const PDFAppEditContentToolEntry* findToolByKey(const QKeySequence& key) const;

    /// The tool, which edits the node (PDFAppEditContentToolEntry::isEditorOf), nullptr = none
    const PDFAppEditContentToolEntry* findEditorTool(const PDFContentNode& node, const PDFContentContainer& container) const;

    /// The entry, which draws the node (by priority, then by registration), nullptr = none: the
    /// scene then draws nothing for the node and reports it once (a missing entry is a bug)
    const PDFAppEditContentItemEntry* findItem(const PDFContentNode& node, const PDFContentContainer& container) const;
    std::vector<const PDFAppEditContentItemEntry*> getItems() const;

    std::vector<const PDFAppEditContentOverlayEntry*> getOverlays() const;
    std::vector<const PDFAppEditContentCanvasWidgetEntry*> getCanvasWidgets() const;
    std::vector<const PDFAppEditContentDropEntry*> getDrops() const;

    /// Tabs sorted by their order
    std::vector<const PDFAppEditContentTabEntry*> getTabs() const;
    const PDFAppEditContentTabEntry* findTab(const QString& id) const;

    /// The service entries in the order of their registration (the order, in which the context
    /// creates their objects; a replaced entry keeps its place)
    std::vector<const PDFAppEditContentServiceEntry*> getServices() const;
    const PDFAppEditContentServiceEntry* findService(const QString& id) const;

    /// Cards sorted by their order
    std::vector<const PDFAppEditContentCardEntry*> getCards() const;
    const PDFAppEditContentCardEntry* findCard(const QString& id) const;

    /// The rows other packages add to a card (PDFAppEditContentCardRowEntry), sorted by their order, equal orders
    /// in the order of the registration; empty for a card without such rows
    std::vector<const PDFAppEditContentCardRowEntry*> getCardRows(const QString& cardId) const;

    /// Actions in the order of their registration / of a menu sorted by group and order
    std::vector<const PDFAppEditContentActionEntry*> getActions() const;
    std::vector<const PDFAppEditContentActionEntry*> getMenuActions(const QString& menuId) const;
    const PDFAppEditContentActionEntry* findAction(const QString& id) const;

    /// The action of the key in the scope, nullptr = none
    const PDFAppEditContentActionEntry* findActionByKey(const QKeySequence& key, PDFAppEditContentKeyScope scope) const;

    /// The action, which answers the command of the application
    /// (PDFAppEditContentActionEntry::getApplicationCommandIds; the first one registered, when a
    /// faulty registry has two), nullptr = none. Cheap (an index built at the registration): the
    /// shell asks for every command of the application at a change of its state.
    const PDFAppEditContentActionEntry* findActionByApplicationCommand(const QString& commandId) const;

    /// The placement of the action in the menu (group and order), no value = it is not there. A
    /// value, not a pointer (R8-12): getPlacements returns a temporary vector, a pointer into it
    /// dangled at three callers.
    static std::optional<PDFAppEditContentActionEntry::Placement> findPlacement(const std::vector<PDFAppEditContentActionEntry::Placement>& placements, const QString& menuId);

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

/// A row of the table of the keys of the tool
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentKeyRow
{
public:
    QKeySequence sequence;
    PDFAppEditContentKeyScope scope = PDFAppEditContentKeyScope::Tool;
    QString title;          ///< Translated title of the tool or of the action
    QString toolId;         ///< The tool of the key; empty for an action
    QString actionId;       ///< The action of the key; empty for a tool
};

/// The table of the keys of the tool (zadani_gui.md 4.20): the keys of the tool entries and of
/// the action entries of a registry. The dialog Keyboard shortcuts shows it (P14); the test of the skeleton
/// checks it against the commands of the application.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentKeyTable
{
public:
    PDFAppEditContentKeyTable() = delete;

    /// The rows of the registry: the tools in their order, then the actions in the order of
    /// their registration
    static std::vector<PDFAppEditContentKeyRow> getRows(const PDFAppEditContentRegistry& registry);

    /// Unmodified keys of the canvas, which the view and the active tool handle themselves and no
    /// entry may take (zadani_gui.md 4.20, way 1: P of Preview is an action; the arrows, Enter,
    /// Delete, Backspace, Tab belong to the tools)
    static std::vector<QKeySequence> getReservedCanvasKeys();

    /// Shortcuts, which the shell handles while the tool is open, and no entry may take: Esc,
    /// Ctrl+Return and Ctrl+Enter (PDFDocumentToolShell)
    static std::vector<QKeySequence> getShellKeys();

    /// The problems of the rows: an empty key, a key of more than one combination, a key used
    /// twice in one scope, a key of the scope Canvas with a modifier other than Shift or a
    /// reserved canvas key, a key of the scope Tool without Ctrl or Alt (except the function
    /// keys), a key of getShellKeys or of \p applicationShortcuts (the default shortcuts of the
    /// commands of the application, which act in the whole window: PDFAppCommandRegistry).
    /// Empty = the table is valid. The texts are for a test log (English, not translated).
    static QStringList check(const std::vector<PDFAppEditContentKeyRow>& rows, const std::vector<QKeySequence>& applicationShortcuts);

    /// The problems of the application commands answered by the action entries of the registry
    /// (PDFAppEditContentActionEntry::getApplicationCommandIds): a command, which is not in
    /// \p commandShortcuts (the shortcuts of every command of the application, of every scope:
    /// PDFAppCommandRegistry, the default and the alternate ones), a command answered by two entries,
    /// a command of the shell (edit.undo, edit.redo, file.save, file.saveAs), and a key of an entry
    /// (of either scope), which is a shortcut of a command the entry answers. Empty = valid. English
    /// texts for a test log.
    static QStringList checkApplicationCommands(const PDFAppEditContentRegistry& registry, const std::map<QString, std::vector<QKeySequence>>& commandShortcuts);

    /// The canvas keys of the registry (the keys of the tool entries and the keys of the scope
    /// Canvas of the action entries), which equal a shortcut of the scope Canvas of a command of
    /// the application, which an action entry of the registry answers (R6-6): on the canvas of
    /// the tool the key of the registry wins (the view asks the keys of the tool entries and the
    /// canvas keys of the registry before the Canvas-scope commands of the application), so the
    /// command is reachable there only by the menu, the status bar and MCP. Every such key is
    /// reported; a test accepts only the ones the plan decided (P = Preview over view.fitPage,
    /// zadani_gui.md 4.15 / 4.20). \p canvasCommandShortcuts are the shortcuts of the commands of
    /// the scope Canvas (default and alternate ones, PDFAppCommandRegistry); a command no entry
    /// answers is no conflict (its key never reaches the tool canvas). English texts for a test log.
    static QStringList checkCanvasKeys(const PDFAppEditContentRegistry& registry, const std::map<QString, std::vector<QKeySequence>>& canvasCommandShortcuts);

    /// The commands of the application, which the shell of the tool answers itself and no entry
    /// may answer: edit.undo, edit.redo (the own undo target of the tool), file.save, file.saveAs
    /// (the save question, PDFDocumentToolGUI::getSaveQuestion)
    static QStringList getShellCommandIds();
};

/// The entries of the application: one line per package file
class PDF4QTLIBAPPSHARED_EXPORT PDFAppEditContentBuiltins
{
public:
    PDFAppEditContentBuiltins() = delete;

    /// Adds the entries of every package file of the stages, which exist, in a fixed order.
    /// The only place, which names the registerParts functions (pdfappeditcontentregistry.cpp;
    /// the coordinator adds the line of a new file with its line of tools.cmake).
    static void registerAll(PDFAppEditContentRegistry* registry);
};

}   // namespace pdf

#endif // PDFAPPEDITCONTENTREGISTRY_H
