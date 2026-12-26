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

// Tests of the menus of the tabs of the main window (PDFAppTabMenu): the rows of every kind of tab,
// the list of the open tabs and its button, the close of more tabs by one question, Reopen Closed Tab,
// the middle button, the tooltip and the lifetime of an open menu.

#include "appasyncdialogs.h"
#include "appdocumentfixture.h"
#include "apptoolowntabfixture.h"

#include "pdfappcommand.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentsave.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappfiledrop.h"
#include "pdfapphomedialogs.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfapproute.h"
#include "pdfapproutetable.h"
#include "pdfapptabmenu.h"
#include "pdfapptoolinputlist.h"
#include "pdfapptooltab.h"
#include "pdfapptopbar.h"
#include "pdfappwindowframe.h"

#include "pdfcomponentpanels.h"
#include "pdfcomponentwindow.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumentbuilder.h"
#include "pdfthememanager.h"
#include "pdftooltip.h"
#include "pdfwidgetstyle.h"
#include "pdfwidgetstyleproperties.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QHelpEvent>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalSpy>
#include <QToolButton>
#include <QtTest>

using pdftest::AppDocumentFixture;
using pdftest::AppDocumentSamples;
using pdftest::AppToolOwnTabFixture;
using Row = pdf::PDFAppTabMenu::Row;
using Choice = pdf::PDFAppDocumentChoice;
using TabSet = pdf::PDFAppMainWindow::TabSet;

/// The window of the tests of the menus of the tabs
class TabsFixture : public AppToolOwnTabFixture
{
public:
    explicit TabsFixture(QSize size = QSize(1440, 960)) : AppToolOwnTabFixture(size) { }

    /// A document in a tab of the window (\p subfolder: created below the folder of the fixture)
    pdf::PDFAppDocumentTab* openFile(const QString& name, int pageCount = 1, const QString& subfolder = QString())
    {
        const QString fileFolder = subfolder.isEmpty() ? folder() : QDir(folder()).absoluteFilePath(subfolder);
        QDir().mkpath(fileFolder);
        pdf::PDFAppDocumentTab* tab = open(AppDocumentSamples::simple(fileFolder, name, pageCount));
        return tab && waitFor([tab]() { return tab->getDocument()->isReady(); }) ? tab : nullptr;
    }

    /// An unsaved change of the document
    static bool change(pdf::PDFAppDocumentTab* tab)
    {
        pdf::PDFAppDocument* document = tab->getDocument();
        pdf::PDFDocumentBuilder builder(document->getDocument().data());
        builder.setDocumentTitle(QStringLiteral("Changed"));
        pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
        const bool isChanged = document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::None), QStringLiteral("Change"), document->getVersion(), pdf::PDFAppChangeSource::User);
        settle();
        return isChanged && document->isModified();
    }

    pdf::PDFDocumentTabBar* tabBar() const { return window->getTabBar(); }
    pdf::PDFAppTopBar* topBar() const { return window->getTopBar(); }
    pdf::PDFOpenTabsMenu* menu() const { return window->getTabMenu()->getMenu(); }
    int indexOf(const pdf::PDFAppTab* tab) const { return window->findTabIndex(tab->getId()); }

    /// The names of the tabs in the order of the tab bar
    QStringList names() const
    {
        QStringList names;
        for (const pdf::PDFAppTab* tab : window->getTabs())
        {
            names << tab->getTabTitle();
        }
        return names;
    }

    /// The names of the tabs, which become current from now on
    const QStringList& watchShownTabs()
    {
        m_shownTabs.clear();
        QObject::connect(tabBar(), &QTabBar::currentChanged, tabBar(), [this](int index) { m_shownTabs << tabBar()->tabText(index); });
        return m_shownTabs;
    }

    /// The right button (or the Menu key) at the position of the widget
    static void requestMenu(QWidget* widget, const QPoint& position, QContextMenuEvent::Reason reason = QContextMenuEvent::Mouse)
    {
        QContextMenuEvent event(reason, position, widget->mapToGlobal(position));
        QApplication::sendEvent(widget, &event);
    }

    /// The menu of the tab by the right button over it
    pdf::PDFOpenTabsMenu* openMenu(const pdf::PDFAppTab* tab)
    {
        requestMenu(tabBar(), tabBar()->tabRect(indexOf(tab)).center());
        return menu();
    }

    /// The menu of the free area of the bar
    pdf::PDFOpenTabsMenu* openBarMenu()
    {
        requestMenu(topBar(), QPoint(topBar()->getTabListButton()->x() - 30, 20));
        return menu();
    }

    /// The rows as the user reads them: "Close|Ctrl+W", a disabled row in brackets, "-" a separator, ">" a submenu
    static QStringList rows(const QMenu* menu)
    {
        QStringList rows;
        for (const QAction* action : menu->actions())
        {
            QString text = action->isSeparator() ? QStringLiteral("-") : action->text();
            text.replace(QLatin1Char('\t'), QLatin1Char('|'));
            text += action->menu() ? QStringLiteral(">") : QString();
            rows << (action->isEnabled() || action->isSeparator() ? text : QStringLiteral("[%1]").arg(text));
        }
        return rows;
    }

    /// Chooses the row of the shown menu by a click and lets the queued work run. \returns false without an enabled row
    bool choose(Row row, QMenu* rowMenu = nullptr)
    {
        QMenu* shownMenu = rowMenu ? rowMenu : menu();
        QAction* action = pdf::PDFAppTabMenu::findRow(shownMenu, row);
        if (!action || !action->isEnabled())
        {
            return false;
        }
        QTest::mouseClick(shownMenu, Qt::LeftButton, Qt::NoModifier, shownMenu->actionGeometry(action).center());
        settle();
        return true;
    }

    /// Closes the tab, no question expected
    bool close(pdf::PDFAppTab* tab)
    {
        const bool isClosed = window->closeTab(tab);
        settle();
        return isClosed;
    }

    /// The question of the close of more tabs (nullptr = none is open)
    static pdf::PDFAppQuitUnsavedDialog* question() { return findDialog<pdf::PDFAppQuitUnsavedDialog>(); }

    /// Answers the question of the close of more tabs
    static bool answer(Choice choice)
    {
        pdf::PDFAppQuitUnsavedDialog* dialog = question();
        QPushButton* button = dialog ? dialog->getChoiceButton(choice) : nullptr;
        if (!button)
        {
            return false;
        }
        button->click();
        settle();
        return true;
    }

private:
    QStringList m_shownTabs;
};

class AppTabsTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanup();

    void rowsOfTabKinds();
    void rowsOfFreeArea();
    void menuActsOnItsTab();
    void menuWhileTabMovesAndCloses();
    void menuStaysInWindow_data();
    void menuStaysInWindow();
    void keyboard();
    void goToTab();
    void distinguishingFolders_data();
    void distinguishingFolders();
    void tabListButton_data();
    void tabListButton();
    void longTabList();
    void closeMoreAsksOnce();
    void closeMoreSavesAll();
    void closeMoreStopsAtFailedSave();
    void closeMoreAsksAboutLaterChange();
    void closeMoreAsksAboutLaterRun_data();
    void closeMoreAsksAboutLaterRun();
    void closeMoreAsksTools();
    void closeMoreAsksRunningOperation();
    void quitAsksRunningOperation();
    void currentTabAfterClose();
    void nothingClosesDuringQuestion();
    void closeSavedKeepsWork();
    void reopenDocument();
    void reopenHelp();
    void reopenWhatCannotBeOpened();
    void reopenIsLimited();
    void middleButton();
    void toolTip();
    void fileRowsAndWorkspace();
    void openMenuLifetime_data();
    void openMenuLifetime();
    void pictures_data();
    void pictures();
};

void AppTabsTest::initTestCase()
{
    QApplication::setStyle(new pdf::PDFWidgetStyle());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    qRegisterMetaType<pdf::PDFDocumentToolResult>();
}

void AppTabsTest::cleanup()
{
    pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Light);
    pdf::PDFAppFileDialogs::setSaveFileHandler({});
}

void AppTabsTest::rowsOfTabKinds()
{
    // The rows of the design (tabs-menu-kinds 1950:38073): a row, which does not fit the kind of the tab, is left out, a
    // row with nothing to do is disabled
    TabsFixture fixture;
    QVERIFY(fixture.registerOwnTabTool(QStringLiteral("convert.blank")));
    pdf::PDFAppDocumentTab* invoice = fixture.openFile(QStringLiteral("Invoice.pdf"));
    QVERIFY(invoice);

    // Home and one unsaved document, nothing closed yet: nothing else to close or to reopen
    QVERIFY(TabsFixture::change(invoice));
    QCOMPARE(TabsFixture::rows(fixture.openMenu(invoice)),
             QStringList({ "Close|Ctrl+W", "[Close Others]", "[Close Tabs to the Right]", "[Close All Saved]", "-", "[Reopen Closed Tab|Ctrl+Shift+T]", "Go to Tab>", "-",
                           "Show in Folder", "Copy Path", "-", "Save as Workspace…" }));

    pdf::PDFAppDocumentTab* closed = fixture.openFile(QStringLiteral("Closed.pdf"));
    QVERIFY(closed && fixture.close(closed));
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(invoice->getDocument());
    QVERIFY(copy);
    fixture.window->showHelp();
    pdf::PDFAppTab* help = fixture.window->findHelpTab();
    pdf::PDFAppToolTab* tool = fixture.createToolTab(QStringLiteral("convert.blank"));
    pdf::PDFAppDocumentTab* last = fixture.openFile(QStringLiteral("Last.pdf"));
    QVERIFY(help && tool && last);

    // Another tab than the current one: Ctrl+W does not close it
    const QStringList reopenAndGoTo = { "-", "Reopen Closed Tab|Ctrl+Shift+T", "Go to Tab>", "-" };
    const QStringList closeRows = { "Close", "Close Others", "Close Tabs to the Right", "Close All Saved" };
    QCOMPARE(TabsFixture::rows(fixture.openMenu(invoice)), closeRows + reopenAndGoTo + QStringList({ "Show in Folder", "Copy Path", "-", "Save as Workspace…" }));
    QCOMPARE(TabsFixture::rows(fixture.openMenu(copy)), closeRows + reopenAndGoTo + QStringList({ "[Show in Folder]", "[Copy Path]", "-", "Save as Workspace…" }));
    QCOMPARE(TabsFixture::rows(fixture.openMenu(help)), closeRows + reopenAndGoTo + QStringList({ "Save as Workspace…" }));
    QCOMPARE(TabsFixture::rows(fixture.openMenu(tool)), closeRows + reopenAndGoTo + QStringList({ "Save as Workspace…" }));
    QCOMPARE(TabsFixture::rows(fixture.openMenu(fixture.window->getHomeTab())),
             QStringList({ "Close Others", "Close All Saved" }) + reopenAndGoTo + QStringList({ "Save as Workspace…" }));

    // The last tab has nothing to its right
    QCOMPARE(TabsFixture::rows(fixture.openMenu(last)).mid(0, 4), QStringList({ "Close|Ctrl+W", "Close Others", "[Close Tabs to the Right]", "Close All Saved" }));

    // The keys of the user are shown
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::closeTab(), QStringLiteral("Ctrl+F4")).isError());
    TabsFixture::settle();
    QCOMPARE(TabsFixture::rows(fixture.openMenu(last)).front(), QStringLiteral("Close|Ctrl+F4"));
}

