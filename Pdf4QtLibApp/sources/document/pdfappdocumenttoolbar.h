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

#ifndef PDFAPPDOCUMENTTOOLBAR_H
#define PDFAPPDOCUMENTTOOLBAR_H

#include "pdfappglobal.h"

#include "pdfthemecolors.h"

#include <QAccessibleWidget>
#include <QMenu>
#include <QPointer>
#include <QToolButton>
#include <QWidget>

#include <map>
#include <vector>

class QHBoxLayout;

namespace pdf
{

class PDFAppDocumentPanelPopup;
class PDFAppDocumentSelectMenu;
class PDFAppDocumentView;
class PDFLineEdit;
class PDFToolBarField;

/// The menu bar of the panels of a toolbar, one place for the toolbar of the document and
/// for the toolbar of a tool: with a panel open, the pointer over another panel button or
/// Left / Right go to the panel of that button. The toolbars keep their own lists of the
/// buttons and open their panels themselves.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolbarMenuBar
{
public:
    PDFAppToolbarMenuBar() = delete;

    /// A panel grabs the mouse: the moves without a button reach the filter only with
    /// the tracking of the mouse
    static void watchPanel(QWidget* panel, QObject* filter);

    /// The button, to which a mouse move over the panel window \p popup switches: a move
    /// outside of the panel (the margin of its shadow is not a part of it) over another
    /// visible button. nullptr for any other event.
    static QToolButton* findHoverTarget(const QWidget* popup, const QEvent* event, const std::vector<QToolButton*>& buttons, const QToolButton* openButton);

    /// The neighboring visible and enabled button of \p openButton, around the ends;
    /// nullptr = none
    static QToolButton* findNeighbor(const std::vector<QToolButton*>& buttons, const QToolButton* openButton, bool isNext);

    /// A modal window (a dialog opened from a panel) blocks the toolbar
    static bool isBlockedByModalWindow(const QWidget* toolbar);
};

/// Divider of the toolbar, of the info bars and of the panels: a line of 1 px
/// with the paddings at its sides (vertical divider 193:792 border/separator,
/// horizontal divider 196:2605 border/divider over the whole width)
class PDF4QTLIBAPPSHARED_EXPORT PDFAppToolbarDivider : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// \param orientation Direction of the line
    /// \param length Length of the line (0 = the line fills the widget)
    /// \param padding Padding at each side of the line
    /// \param color Color of the line
    explicit PDFAppToolbarDivider(Qt::Orientation orientation, int length, int padding, PDFThemeColors::Color color, QWidget* parent = nullptr);

    virtual QSize sizeHint() const override;
    virtual QSize minimumSizeHint() const override;

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    Qt::Orientation m_orientation;
    int m_length;
    int m_padding;
    PDFThemeColors::Color m_color;
};

/// The Select button of the toolbar of the document (193:870): a toolbar button, which
/// opens the Select menu by its own popup (A0, QR3.5: no menu of QToolButton, whose
/// InstantPopup runs the nested event loop of QMenu::exec). It looks as the tool button
/// with an instant menu: the menu chevron, and the open look while the menu opened by
/// the button is shown (setMenuOpen). The toolbar opens the menu on pressed - the press
/// of the mouse and Space, as QToolButton opens an instant menu.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentSelectButton : public QToolButton
{
    Q_OBJECT

private:
    using BaseClass = QToolButton;

public:
    explicit PDFAppDocumentSelectButton(QWidget* parent);
    virtual ~PDFAppDocumentSelectButton() override;

    /// The menu opened by the button is shown (the open look of the button)
    void setMenuOpen(bool isOpen);
    bool isMenuOpen() const { return m_isMenuOpen; }

    /// The menu, which the button opens (not a menu of QToolButton: its accessible
    /// child, as the menu of a tool button is)
    void setPopupMenu(QMenu* menu) { m_popupMenu = menu; }
    QMenu* getPopupMenu() const { return m_popupMenu.data(); }

    /// Asks the toolbar to open the menu (the action Show Menu of the accessibility;
    /// the last call: its slot opens the popup). Nothing for a disabled button.
    void requestMenu();

Q_SIGNALS:
    /// The menu is requested other than by a press (accessibility)
    void menuRequested();

protected:
    virtual void initStyleOption(QStyleOptionToolButton* option) const override;

private:
    bool m_isMenuOpen = false;
    QPointer<QMenu> m_popupMenu;
};

