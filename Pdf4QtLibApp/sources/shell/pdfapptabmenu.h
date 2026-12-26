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

#ifndef PDFAPPTABMENU_H
#define PDFAPPTABMENU_H

#include "pdfappglobal.h"

#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QStringList>

class QAction;
class QMenu;

namespace pdf
{

class PDFAppMainWindow;
class PDFAppTab;
class PDFOpenTabsMenu;

/// The menus of the tabs of a main window: the menu of a tab (a click with the right
/// button, Shift+F10 on the focused tab), the menu of the free area of the tab bar and the
/// list of the open tabs (the button beside the window controls, the submenu Go to Tab).
/// They hang under the top bar and stay inside of the window.
///
/// The menu of a tab belongs to the tab under the pointer and never switches to it; the tab
/// looks pressed while the menu is open. The tab is held by its id: it may be moved or closed
/// while the menu is open (an assistant, the end of a save) - the menu of a closed tab closes. A
/// row that does not fit the kind of the tab is left out, a row with nothing to do is disabled.
///
/// The menus only ask: the window (or its command) does the work of every row, from the event
/// loop after the menu has closed. One menu at a time; a child of the window (step A: its logical
/// owner is this object), deleted when it is closed. No nested event loop (popup).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppTabMenu : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// What a row does (the data of its action with the id of its tab)
    enum class Row
    {
        Close,              ///< Close the tab of the menu
        CloseOthers,        ///< Close Others
        CloseRight,         ///< Close Tabs to the Right
        CloseSaved,         ///< Close All Saved
        CloseAll,           ///< Close All
        Reopen,             ///< Reopen Closed Tab
        PreviousTab,        ///< Previous Tab
        NextTab,            ///< Next Tab
        ActivateTab,        ///< A tab of the list
        ShowInFolder,       ///< Show in Folder
        CopyPath,           ///< Copy Path
        SaveWorkspace,      ///< Save as Workspace…
        NewTab              ///< New Tab
    };
    Q_ENUM(Row)

    explicit PDFAppTabMenu(PDFAppMainWindow* window);
    virtual ~PDFAppTabMenu() override;

    /// The menu of the tab at the horizontal position of the pointer (\p isKeyboard: at the tab, the first
    /// row is active)
    void showTabMenu(PDFAppTab* tab, const QPoint& globalPosition, bool isKeyboard);

    /// The menu of the free area of the bar
    void showBarMenu(const QPoint& globalPosition, bool isKeyboard);

    /// The list of the open tabs under its button
    void showTabList();

    /// The shown menu, nullptr = none
    PDFOpenTabsMenu* getMenu() const;

    /// The submenu Go to Tab of the shown menu, nullptr = none
    PDFOpenTabsMenu* getGoToMenu() const;

    /// The action of the row in the menu (its submenu is not searched), nullptr = the menu has no such row
    static QAction* findRow(const QMenu* menu, Row row);

    /// Closes the menu
    void closeMenu();

    /// The tab has left the window: its menu closes
    void forgetTab(quint64 id);

    /// The folders, which tell the equal names apart (Go to Tab): the last folders of the path of each file, whose
    /// name \p titles has more than once - as many as make them different. Empty for the other tabs and for a tab
    /// without a file.
    /// \param titles Names of the tabs
    /// \param paths Paths of their files (empty = no file), as many as the names
    static QStringList getDistinguishingFolders(const QStringList& titles, const QStringList& paths);

private:
    PDFOpenTabsMenu* createMenu(const QString& objectName);
    QAction* addRow(QMenu* menu, Row row, const QString& text, const QString& iconName, const QString& shortcut, bool isEnabled, quint64 tabId = 0);

    /// The rows Reopen Closed Tab and Go to Tab with its submenu
    void addReopenAndGoTo(PDFOpenTabsMenu* menu);
    void addSaveWorkspace(PDFOpenTabsMenu* menu);

    /// The rows of the open tabs in the order of the tab bar
    void addOpenTabs(PDFOpenTabsMenu* menu);
    QString getShortcutText(const QString& commandId) const;

    /// Global rectangles of the top bar and of the window
    QRect getBarRect() const;
    QRect getWindowRect() const;

    void onRowTriggered(QAction* action);

    /// The work of the row (queued by onRowTriggered); the last call may delete the window
    void runRow(pdf::PDFAppTabMenu::Row row, quint64 tabId);
    void onMenuAboutToHide();

    /// The look of the tab of the menu and of the button of the list
    void setMenuTab(quint64 id);
    void setListPressed(bool isPressed);

    QPointer<PDFAppMainWindow> m_window;
    QPointer<PDFOpenTabsMenu> m_menu;
    QPointer<PDFOpenTabsMenu> m_goToMenu;
    quint64 m_menuTabId = 0;    ///< The tab of the shown menu, 0 = none
};

}   // namespace pdf

#endif // PDFAPPTABMENU_H