void AppTabsTest::rowsOfFreeArea()
{
    TabsFixture fixture;
    QCOMPARE(TabsFixture::rows(fixture.openBarMenu()), QStringList({ "New Tab|Ctrl+T", "[Reopen Closed Tab|Ctrl+Shift+T]", "Go to Tab>", "-", "[Save as Workspace…]", "-", "[Close All]" }));
    QVERIFY(fixture.choose(Row::NewTab));
    QCOMPARE(fixture.names(), QStringList({ "Home", "New tab" }));

    QVERIFY(fixture.openFile(QStringLiteral("A.pdf")));
    QCOMPARE(TabsFixture::rows(fixture.openBarMenu()), QStringList({ "New Tab|Ctrl+T", "[Reopen Closed Tab|Ctrl+Shift+T]", "Go to Tab>", "-", "Save as Workspace…", "-", "Close All" }));
    QVERIFY(fixture.choose(Row::CloseAll));
    QCOMPARE(fixture.names(), QStringList({ "Home" }));

    // The New tab button and the free part of the tab bar are the free area, the buttons of the window have no menu
    fixture.window->getTabMenu()->closeMenu();
    TabsFixture::settle();
    TabsFixture::requestMenu(fixture.topBar()->getNewTabButton(), QPoint(5, 5));
    QVERIFY(fixture.menu());
    QCOMPARE(fixture.menu()->objectName(), QStringLiteral("tabBarMenu"));
    fixture.window->getTabMenu()->closeMenu();
    TabsFixture::settle();
    TabsFixture::requestMenu(fixture.topBar()->getTabListButton(), QPoint(5, 5));
    TabsFixture::requestMenu(fixture.topBar()->getWindowControls()->getButton(pdf::PDFWindowControls::Kind::Close), QPoint(5, 5));
    QVERIFY(!fixture.menu());
}

void AppTabsTest::menuActsOnItsTab()
{
    // The menu belongs to the tab under the pointer and does not switch to it; the tab looks pressed meanwhile
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    pdf::PDFAppDocumentTab* third = fixture.openFile(QStringLiteral("Third.pdf"));
    QVERIFY(first && second && third);
    const QStringList& shown = fixture.watchShownTabs();

    const QRect tabRect = fixture.tabBar()->tabRect(fixture.indexOf(second));
    const QPoint probe(tabRect.left() + 4, tabRect.bottom() - 4);
    const QColor before = fixture.tabBar()->grab().toImage().pixelColor(probe);
    pdf::PDFOpenTabsMenu* menu = fixture.openMenu(second);
    QVERIFY(menu && menu->isVisible());
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(third));
    QVERIFY(fixture.tabBar()->isTabMenuOpen(fixture.indexOf(second)));
    QVERIFY(!fixture.tabBar()->isTabMenuOpen(fixture.indexOf(first)));
    const QColor marked = fixture.tabBar()->grab().toImage().pixelColor(probe);
    QVERIFY(marked != before);

    // The menu hangs 4 px under the bar at the pointer
    QCOMPARE(menu->getPanelGeometry().top(), fixture.topBar()->mapToGlobal(QPoint(0, pdf::PDFAppTopBar::HEIGHT + 4)).y());
    QCOMPARE(menu->getPanelGeometry().left(), fixture.tabBar()->mapToGlobal(tabRect.center()).x());

    // Esc gives the look back
    QTest::keyClick(menu, Qt::Key_Escape);
    TabsFixture::settle();
    QVERIFY(!fixture.menu());
    QVERIFY(!fixture.tabBar()->isTabMenuOpen(fixture.indexOf(second)));
    QCOMPARE(fixture.tabBar()->grab().toImage().pixelColor(probe), before);

    QVERIFY(fixture.openMenu(second));
    QVERIFY(fixture.choose(Row::Close));
    QCOMPARE(fixture.names(), QStringList({ "Home", "First.pdf", "Third.pdf" }));
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(third));

    QVERIFY(fixture.openMenu(first));
    QVERIFY(fixture.choose(Row::CloseRight));
    QCOMPARE(fixture.names(), QStringList({ "Home", "First.pdf" }));

    // The second tab has never been shown (the tab bar tells a new index of the current tab too)
    QCOMPARE(QSet<QString>(shown.cbegin(), shown.cend()), QSet<QString>({ "Third.pdf", "First.pdf" }));
}

void AppTabsTest::menuWhileTabMovesAndCloses()
{
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(first && second);

    // The tab is moved, while its menu is open (its index belongs to another tab then): the row still closes it
    QVERIFY(fixture.openMenu(first));
    fixture.tabBar()->moveTab(fixture.indexOf(first), fixture.indexOf(second));
    QVERIFY(fixture.tabBar()->isTabMenuOpen(fixture.indexOf(first)));
    QVERIFY(!fixture.tabBar()->isTabMenuOpen(fixture.indexOf(second)));
    QVERIFY(fixture.choose(Row::Close));
    QCOMPARE(fixture.names(), QStringList({ "Home", "Second.pdf" }));

    // The tab is closed, while its menu is open: the menu closes, no other tab goes
    pdf::PDFAppDocumentTab* third = fixture.openFile(QStringLiteral("Third.pdf"));
    QVERIFY(third);
    QPointer<pdf::PDFOpenTabsMenu> menu = fixture.openMenu(third);
    QVERIFY(menu);
    QVERIFY(fixture.close(third));
    QTRY_VERIFY(!menu);
    QCOMPARE(fixture.names(), QStringList({ "Home", "Second.pdf" }));
    for (int i = 0; i < fixture.tabBar()->count(); ++i)
    {
        QVERIFY(!fixture.tabBar()->isTabMenuOpen(i));
    }

    // The row was chosen and the tab closes before the work of the row
    third = fixture.openFile(QStringLiteral("Fourth.pdf"));
    QVERIFY(third);
    menu = fixture.openMenu(third);
    pdf::PDFAppTabMenu::findRow(menu, Row::Close)->trigger();
    fixture.window->closeTab(third);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "Second.pdf" }));
}

void AppTabsTest::menuStaysInWindow_data()
{
    QTest::addColumn<bool>("isRightToLeft");
    QTest::newRow("left-to-right") << false;
    QTest::newRow("right-to-left") << true;
}

void AppTabsTest::menuStaysInWindow()
{
    QFETCH(bool, isRightToLeft);
    TabsFixture fixture(QSize(780, 560));
    fixture.window->move(0, 0);
    fixture.window->setLayoutDirection(isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    QVERIFY(fixture.openFile(QStringLiteral("First.pdf")));
    TabsFixture::settle();
    const QRect windowRect(fixture.window->mapToGlobal(QPoint(0, 0)), fixture.window->size());

    // The panel starts at the pointer, at the trailing end of the window it is pushed inside
    for (const int distance : { 4, 200, 400, 640, 775 })
    {
        const int x = isRightToLeft ? fixture.topBar()->width() - 1 - distance : distance;
        fixture.window->getTabMenu()->showBarMenu(fixture.topBar()->mapToGlobal(QPoint(x, 20)), false);
        pdf::PDFOpenTabsMenu* menu = fixture.menu();
        QVERIFY(menu);
        const QRect panel = menu->getPanelGeometry();
        const int pointer = fixture.topBar()->mapToGlobal(QPoint(x, 0)).x();
        QVERIFY2(windowRect.contains(panel), qPrintable(QStringLiteral("%1: %2 - %3").arg(distance).arg(panel.left()).arg(panel.right())));
        QCOMPARE(panel.top(), windowRect.top() + pdf::PDFAppTopBar::HEIGHT + 4);
        if (distance + panel.width() < windowRect.width())
        {
            QCOMPARE(isRightToLeft ? panel.right() : panel.left(), pointer);
        }
        else
        {
            QCOMPARE(isRightToLeft ? panel.left() : panel.right(), isRightToLeft ? windowRect.left() : windowRect.right());
        }
    }
}

void AppTabsTest::keyboard()
{
    // Shift+F10 and the Menu key open the menu of the focused tab (the current one) at the tab, its first row is active
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(first && second);
    fixture.window->activateTab(first);
    fixture.tabBar()->setFocus();

    // Qt gives the position of the middle of the widget with the key: another tab may lie there
    TabsFixture::requestMenu(fixture.tabBar(), fixture.tabBar()->tabRect(fixture.indexOf(second)).center(), QContextMenuEvent::Keyboard);
    pdf::PDFOpenTabsMenu* menu = fixture.menu();
    QVERIFY(menu);
    QVERIFY(fixture.tabBar()->isTabMenuOpen(fixture.indexOf(first)));
    QCOMPARE(menu->getPanelGeometry().left(), fixture.tabBar()->mapToGlobal(fixture.tabBar()->tabRect(fixture.indexOf(first)).topLeft()).x());
    QCOMPARE(menu->activeAction(), pdf::PDFAppTabMenu::findRow(menu, Row::Close));

    // The rows by the keys: Close Others
    QTest::keyClick(menu, Qt::Key_Down);
    QCOMPARE(menu->activeAction(), pdf::PDFAppTabMenu::findRow(menu, Row::CloseOthers));
    QTest::keyClick(menu, Qt::Key_Return);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "First.pdf" }));

    // Ctrl+Shift+T opens the closed tab again
    QAction* reopen = fixture.window->getCommandAction(pdf::PDFAppCommands::reopenTab());
    QCOMPARE(reopen->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T));
    QVERIFY(reopen->isEnabled());
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.data()));
    QTest::keyClick(fixture.window.data(), Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "First.pdf", "Second.pdf" }));
    QVERIFY(!reopen->isEnabled());
}