#if QT_CONFIG(accessibility)
/// The accessible interface of the Select button: the one of a QToolButton with an
/// instant menu (QAccessibleToolButton of Qt 6.11.2 for InstantPopup) - role
/// ButtonMenu, the states of a button with hasPopup and hotTracked (auto raise),
/// the action Show Menu only, the menu as the child 0, no children counted. Show
/// Menu opens the menu by the popup of the toolbar (PDFAppDocumentSelectButton::
/// requestMenu, no nested event loop). Installed by the button (installFactory).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentSelectButtonAccessible : public QAccessibleWidget
{
private:
    using BaseClass = QAccessibleWidget;

public:
    explicit PDFAppDocumentSelectButtonAccessible(PDFAppDocumentSelectButton* button);

    PDFAppDocumentSelectButton* button() const;

    virtual QAccessible::State state() const override;
    virtual QString text(QAccessible::Text textType) const override;
    virtual int childCount() const override;
    virtual QAccessibleInterface* child(int index) const override;
    virtual QStringList actionNames() const override;
    virtual void doAction(const QString& actionName) override;
    virtual QStringList keyBindingsForAction(const QString& actionName) const override;

    /// The factory of the interface (QAccessible::installFactory)
    static QAccessibleInterface* create(const QString& className, QObject* object);

    /// Installs the factory once (removed, when the library is unloaded)
    static void installFactory();
};
#endif

/// Toolbar of the document view (Figma toolbar 193:785, 52 px, bg/subtle with the
/// border at the bottom): the sidebar, save, undo and redo buttons and the menu
/// buttons File / View / Annotate / Insert / Go to / Tools at the leading side,
/// the page navigation and the zoom in the center, the button of the dialog Keyboard
/// shortcuts, the Select menu button and the search field at the trailing side. The
/// buttons run the commands of the tab (PDFAppDocumentView::requestCommand), the menu
/// buttons open the panels below them. In a narrow window the menu buttons lose their
/// texts, the search field gets narrower and the zoom with the keyboard button,
/// Annotate / Insert and the page navigation are hidden in this order (the commands
/// stay in the panels and on the keyboard).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppDocumentToolbar : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Height of the toolbar
    static constexpr int HEIGHT = 52;

    /// Width of the search field (search 193:878) and its narrow widths
    static constexpr int SEARCH_FIELD_WIDTH = 240;
    static constexpr int SEARCH_FIELD_NARROW_WIDTH = 160;
    static constexpr int SEARCH_FIELD_MINIMUM_WIDTH = 120;

    /// Gap between the toolbar and a panel opened below it
    static constexpr int PANEL_GAP = 4;

    /// Panels opened by the menu buttons
    enum class Panel
    {
        File,
        View,
        GoTo,
        Annotate,   ///< Step 4, package A (877:10157)
        Insert,     ///< Step 4, package A (196:3160)
        Tools       ///< Step 6, package C (196:3650)
    };

    explicit PDFAppDocumentToolbar(PDFAppDocumentView* view, QWidget* parent = nullptr);
    virtual ~PDFAppDocumentToolbar() override;

    /// Toolbar button 190:538: 36 x 36, icon 20, no background at rest (also the buttons
    /// of the toolbar of a tool, 291:1006)
    static QToolButton* createToolbarButton(const QString& objectName, const QString& iconName, QWidget* parent);

    /// Toolbar menu button 190:577: icon 18 and the label Medium 13; Open = checked
    /// (also tb-tutorial 291:1160 of the toolbar of a tool)
    static QToolButton* createToolbarMenuButton(const QString& objectName, const QString& iconName, QWidget* parent);

    PDFAppDocumentView* getView() const;

    /// Search field of the document (search 193:878); package D connects it
    PDFLineEdit* getSearchField() const;

    /// Fields of the page and of the zoom
    PDFToolBarField* getPageField() const;
    PDFToolBarField* getZoomField() const;

    /// Button of a command (nullptr for a command without a button)
    QToolButton* getCommandButton(const QString& commandId) const;

    /// Menu buttons (File, View, Annotate, Insert, Go to, Tools) by the name of
    /// their object (menuFile, menuView, ...), the Select menu button
    QToolButton* getMenuButton(Panel panel) const;
    QToolButton* getAnnotateButton() const;
    QToolButton* getInsertButton() const;
    QToolButton* getToolsButton() const;
    QToolButton* getSelectButton() const;
    PDFAppDocumentSelectMenu* getSelectMenu() const;

    /// Opens the panel below its menu button. \returns the panel (nullptr, when the
    /// button is not visible or the toolbar is hidden).
    PDFAppDocumentPanelPopup* openPanel(Panel panel);

    /// Panel of the menu button (created at the first opening), nullptr before
    PDFAppDocumentPanelPopup* findPanel(Panel panel) const;

    /// Panel, which is open (nullptr, if none)
    PDFAppDocumentPanelPopup* getOpenPanel() const;

    /// Buttons of the panels in the order of the toolbar: File, View, Annotate,
    /// Insert, Go to, Tools and the Select button (its menu is a panel too); the buttons,
    /// which do not exist, are left out
    std::vector<QToolButton*> getPanelButtons() const;

    /// Button of the open panel or of the open Select menu (nullptr, if none is open)
    QToolButton* getOpenPanelButton() const;

    /// Menu bar: with a panel (or the Select menu) open, the panel of \p button
    /// opens instead of it at once (no click; the pointer moved over the button or
    /// Left / Right). Nothing happens without an open panel, for the button of the
    /// open panel, a hidden or disabled button, a button of no panel, or while a
    /// modal window blocks the toolbar. The keyboard focus goes into the new panel
    /// as at a click; \p byKeyboard makes the first item of the Select menu current.
    /// \returns true, when the panel of the button is open. The toolbar can be
    /// deleted meanwhile (an application filter of the shown panel).
    bool switchPanel(QToolButton* button, bool byKeyboard);

    /// Reads the states of the commands, the page and the zoom again
    void updateState();

    /// Number of the steps, which make the toolbar narrower (0 = everything shown)
    int getCollapseLevel() const { return m_collapseLevel; }

    virtual QSize minimumSizeHint() const override;

    /// Tooltips of the icon buttons (PDFAppDocumentView::getCommandToolTip); the view
    /// calls it, when the shortcuts of the user change
    void updateCommandToolTips();

