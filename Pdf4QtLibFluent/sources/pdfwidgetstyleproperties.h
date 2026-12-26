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

#ifndef PDFWIDGETSTYLEPROPERTIES_H
#define PDFWIDGETSTYLEPROPERTIES_H

#include "pdffluentglobal.h"

#include <QVariant>

class QObject;
class QWidget;

namespace pdf
{

/// Dynamic properties of widgets (and actions), by which the style selects
/// a variant of the look of the design. A property is set by \p set, which
/// also applies the new look to a widget, which is already shown.
class PDF4QTLIBFLUENTSHARED_EXPORT PDFWidgetStyleProperties
{
public:
    PDFWidgetStyleProperties() = delete;

    /// QPushButton: the primary button (the default button of a dialog is primary by itself)
    static constexpr const char* PRIMARY = "primary";

    /// QAction of a menu, QPushButton: destructive action
    static constexpr const char* DESTRUCTIVE = "destructive";

    /// QLineEdit: pill shaped field (search field)
    static constexpr const char* PILL = "pill";

    /// QLineEdit: height of the field in pixels (34 by default; password field 40,
    /// toolbar field 32)
    static constexpr const char* FIELD_HEIGHT = "fieldHeight";

    /// QLineEdit: distances of the text from the left and from the right edge of the
    /// field (QMargins, the border is included), when the field holds icons or
    /// buttons of its own beside the text (password field, toolbar field)
    static constexpr const char* FIELD_TEXT_INSETS = "fieldTextInsets";

    /// QMenu (a popup window): global rectangle (QRect) of the widget, which has
    /// opened the popup below or above itself and which does not take the focus
    /// (a menu button). The style keeps the panel of the popup (without its shadow)
    /// at the edge, by which the popup is aligned with the widget. The property
    /// is valid for one showing of the popup, the style removes it at its hiding.
    static constexpr const char* POPUP_ANCHOR = "popupAnchor";

    /// QWidget (a popup window with the property popover): the window places its
    /// panel by itself (its position already counts with the margins of the
    /// shadow), the style does not move it, when it is shown (Color palette popover)
    static constexpr const char* POPUP_PLACED = "popupPlaced";

    /// QAction of PDFOpenTabsMenu: the drawn label of the row (QString), the name of a file:
    /// data elided in the middle, no mnemonic. The text of the action is the whole
    /// name of the row for assistive technologies then.
    static constexpr const char* MENU_FILE_NAME = "menuFileName";

    /// QAction with MENU_FILE_NAME: muted text at the trailing side of the row (QString),
    /// the folder of a file, whose name is in the menu twice
    static constexpr const char* MENU_DETAIL = "menuDetail";

    /// QAction with MENU_FILE_NAME: the dot of unsaved changes after the label
    static constexpr const char* MENU_UNSAVED = "menuUnsaved";

    /// QMenu: the widest panel of the menu in pixels (int, its border and padding included),
    /// the labels of its rows are elided
    static constexpr const char* MENU_MAXIMUM_WIDTH = "menuMaximumWidth";

    /// QMenu: the shown menu keeps its height and its position, when it scrolls (QMenu makes a
    /// scrolled menu first as high as the screen, it would cover what it hangs under)
    static constexpr const char* MENU_FIXED_HEIGHT = "menuFixedHeight";

    /// QLineEdit, QTextEdit, QComboBox, QSpinBox: the value is invalid
    static constexpr const char* INVALID = "error";

    /// QComboBox: compact variant of property rows
    static constexpr const char* COMPACT = "compact";

    /// QComboBox: select with a prefix drawn before the value
    static constexpr const char* SELECT = "select";

    /// QComboBox: text of the prefix of the select
    static constexpr const char* SELECT_PREFIX = "selectPrefix";

    /// QFrame, QGroupBox, QTabWidget, QWidget: card
    static constexpr const char* CARD = "card";

    /// QFrame, QTextEdit, QWidget: note box
    static constexpr const char* NOTE = "note";

    /// QWidget: page filled with the color of the canvas (background of windows)
    static constexpr const char* CANVAS = "canvas";

    /// QFrame, QWidget: panel of a sidebar
    static constexpr const char* PANEL = "panel";

    /// QDockWidget: sidebar without a title bar
    static constexpr const char* SIDEBAR = "sidebar";

    /// QToolButton: icon tab of a sidebar
    static constexpr const char* SIDEBAR_TAB = "sidebarTab";

    /// QToolBar: row of the icon tabs of a sidebar
    static constexpr const char* SIDEBAR_TABS = "sidebarTabs";

    /// QToolButton with SIDEBAR_TAB and Qt::ToolButtonTextBesideIcon: the tab shows its label next to
    /// the icon and is as wide as they need (the tabs of PDFSideTabRow); without it a Sidebar tab is
    /// always 32 x 32
    static constexpr const char* SIDEBAR_TAB_LABEL = "sidebarTabLabel";

    /// QTabBar: tabs of the documents (they scroll, their labels are not elided).
    /// Other widgets: the top bar of the application holding the tabs of the
    /// documents and the button of a new tab (background bg/titlebar).
    static constexpr const char* DOCUMENT_TABS = "documentTabs";

    /// QToolButton: button of a new tab of the document tabs
    static constexpr const char* NEW_TAB = "newTab";

    /// QToolButton: segment of a segmented control
    static constexpr const char* SEGMENT = "segment";