void AppTabsTest::goToTab()
{
    // The tabs in the order of the bar with their icons, the check of the current one, the dot of unsaved changes and
    // the folder of a name, which is there twice
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* report = fixture.openFile(QStringLiteral("Project & Report.pdf"));
    pdf::PDFAppDocumentTab* archived = fixture.openFile(QStringLiteral("Invoice.pdf"), 1, QStringLiteral("Archive"));
    pdf::PDFAppDocumentTab* invoice = fixture.openFile(QStringLiteral("Invoice.pdf"), 1, QStringLiteral("Invoices"));
    QVERIFY(report && archived && invoice);
    QVERIFY(TabsFixture::change(invoice));
    fixture.window->activateTab(report);

    pdf::PDFOpenTabsMenu* menu = fixture.openMenu(archived);
    QVERIFY(menu);
    pdf::PDFOpenTabsMenu* goTo = fixture.window->getTabMenu()->getGoToMenu();
    QVERIFY(goTo);
    using Properties = pdf::PDFWidgetStyleProperties;
    const QList<QAction*> actions = goTo->actions();
    QCOMPARE(TabsFixture::rows(goTo).mid(0, 3), QStringList({ "Previous Tab|Ctrl+Shift+Tab", "Next Tab|Ctrl+Tab", "-" }));
    QCOMPARE(actions.size(), qsizetype(3 + 4));

    // The name of a file is data (an ampersand is no mnemonic); assistive technologies hear the folder and the dot
    QCOMPARE(actions[3]->property(Properties::MENU_FILE_NAME).toString(), QStringLiteral("Home"));
    QCOMPARE(actions[4]->property(Properties::MENU_FILE_NAME).toString(), QStringLiteral("Project & Report.pdf"));
    QCOMPARE(actions[4]->text(), QStringLiteral("Project && Report.pdf"));
    QCOMPARE(actions[5]->property(Properties::MENU_DETAIL).toString(), QStringLiteral("Archive"));
    QCOMPARE(actions[5]->text(), QStringLiteral("Invoice.pdf, folder Archive"));
    QCOMPARE(actions[6]->property(Properties::MENU_DETAIL).toString(), QStringLiteral("Invoices"));
    QCOMPARE(actions[6]->text(), QStringLiteral("Invoice.pdf, folder Invoices, unsaved changes"));
    QCOMPARE(QList<bool>({ actions[3]->isChecked(), actions[4]->isChecked(), actions[5]->isChecked(), actions[6]->isChecked() }), QList<bool>({ false, true, false, false }));
    QCOMPARE(QList<bool>({ actions[5]->property(Properties::MENU_UNSAVED).toBool(), actions[6]->property(Properties::MENU_UNSAVED).toBool() }), QList<bool>({ false, true }));
    for (int i = 3; i < 7; ++i)
    {
        QVERIFY(!actions[i]->icon().isNull());
    }

    // The submenu opens and its row switches to the tab
    menu->setActiveAction(goTo->menuAction());
    QTest::keyClick(menu, Qt::Key_Right);
    QTRY_VERIFY(goTo->isVisible());
    QTest::mouseClick(goTo, Qt::LeftButton, Qt::NoModifier, goTo->actionGeometry(actions[6]).center());
    TabsFixture::settle();
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(invoice));
    QVERIFY(!fixture.menu());

    // Previous Tab and Next Tab are the commands of the window (from the current tab)
    fixture.openMenu(report);
    QVERIFY(pdf::PDFAppTabMenu::findRow(fixture.window->getTabMenu()->getGoToMenu(), Row::PreviousTab));
    pdf::PDFAppTabMenu::findRow(fixture.window->getTabMenu()->getGoToMenu(), Row::PreviousTab)->trigger();
    fixture.window->getTabMenu()->closeMenu();
    TabsFixture::settle();
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(archived));
}

void AppTabsTest::distinguishingFolders_data()
{
    QTest::addColumn<QStringList>("titles");
    QTest::addColumn<QStringList>("paths");
    QTest::addColumn<QStringList>("folders");

    QTest::newRow("different names") << QStringList({ "A.pdf", "B.pdf" }) << QStringList({ "C:/X/A.pdf", "C:/Y/B.pdf" }) << QStringList({ "", "" });
    QTest::newRow("last folder") << QStringList({ "A.pdf", "Home", "a.PDF" }) << QStringList({ "C:/Docs/X/A.pdf", "", "C:/Docs/Y/a.PDF" }) << QStringList({ "X", "", "Y" });
    QTest::newRow("equal last folder") << QStringList({ "A.pdf", "A.pdf" }) << QStringList({ "C:/Docs/2025/Final/A.pdf", "C:/Docs/2026/Final/A.pdf" }) << QStringList({ "2025/Final", "2026/Final" });
    QTest::newRow("different drives") << QStringList({ "A.pdf", "A.pdf" }) << QStringList({ "C:/Docs/A.pdf", "D:/Docs/A.pdf" }) << QStringList({ "C:/Docs", "D:/Docs" });
    QTest::newRow("one path ends the other") << QStringList({ "A.pdf", "A.pdf" }) << QStringList({ "/docs/x/A.pdf", "/x/A.pdf" }) << QStringList({ "docs/x", "x" });
    QTest::newRow("three files") << QStringList({ "A.pdf", "A.pdf", "A.pdf" }) << QStringList({ "C:/1/X/A.pdf", "C:/2/X/A.pdf", "C:/2/Y/A.pdf" }) << QStringList({ "1/X", "2/X", "Y" });
    QTest::newRow("a copy without a file") << QStringList({ "A.pdf", "A.pdf" }) << QStringList({ "C:/Docs/A.pdf", "" }) << QStringList({ "Docs", "" });
}

void AppTabsTest::distinguishingFolders()
{
    QFETCH(QStringList, titles);
    QFETCH(QStringList, paths);
    QFETCH(QStringList, folders);
    for (QString& folder : folders)
    {
        folder = QDir::toNativeSeparators(folder);
    }
    QCOMPARE(pdf::PDFAppTabMenu::getDistinguishingFolders(titles, paths), folders);
}

void AppTabsTest::tabListButton_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("tabs");
    QTest::addColumn<bool>("isRightToLeft");

    for (const int width : { 720, 1024, 1440, 2200 })
    {
        for (const int tabs : { 0, 12 })
        {
            for (const bool isRightToLeft : { false, true })
            {
                QTest::addRow("%d px, %d tabs, %s", width, tabs, isRightToLeft ? "rtl" : "ltr") << width << tabs << isRightToLeft;
            }
        }
    }
}

void AppTabsTest::tabListButton()
{
    // The button stands directly before Minimize in every width, at least 46 px of the free area stay before it; it is a
    // client area, Maximize keeps the Snap Layouts
    QFETCH(int, width);
    QFETCH(int, tabs);
    QFETCH(bool, isRightToLeft);
    TabsFixture fixture(QSize(width, 700));
    fixture.window->setLayoutDirection(isRightToLeft ? Qt::RightToLeft : Qt::LeftToRight);
    for (int i = 0; i < tabs; ++i)
    {
        QVERIFY(fixture.window->createNewTab());
    }
    TabsFixture::settle();
    QCOMPARE(fixture.window->width(), width);

    using Kind = pdf::PDFWindowControls::Kind;
    pdf::PDFWindowButton* button = fixture.topBar()->getTabListButton();
    QVERIFY(button->isVisible());
    QCOMPARE(button->size(), QSize(46, 38));
    QCOMPARE(button->accessibleName().isEmpty() ? button->text() : button->accessibleName(), QStringLiteral("Open tabs"));
    QCOMPARE(button->toolTip(), QStringLiteral("Open tabs"));
    const QRect buttonRect(button->mapTo(fixture.window.data(), QPoint(0, 0)), button->size());
    const QRect minimizeRect = fixture.topBar()->getWindowControls()->getButtonRect(Kind::Minimize);
    const QRect newTabRect(fixture.topBar()->getNewTabButton()->mapTo(fixture.window.data(), QPoint(0, 0)), fixture.topBar()->getNewTabButton()->size());
    QCOMPARE(buttonRect.top(), 0);
    int freeLeft = 0;
    int freeRight = 0;
    if (isRightToLeft)
    {
        QCOMPARE(buttonRect.left(), minimizeRect.right() + 1);
        freeLeft = buttonRect.right() + 1;
        freeRight = newTabRect.left() - 1;
    }
    else
    {
        QCOMPARE(buttonRect.right() + 1, minimizeRect.left());
        freeLeft = newTabRect.right() + 1;
        freeRight = buttonRect.left() - 1;
    }
    QVERIFY2(freeRight - freeLeft + 1 >= 46, qPrintable(QString::number(freeRight - freeLeft + 1)));

    const pdf::PDFAppWindowFrame* frame = fixture.window->getFrame();
    using Result = pdf::PDFAppHitTestResult;
    for (const int x : { buttonRect.left(), buttonRect.center().x(), buttonRect.right() })
    {
        QCOMPARE(frame->hitTest(QPoint(x, 20)), Result::Client);
    }
    for (const int x : { freeLeft, freeLeft + 23, freeRight })
    {
        QCOMPARE(frame->hitTest(QPoint(x, 20)), Result::Caption);
    }
    QCOMPARE(frame->hitTest(fixture.topBar()->getWindowControls()->getButtonRect(Kind::Maximize).center()), Result::MaximizeButton);

    // The list hangs under the button, aligned with its trailing edge; the button is pressed meanwhile
    QTest::mouseClick(button, Qt::LeftButton);
    pdf::PDFOpenTabsMenu* menu = fixture.menu();
    QVERIFY(menu);
    QVERIFY(button->isExternalPressed());
    QCOMPARE(menu->actions().size(), qsizetype(tabs + 1));
    const QRect panel = menu->getPanelGeometry().translated(-fixture.window->mapToGlobal(QPoint(0, 0)));
    QCOMPARE(isRightToLeft ? panel.left() : panel.right(), isRightToLeft ? buttonRect.left() : buttonRect.right());
    QCOMPARE(panel.top(), 42);

    // A press of the button closes the list and does not open it again
    QTest::mousePress(menu, Qt::LeftButton, Qt::NoModifier, menu->mapFromGlobal(button->mapToGlobal(QPoint(23, 5))));
    QVERIFY(menu->testAttribute(Qt::WA_NoMouseReplay));
    TabsFixture::settle();
    QVERIFY(!fixture.menu());
    QVERIFY(!button->isExternalPressed());
}