protected:
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;
    virtual void changeEvent(QEvent* event) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// The look of a toolbar button 190:538 (createToolbarButton) set on \p button
    static QToolButton* initToolbarButton(QToolButton* button, const QString& objectName, const QString& iconName);

    QToolButton* createButton(const QString& objectName, const QString& iconName);
    QToolButton* createCommandButton(const QString& commandId, const QString& iconName);
    QToolButton* createMenuButton(const QString& objectName, const QString& iconName);
    void retranslate();
    void updateCollapse();
    void applyCollapse(int level);
    void invalidateGroupSizes();
    void updatePageField();
    void updateZoomField();
    void updateSelectButton();
    void onCommandButtonClicked();
    void onMenuButtonClicked();
    void onPanelClosed();
    void onPanelDestroyed(QObject* object);
    void onPanelNeighborRequested(bool isNext);
    void onSelectMenuAboutToHide();
    void onSelectButtonPressed();
    void switchToNeighbor(bool isNext);

    /// Opens the Select menu by popup (no nested event loop). \p isByButton: opened
    /// by the press of the Select button (the open look of the button, as its instant
    /// menu had); \p byKeyboard makes the current tool the current item.
    void openSelectMenu(bool byKeyboard, bool isByButton);
    bool isPanelWindow(const QObject* object) const;
    void onPageFieldEdited();
    void onZoomFieldEdited();
    void onViewChanged();

    QPointer<PDFAppDocumentView> m_view;
    QPointer<QHBoxLayout> m_layout;
    QPointer<QWidget> m_leftGroup;
    QPointer<QWidget> m_pageGroup;
    QPointer<QWidget> m_zoomGroup;
    QPointer<QWidget> m_rightGroup;
    std::map<QString, QPointer<QToolButton>> m_commandButtons;
    std::vector<QPointer<QToolButton>> m_menuButtons;     ///< File, View, Annotate, Insert, Go to, Tools
    QPointer<QToolButton> m_fileButton;
    QPointer<QToolButton> m_viewButton;
    QPointer<QToolButton> m_annotateButton;
    QPointer<QToolButton> m_insertButton;
    QPointer<QToolButton> m_goToButton;
    QPointer<QToolButton> m_toolsButton;
    QPointer<PDFAppDocumentSelectButton> m_selectButton;
    QPointer<PDFAppDocumentSelectMenu> m_selectMenu;
    QPointer<PDFToolBarField> m_pageField;
    QPointer<PDFToolBarField> m_zoomField;
    QPointer<PDFLineEdit> m_searchField;
    std::map<Panel, QPointer<PDFAppDocumentPanelPopup>> m_panels;
    std::map<Panel, QMetaObject::Connection> m_panelEndConnections;   ///< aboutToBeDeleted of the notifiers of m_panels
    int m_collapseLevel = 0;
    bool m_isUpdatingCollapse = false;
};

}   // namespace pdf

#endif // PDFAPPDOCUMENTTOOLBAR_H