    /// QToolButton, QPushButton: filter chip
    static constexpr const char* CHIP = "chip";

    /// QToolButton, QPushButton: number shown after the label of a filter chip
    /// (Medium 11), the count is not shown, when the property is not set
    static constexpr const char* CHIP_COUNT = "chipCount";

    /// QToolButton, QPushButton: checkable filter chip, which is an on / off option
    /// (Whole words, Regular expression). When it is on, it shows the check mark
    /// instead of its icon; it has always the place of the icon, so it keeps its width.
    static constexpr const char* OPTION = "option";

    /// QToolButton, QLabel: item of the status bar
    static constexpr const char* STATUS_ITEM = "statusItem";

    /// QMenu, QFrame: popover panel
    static constexpr const char* POPOVER = "popover";

    /// QDialog, QWidget: dialog shown inside of a tab over a scrim
    static constexpr const char* OVERLAY = "overlay";

    /// QTreeView, QTableView, QListView: look of the rows of the view, a row of a
    /// component of the design: "outline" (Outline row: radius 8, paddings 6 / 8,
    /// chevron 14 in the slot of 16, indentation 18, focus ring 2 px inside),
    /// "contents" (contents of the manual: height 28, radius 6, chevron 14 at 8,
    /// gap 8, indentation 24, otherwise as the outline),
    /// "certificate" (Certificate row: height 34, padding 10, focus ring 2 px inside,
    /// the selection keeps the colors of the texts), "library" (Library row: height
    /// 30, padding 10, no hover). Set it by PDFTreeView::setRowStyle.
    static constexpr const char* ROW_STYLE = "rowStyle";

    /// QProgressBar: thin progress line
    static constexpr const char* THIN = "thin";

    /// QAbstractSpinBox: width reserved for the suffix drawn by the widget
    static constexpr const char* SUFFIX_WIDTH = "suffixWidth";

    /// QAbstractSpinBox: width reserved for the prefix drawn by the widget
    static constexpr const char* PREFIX_WIDTH = "prefixWidth";

    /// Item of the status bar: tone of the item, "warning" for a warning
    static constexpr const char* TONE = "tone";

    /// QWidget: radius of the shape of the widget (used by the focus frame)
    static constexpr const char* RADIUS = "radius";

    /// QToolButton: color of the icon of a segment in all enabled states, the value
    /// of PDFThemeColors::Color (the sun of the Light segment of the theme switch)
    static constexpr const char* ICON_COLOR = "iconColor";

    /// QToolButton (Action tile 190:740, Qt::ToolButtonTextUnderIcon): QColor of
    /// the optional color bar of the tile (property Color bar of the component):
    /// a bar 18 x 3 (radius 1.5) centered right below the icon, the remembered
    /// color of the tool of the tile (the text markup tiles of the Annotate panel
    /// 877:10157). A canonical annotation color (the light-theme value of an
    /// annotation/* token, PDFColorSwatchRow) is drawn as the token of the current
    /// theme, another color as it is; a color, which cannot be told from the fill
    /// of the tile, gets a 1 px border/strong outline; a disabled tile draws the
    /// bar in icon/disabled. No property or an invalid color = no bar.
    static constexpr const char* COLOR_BAR = "colorBar";

    /// QToolButton (Action tile 190:740): the tile is the target of an editor
    /// beside it, which is not the checked tile (the color row of the Annotate
    /// panel edits the color of the hovered or focused tile, 1295:31357): 1 px
    /// border/strong inside of the shape of the tile
    static constexpr const char* EDIT_TARGET = "editTarget";

    /// QToolButton: the button shows the chevron of a menu, although it has
    /// no menu (it opens a popup of its own)
    static constexpr const char* MENU_INDICATOR = "menuIndicator";

    /// QToolButton: the menu, which the button opens by popup() without being the menu of
    /// the button (no nested event loop of QToolButton::showMenu), is shown - the button
    /// looks as a button of an open menu (as QToolButton with its menu shown)
    static constexpr const char* MENU_OPEN = "menuOpen";

    /// QToolButton: an icon-only toolbar button (Toolbar button 190:538, the drawing
    /// tools of Sign by Hand 435:8712) whatever its text and its tool button style:
    /// the style draws and measures only the icon, the text stays the accessible
    /// name and the source of the tooltip of the button
    static constexpr const char* ICON_ONLY = "iconOnly";

    /// QAbstractScrollArea: the scroll bars lie over the edge of the viewport,
    /// the layout reserves no width for them (the viewport takes the whole area;
    /// PM_ScrollView_ScrollBarOverlap). The bar draws only its groove and its
    /// slider, its gutters show the content below. Allowed only where the content
    /// keeps a free padding of the scroll bar extent at the edge (the page area of
    /// the application): a scroll bar never covers content (owner 2026-12-24).
    static constexpr const char* OVERLAY_SCROLL_BARS = "overlayScrollBars";

    /// QComboBox: the mixed state (PDFComboBox::setMixed) - its placeholder "Mixed" is
    /// drawn as a value (text/primary), not muted (edit-content-v2-multi-selected 1647:49442)
    static constexpr const char* MIXED = "mixed";

    /// Sets the property and applies the look to the widget
    static void set(QWidget* widget, const char* name, const QVariant& value = QVariant(true));

    /// Returns true, if the object has the property and its value is not false
    static bool isSet(const QObject* object, const char* name);
};

}   // namespace pdf

#endif // PDFWIDGETSTYLEPROPERTIES_H