void AppTabsTest::longTabList()
{
    // 200 tabs: the list is as high as the place under the bar, it scrolls and opens with the current tab visible
    TabsFixture fixture(QSize(780, 560));
    pdf::PDFAppDocumentTab* named = fixture.openFile(QStringLiteral("Technical_Specification_and_Drawings_of_the_Whole_Building_Revision_12.pdf"));
    QVERIFY(named);
    while (fixture.window->createNewTab())
    {
    }
    QCOMPARE(fixture.tabBar()->count(), pdf::PDFAppMainWindow::MAXIMUM_TABS);
    fixture.tabBar()->moveTab(fixture.indexOf(named), 150);
    fixture.tabBar()->setCurrentIndex(120);
    TabsFixture::settle();

    QTest::mouseClick(fixture.topBar()->getTabListButton(), Qt::LeftButton);
    pdf::PDFOpenTabsMenu* menu = fixture.menu();
    QVERIFY(menu);
    QCOMPARE(menu->actions().size(), qsizetype(200));
    const QRect screen = fixture.window->screen()->availableGeometry();
    const QRect panel = menu->getPanelGeometry();
    QCOMPARE(panel.width(), 360);
    QCOMPARE(panel.top(), fixture.window->mapToGlobal(QPoint(0, 42)).y());
    QCOMPARE(panel.bottom(), screen.bottom());

    // The panel without its padding 7 and the rows of the scrollers 20
    const QRect rowsArea = menu->rect().marginsRemoved(menu->contentsMargins()).adjusted(7, 27, -7, -27);
    const QList<QAction*> actions = menu->actions();
    QVERIFY(rowsArea.contains(menu->actionGeometry(actions[120])));
    QVERIFY(!rowsArea.intersects(menu->actionGeometry(actions[60])));
    QVERIFY(!menu->activeAction());

    // The arrows start at the current tab; the scrolled list stays under the bar
    QTest::keyClick(menu, Qt::Key_Down);
    QCOMPARE(menu->activeAction(), actions[120]);
    for (int i = 0; i < 25; ++i)
    {
        QTest::keyClick(menu, Qt::Key_Down);
    }
    QCOMPARE(menu->activeAction(), actions[145]);
    QCOMPARE(menu->getPanelGeometry(), panel);
    QVERIFY(rowsArea.contains(menu->actionGeometry(actions[145])));

    // A letter goes to the next name, which starts with it, the same letter again further
    QTest::keyClick(menu, Qt::Key_H);
    QCOMPARE(menu->activeAction(), actions[0]);
    QCOMPARE(menu->actionGeometry(actions[0]).top(), rowsArea.top() - 20);
    QCOMPARE(menu->getPanelGeometry(), panel);
    QTest::qWait(QApplication::keyboardInputInterval() + 50);
    QTest::keyClick(menu, Qt::Key_T);
    QCOMPARE(menu->activeAction(), actions[150]);
    QTest::qWait(QApplication::keyboardInputInterval() + 50);
    QTest::keyClicks(menu, QStringLiteral("nn"));
    QCOMPARE(menu->activeAction(), actions[152]);
    QTest::qWait(QApplication::keyboardInputInterval() + 50);
    QTest::keyClicks(menu, QStringLiteral("te"));
    QCOMPARE(menu->activeAction(), actions[150]);
    QTest::keyClick(menu, Qt::Key_Return);
    TabsFixture::settle();
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(named));
}

void AppTabsTest::closeMoreAsksOnce()
{
    // Close Others: one question lists only the documents of the set, Cancel closes nothing, Close Without Saving closes
    // them all and makes the tab of the menu the current one
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* kept = fixture.openFile(QStringLiteral("Kept.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    pdf::PDFAppDocumentTab* clean = fixture.openFile(QStringLiteral("Clean.pdf"));
    QVERIFY(first && kept && second && clean);
    for (pdf::PDFAppDocumentTab* tab : { first, kept, second })
    {
        QVERIFY(TabsFixture::change(tab));
    }
    const QStringList names = fixture.names();

    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(fixture.openMenu(kept));
    QVERIFY(fixture.choose(Row::CloseOthers));
    pdf::PDFAppQuitUnsavedDialog* question = TabsFixture::question();
    QVERIFY(question);
    QCOMPARE(question->getList()->getItemCount(), 2);
    QStringList texts;
    for (const QLabel* label : question->findChildren<QLabel*>())
    {
        texts << label->text();
    }
    for (const pdf::PDFLabel* label : question->findChildren<pdf::PDFLabel*>())
    {
        texts << label->text();
    }
    QVERIFY2(texts.contains(QStringLiteral("Save the changes before closing?")), qPrintable(texts.join(QLatin1Char('\n'))));
    QVERIFY(texts.contains(QStringLiteral("2 documents have unsaved changes. If you close them without saving, the changes are lost.")));
    QCOMPARE(question->getChoiceButton(Choice::Discard)->text(), QStringLiteral("Close Without Saving"));
    QCOMPARE(question->getChoiceButton(Choice::Save)->text(), QStringLiteral("Save All"));
    QCOMPARE(fixture.names(), names);

    QVERIFY(TabsFixture::answer(Choice::Cancel));
    QCOMPARE(fixture.names(), names);
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(clean));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    QVERIFY(!fixture.window->hasClosedTab());

    // Esc is Cancel
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Others, kept), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(pdftest::AppAsyncDialogs::reject(QStringLiteral("closeTabsUnsavedDialog")));
    QCOMPARE(fixture.names(), names);

    QVERIFY(fixture.openMenu(kept));
    QVERIFY(fixture.choose(Row::CloseOthers));
    QVERIFY(TabsFixture::answer(Choice::Discard));
    QCOMPARE(fixture.names(), QStringList({ "Home", "Kept.pdf" }));
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(kept));
    QVERIFY(kept->getDocument()->isModified());
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));

    // The quit after it asks in its own words
    QVERIFY(!fixture.window->close());
    question = TabsFixture::question();
    QVERIFY(question);
    QCOMPARE(question->getChoiceButton(Choice::Discard)->text(), QStringLiteral("Quit Without Saving"));
    QVERIFY(TabsFixture::answer(Choice::Cancel));
}

void AppTabsTest::closeMoreSavesAll()
{
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* outside = fixture.openFile(QStringLiteral("Outside.pdf"));
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(outside && first && second);
    const QString outsideFile = outside->getDocument()->getFilePath();
    const QStringList files = { first->getDocument()->getFilePath(), second->getDocument()->getFilePath() };
    QList<QByteArray> before;
    const auto read = [](const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray outsideBefore = read(outsideFile);
    for (const QString& file : files)
    {
        before << read(file);
    }
    QVERIFY(TabsFixture::change(outside) && TabsFixture::change(first) && TabsFixture::change(second));

    // Close Tabs to the Right, Save All: the files are written, only then the tabs close; the others are not saved
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(fixture.openMenu(outside));
    QVERIFY(fixture.choose(Row::CloseRight));
    QCOMPARE(TabsFixture::question()->getList()->getItemCount(), 2);
    QVERIFY(TabsFixture::answer(Choice::Save));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.names(), QStringList({ "Home", "Outside.pdf" }), 20000 * AppDocumentFixture::getTimeoutFactor());
    for (int i = 0; i < 2; ++i)
    {
        QVERIFY(read(files[i]) != before[i]);
    }
    QCOMPARE(read(outsideFile), outsideBefore);
    QVERIFY(outside->getDocument()->isModified());
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(outside));
    QVERIFY(fixture.window->isVisible());
}

void AppTabsTest::closeMoreStopsAtFailedSave()
{
    // The save of a copy without a file is canceled in its dialog: no tab closes, also not the document saved before it
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    QVERIFY(first && TabsFixture::change(first));
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(first->getDocument());
    QVERIFY(copy);
    TabsFixture::settle();
    const QStringList names = fixture.names();
    pdf::PDFAppFileDialogs::setSaveFileHandler([](QWidget*, const QString&) { return QString(); });

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(TabsFixture::answer(Choice::Save));
    QTRY_VERIFY_WITH_TIMEOUT(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()), 20000 * AppDocumentFixture::getTimeoutFactor());
    TabsFixture::settle();
    QCOMPARE(fixture.names(), names);
    QVERIFY(!first->getDocument()->isModified());
    QVERIFY(copy->getDocument()->isModified());

    // The next request asks again, now only about the copy
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    QCOMPARE(TabsFixture::question()->getList()->getItemCount(), 1);
    QVERIFY(TabsFixture::answer(Choice::Discard));
    QCOMPARE(fixture.names(), QStringList({ "Home" }));
}

void AppTabsTest::closeMoreAsksAboutLaterChange()
{
    // The user changes a document of the set, while Save All writes the others: the change is asked about, not lost
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* changed = fixture.openFile(QStringLiteral("Changed.pdf"));
    pdf::PDFAppDocumentTab* clean = fixture.openFile(QStringLiteral("Clean.pdf"));
    QVERIFY(changed && clean && TabsFixture::change(changed));

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    QCOMPARE(TabsFixture::question()->getList()->getItemCount(), 1);
    TabsFixture::question()->getChoiceButton(Choice::Save)->click();
    QVERIFY(TabsFixture::change(clean));
    QTRY_VERIFY_WITH_TIMEOUT(TabsFixture::question(), 20000 * AppDocumentFixture::getTimeoutFactor());
    QVERIFY(!changed->getDocument()->isModified());
    QCOMPARE(TabsFixture::question()->getList()->getItemCount(), 1);
    QCOMPARE(fixture.tabBar()->count(), 3);
    QVERIFY(TabsFixture::answer(Choice::Cancel));
    QCOMPARE(fixture.names(), QStringList({ "Home", "Changed.pdf", "Clean.pdf" }));
}

