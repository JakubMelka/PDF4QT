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

#include "pdfapptabmenu.h"
#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappfiledrop.h"
#include "pdfapphomebasepage.h"
#include "pdfappmainwindow.h"
#include "pdfapptab.h"
#include "pdfapptopbar.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentwindow.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemeiconengine.h"

#include <QAction>
#include <QDir>
#include <QMenu>
#include <QVariant>

namespace pdf
{

PDFAppTabMenu::PDFAppTabMenu(PDFAppMainWindow* window) :
    BaseClass(window),
    m_window(window)
{

}

PDFAppTabMenu::~PDFAppTabMenu() = default;

PDFOpenTabsMenu* PDFAppTabMenu::getMenu() const
{
    return m_menu.data();
}

PDFOpenTabsMenu* PDFAppTabMenu::getGoToMenu() const
{
    return m_goToMenu.data();
}

QAction* PDFAppTabMenu::findRow(const QMenu* menu, Row row)
{
    const QList<QAction*> actions = menu ? menu->actions() : QList<QAction*>();
    for (QAction* action : actions)
    {
        const QVariantList data = action->data().toList();
        if (data.size() == 2 && data.front().toInt() == int(row))
        {
            return action;
        }
    }
    return nullptr;
}

void PDFAppTabMenu::closeMenu()
{
    if (m_menu)
    {
        // The menu deletes itself (WA_DeleteOnClose), its aboutToHide gives the looks back
        m_menu->close();
    }
}

void PDFAppTabMenu::forgetTab(quint64 id)
{
    if (id != 0 && id == m_menuTabId && m_menu)
    {
        // The tab is leaving the window now: the menu closes from the event loop
        QMetaObject::invokeMethod(m_menu.data(), &QWidget::close, Qt::QueuedConnection);
    }
}

PDFOpenTabsMenu* PDFAppTabMenu::createMenu(const QString& objectName)
{
    closeMenu();

    PDFOpenTabsMenu* menu = new PDFOpenTabsMenu(m_window.data());
    menu->setObjectName(objectName);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    PDFDeferredDeletion::setOwner(menu, this);

    // The rows of the submenu are reported by the menu too
    PDFDeferredDeletion::connect(menu, &QMenu::triggered, this, &PDFAppTabMenu::onRowTriggered);
    PDFDeferredDeletion::connect(menu, &QMenu::aboutToHide, this, &PDFAppTabMenu::onMenuAboutToHide);
    m_menu = menu;
    m_goToMenu = nullptr;
    return menu;
}

QAction* PDFAppTabMenu::addRow(QMenu* menu, Row row, const QString& text, const QString& iconName, const QString& shortcut, bool isEnabled, quint64 tabId)
{
    // The keys are only a text: a shortcut of the action would compete with the command of the window
    QAction* action = menu->addAction(iconName.isEmpty() ? QIcon() : PDFThemeIcons::getIcon(iconName), shortcut.isEmpty() ? text : text + QLatin1Char('\t') + shortcut);
    action->setData(QVariantList({ int(row), tabId }));
    action->setEnabled(isEnabled);
    return action;
}

QString PDFAppTabMenu::getShortcutText(const QString& commandId) const
{
    const QAction* action = m_window ? m_window->getCommandAction(commandId) : nullptr;
    return action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
}

QRect PDFAppTabMenu::getWindowRect() const
{
    return m_window ? QRect(m_window->mapToGlobal(QPoint(0, 0)), m_window->size()) : QRect();
}

QRect PDFAppTabMenu::getBarRect() const
{
    const PDFAppTopBar* topBar = m_window ? m_window->getTopBar() : nullptr;
    return topBar ? QRect(topBar->mapToGlobal(QPoint(0, 0)), topBar->size()) : getWindowRect();
}

void PDFAppTabMenu::showTabMenu(PDFAppTab* tab, const QPoint& globalPosition, bool isKeyboard)
{
    if (!m_window || !tab || PDFDeferredDeletion::isRetired(tab))
    {
        return;
    }

    using Set = PDFAppMainWindow::TabSet;
    const quint64 id = tab->getId();
    PDFOpenTabsMenu* menu = createMenu(QStringLiteral("tabMenu"));

    if (tab->isClosable())
    {
        // Ctrl+W closes the current tab: the menu of another one does not show it
        const bool isCurrent = tab == m_window->getCurrentTab();
        addRow(menu, Row::Close, tr("Close"), QStringLiteral("x"), isCurrent ? getShortcutText(PDFAppCommands::closeTab()) : QString(), !m_window->isTabCloseBlocked(), id);
    }
    addRow(menu, Row::CloseOthers, tr("Close Others"), QString(), QString(), m_window->canCloseTabs(Set::Others, tab), id);
    if (tab->getKind() != PDFAppTabKind::Home)
    {
        addRow(menu, Row::CloseRight, tr("Close Tabs to the Right"), QString(), QString(), m_window->canCloseTabs(Set::ToTheRight, tab), id);
    }
    addRow(menu, Row::CloseSaved, tr("Close All Saved"), QString(), QString(), m_window->canCloseTabs(Set::Saved, nullptr));

    menu->addSeparator();
    addReopenAndGoTo(menu);

    if (const PDFAppDocumentTab* documentTab = qobject_cast<const PDFAppDocumentTab*>(tab))
    {
        const PDFAppDocument* document = documentTab->getDocument();
        const QString path = document ? document->getFilePath() : QString();
        menu->addSeparator();
        addRow(menu, Row::ShowInFolder, PDFAppHomeBasePage::getActionText(PDFAppHomeAction::ShowInFolder), PDFAppHomeBasePage::getActionIconName(PDFAppHomeAction::ShowInFolder),
               QString(), PDFAppDocumentActions::getFolderUrl(path).isValid(), id);
        addRow(menu, Row::CopyPath, PDFAppHomeBasePage::getActionText(PDFAppHomeAction::CopyPath), PDFAppHomeBasePage::getActionIconName(PDFAppHomeAction::CopyPath),
               QString(), !path.isEmpty(), id);
    }

    menu->addSeparator();
    addSaveWorkspace(menu);

    setMenuTab(id);
    if (isKeyboard)
    {
        // Qt selects no row of a menu opened by popup
        for (QAction* action : menu->actions())
        {
            if (action->isEnabled() && !action->isSeparator())
            {
                menu->setActiveAction(action);
                break;
            }
        }
    }

    // The last call: the slots of aboutToShow may do anything
    menu->popupUnder(getBarRect(), globalPosition.x(), getWindowRect());
}

void PDFAppTabMenu::showBarMenu(const QPoint& globalPosition, bool isKeyboard)
{
    if (!m_window)
    {
        return;
    }

    PDFOpenTabsMenu* menu = createMenu(QStringLiteral("tabBarMenu"));
    const PDFDocumentTabBar* tabBar = m_window->getTabBar();
    QAction* newTabAction = addRow(menu, Row::NewTab, tr("New Tab"), QStringLiteral("plus"), getShortcutText(PDFAppCommands::newTab()), tabBar && tabBar->count() < PDFAppMainWindow::MAXIMUM_TABS);
    addReopenAndGoTo(menu);
    menu->addSeparator();
    addSaveWorkspace(menu);
    menu->addSeparator();
    addRow(menu, Row::CloseAll, tr("Close All"), QString(), QString(), m_window->canCloseTabs(PDFAppMainWindow::TabSet::All, nullptr));

    if (isKeyboard && newTabAction->isEnabled())
    {
        menu->setActiveAction(newTabAction);
    }
    menu->popupUnder(getBarRect(), globalPosition.x(), getWindowRect());
}

void PDFAppTabMenu::showTabList()
{
    const PDFAppTopBar* topBar = m_window ? m_window->getTopBar() : nullptr;
    const PDFWindowButton* button = topBar ? topBar->getTabListButton() : nullptr;
    if (!button)
    {
        return;
    }

    PDFOpenTabsMenu* menu = createMenu(QStringLiteral("tabListMenu"));
    addOpenTabs(menu);
    setListPressed(true);
    menu->popupUnderButton(button, getWindowRect());
}

void PDFAppTabMenu::addReopenAndGoTo(PDFOpenTabsMenu* menu)
{
    addRow(menu, Row::Reopen, tr("Reopen Closed Tab"), QString(), getShortcutText(PDFAppCommands::reopenTab()), m_window->hasClosedTab());

    PDFOpenTabsMenu* goToMenu = new PDFOpenTabsMenu(menu);
    goToMenu->setObjectName(QStringLiteral("goToTabMenu"));
    goToMenu->setTitle(tr("Go to Tab"));
    const bool isMoreTabs = m_window->getTabs().size() > 1;
    const Qt::LayoutDirection direction = m_window->layoutDirection();
    addRow(goToMenu, Row::PreviousTab, tr("Previous Tab"), PDFAppPage::getDirectionalIconName(QStringLiteral("chevron-left"), direction), getShortcutText(PDFAppCommands::previousTab()), isMoreTabs);
    addRow(goToMenu, Row::NextTab, tr("Next Tab"), PDFAppPage::getDirectionalIconName(QStringLiteral("chevron-right"), direction), getShortcutText(PDFAppCommands::nextTab()), isMoreTabs);
    goToMenu->addSeparator();
    addOpenTabs(goToMenu);
    menu->addMenu(goToMenu);
    m_goToMenu = goToMenu;
}

void PDFAppTabMenu::addSaveWorkspace(PDFOpenTabsMenu* menu)
{
    addRow(menu, Row::SaveWorkspace, tr("Save as Workspace…"), QStringLiteral("save"), QString(), !PDFAppDocumentActions::getOpenDocuments(m_window.data()).empty());
}

void PDFAppTabMenu::addOpenTabs(PDFOpenTabsMenu* menu)
{
    const PDFDocumentTabBar* tabBar = m_window->getTabBar();
    const QList<PDFAppTab*> tabs = m_window->getTabs();
    const PDFAppTab* currentTab = m_window->getCurrentTab();

    QStringList titles;
    QStringList paths;
    for (const PDFAppTab* tab : tabs)
    {
        const PDFAppDocumentTab* documentTab = qobject_cast<const PDFAppDocumentTab*>(tab);
        const PDFAppDocument* document = documentTab ? documentTab->getDocument() : nullptr;
        titles << tab->getTabTitle();
        paths << (document ? document->getFilePath() : QString());
    }
    const QStringList folders = getDistinguishingFolders(titles, paths);

    for (qsizetype i = 0; i < tabs.size(); ++i)
    {
        PDFOpenTabsMenu::Tab row;
        row.title = titles[i];
        row.detail = folders[i];
        row.icon = PDFThemeIcons::getIcon(tabs[i]->getTabIconName());
        row.isUnsaved = tabBar && tabBar->isTabUnsaved(m_window->findTabIndex(tabs[i]->getId()));
        row.isCurrent = tabs[i] == currentTab;
        menu->addTab(row)->setData(QVariantList({ int(Row::ActivateTab), tabs[i]->getId() }));
    }
}

QStringList PDFAppTabMenu::getDistinguishingFolders(const QStringList& titles, const QStringList& paths)
{
    // The folders of the files from the last one (a drive or a share is the first part)
    QList<QStringList> folders;
    for (const QString& path : paths)
    {
        QStringList parts = QDir::fromNativeSeparators(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        if (!parts.isEmpty())
        {
            parts.removeLast();
        }
        folders << parts;
    }

    QStringList result;
    for (qsizetype i = 0; i < titles.size(); ++i)
    {
        const QStringList& own = i < folders.size() ? folders[i] : QStringList();
        qsizetype count = 0;
        for (qsizetype j = 0; j < titles.size() && !own.isEmpty(); ++j)
        {
            if (j == i || titles[j].compare(titles[i], Qt::CaseInsensitive) != 0)
            {
                continue;
            }

            // The number of the last folders, which differ from the other file of the name (one at least)
            const QStringList& other = j < folders.size() ? folders[j] : QStringList();
            qsizetype equal = 0;
            while (equal < own.size() && equal < other.size() && own[own.size() - 1 - equal].compare(other[other.size() - 1 - equal], Qt::CaseInsensitive) == 0)
            {
                ++equal;
            }
            count = qMax(count, qMin(equal + 1, own.size()));
        }
        result << QDir::toNativeSeparators(own.mid(own.size() - count).join(QLatin1Char('/')));
    }
    return result;
}

void PDFAppTabMenu::onRowTriggered(QAction* action)
{
    const QVariantList data = action ? action->data().toList() : QVariantList();
    if (data.size() != 2)
    {
        return;
    }

    // Qt reads the menu after this signal: the work, which may delete the menu and the window, comes from the event loop
    QMetaObject::invokeMethod(this, &PDFAppTabMenu::runRow, Qt::QueuedConnection, static_cast<Row>(data[0].toInt()), data[1].toULongLong());
}

void PDFAppTabMenu::runRow(Row row, quint64 tabId)
{
    if (!m_window)
    {
        return;
    }

    // The state is read again: the tab may have been closed or moved meanwhile
    using Set = PDFAppMainWindow::TabSet;
    PDFAppMainWindow* window = m_window.data();
    PDFAppTab* tab = window->findTab(tabId);
    switch (row)
    {
        case Row::Close:
            window->closeTabByUser(tab);
            break;

        case Row::CloseOthers:
        case Row::CloseRight:
            if (tab)
            {
                window->requestCloseTabs(row == Row::CloseOthers ? Set::Others : Set::ToTheRight, tab);
            }
            break;

        case Row::CloseSaved:
            window->requestCloseTabs(Set::Saved, nullptr);
            break;

        case Row::CloseAll:
            window->requestCloseTabs(Set::All, nullptr);
            break;

        case Row::Reopen:
            window->reopenClosedTab();
            break;

        case Row::PreviousTab:
        case Row::NextTab:
            if (QAction* action = window->getCommandAction(row == Row::NextTab ? PDFAppCommands::nextTab() : PDFAppCommands::previousTab()))
            {
                action->trigger();
            }
            break;

        case Row::ActivateTab:
            window->activateTab(tab);
            break;

        case Row::ShowInFolder:
            window->showTabInFolder(tab);
            break;

        case Row::CopyPath:
            if (const PDFAppDocumentTab* documentTab = qobject_cast<const PDFAppDocumentTab*>(tab); documentTab && documentTab->getDocument())
            {
                PDFAppDocumentActions::copyPath(documentTab->getDocument()->getFilePath());
            }
            break;

        case Row::SaveWorkspace:
            window->showSaveWorkspaceDialog();
            break;

        case Row::NewTab:
            window->openNewTab();
            break;
    }
}

void PDFAppTabMenu::onMenuAboutToHide()
{
    setMenuTab(0);
    setListPressed(false);
}

void PDFAppTabMenu::setMenuTab(quint64 id)
{
    if (PDFDocumentTabBar* tabBar = m_window ? m_window->getTabBar() : nullptr)
    {
        tabBar->setTabMenuOpen(m_window->findTabIndex(m_menuTabId), false);
        tabBar->setTabMenuOpen(m_window->findTabIndex(id), true);
    }
    m_menuTabId = id;
}

void PDFAppTabMenu::setListPressed(bool isPressed)
{
    const PDFAppTopBar* topBar = m_window ? m_window->getTopBar() : nullptr;
    if (PDFWindowButton* button = topBar ? topBar->getTabListButton() : nullptr)
    {
        button->setExternalPressed(isPressed);
    }
}

}   // namespace pdf

#include "moc_pdfapptabmenu.cpp"