void AppTabsTest::closeMoreAsksAboutLaterRun_data()
{
    QTest::addColumn<QString>("run");
    QTest::newRow("printing-started-later") << QStringLiteral("print");
    QTest::newRow("tool-started-later") << QStringLiteral("tool");
    QTest::newRow("printing-stopped-before") << QStringLiteral("stopped");
}

void AppTabsTest::closeMoreAsksAboutLaterRun()
{
    // The user starts printing or a tool, while Save All waits for the name of a copy: the run is asked about after the
    // save. A run, which was stopped by its question and is still ending, is not asked about again.
    QFETCH(QString, run);
    TabsFixture fixture;
    std::shared_ptr<pdftest::OwnTabTestTool> blank = fixture.registerOwnTabTool(QStringLiteral("convert.blank"));
    QVERIFY(blank);
    pdf::PDFAppDocumentTab* document = fixture.openFile(QStringLiteral("Document.pdf"));
    QVERIFY(document);
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(document->getDocument());
    QVERIFY(copy);
    QPointer<pdf::PDFAppToolTab> tool = fixture.createToolTab(QStringLiteral("convert.blank"));
    QVERIFY(tool);
    const QStringList names = fixture.names();
    pdf::PDFAppFileDialogs::setSaveFileHandler({});
    QPointer<pdf::PDFAppDocumentOperation> print;
    const auto startPrint = [&]() { print = document->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false); };

    pdftest::NestedEventLoopGuard loopGuard;
    const bool isStoppedBefore = run == QStringLiteral("stopped");
    if (isStoppedBefore)
    {
        startPrint();
    }
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    if (isStoppedBefore)
    {
        QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("stopAndCloseButton")));
        QVERIFY(print && print->isCancelRequested());
    }
    QVERIFY(TabsFixture::answer(Choice::Save));
    QVERIFY(pdftest::AppAsyncDialogs::findFileRequest());
    if (run == QStringLiteral("print"))
    {
        startPrint();
    }
    else if (run == QStringLiteral("tool"))
    {
        blank->setHold(true);
        TabsFixture::getShell(tool)->confirm();
        QVERIFY(TabsFixture::waitForState(TabsFixture::getShell(tool), pdf::PDFDocumentToolShell::State::Running));
    }
    QVERIFY(pdftest::AppAsyncDialogs::answerFile(fixture.path(QStringLiteral("Saved.pdf"))));

    if (!isStoppedBefore)
    {
        QTRY_VERIFY_WITH_TIMEOUT(pdf::PDFAppLeaveFlow::findRunning(fixture.window.data()) && pdf::PDFAppLeaveFlow::findRunning(fixture.window.data())->isQuestionOpen(),
                                 20000 * AppDocumentFixture::getTimeoutFactor());
        QCOMPARE(fixture.window->getTabs().size(), qsizetype(4));
        QVERIFY(QFile::exists(fixture.path(QStringLiteral("Saved.pdf"))));
        QDialog* question = pdf::PDFAppLeaveFlow::findRunning(fixture.window.data())->getQuestion();
        question->reject();
        TabsFixture::settle();
        QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
        QCOMPARE(fixture.window->getTabs().size(), names.size());
        QVERIFY(run != QStringLiteral("print") || (print && !print->isCancelRequested()));
        QVERIFY(run != QStringLiteral("tool") || TabsFixture::getShell(tool)->getState() == pdf::PDFDocumentToolShell::State::Running);
        blank->setHold(false);
        return;
    }
    QTRY_COMPARE_WITH_TIMEOUT(fixture.names(), QStringList({ "Home" }), 20000 * AppDocumentFixture::getTimeoutFactor());
    QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());
}

void AppTabsTest::closeMoreAsksTools()
{
    // The tools are asked first, as at the quit: Keep closes nothing; the answer of a tool by closing is final, also when
    // the documents after it are canceled (owner 2026-11-24)
    TabsFixture fixture;
    QVERIFY(fixture.registerOwnTabTool(QStringLiteral("pages.merge")));
    pdf::PDFAppDocumentTab* document = fixture.openFile(QStringLiteral("Document.pdf"));
    QVERIFY(document && TabsFixture::change(document));
    pdf::PDFAppToolInputList* list = new pdf::PDFAppToolInputList(nullptr);
    list->addOpenDocument(document->getDocument());
    QPointer<pdf::PDFAppToolTab> tool = fixture.createToolTab(QStringLiteral("pages.merge"), list);
    pdf::PDFAppDocumentTab* kept = fixture.openFile(QStringLiteral("Kept.pdf"));
    QVERIFY(tool && kept);
    const QStringList names = fixture.names();

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Others, kept), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(!TabsFixture::question());
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("cancelButton")));
    QVERIFY(!TabsFixture::question());
    QCOMPARE(fixture.names(), names);

    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Others, kept), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("toolTabCloseDialog"), QStringLiteral("closeTabButton")));
    QVERIFY(TabsFixture::question());
    QCOMPARE(fixture.names(), names);
    QVERIFY(TabsFixture::answer(Choice::Cancel));
    QCOMPARE(fixture.names(), QStringList({ "Home", "Document.pdf", "Kept.pdf" }));

    // A tool outside of the set is not asked
    list = new pdf::PDFAppToolInputList(nullptr);
    list->addOpenDocument(document->getDocument());
    fixture.window->activateTab(fixture.window->getHomeTab());
    tool = fixture.createToolTab(QStringLiteral("pages.merge"), list);
    QVERIFY(tool);
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::ToTheRight, document), pdf::PDFAppLeaveResult::Done);
    TabsFixture::settle();
    QVERIFY(tool);
    QCOMPARE(fixture.window->getTabs().size(), qsizetype(3));
    QVERIFY(fixture.names().contains(QStringLiteral("Document.pdf")));
}

void AppTabsTest::closeMoreAsksRunningOperation()
{
    // Printing of a document of the set is asked about as at the close of its tab
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* printed = fixture.openFile(QStringLiteral("Printed.pdf"));
    pdf::PDFAppDocumentTab* other = fixture.openFile(QStringLiteral("Other.pdf"));
    QVERIFY(printed && other);
    QPointer<pdf::PDFAppDocumentOperation> print = printed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);

    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("keepRunningButton")));
    QCOMPARE(fixture.tabBar()->count(), 3);
    QVERIFY(print && !print->isCancelRequested());

    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("stopAndCloseButton")));
    QCOMPARE(fixture.names(), QStringList({ "Home" }));
}

void AppTabsTest::quitAsksRunningOperation()
{
    // The quit asks about each running operation in its words; Keep Running keeps the window and the operation
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* printed = fixture.openFile(QStringLiteral("Printed.pdf"));
    pdf::PDFAppDocumentTab* other = fixture.openFile(QStringLiteral("Other.pdf"));
    QVERIFY(printed && other);
    QPointer<pdf::PDFAppDocumentOperation> print = printed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    QPointer<pdf::PDFAppDocumentOperation> secondPrint = other->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);

    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    const pdf::PDFAppLeaveFlow* flow = pdf::PDFAppLeaveFlow::findRunning(fixture.window.data());
    const QDialog* question = flow ? flow->getQuestion() : nullptr;
    QVERIFY(question);
    QStringList texts;
    for (const QLabel* label : question->findChildren<QLabel*>())
    {
        texts << label->text();
    }
    QVERIFY2(texts.contains(QStringLiteral("Stop Printing and quit?")), qPrintable(texts.join('|')));
    QVERIFY2(texts.contains(QStringLiteral("Printing is still running on Printed.pdf. Quitting stops it. The document and the file stay unchanged.")), qPrintable(texts.join('|')));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("stopAndCloseButton"))->text(), QStringLiteral("Stop and Quit"));
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("keepRunningButton")));
    TabsFixture::settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));
    QVERIFY(print && !print->isCancelRequested() && secondPrint && !secondPrint->isCancelRequested());

    // A save: of a document without changes (a copy into another file) it is asked about as printing; with unsaved
    // changes only the question of the changes comes, its Save All writes them
    print->finish();
    secondPrint->finish();
    TabsFixture::settle();
    QPointer<pdf::PDFAppDocumentOperation> save = printed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Save, QStringLiteral("Saving"), false);
    QVERIFY(!fixture.window->close());
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("keepRunningButton")));
    QVERIFY(TabsFixture::change(printed));
    QVERIFY(!fixture.window->close());
    QVERIFY(TabsFixture::answer(Choice::Cancel));
    QVERIFY(save && !save->isCancelRequested());
    save->finish();
    TabsFixture::settle();
    printed->getDocument()->setSaved();
    print = printed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    secondPrint = other->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);

    QVERIFY(!fixture.window->close());
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("stopAndCloseButton")));
    TabsFixture::settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeRunningDialog"), QStringLiteral("stopAndCloseButton")));
    TabsFixture::settle();
    QVERIFY(!fixture.window || !fixture.window->isVisible());
}

void AppTabsTest::currentTabAfterClose()
{
    // The usual neighbor of a closing current tab: the first staying tab to its right, else to its left; no closing tab is
    // shown on the way
    TabsFixture fixture;
    QList<pdf::PDFAppDocumentTab*> tabs;
    for (const char* name : { "A.pdf", "B.pdf", "C.pdf", "D.pdf" })
    {
        tabs << fixture.openFile(QString::fromLatin1(name));
        QVERIFY(tabs.back());
    }
    QVERIFY(TabsFixture::change(tabs[0]) && TabsFixture::change(tabs[3]));
    fixture.window->activateTab(tabs[1]);
    const QStringList& shown = fixture.watchShownTabs();
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Saved, nullptr), pdf::PDFAppLeaveResult::Done);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "A.pdf", "D.pdf" }));
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(tabs[3]));

    QCOMPARE(QSet<QString>(shown.cbegin(), shown.cend()), QSet<QString>({ "D.pdf" }));

    fixture.window->activateTab(tabs[3]);
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::ToTheRight, tabs[0]), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(TabsFixture::answer(Choice::Discard));
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(tabs[0]));

    // Nothing to close: nothing happens
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::ToTheRight, tabs[0]), pdf::PDFAppLeaveResult::Refused);
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window.data()));

    // Close Others shows the tab, which stays, even when Home was the current one
    pdf::PDFAppDocumentTab* another = fixture.openFile(QStringLiteral("E.pdf"));
    QVERIFY(another);
    fixture.window->activateTab(fixture.window->getHomeTab());
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Others, tabs[0]), pdf::PDFAppLeaveResult::Done);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "A.pdf" }));
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(tabs[0]));
}

void AppTabsTest::nothingClosesDuringQuestion()
{
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(first && second && TabsFixture::change(first));
    QVERIFY(!fixture.window->close());
    QPointer<pdf::PDFAppQuitUnsavedDialog> question = TabsFixture::question();
    QVERIFY(question);

    // The question of the quit is open: no way closes a tab, the window does not start a second flow
    fixture.window->closeTabByUser(second);
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Refused);
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Saved, nullptr), pdf::PDFAppLeaveResult::Refused);
    Q_EMIT fixture.tabBar()->tabCloseRequested(fixture.indexOf(second));
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "First.pdf", "Second.pdf" }));
    QCOMPARE(TabsFixture::question(), question.data());

    // The rows of the close are disabled
    fixture.window->getTabMenu()->showTabMenu(second, fixture.tabBar()->mapToGlobal(QPoint(5, 5)), false);
    QCOMPARE(TabsFixture::rows(fixture.menu()).mid(0, 4), QStringList({ "[Close|Ctrl+W]", "[Close Others]", "[Close Tabs to the Right]", "[Close All Saved]" }));
    fixture.window->getTabMenu()->closeMenu();
    QVERIFY(TabsFixture::answer(Choice::Cancel));
}

void AppTabsTest::closeSavedKeepsWork()
{
    // Close All Saved asks nothing: a tab with the dot, a tool with work or in a run and a document with a running job stay
    TabsFixture fixture;
    QVERIFY(fixture.registerOwnTabTool(QStringLiteral("pages.merge")));
    std::shared_ptr<pdftest::OwnTabTestTool> blank = fixture.registerOwnTabTool(QStringLiteral("convert.blank"));
    QVERIFY(blank);
    pdf::PDFAppDocumentTab* saved = fixture.openFile(QStringLiteral("Saved.pdf"));
    pdf::PDFAppDocumentTab* unsaved = fixture.openFile(QStringLiteral("Unsaved.pdf"));
    pdf::PDFAppDocumentTab* printed = fixture.openFile(QStringLiteral("Printed.pdf"));
    pdf::PDFAppDocumentTab* indexed = fixture.openFile(QStringLiteral("Indexed.pdf"));
    QVERIFY(saved && unsaved && printed && indexed && TabsFixture::change(unsaved));
    QPointer<pdf::PDFAppDocumentOperation> print = printed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Print, QStringLiteral("Printing"), false);
    QPointer<pdf::PDFAppDocumentOperation> index = indexed->getDocument()->beginOperation(pdf::PDFAppDocumentOperationKind::Index, QStringLiteral("Index"), false);

    pdf::PDFAppToolInputList* list = new pdf::PDFAppToolInputList(nullptr);
    list->addOpenDocument(saved->getDocument());
    QPointer<pdf::PDFAppToolTab> withWork = fixture.createToolTab(QStringLiteral("pages.merge"), list);
    QPointer<pdf::PDFAppToolTab> idle = fixture.createToolTab(QStringLiteral("convert.blank"));
    QPointer<pdf::PDFAppToolTab> running = fixture.createToolTab(QStringLiteral("convert.blank"));
    QVERIFY(withWork && idle && running);
    blank->setHold(true);
    TabsFixture::getShell(running)->confirm();
    QVERIFY(TabsFixture::waitForState(TabsFixture::getShell(running), pdf::PDFDocumentToolShell::State::Running));
    fixture.window->showHelp();

    QVERIFY(fixture.openBarMenu());
    fixture.window->getTabMenu()->closeMenu();
    QVERIFY(fixture.openMenu(unsaved));
    QVERIFY(fixture.choose(Row::CloseSaved));
    QVERIFY(pdftest::AppAsyncDialogs::isNothingOpen());
    QVERIFY(withWork && running && !idle);
    QCOMPARE(fixture.window->getTabs(), QList<pdf::PDFAppTab*>({ fixture.window->getHomeTab(), unsaved, printed, withWork.data(), running.data() }));
    QVERIFY(!print->isCancelRequested());
    QCOMPARE(TabsFixture::getShell(running)->getState(), pdf::PDFDocumentToolShell::State::Running);
    blank->setHold(false);
    TabsFixture::getShell(running)->stop();
}

void AppTabsTest::reopenDocument()
{
    // The last closed tab first, each at its place and its page; a file open already is only activated
    TabsFixture fixture;
    QList<pdf::PDFAppDocumentTab*> tabs;
    for (const char* name : { "A.pdf", "B.pdf", "C.pdf", "D.pdf" })
    {
        tabs << fixture.openFile(QString::fromLatin1(name), 9);
        QVERIFY(tabs.back());
    }
    const QStringList names = fixture.names();
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::document(tabs[1]->getDocumentId(), 7), pdf::PDFAppNavigationMode::Push, tabs[1]);
    QTRY_COMPARE(tabs[1]->getView()->getDisplayedPageIndex(), pdf::PDFInteger(6));

    // Another window changes the last page of the file in Recent meanwhile: the page of the closed tab counts
    const QString fileB = tabs[1]->getDocument()->getFilePath();
    QVERIFY(fixture.close(tabs[1]));
    QVERIFY(!fixture.context->getRecent().setReadingState(fileB, 2, 9, false).isError());
    QVERIFY(fixture.close(tabs[2]));
    QCOMPARE(fixture.names(), QStringList({ "Home", "A.pdf", "D.pdf" }));

    // An empty tab New tab is not replaced by a reopened one
    pdf::PDFAppTab* newTab = fixture.window->openNewTab();
    QVERIFY(newTab);
    fixture.window->reopenClosedTab();
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "A.pdf", "C.pdf", "D.pdf", "New tab" }));
    QCOMPARE(fixture.window->getCurrentTab()->getTabTitle(), QStringLiteral("C.pdf"));
    QVERIFY(fixture.openBarMenu());
    QVERIFY(fixture.choose(Row::Reopen));
    QVERIFY(fixture.close(newTab));
    QCOMPARE(fixture.names(), names);
    pdf::PDFAppDocumentTab* reopened = fixture.currentDocumentTab();
    QVERIFY(reopened);
    QCOMPARE(reopened->getDocument()->getFilePath(), fileB);
    QTRY_COMPARE(reopened->getView()->getDisplayedPageIndex(), pdf::PDFInteger(6));
    QVERIFY(!fixture.window->hasClosedTab());

    // More tabs closed at once come back one by one to their places
    QCOMPARE(fixture.window->requestCloseTabs(TabSet::All, nullptr), pdf::PDFAppLeaveResult::Done);
    TabsFixture::settle();
    for (int i = 0; i < 4; ++i)
    {
        fixture.window->reopenClosedTab();
        TabsFixture::settle();
    }
    QCOMPARE(fixture.names(), names);

    // Opened meanwhile by another way: activated, no second tab, its page stays
    pdf::PDFAppDocumentTab* first = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getTabs()[1]);
    QVERIFY(TabsFixture::waitFor([first]() { return first->getDocument()->isReady(); }));
    const QString fileA = first->getDocument()->getFilePath();
    QVERIFY(fixture.close(first));
    pdf::PDFAppDocumentTab* again = fixture.open(fileA, 4);
    QVERIFY(again);
    QTRY_COMPARE(again->getView()->getDisplayedPageIndex(), pdf::PDFInteger(3));
    fixture.window->activateTab(fixture.window->getHomeTab());
    fixture.window->reopenClosedTab();
    TabsFixture::settle();
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(again));
    QCOMPARE(again->getView()->getDisplayedPageIndex(), pdf::PDFInteger(3));
    QCOMPARE(fixture.tabBar()->count(), 5);
}

void AppTabsTest::reopenHelp()
{
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* document = fixture.openFile(QStringLiteral("A.pdf"));
    QVERIFY(document);
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::help(QStringLiteral("window-and-tabs")));
    pdf::PDFAppTab* help = fixture.window->findHelpTab();
    QVERIFY(help);
    fixture.tabBar()->moveTab(fixture.indexOf(help), 1);
    QCOMPARE(fixture.names(), QStringList({ "Home", "Help", "A.pdf" }));
    QVERIFY(fixture.close(help));

    fixture.window->activateTab(document);
    fixture.window->reopenClosedTab();
    TabsFixture::settle();
    help = fixture.window->findHelpTab();
    QVERIFY(help);
    QCOMPARE(fixture.names(), QStringList({ "Home", "Help", "A.pdf" }));
    QCOMPARE(fixture.window->getCurrentTab(), help);
    QCOMPARE(fixture.getShownHelpTopic(), QStringLiteral("window-and-tabs"));

    // The manual open already keeps its topic
    QVERIFY(fixture.close(help));
    fixture.window->getNavigator()->navigate(pdf::PDFAppRoutes::help(QStringLiteral("keyboard-shortcuts")));
    fixture.window->activateTab(document);
    fixture.window->reopenClosedTab();
    TabsFixture::settle();
    QCOMPARE(fixture.getShownHelpTopic(), QStringLiteral("keyboard-shortcuts"));
}

void AppTabsTest::reopenWhatCannotBeOpened()
{
    TabsFixture fixture;
    QVERIFY(fixture.registerOwnTabTool(QStringLiteral("convert.blank")));

    // A document without a file, a tool and a tab New tab are not remembered
    pdf::PDFAppDocumentTab* document = fixture.openFile(QStringLiteral("A.pdf"));
    QVERIFY(document);
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(document->getDocument());
    QVERIFY(copy);
    copy->setCloseConfirmed(true);
    QVERIFY(fixture.close(copy));
    QVERIFY(fixture.close(fixture.createToolTab(QStringLiteral("convert.blank"))));
    QVERIFY(fixture.close(fixture.window->openNewTab()));
    QVERIFY(!fixture.window->hasClosedTab());
    fixture.window->reopenClosedTab();
    QCOMPARE(fixture.tabBar()->count(), 2);

    // A missing file is reported as at every opening and it is not offered again
    const QString file = document->getDocument()->getFilePath();
    QVERIFY(fixture.close(document));
    QVERIFY(QFile::remove(file));
    fixture.window->reopenClosedTab();
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QCOMPARE(fixture.window->getOpenFailedDialog()->getFailures().front().reason, QStringLiteral("File not found"));
    QVERIFY(!fixture.window->hasClosedTab());
    fixture.window->getOpenFailedDialog()->reject();
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home" }));

    // A file, which could not be read, was no open document
    QFile damaged(fixture.path(QStringLiteral("Damaged.pdf")));
    QVERIFY(damaged.open(QIODevice::WriteOnly));
    damaged.write("%PDF-1.7\nnothing");
    damaged.close();
    fixture.window->openDocuments({ damaged.fileName() }, 0);
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    fixture.window->getOpenFailedDialog()->reject();
    QTRY_COMPARE(fixture.names(), QStringList({ "Home" }));
    QVERIFY(!fixture.window->hasClosedTab());

    // There is no place for the tab: it is reported and offered again later
    document = fixture.openFile(QStringLiteral("B.pdf"));
    QVERIFY(document && fixture.close(document));
    while (fixture.window->createNewTab())
    {
    }
    fixture.window->reopenClosedTab();
    QTRY_VERIFY(fixture.window->getOpenFailedDialog());
    QCOMPARE(fixture.window->getOpenFailedDialog()->getFailures().front().reason, QStringLiteral("There are too many tabs"));
    QVERIFY(fixture.window->hasClosedTab());
    fixture.window->getOpenFailedDialog()->reject();
    TabsFixture::settle();
    fixture.window->requestCloseTabs(TabSet::All, nullptr);
    TabsFixture::settle();
    fixture.window->reopenClosedTab();
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "B.pdf" }));
}

void AppTabsTest::reopenIsLimited()
{
    // The last 20 closed tabs are remembered, the oldest is forgotten
    TabsFixture fixture;
    for (int i = 0; i < 21; ++i)
    {
        pdf::PDFAppDocumentTab* tab = fixture.openFile(QStringLiteral("%1.pdf").arg(i));
        QVERIFY(tab && fixture.close(tab));
    }
    int count = 0;
    while (fixture.window->hasClosedTab() && count < 30)
    {
        fixture.window->reopenClosedTab();
        TabsFixture::settle();
        ++count;
    }
    QCOMPARE(count, 20);
    QVERIFY(!fixture.names().contains(QStringLiteral("0.pdf")));
    QVERIFY(fixture.names().contains(QStringLiteral("1.pdf")));
}

void AppTabsTest::middleButton()
{
    // The middle button closes the tab as its cross does, by the press and the release on the same tab
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(first && second);
    pdf::PDFDocumentTabBar* tabBar = fixture.tabBar();
    const QPoint firstCenter = tabBar->tabRect(fixture.indexOf(first)).center();
    const QPoint secondCenter = tabBar->tabRect(fixture.indexOf(second)).center();

    QTest::mousePress(tabBar, Qt::MiddleButton, Qt::NoModifier, firstCenter);
    QTest::mouseRelease(tabBar, Qt::MiddleButton, Qt::NoModifier, secondCenter);
    TabsFixture::settle();
    QCOMPARE(tabBar->count(), 3);
    QCOMPARE(fixture.window->getCurrentTab(), static_cast<pdf::PDFAppTab*>(second));

    // Home stays
    QTest::mouseClick(tabBar, Qt::MiddleButton, Qt::NoModifier, tabBar->tabRect(0).center());
    TabsFixture::settle();
    QCOMPARE(tabBar->count(), 3);

    // Another tab came under the pointer between the press and the release (an assistant closed the pressed one)
    QTest::mousePress(tabBar, Qt::MiddleButton, Qt::NoModifier, firstCenter);
    QVERIFY(fixture.close(first));
    QTest::mouseRelease(tabBar, Qt::MiddleButton, Qt::NoModifier, firstCenter);
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home", "Second.pdf" }));

    // The question of the tab as at its cross
    QVERIFY(TabsFixture::change(second));
    QTest::mouseClick(tabBar, Qt::MiddleButton, Qt::NoModifier, tabBar->tabRect(1).center());
    TabsFixture::settle();
    QVERIFY(pdftest::AppAsyncDialogs::answer(QStringLiteral("closeUnsavedDialog"), QStringLiteral("cancelButton")));
    QCOMPARE(tabBar->count(), 2);
    second->setCloseConfirmed(true);
    QTest::mouseClick(tabBar, Qt::MiddleButton, Qt::NoModifier, tabBar->tabRect(1).center());
    TabsFixture::settle();
    QCOMPARE(fixture.names(), QStringList({ "Home" }));

    // The scroll buttons lie over the tabs, which do not fit: no tab below them is closed and none has a menu there
    for (int i = 0; i < 40; ++i)
    {
        QVERIFY(fixture.window->createNewTab());
    }
    TabsFixture::settle();
    const QList<QToolButton*> buttons = tabBar->findChildren<QToolButton*>(QString(), Qt::FindDirectChildrenOnly);
    int scrollButtons = 0;
    for (QToolButton* button : buttons)
    {
        if (button->isVisible() && button->arrowType() != Qt::NoArrow)
        {
            ++scrollButtons;
            const QPoint position = button->geometry().center();
            QVERIFY(tabBar->tabAt(position) >= 0);
            QCOMPARE(tabBar->getTabUnder(position), -1);
            QTest::mouseClick(tabBar, Qt::MiddleButton, Qt::NoModifier, position);
            TabsFixture::settle();
            TabsFixture::requestMenu(tabBar, position);
            QCOMPARE(fixture.menu()->objectName(), QStringLiteral("tabBarMenu"));
        }
    }
    QCOMPARE(scrollButtons, 2);
    QCOMPARE(tabBar->count(), 41);
}

void AppTabsTest::toolTip()
{
    // The name and the full path of a document, only the name without a file; a long path stays in one line
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.openFile(QStringLiteral("Invoice.pdf"), 1, QStringLiteral("Archive/%1/%1").arg(QString(60, QLatin1Char('x'))));
    QVERIFY(tab);
    pdf::PDFAppDocumentTab* copy = fixture.window->openDocumentCopy(tab->getDocument());
    QVERIFY(copy);
    QCOMPARE(fixture.tabBar()->tabToolTip(fixture.indexOf(tab)), QStringLiteral("Invoice.pdf\n") + QDir::toNativeSeparators(tab->getDocument()->getFilePath()));
    QCOMPARE(fixture.tabBar()->tabToolTip(fixture.indexOf(copy)), copy->getTabTitle());
    QCOMPARE(fixture.tabBar()->tabToolTip(0), QStringLiteral("Home"));

    const auto show = [&fixture](int index)
    {
        const QPoint position = fixture.tabBar()->tabRect(index).center();
        QHelpEvent event(QEvent::ToolTip, position, fixture.tabBar()->mapToGlobal(position));
        QApplication::sendEvent(fixture.tabBar(), &event);
    };
    show(0);
    QVERIFY(pdf::PDFToolTip::isVisible());
    const int singleHeight = pdf::PDFToolTip::getWindow()->height();
    show(fixture.indexOf(tab));
    QVERIFY(pdf::PDFToolTip::isVisible());
    QCOMPARE(pdf::PDFToolTip::getTitle(), QStringLiteral("Invoice.pdf"));
    QCOMPARE(pdf::PDFToolTip::getStyle(), pdf::PDFToolTip::Style::File);
    QCOMPARE(pdf::PDFToolTip::getWindow()->height(), singleHeight + 2 + 15);
    QVERIFY(pdf::PDFToolTip::getWindow()->width() < 480 + 22 + 2 * 24 + 1);
    pdf::PDFToolTip::hideText();

    // Save As of the document elsewhere renames the path
    const QString target = fixture.path(QStringLiteral("Moved/Invoice.pdf"));
    QDir().mkpath(QFileInfo(target).path());
    pdf::PDFAppDocument* document = tab->getDocument();
    QVERIFY(QFile::copy(document->getFilePath(), target));
    document->setSavedAs(document->getVersion(), target, document->getOriginalData());
    TabsFixture::settle();
    QCOMPARE(fixture.tabBar()->tabToolTip(fixture.indexOf(tab)), QStringLiteral("Invoice.pdf\n") + QDir::toNativeSeparators(QFileInfo(target).canonicalFilePath()));
}

void AppTabsTest::fileRowsAndWorkspace()
{
    TabsFixture fixture;
    fixture.window->getNavigator()->setExternalUrlsEnabled(false);
    pdf::PDFAppDocumentTab* first = fixture.openFile(QStringLiteral("First.pdf"), 1, QStringLiteral("Folder"));
    pdf::PDFAppDocumentTab* second = fixture.openFile(QStringLiteral("Second.pdf"));
    QVERIFY(first && second);

    // The rows of another tab than the current one take its file
    QSignalSpy urlSpy(fixture.window->getNavigator(), &pdf::PDFAppNavigator::externalUrlOpened);
    QVERIFY(fixture.openMenu(first));
    QVERIFY(fixture.choose(Row::ShowInFolder));
    QCOMPARE(urlSpy.count(), 1);
    QCOMPARE(urlSpy.front().front().toUrl(), QUrl::fromLocalFile(QFileInfo(first->getDocument()->getFilePath()).path()));

    QApplication::clipboard()->clear();
    QVERIFY(fixture.openMenu(first));
    QVERIFY(fixture.choose(Row::CopyPath));
    QCOMPARE(QApplication::clipboard()->text(), QDir::toNativeSeparators(first->getDocument()->getFilePath()));

    // A folder of another computer is never opened: its row has nothing to do
    QVERIFY(!pdf::PDFAppDocumentActions::getFolderUrl(QStringLiteral("//server/share/File.pdf")).isValid());
    QVERIFY(!pdf::PDFAppDocumentActions::getFolderUrl(QString()).isValid());

    // The dialog of the workspaces with both documents, once
    QVERIFY(fixture.openBarMenu());
    QVERIFY(fixture.choose(Row::SaveWorkspace));
    QPointer<pdf::PDFAppSaveWorkspaceDialog> dialog = AppDocumentFixture::findDialog<pdf::PDFAppSaveWorkspaceDialog>();
    QVERIFY(dialog);
    QCOMPARE(dialog->getDocumentCheckBoxes().size(), qsizetype(2));
    fixture.window->showSaveWorkspaceDialog();
    QCOMPARE(fixture.window->findChildren<pdf::PDFAppSaveWorkspaceDialog*>().size(), qsizetype(1));
    dialog->reject();
    TabsFixture::settle();
    QVERIFY(!dialog);
}

void AppTabsTest::openMenuLifetime_data()
{
    QTest::addColumn<QString>("menuKind");
    QTest::addColumn<QString>("end");

    for (const char* menuKind : { "tab", "bar", "list" })
    {
        for (const char* end : { "window closed", "window deleted", "menu deleted", "tab bar deleted", "language", "theme", "row and window deleted" })
        {
            QTest::addRow("%s, %s", menuKind, end) << QString::fromLatin1(menuKind) << QString::fromLatin1(end);
        }
    }
}

void AppTabsTest::openMenuLifetime()
{
    QFETCH(QString, menuKind);
    QFETCH(QString, end);
    TabsFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.openFile(QStringLiteral("First.pdf"));
    QVERIFY(tab);
    if (menuKind == QStringLiteral("tab"))
    {
        fixture.openMenu(tab);
    }
    else if (menuKind == QStringLiteral("bar"))
    {
        fixture.openBarMenu();
    }
    else
    {
        QTest::mouseClick(fixture.topBar()->getTabListButton(), Qt::LeftButton);
    }
    QPointer<pdf::PDFOpenTabsMenu> menu = fixture.menu();
    QVERIFY(menu && menu->isVisible());
    if (pdf::PDFOpenTabsMenu* goTo = fixture.window->getTabMenu()->getGoToMenu())
    {
        menu->setActiveAction(goTo->menuAction());
        QTest::keyClick(menu.data(), Qt::Key_Right);
        QTRY_VERIFY(goTo->isVisible());
    }

    if (end == QStringLiteral("window closed"))
    {
        QVERIFY(fixture.window->close());
        TabsFixture::settle();
        QVERIFY(!menu);
    }
    else if (end == QStringLiteral("window deleted"))
    {
        AppDocumentFixture::deleteNow(fixture.window.data());
        TabsFixture::settle();
        QVERIFY(!menu);
        QVERIFY(!QApplication::activePopupWidget());
    }
    else if (end == QStringLiteral("menu deleted"))
    {
        AppDocumentFixture::deleteNow(menu.data());
        TabsFixture::settle();
        QVERIFY(fixture.openMenu(tab));
        QVERIFY(fixture.choose(Row::Close));
        QCOMPARE(fixture.names(), QStringList({ "Home" }));
    }
    else if (end == QStringLiteral("tab bar deleted"))
    {
        AppDocumentFixture::deleteNow(fixture.tabBar());
        menu->close();
        TabsFixture::settle();
        QVERIFY(!menu);
        fixture.window->getTabMenu()->showTabList();
        fixture.window->getTabMenu()->showBarMenu(QPoint(10, 10), false);
        fixture.window->reopenClosedTab();
        fixture.window->requestCloseTabs(TabSet::All, nullptr);
        TabsFixture::settle();
        QVERIFY(fixture.window);
    }
    else if (end == QStringLiteral("language"))
    {
        // The menu has the texts of the former language: it closes, the next one has the new ones
        QEvent languageChange(QEvent::LanguageChange);
        QApplication::sendEvent(fixture.window.data(), &languageChange);
        TabsFixture::settle();
        QVERIFY(!menu);
        QVERIFY(!fixture.topBar()->getTabListButton()->isExternalPressed());
        QVERIFY(!fixture.tabBar()->isTabMenuOpen(1));
    }
    else if (end == QStringLiteral("theme"))
    {
        const QImage light = menu->grab().toImage();
        pdf::PDFThemeManager::getInstance()->setScheme(pdf::PDFThemeColors::Scheme::Dark);
        TabsFixture::settle();
        QVERIFY(menu && menu->isVisible());
        const QPoint probe = menu->rect().marginsRemoved(menu->contentsMargins()).topLeft() + QPoint(3, 40);
        const QColor dark = menu->grab().toImage().pixelColor(probe);
        QVERIFY(light.pixelColor(probe).lightness() > 200);
        QVERIFY(dark.lightness() < 80);
        menu->close();
    }
    else
    {
        // The row has been chosen, the window goes before its queued work
        const QList<QAction*> actions = menu->actions();
        for (QAction* action : actions)
        {
            if (action->isEnabled() && !action->isSeparator() && !action->menu())
            {
                action->trigger();
                break;
            }
        }
        AppDocumentFixture::deleteNow(fixture.window.data());
        TabsFixture::settle();
        QVERIFY(!menu);
    }
}

void AppTabsTest::pictures_data()
{
    QTest::addColumn<bool>("isDark");
    QTest::newRow("light") << false;
    QTest::newRow("dark") << true;
}

void AppTabsTest::pictures()
{
    // The windows of the design (tabs-menu-document 1949:35631 and the frames beside it) with PDF4QT_APP_SCREENSHOTS; no
    // color leaks from the palette and nothing of the menus is cut
    QFETCH(bool, isDark);
    const pdf::PDFThemeColors::Scheme scheme = isDark ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light;
    const QString theme = isDark ? QStringLiteral("dark") : QStringLiteral("light");
    TabsFixture fixture;

    // After the window: it applies the theme of the settings
    pdf::PDFThemeManager::getInstance()->setScheme(scheme);
    QVERIFY(fixture.registerOwnTabTool(QStringLiteral("pages.merge")));
    pdf::PDFAppDocumentTab* report = fixture.openFile(QStringLiteral("Project_Report.pdf"), 12);
    pdf::PDFAppDocumentTab* contract = fixture.openFile(QStringLiteral("Contract.pdf"));
    pdf::PDFAppDocumentTab* archived = fixture.openFile(QStringLiteral("Invoice.pdf"), 1, QStringLiteral("Archive"));
    pdf::PDFAppDocumentTab* invoice = fixture.openFile(QStringLiteral("Invoice.pdf"), 1, QStringLiteral("Invoices"));
    pdf::PDFAppDocumentTab* closed = fixture.openFile(QStringLiteral("Closed.pdf"));
    QVERIFY(report && contract && archived && invoice && closed && fixture.close(closed));
    pdf::PDFAppToolTab* merge = fixture.createToolTab(QStringLiteral("pages.merge"));
    QVERIFY(merge);
    fixture.window->showHelp();
    contract->getDocument()->setLocked(true);
    QVERIFY(TabsFixture::change(report) && TabsFixture::change(invoice));
    fixture.window->activateTab(report);
    TabsFixture::settle();

    const auto check = [&fixture, &theme, scheme](const QString& name)
    {
        TabsFixture::settle();
        fixture.screenshot(QStringLiteral("tabs-%1-%2").arg(name, theme));
        if (pdf::PDFThemeManager::getInstance()->getTheme().getScheme() != scheme)
        {
            return -1;
        }
        return fixture.menu() ? TabsFixture::countLeakPixels(TabsFixture::render(fixture.menu(), 1.0)) : 0;
    };

    pdf::PDFOpenTabsMenu* menu = fixture.openMenu(archived);
    QVERIFY(menu);

    // The width of the longest row with its keys (the design: 260)
    QVERIFY2(qAbs(menu->getPanelGeometry().width() - 260) <= 2, qPrintable(QString::number(menu->getPanelGeometry().width())));
    QCOMPARE(check(QStringLiteral("menu-document")), 0);
    pdf::PDFOpenTabsMenu* goTo = fixture.window->getTabMenu()->getGoToMenu();
    menu->setActiveAction(goTo->menuAction());
    QTest::keyClick(menu, Qt::Key_Right);
    QTRY_VERIFY(goTo->isVisible());
    QCOMPARE(check(QStringLiteral("menu-go-to")), 0);
    QCOMPARE(TabsFixture::countLeakPixels(TabsFixture::render(goTo, 1.0)), 0);
    fixture.window->getTabMenu()->closeMenu();
    TabsFixture::settle();

    QVERIFY(fixture.openBarMenu());
    QCOMPARE(check(QStringLiteral("menu-free-area")), 0);
    fixture.window->getTabMenu()->closeMenu();
    TabsFixture::settle();

    QCOMPARE(fixture.window->requestCloseTabs(TabSet::Others, contract), pdf::PDFAppLeaveResult::Pending);
    QCOMPARE(check(QStringLiteral("close-unsaved")), 0);
    QVERIFY(TabsFixture::answer(Choice::Cancel));

    for (const char* name : { "Annual_Report_2026.pdf", "Budget_2026.pdf", "Technical_Specification_of_the_Building_and_Drawings_Rev_12.pdf", "Handbook.pdf", "Price_List.pdf", "Order_1042.pdf" })
    {
        QVERIFY(fixture.openFile(QString::fromLatin1(name)));
    }
    fixture.window->activateTab(report);
    TabsFixture::settle();
    QTest::mouseClick(fixture.topBar()->getTabListButton(), Qt::LeftButton);
    QVERIFY(fixture.menu());
    QCOMPARE(fixture.menu()->getPanelGeometry().width(), 360);
    QCOMPARE(check(QStringLiteral("list")), 0);
}

QTEST_MAIN(AppTabsTest)

#include "tst_apptabstest.moc"
