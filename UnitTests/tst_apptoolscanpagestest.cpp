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

// The list of the scanned pages of Scan to PDF and the commands over them (package S4; GUI_overhaul/newapp_tools_scan.md
// 6.6, 7, QS.6, QS.7): what a command does to the pages, to the selection and to Undo, what is refused while the scanner
// works; the model, the selection by the mouse and the keys, the drag, the menu, the scroll position, the page in work,
// the screen reader, the order of the deletions. Most pages are made here without a scan (commitPages takes any page).

#include "apptoolowntabfixture.h"
#include "testscannerbackend.h"

#include "pdfappcontext.h"
#include "pdfappscanedits.h"
#include "pdfappscanlist.h"
#include "pdfappscanworkspace.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptooltab.h"
#include "pdfdeferreddeletion.h"
#include "pdfthememanager.h"
#include "pdfwidgetstyle.h"

#include <QAbstractItemModelTester>
#include <QAccessible>
#include <QApplication>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QIdentityProxyModel>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QtTest>

#include <memory>
#include <vector>

using Command = pdf::PDFAppScanEdits::Command;
using Phase = pdf::PDFAppScanWorkspace::Phase;
using Item = pdf::PDFAppScanPageItem;
using Ids = std::vector<quint64>;
using IdSet = std::set<quint64>;

Q_DECLARE_METATYPE(Ids)
Q_DECLARE_METATYPE(Qt::Key)

/// The workspace over the fake scanner without a shell, the commands and the list in a window of the size of the panel
class PagesFixture : public pdftest::AppDocumentFixture
{
public:
    explicit PagesFixture(int pageCount = 0) :
        scanner(TestScannerBackend::createStandard())
    {
        context->setScannerBackend(scanner);
        host = std::make_unique<QWidget>();
        workspace = new pdf::PDFAppScanWorkspace(context.get(), host.get());
        edits = new pdf::PDFAppScanEdits(workspace, host.get());
        if (pageCount > 0)
        {
            workspace->commitPages(createPages(pageCount), QStringLiteral("Test pages"));
        }
    }

    ~PagesFixture()
    {
        // The list first, as the shell does (its parts before its GUI)
        delete listWindow.data();
        host.reset();
    }

    /// A page without a file: the number is in its thumbnail and in its id (1000 + number)
    static Item createPage(int number, bool isBlank = false, pdf::PDFScannedPage::Color color = pdf::PDFScannedPage::Color::Color, double resolution = 300.0)
    {
        pdf::PDFScannedPage::Data data;
        data.pixelSize = QSize(2480, 3508);
        data.resolutionX = resolution;
        data.resolutionY = resolution;
        data.color = color;
        data.thumbnail = TestScannerBackend::createPicture(QSize(226, 320), isBlank ? 0 : (number - 1) % 9 + 1);
        data.isBlank = isBlank;
        Item item;
        item.id = quint64(1000 + number);
        item.page = pdf::PDFScannedPage(std::move(data));
        return item;
    }

    static std::vector<Item> createPages(int count, const std::set<int>& blankPages = { })
    {
        std::vector<Item> pages;
        for (int number = 1; number <= count; ++number)
        {
            pages.push_back(createPage(number, blankPages.contains(number)));
        }
        return pages;
    }

    /// The list in its own window, as wide as the content of the left panel (279)
    pdf::PDFAppScanPageList* showList(int height = 640)
    {
        listWindow = new QWidget();
        listWindow->resize(279 + 21, height);
        QVBoxLayout* layout = new QVBoxLayout(listWindow);
        layout->setContentsMargins(10, 14, 11, 12);
        list = new pdf::PDFAppScanPageList(workspace, edits, listWindow);
        layout->addWidget(list);
        listWindow->show();
        listWindow->activateWindow();
        if (!QTest::qWaitForWindowActive(listWindow))
        {
            return nullptr;
        }
        settle();
        if (list->getView()->isVisible())
        {
            list->getView()->setFocus();
        }
        settle();
        return list;
    }

    /// The numbers of the pages in their order (the ids without 1000)
    Ids order() const
    {
        Ids ids;
        for (const Item& item : workspace->getPages())
        {
            ids.push_back(item.id - 1000);
        }
        return ids;
    }

    /// The numbers of the selected pages
    Ids selected() const
    {
        Ids ids;
        for (const quint64 id : workspace->getSelectedPageIds())
        {
            ids.push_back(id - 1000);
        }
        return ids;
    }

    int current() const { return int(workspace->getCurrentPageId()) - 1000; }

    void select(int currentNumber, const Ids& numbers)
    {
        IdSet ids;
        for (const quint64 number : numbers)
        {
            ids.insert(1000 + number);
        }
        workspace->setSelection(quint64(1000 + currentNumber), ids);
    }

    pdf::PDFAppScanPageView* view() const { return list->getView(); }
    QRect tile(int row) const { return view()->visualRect(list->getModel()->index(row)); }

    void click(int row, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, modifiers, tile(row).center());
        settle();
    }

    void key(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QTest::keyClick(view(), key, modifiers);
        settle();
    }

    /// A move of the pressed left button (QTest::mouseMove has no button offscreen)
    void moveMouse(const QPoint& position, Qt::MouseButtons buttons = Qt::LeftButton)
    {
        QMouseEvent event(QEvent::MouseMove, QPointF(position), QPointF(view()->viewport()->mapToGlobal(position)), Qt::NoButton, buttons, Qt::NoModifier);
        QApplication::sendEvent(view()->viewport(), &event);
    }

    void pressMouse(const QPoint& position) { QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, position); }
    void releaseMouse(const QPoint& position)
    {
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, position);
        settle();
    }

    void drag(int fromRow, const QPoint& target)
    {
        pressMouse(tile(fromRow).center());
        moveMouse(tile(fromRow).center() + QPoint(QApplication::startDragDistance() + 1, 0));
        moveMouse(target);
        releaseMouse(target);
    }

    /// The scanner is ready with small pages of its feeder (437 x 620 pixels)
    bool startScanner()
    {
        workspace->start(pdf::PDFAppScanSettings());
        if (!pdftest::AppToolShellFixture::waitFor([this]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return false;
        }
        pdf::PDFAppScanSettings settings = workspace->getSettings();
        settings.source = pdf::PDFScanSource::Feeder;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace->setSettings(settings);
        return workspace->canScan();
    }

    std::shared_ptr<TestScannerBackend> scanner;
    std::unique_ptr<QWidget> host;                      ///< The parent of the workspace and of the commands
    QPointer<pdf::PDFAppScanWorkspace> workspace;
    QPointer<pdf::PDFAppScanEdits> edits;
    QPointer<QWidget> listWindow;
    QPointer<pdf::PDFAppScanPageList> list;
};

/// The model with the identity of the page as the text: QAbstractItemModelTester wants the texts of the neighbors of a
/// change to stay, but the numbers of the pages change with their places
class PageIdentityModel : public QIdentityProxyModel
{
public:
    using QIdentityProxyModel::QIdentityProxyModel;

    virtual QVariant data(const QModelIndex& index, int role) const override
    {
        const pdf::PDFAppScanPageModel* model = qobject_cast<const pdf::PDFAppScanPageModel*>(sourceModel());
        return role == Qt::DisplayRole ? QVariant(model->getPageId(index.row())) : QIdentityProxyModel::data(index, role);
    }
};

class AppToolScanPagesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void commandsWithoutPages();
    void turnPages();
    void removePages_data();
    void removePages();
    void removeBlankPages();
    void moveOnePlace_data();
    void moveOnePlace();
    void movePagesToTarget_data();
    void movePagesToTarget();
    void replacePage();
    void commandsWhileScanning();
    void commandsWhileShellRuns();
    void keysOfTheList();

    void modelFollowsPages_data();
    void modelFollowsPages();
    void pictureOfTurnedPage();
    void pictureOfUnequalResolutions();
    void textsOfPages();
    void summaryText();

    void emptyList();
    void selectionByMouse();
    void selectionByKeys();
    void clickBesidePagesKeepsCurrentPage();
    void selectionFromOutside();
    void commandKeys();
    void keysBeforeShortcuts();
    void dropTargets();
    void dragMovesSelection();
    void dragEndsWithoutMove();
    void dragScrollsAtEdge();
    void contextMenu();
    void removeBlankPagesButton();
    void commandShowsCurrentPage();
    void newPagesKeepScrollPosition();
    void pageInWork();
    void rightToLeft();
    void screenReader();
    void manyPages();
    void deletedBySlots();
    void deletionOrder();
    void keysInTheTool();
    void screenshots();
};

void AppToolScanPagesTest::initTestCase()
{
    QVERIFY2(pdf::PDFScannerBackendFactory::isRealBackendRefused(), "testscannerguard.cpp is not a part of this test");
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

// ------------------------------------------------------------------ the commands

void AppToolScanPagesTest::commandsWithoutPages()
{
    PagesFixture fixture;
    for (const Command command : { Command::TurnLeft, Command::TurnRight, Command::Replace, Command::Remove, Command::RemoveBlankPages, Command::MoveBackward, Command::MoveForward, Command::SelectAll })
    {
        QVERIFY(!fixture.edits->isEnabled(command));
        QCOMPARE(fixture.edits->getRefusalReason(command), QStringLiteral("Scan a page first"));
        QVERIFY(!fixture.edits->execute(command));
    }
    QVERIFY(!fixture.edits->movePages({ 1001 }, 0));
    QVERIFY(!fixture.workspace->canUndo());

    // The tool without a shell has no workspace
    pdf::PDFAppScanEdits edits(nullptr, nullptr);
    QVERIFY(!edits.isEnabled(Command::Remove));
    QVERIFY(!edits.execute(Command::SelectAll));
    QVERIFY(!edits.movePages({ 1001 }, 0));
    QCOMPARE(edits.getBlankPageCount(), 0);
}

void AppToolScanPagesTest::turnPages()
{
    PagesFixture fixture(3);
    fixture.select(2, { 2 });
    QVERIFY(fixture.edits->execute(Command::TurnRight));
    QCOMPARE(fixture.workspace->getPages()[0].turn, pdf::PageRotation::None);
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::Rotate90);
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Turn Page Right"));
    QCOMPARE(fixture.current(), 2);

    // Left twice: from right over none to left
    QVERIFY(fixture.edits->execute(Command::TurnLeft));
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Turn Page Left"));
    QVERIFY(fixture.edits->execute(Command::TurnLeft));
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::Rotate270);

    // More pages turn each from its own turn, one step together
    fixture.select(3, { 2, 3 });
    QVERIFY(fixture.edits->execute(Command::TurnRight));
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::None);
    QCOMPARE(fixture.workspace->getPages()[2].turn, pdf::PageRotation::Rotate90);
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Turn 2 Pages Right"));
    QCOMPARE(fixture.selected(), (Ids{ 2, 3 }));
    fixture.workspace->undo();
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::Rotate270);
    QCOMPARE(fixture.workspace->getPages()[2].turn, pdf::PageRotation::None);
    fixture.workspace->redo();
    QCOMPARE(fixture.workspace->getPages()[2].turn, pdf::PageRotation::Rotate90);
}

void AppToolScanPagesTest::removePages_data()
{
    QTest::addColumn<int>("current");
    QTest::addColumn<Ids>("selected");
    QTest::addColumn<Ids>("rest");
    QTest::addColumn<int>("newCurrent");
    QTest::addColumn<QString>("stepText");

    // The next page after the current one is shown; behind the last one the page before it
    QTest::newRow("middle") << 3 << Ids{ 3 } << Ids{ 1, 2, 4, 5 } << 4 << QStringLiteral("Remove Page");
    QTest::newRow("last") << 5 << Ids{ 5 } << Ids{ 1, 2, 3, 4 } << 4 << QStringLiteral("Remove Page");
    QTest::newRow("first") << 1 << Ids{ 1 } << Ids{ 2, 3, 4, 5 } << 2 << QStringLiteral("Remove Page");
    QTest::newRow("range") << 2 << Ids{ 2, 3, 4 } << Ids{ 1, 5 } << 5 << QStringLiteral("Remove 3 Pages");
    QTest::newRow("to the end") << 3 << Ids{ 3, 4, 5 } << Ids{ 1, 2 } << 2 << QStringLiteral("Remove 3 Pages");
    QTest::newRow("gaps") << 4 << Ids{ 2, 4, 5 } << Ids{ 1, 3 } << 3 << QStringLiteral("Remove 3 Pages");
    QTest::newRow("all") << 2 << Ids{ 1, 2, 3, 4, 5 } << Ids{ } << -1000 << QStringLiteral("Remove 5 Pages");
}

void AppToolScanPagesTest::removePages()
{
    QFETCH(int, current);
    QFETCH(Ids, selected);
    QFETCH(Ids, rest);
    QFETCH(int, newCurrent);
    QFETCH(QString, stepText);

    PagesFixture fixture(5);
    fixture.select(current, selected);
    std::vector<int> shownPages;
    connect(fixture.workspace, &pdf::PDFAppScanWorkspace::selectionChanged, fixture.workspace, [&fixture, &shownPages]() { shownPages.push_back(fixture.current()); });
    QVERIFY(fixture.edits->execute(Command::Remove));
    QCOMPARE(fixture.order(), rest);
    QCOMPARE(fixture.current(), newCurrent);
    QCOMPARE(fixture.selected(), rest.empty() ? Ids() : Ids{ quint64(newCurrent) });
    QCOMPARE(fixture.workspace->getUndoText(), stepText);

    // The canvas goes to the new page at once, never over the first one
    QCOMPARE(shownPages, std::vector<int>{ newCurrent });
    fixture.workspace->undo();
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4, 5 }));
}

void AppToolScanPagesTest::removeBlankPages()
{
    // QS.6: only by the command, never by itself; the current page stays, when it has something on it
    PagesFixture fixture;
    QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(6, { 2, 4, 6 }), QStringLiteral("Test pages")));
    QCOMPARE(fixture.edits->getBlankPageCount(), 3);
    fixture.select(3, { 3, 4 });
    QVERIFY(fixture.edits->execute(Command::RemoveBlankPages));
    QCOMPARE(fixture.order(), (Ids{ 1, 3, 5 }));
    QCOMPARE(fixture.current(), 3);
    QCOMPARE(fixture.selected(), (Ids{ 3 }));
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Remove Blank Pages"));
    QCOMPARE(fixture.edits->getBlankPageCount(), 0);
    QVERIFY(!fixture.edits->isEnabled(Command::RemoveBlankPages));
    QCOMPARE(fixture.edits->getRefusalReason(Command::RemoveBlankPages), QStringLiteral("No page is blank"));
    fixture.workspace->undo();
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4, 5, 6 }));

    fixture.select(4, { 4 });
    QVERIFY(fixture.edits->execute(Command::RemoveBlankPages));
    QCOMPARE(fixture.current(), 5);
}

void AppToolScanPagesTest::moveOnePlace_data()
{
    QTest::addColumn<bool>("isForward");
    QTest::addColumn<Ids>("selected");
    QTest::addColumn<Ids>("result");       // Empty = refused
    QTest::newRow("back") << false << Ids{ 3 } << Ids{ 1, 3, 2, 4, 5 };
    QTest::newRow("forward") << true << Ids{ 3 } << Ids{ 1, 2, 4, 3, 5 };
    QTest::newRow("block back") << false << Ids{ 3, 4 } << Ids{ 1, 3, 4, 2, 5 };
    QTest::newRow("block forward") << true << Ids{ 2, 3 } << Ids{ 1, 4, 2, 3, 5 };
    QTest::newRow("gap kept back") << false << Ids{ 2, 4 } << Ids{ 2, 1, 4, 3, 5 };
    QTest::newRow("gap kept forward") << true << Ids{ 2, 4 } << Ids{ 1, 3, 2, 5, 4 };
    QTest::newRow("one at the edge") << false << Ids{ 1, 3 } << Ids{ 1, 3, 2, 4, 5 };
    QTest::newRow("at the beginning") << false << Ids{ 1, 2 } << Ids{ };
    QTest::newRow("at the end") << true << Ids{ 4, 5 } << Ids{ };
    QTest::newRow("all") << true << Ids{ 1, 2, 3, 4, 5 } << Ids{ };
}

void AppToolScanPagesTest::moveOnePlace()
{
    QFETCH(bool, isForward);
    QFETCH(Ids, selected);
    QFETCH(Ids, result);

    PagesFixture fixture(5);
    const Command command = isForward ? Command::MoveForward : Command::MoveBackward;
    fixture.select(int(selected.front()), selected);
    QCOMPARE(fixture.edits->isEnabled(command), !result.empty());
    QCOMPARE(fixture.edits->execute(command), !result.empty());
    QCOMPARE(fixture.order(), result.empty() ? (Ids{ 1, 2, 3, 4, 5 }) : result);
    QCOMPARE(fixture.selected(), selected);
    if (!result.empty())
    {
        QCOMPARE(fixture.workspace->getUndoText(), selected.size() == 1 ? QStringLiteral("Move Page") : QStringLiteral("Move 2 Pages"));
    }
}

void AppToolScanPagesTest::movePagesToTarget_data()
{
    QTest::addColumn<Ids>("moved");
    QTest::addColumn<int>("target");
    QTest::addColumn<Ids>("result");
    QTest::newRow("to the beginning") << Ids{ 4 } << 0 << Ids{ 4, 1, 2, 3, 5 };
    QTest::newRow("to the end") << Ids{ 2 } << 5 << Ids{ 1, 3, 4, 5, 2 };
    QTest::newRow("forward") << Ids{ 1 } << 3 << Ids{ 2, 3, 1, 4, 5 };
    QTest::newRow("gathered") << Ids{ 1, 3, 5 } << 2 << Ids{ 2, 1, 3, 5, 4 };
    QTest::newRow("gathered inside") << Ids{ 2, 5 } << 3 << Ids{ 1, 3, 2, 5, 4 };
    QTest::newRow("same place before") << Ids{ 3 } << 2 << Ids{ 1, 2, 3, 4, 5 };
    QTest::newRow("same place after") << Ids{ 3 } << 3 << Ids{ 1, 2, 3, 4, 5 };
}

void AppToolScanPagesTest::movePagesToTarget()
{
    QFETCH(Ids, moved);
    QFETCH(int, target);
    QFETCH(Ids, result);

    PagesFixture fixture(5);
    IdSet ids;
    for (const quint64 number : moved)
    {
        ids.insert(1000 + number);
    }
    ids.insert(9999);       // An unknown page is left out
    const bool isChanged = result != Ids{ 1, 2, 3, 4, 5 };
    QCOMPARE(fixture.edits->movePages(ids, target), isChanged);
    QCOMPARE(fixture.order(), result);

    // A drop at the same place makes no step
    QCOMPARE(fixture.workspace->getUndoText() == QStringLiteral("Test pages"), !isChanged);
}

void AppToolScanPagesTest::replacePage()
{
    // QS.7: the current page by a new scan; the step comes with the page
    PagesFixture fixture(3);
    fixture.select(2, { 2, 3 });
    QVERIFY(fixture.edits->execute(Command::TurnRight));
    QVERIFY(!fixture.edits->isEnabled(Command::Replace));
    QCOMPARE(fixture.edits->getRefusalReason(Command::Replace), QStringLiteral("The scanner is not ready"));
    QVERIFY(fixture.startScanner());
    QVERIFY(fixture.edits->isEnabled(Command::Replace));

    const pdf::PDFScannedPage oldPage = fixture.workspace->getPages()[1].page;
    quint64 replacedAtStart = 0;
    connect(fixture.workspace, &pdf::PDFAppScanWorkspace::stateChanged, fixture.workspace, [&]() { replacedAtStart = replacedAtStart != 0 ? replacedAtStart : fixture.edits->getReplacedPageId(); });
    fixture.scanner->holdPages();
    QVERIFY(fixture.edits->execute(Command::Replace));
    QCOMPARE(replacedAtStart, quint64(1002));
    QCOMPARE(fixture.edits->getReplacedPageId(), quint64(1002));
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Turn 2 Pages Right"));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    QCOMPARE(fixture.edits->getReplacedPageId(), quint64(0));
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3 }));
    QVERIFY(!fixture.workspace->getPages()[1].page.isSame(oldPage));
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::None);
    QCOMPARE(fixture.workspace->getPages()[2].turn, pdf::PageRotation::Rotate90);
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Replace Page"));

    // A scan of more pages after it replaces nothing
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    QCOMPARE(fixture.edits->getReplacedPageId(), quint64(0));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanPagesTest::commandsWhileScanning()
{
    PagesFixture fixture(4);
    QVERIFY(fixture.startScanner());
    fixture.select(2, { 2 });
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    for (const Command command : { Command::TurnLeft, Command::TurnRight, Command::Replace, Command::Remove, Command::RemoveBlankPages, Command::MoveBackward, Command::MoveForward })
    {
        QCOMPARE(fixture.edits->getRefusalReason(command), QStringLiteral("The scanner is working"));
        QVERIFY(!fixture.edits->execute(command));
    }
    QVERIFY(!fixture.edits->movePages({ 1001 }, 4));
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4 }));

    // The selection works
    QVERIFY(fixture.edits->execute(Command::SelectAll));
    QCOMPARE(fixture.selected(), (Ids{ 1, 2, 3, 4 }));
    QCOMPARE(fixture.current(), 2);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    QVERIFY(fixture.edits->isEnabled(Command::TurnLeft));
}

void AppToolScanPagesTest::commandsWhileShellRuns()
{
    // The PDF is made or its result is decided
    PagesFixture fixture(3);
    fixture.workspace->setEditing(false);
    QVERIFY(!fixture.edits->getRefusalReason(Command::Remove).isEmpty());
    QVERIFY(!fixture.edits->execute(Command::Remove));
    QVERIFY(!fixture.edits->movePages({ 1001 }, 3));
    QVERIFY(fixture.edits->execute(Command::SelectAll));
    fixture.workspace->setEditing(true);
    QVERIFY(fixture.edits->execute(Command::Remove));
    QCOMPARE(fixture.order(), Ids());
}

void AppToolScanPagesTest::keysOfTheList()
{
    // The dialog Keyboard shortcuts and the handler read this one group
    PagesFixture fixture(2);
    std::vector<pdf::PDFAppToolKeyGroup> groups = fixture.edits->getKeyGroups();
    QCOMPARE(groups.size(), size_t(1));
    QCOMPARE(groups.front().place, pdf::PDFAppToolKeyGroup::Place::Part);
    const std::vector<std::pair<QKeySequence, int>> expected = {
        { QKeySequence(Qt::Key_Delete), int(Command::Remove) },
        { QKeySequence(Qt::Key_Backspace), int(Command::Remove) },
        { QKeySequence(Qt::CTRL | Qt::Key_A), int(Command::SelectAll) },
        { QKeySequence(Qt::ALT | Qt::Key_Left), int(Command::MoveBackward) },
        { QKeySequence(Qt::ALT | Qt::Key_Up), int(Command::MoveBackward) },
        { QKeySequence(Qt::ALT | Qt::Key_Right), int(Command::MoveForward) },
        { QKeySequence(Qt::ALT | Qt::Key_Down), int(Command::MoveForward) },
        { QKeySequence(Qt::SHIFT | Qt::Key_F4), int(Command::TurnLeft) },
        { QKeySequence(Qt::Key_F4), int(Command::TurnRight) },
        { QKeySequence(Qt::Key_Home), -1 },
        { QKeySequence(Qt::Key_End), -1 },
        { QKeySequence(Qt::SHIFT | Qt::Key_Down), -1 },
        { QKeySequence(Qt::CTRL | Qt::Key_Space), -1 },
    };
    for (const auto& [sequence, id] : expected)
    {
        const pdf::PDFAppToolKey* key = groups.front().findKey(sequence);
        QVERIFY2(key, qPrintable(sequence.toString()));
        QCOMPARE(key->id, id);
    }

    // The first page is selected: it cannot go back, the reason is in the list
    QVERIFY(groups.front().findKey(QKeySequence(Qt::Key_Delete))->isAvailable);
    QVERIFY(!groups.front().findKey(QKeySequence(Qt::ALT | Qt::Key_Left))->isAvailable);
    QCOMPARE(groups.front().findKey(QKeySequence(Qt::ALT | Qt::Key_Left))->reason, QStringLiteral("The selected pages are the first ones"));

    QVERIFY(fixture.edits->execute(Command::SelectAll));
    QVERIFY(fixture.edits->execute(Command::Remove));
    groups = fixture.edits->getKeyGroups();
    for (const pdf::PDFAppToolKey& key : groups.front().keys)
    {
        QVERIFY2(!key.isAvailable, qPrintable(key.title));
        QCOMPARE(key.reason, QStringLiteral("Scan a page first"));
    }
}

// ------------------------------------------------------------------ the model

void AppToolScanPagesTest::modelFollowsPages_data()
{
    QTest::addColumn<Ids>("before");
    QTest::addColumn<Ids>("after");
    QTest::newRow("append") << Ids{ 1, 2 } << Ids{ 1, 2, 3, 4 };
    QTest::newRow("insert") << Ids{ 1, 4, 6 } << Ids{ 1, 2, 3, 4, 5, 6 };
    QTest::newRow("remove") << Ids{ 1, 2, 3, 4, 5, 6 } << Ids{ 2, 5 };
    QTest::newRow("move") << Ids{ 1, 2, 3, 4, 5 } << Ids{ 4, 1, 5, 2, 3 };
    QTest::newRow("everything") << Ids{ 1, 2, 3, 4, 5 } << Ids{ 7, 5, 8, 2, 1, 9 };
    QTest::newRow("all gone") << Ids{ 1, 2, 3 } << Ids{ };
    QTest::newRow("others") << Ids{ 1, 2 } << Ids{ 3, 4, 5 };
}

void AppToolScanPagesTest::modelFollowsPages()
{
    // A page keeps its row for the view (selection, focus) whatever happens to the others; also with the page in work
    QFETCH(Ids, before);
    QFETCH(Ids, after);
    for (const bool hasWork : { false, true })
    {
        pdf::PDFAppScanPageModel model(nullptr);
        PageIdentityModel identityModel;
        identityModel.setSourceModel(&model);
        QAbstractItemModelTester tester(&identityModel, QAbstractItemModelTester::FailureReportingMode::QtTest);
        std::vector<Item> oldPages;
        std::vector<Item> newPages;
        for (const quint64 number : before)
        {
            oldPages.push_back(PagesFixture::createPage(int(number)));
        }
        for (const quint64 number : after)
        {
            newPages.push_back(PagesFixture::createPage(int(number)));
        }
        model.setPages(oldPages);
        model.setWork(hasWork, 0);
        QCOMPARE(model.rowCount(), int(before.size()) + (hasWork ? 1 : 0));
        std::map<quint64, QPersistentModelIndex> indexes;
        for (int row = 0; row < int(before.size()); ++row)
        {
            indexes[before[size_t(row)]] = QPersistentModelIndex(model.index(row));
        }
        const QPersistentModelIndex workIndex(hasWork ? model.index(int(before.size())) : QModelIndex());

        QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
        model.setPages(newPages);
        QCOMPARE(resetSpy.size(), 0);
        QCOMPARE(model.getPageCount(), int(after.size()));
        for (int row = 0; row < int(after.size()); ++row)
        {
            QCOMPARE(model.getPageId(row), 1000 + after[size_t(row)]);
            QCOMPARE(model.getRow(1000 + after[size_t(row)]), row);
            QCOMPARE(model.index(row).data().toString(), QString::number(row + 1));
        }
        for (const auto& [number, index] : indexes)
        {
            const auto it = std::find(after.cbegin(), after.cend(), number);
            QCOMPARE(index.isValid(), it != after.cend());
            if (index.isValid())
            {
                QCOMPARE(index.row(), int(it - after.cbegin()));
            }
        }
        if (hasWork)
        {
            QCOMPARE(workIndex.row(), int(after.size()));
            QCOMPARE(model.getPageId(workIndex.row()), quint64(0));
        }
    }
}

void AppToolScanPagesTest::pictureOfTurnedPage()
{
    // createPicture: red, green, blue, black in the corners top left, top right, bottom left, bottom right
    pdf::PDFAppScanPageModel model(nullptr);
    model.setPictureSize(QSize(108, 148), 1.0);
    struct Expected
    {
        pdf::PageRotation turn;
        QColor topLeft;
        QColor topRight;
        bool isLandscape;
    };
    const Expected expected[] = {
        { pdf::PageRotation::None, Qt::red, Qt::green, false },
        { pdf::PageRotation::Rotate90, Qt::blue, Qt::red, true },
        { pdf::PageRotation::Rotate180, Qt::black, Qt::blue, false },
        { pdf::PageRotation::Rotate270, Qt::green, Qt::black, true },
    };
    for (const Expected& item : expected)
    {
        Item page = PagesFixture::createPage(1);
        page.turn = item.turn;
        model.setPages({ page });
        const QImage picture = model.index(0).data(pdf::PDFComponentRoles::PixmapRole).value<QPixmap>().toImage();
        QCOMPARE(picture.width() > picture.height(), item.isLandscape);
        QCOMPARE(picture.pixelColor(4, 4), item.topLeft);
        QCOMPARE(picture.pixelColor(picture.width() - 5, 4), item.topRight);
        QVERIFY(picture.width() <= 108 && picture.height() <= 148);
    }

    // The pixels of the screen
    model.setPictureSize(QSize(108, 148), 2.0);
    model.setPages({ PagesFixture::createPage(1) });
    const QPixmap pixmap = model.index(0).data(pdf::PDFComponentRoles::PixmapRole).value<QPixmap>();
    QCOMPARE(pixmap.devicePixelRatio(), 2.0);
    QCOMPARE(pixmap.height(), 296);
}

void AppToolScanPagesTest::pictureOfUnequalResolutions()
{
    // 600 x 300 dpi: twice as many pixels in x as on the paper; the page is A4 and looks so
    pdf::PDFScannedPage::Data data;
    data.pixelSize = QSize(4960, 3508);
    data.resolutionX = 600.0;
    data.resolutionY = 300.0;
    data.thumbnail = TestScannerBackend::createPicture(QSize(320, 226), 1);
    Item item;
    item.id = 1;
    item.page = pdf::PDFScannedPage(std::move(data));
    pdf::PDFAppScanPageModel model(nullptr);
    model.setPictureSize(QSize(108, 148), 1.0);
    model.setPages({ item });
    const QSize size = model.index(0).data(pdf::PDFComponentRoles::PixmapRole).value<QPixmap>().size();
    QCOMPARE(size.height(), 148);
    QVERIFY(qAbs(size.width() - 148 * 210.0 / 297.0) <= 1.0);
}

void AppToolScanPagesTest::textsOfPages()
{
    pdf::PDFAppScanPageModel model(nullptr);
    std::vector<Item> pages = PagesFixture::createPages(12, { 3 });
    pages[4].turn = pdf::PageRotation::Rotate90;
    pages[5].turn = pdf::PageRotation::Rotate270;
    model.setPages(pages);
    QCOMPARE(model.index(0).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 1 of 12"));
    QCOMPARE(model.index(2).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 3 of 12, blank"));
    QCOMPARE(model.index(4).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 5 of 12, turned right"));
    QCOMPARE(model.index(5).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 6 of 12, turned left"));
    QCOMPARE(model.index(2).data(pdf::PDFAppScanPageModel::TagTextRole).toString(), QStringLiteral("Blank"));
    QCOMPARE(model.index(0).data(pdf::PDFAppScanPageModel::TagTextRole).toString(), QString());

    model.setWork(true, 0);
    QCOMPARE(model.index(12).data(Qt::AccessibleTextRole).toString(), QStringLiteral("Page 13 is being scanned"));
    QCOMPARE(model.index(12).data(pdf::PDFAppScanPageModel::TagTextRole).toString(), QStringLiteral("Scanning"));
    QCOMPARE(model.index(12).flags(), Qt::NoItemFlags);
    model.setWork(false, pages[2].id);
    QCOMPARE(model.rowCount(), 12);
    QVERIFY(model.index(2).data(pdf::PDFAppScanPageModel::WorkRole).toBool());
    QCOMPARE(model.index(2).data(pdf::PDFAppScanPageModel::TagTextRole).toString(), QStringLiteral("Scanning"));
    QVERIFY(!model.index(1).data(pdf::PDFAppScanPageModel::WorkRole).toBool());
}

void AppToolScanPagesTest::summaryText()
{
    using Color = pdf::PDFScannedPage::Color;
    using List = pdf::PDFAppScanPageList;
    QCOMPARE(List::getSummaryText({ }), QStringLiteral("Nothing scanned yet"));
    QCOMPARE(List::getSummaryText({ PagesFixture::createPage(1) }), QStringLiteral("1 page · 300 dpi, color"));
    QCOMPARE(List::getSummaryText(PagesFixture::createPages(10, { 2, 6, 8 })), QStringLiteral("10 pages, 3 blank · 300 dpi, color"));

    // A scanner of Windows gives its resolution in pixels per meter: 299.9994 dpi
    QCOMPARE(List::getSummaryText({ PagesFixture::createPage(1, false, Color::Grayscale, 299.9994) }), QStringLiteral("1 page · 300 dpi, grayscale"));

    // Batches of different settings: only what is true for every page
    QCOMPARE(List::getSummaryText({ PagesFixture::createPage(1), PagesFixture::createPage(2, false, Color::BlackAndWhite) }), QStringLiteral("2 pages · 300 dpi"));
    QCOMPARE(List::getSummaryText({ PagesFixture::createPage(1, false, Color::BlackAndWhite), PagesFixture::createPage(2, false, Color::BlackAndWhite, 600.0) }), QStringLiteral("2 pages · black and white"));
    QCOMPARE(List::getSummaryText({ PagesFixture::createPage(1), PagesFixture::createPage(2, false, Color::Grayscale, 600.0) }), QStringLiteral("2 pages"));
}

// ------------------------------------------------------------------ the list

void AppToolScanPagesTest::emptyList()
{
    // convert-scan: the texts only; a scan brings the grid
    PagesFixture fixture;
    pdf::PDFAppScanPageList* list = fixture.showList();
    QVERIFY(list);
    QCOMPARE(list->getHeader()->getTitleLabel()->text(), QStringLiteral("Scanned pages"));
    QCOMPARE(list->getHeader()->getSubtitleLabel()->text(), QStringLiteral("Nothing scanned yet"));
    QCOMPARE(list->getHint()->text(), QStringLiteral("Pages appear here as they come from the scanner."));
    QVERIFY(!list->getView()->isVisible());
    QVERIFY(!list->getRemoveBlankPagesButton()->isVisible());

    QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(3), QStringLiteral("Test pages")));
    PagesFixture::settle();
    QVERIFY(list->getView()->isVisible());
    QCOMPARE(list->getHeader()->getSubtitleLabel()->text(), QStringLiteral("3 pages · 300 dpi, color"));
    QCOMPARE(list->getHint()->text(), QStringLiteral("Scan More adds pages after the last one. Select a page and press Delete to remove it."));

    // convert-scan-scanned: tiles 124 x 183 in two columns 8 apart, the lines 6 apart, the hint 10 below the last one
    // (the panel begins the list at 10, the first tile at 12)
    QCOMPARE(fixture.view()->viewport()->mapTo(list, fixture.tile(0).topLeft()).x(), 2);
    QCOMPARE(fixture.tile(0).size(), QSize(124, 183));
    QCOMPARE(fixture.tile(1).topLeft() - fixture.tile(0).topLeft(), QPoint(132, 0));
    QCOMPARE(fixture.tile(2).topLeft() - fixture.tile(0).topLeft(), QPoint(0, 189));
    QCOMPARE(fixture.view()->verticalScrollBar()->maximum(), 0);
    const int tileBottom = fixture.view()->viewport()->mapTo(list, fixture.tile(2).bottomLeft()).y() + 1;
    QCOMPARE(list->getHint()->y() - tileBottom, 10);
}

void AppToolScanPagesTest::selectionByMouse()
{
    PagesFixture fixture(6);
    QVERIFY(fixture.showList());
    fixture.click(2);
    QCOMPARE(fixture.current(), 3);
    QCOMPARE(fixture.selected(), (Ids{ 3 }));

    // Ctrl adds a page and shows it, Shift the range from the last click
    fixture.click(4, Qt::ControlModifier);
    QCOMPARE(fixture.current(), 5);
    QCOMPARE(fixture.selected(), (Ids{ 3, 5 }));
    fixture.click(1);
    fixture.click(4, Qt::ShiftModifier);
    QCOMPARE(fixture.current(), 5);
    QCOMPARE(fixture.selected(), (Ids{ 2, 3, 4, 5 }));

    // Ctrl on the current page takes it out: the next selected page is shown, the last one the one before it
    fixture.click(2, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 2, 4, 5 }));
    QCOMPARE(fixture.current(), 5);
    fixture.click(4, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 2, 4 }));
    QCOMPARE(fixture.current(), 4);

    // A click on a page of the selection selects it alone (at the release: the press may begin a drag)
    fixture.pressMouse(fixture.tile(1).center());
    QCOMPARE(fixture.selected(), (Ids{ 2, 4 }));
    fixture.releaseMouse(fixture.tile(1).center());
    QCOMPARE(fixture.selected(), (Ids{ 2 }));
    QCOMPARE(fixture.current(), 2);
}

void AppToolScanPagesTest::selectionByKeys()
{
    // Two columns: 1 2 / 3 4 / 5 6 / 7
    PagesFixture fixture(7);
    QVERIFY(fixture.showList());
    QCOMPARE(fixture.current(), 1);
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.selected(), (Ids{ 2 }));

    // Right goes on over the end of the line, Left back
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.selected(), (Ids{ 3 }));
    fixture.key(Qt::Key_Left);
    QCOMPARE(fixture.current(), 2);
    fixture.key(Qt::Key_Down);
    QCOMPARE(fixture.selected(), (Ids{ 4 }));
    fixture.key(Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(fixture.selected(), (Ids{ 4, 5, 6 }));
    QCOMPARE(fixture.current(), 6);
    fixture.key(Qt::Key_Up, Qt::ShiftModifier);
    QCOMPARE(fixture.selected(), (Ids{ 4 }));
    fixture.key(Qt::Key_End);
    QCOMPARE(fixture.selected(), (Ids{ 7 }));
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.selected(), (Ids{ 7 }));
    fixture.key(Qt::Key_Home, Qt::ShiftModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1, 2, 3, 4, 5, 6, 7 }));
    QCOMPARE(fixture.current(), 1);
    fixture.key(Qt::Key_Home);
    QCOMPARE(fixture.selected(), (Ids{ 1 }));
    fixture.key(Qt::Key_Left);
    QCOMPARE(fixture.selected(), (Ids{ 1 }));

    // Ctrl moves only the focus: the canvas keeps its page until Ctrl + Space takes the other one
    fixture.key(Qt::Key_Right, Qt::ControlModifier);
    fixture.key(Qt::Key_Right, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1 }));
    QCOMPARE(fixture.current(), 1);
    QCOMPARE(fixture.view()->currentIndex().row(), 2);
    fixture.key(Qt::Key_Space, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1, 3 }));
    QCOMPARE(fixture.current(), 3);
    fixture.key(Qt::Key_Space, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1 }));
    QCOMPARE(fixture.current(), 1);
    QCOMPARE(fixture.view()->currentIndex().row(), 2);

    fixture.key(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1, 2, 3, 4, 5, 6, 7 }));
    QCOMPARE(fixture.current(), 1);
}

void AppToolScanPagesTest::clickBesidePagesKeepsCurrentPage()
{
    // There is always a current page (the canvas shows it) and it is selected
    PagesFixture fixture(3);
    QVERIFY(fixture.showList());
    fixture.select(2, { 2, 3 });
    QTest::mouseClick(fixture.view()->viewport(), Qt::LeftButton, Qt::NoModifier, fixture.tile(1).center() + QPoint(0, 189));
    PagesFixture::settle();
    QCOMPARE(fixture.current(), 2);
    QCOMPARE(fixture.selected(), (Ids{ 2 }));
    QCOMPARE(fixture.view()->getSelectedRows(), std::vector<int>{ 1 });

    // Ctrl on the only selected page
    fixture.click(1, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 2 }));
    QCOMPARE(fixture.view()->getSelectedRows(), std::vector<int>{ 1 });
}

void AppToolScanPagesTest::selectionFromOutside()
{
    // Another part changes the selection: the list shows it with the focus on the current page
    PagesFixture fixture(5);
    QVERIFY(fixture.showList());
    QCOMPARE(fixture.view()->getSelectedRows(), std::vector<int>{ 0 });
    fixture.select(4, { 2, 4 });
    QCOMPARE(fixture.view()->getSelectedRows(), (std::vector<int>{ 1, 3 }));
    QCOMPARE(fixture.view()->currentIndex().row(), 3);
    PagesFixture::settle();
    QCOMPARE(fixture.current(), 4);
    QCOMPARE(fixture.selected(), (Ids{ 2, 4 }));

    // Another current page of the same selection
    fixture.select(2, { 2, 4 });
    QCOMPARE(fixture.view()->currentIndex().row(), 1);
    QCOMPARE(fixture.view()->getSelectedRows(), (std::vector<int>{ 1, 3 }));

    // Undo of the list of the pages
    fixture.workspace->undo();
    PagesFixture::settle();
    QCOMPARE(fixture.list->getModel()->rowCount(), 0);
    fixture.workspace->redo();
    PagesFixture::settle();
    QCOMPARE(fixture.current(), 1);
    QCOMPARE(fixture.view()->getSelectedRows(), std::vector<int>{ 0 });
}

void AppToolScanPagesTest::commandKeys()
{
    PagesFixture fixture(5);
    QVERIFY(fixture.showList());
    fixture.click(1);
    fixture.key(Qt::Key_F4);
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::Rotate90);
    fixture.key(Qt::Key_F4, Qt::ShiftModifier);
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::None);
    fixture.key(Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(fixture.order(), (Ids{ 1, 3, 2, 4, 5 }));
    fixture.key(Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(fixture.order(), (Ids{ 1, 3, 4, 2, 5 }));
    fixture.key(Qt::Key_Left, Qt::AltModifier);
    fixture.key(Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4, 5 }));
    QCOMPARE(fixture.selected(), (Ids{ 2 }));

    // The keys go on from the page, which was moved
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.current(), 3);
    fixture.key(Qt::Key_Delete);
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 4, 5 }));
    QCOMPARE(fixture.current(), 4);
    fixture.key(Qt::Key_Backspace);
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 5 }));
    fixture.key(Qt::Key_Left);
    QCOMPARE(fixture.current(), 2);
    QVERIFY(fixture.view()->hasFocus());

    // While the PDF is made the key does nothing and nobody else gets it
    fixture.workspace->setEditing(false);
    fixture.key(Qt::Key_Delete);
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 5 }));
}

void AppToolScanPagesTest::keysBeforeShortcuts()
{
    // Alt + Left is Back of the window, Delete a command of the document: in the list the keys are of the list
    PagesFixture fixture(3);
    QVERIFY(fixture.showList());
    for (const pdf::PDFAppToolKeyGroup& group : fixture.edits->getKeyGroups())
    {
        for (const pdf::PDFAppToolKey& key : group.keys)
        {
            for (const QKeySequence& sequence : key.sequences)
            {
                const QKeyCombination combination = sequence[0];
                QKeyEvent event(QEvent::ShortcutOverride, combination.key(), combination.keyboardModifiers());
                event.ignore();
                QApplication::sendEvent(fixture.view(), &event);
                QVERIFY2(event.isAccepted(), qPrintable(sequence.toString()));
            }
        }
    }
    QKeyEvent saveEvent(QEvent::ShortcutOverride, Qt::Key_S, Qt::ControlModifier);
    saveEvent.ignore();
    QApplication::sendEvent(fixture.view(), &saveEvent);
    QVERIFY(!saveEvent.isAccepted());
}

void AppToolScanPagesTest::dropTargets()
{
    // Two columns: 1 2 / 3 4 / 5; the leading half of a tile is the place before it, the other half the one after it
    PagesFixture fixture(5);
    QVERIFY(fixture.showList());
    const pdf::PDFAppScanPageView* view = fixture.view();
    const QRect first = fixture.tile(0);
    const QRect second = fixture.tile(1);
    const QRect third = fixture.tile(2);
    const QRect last = fixture.tile(4);
    QCOMPARE(view->getDropTarget(QPoint(first.left() + 5, first.center().y())).row, 0);
    QCOMPARE(view->getDropTarget(QPoint(first.right() - 5, first.center().y())).row, 1);
    QCOMPARE(view->getDropTarget(QPoint(second.left() + 5, first.center().y())).row, 1);
    QCOMPARE(view->getDropTarget(QPoint(second.right() - 5, first.center().y())).row, 2);
    QCOMPARE(view->getDropTarget(QPoint(third.left() + 5, third.center().y())).row, 2);
    QCOMPARE(view->getDropTarget(QPoint(last.right() - 5, last.center().y())).row, 5);
    QCOMPARE(view->getDropTarget(QPoint(second.center().x(), last.center().y())).row, 5);
    QCOMPARE(view->getDropTarget(QPoint(first.left() + 5, last.bottom() + 60)).row, 5);
    QCOMPARE(view->getDropTarget(QPoint(first.left() + 5, -20)).row, 0);

    // The line stands in the gap of the tiles, at the end of a line on the line of the pointer
    const QRect gapLine = view->getDropTarget(QPoint(second.left() + 5, first.center().y())).line;
    QVERIFY(gapLine.left() > first.right() && gapLine.right() < second.left());
    QCOMPARE(gapLine.height(), first.height());
    const QRect endLine = view->getDropTarget(QPoint(second.right() - 5, first.center().y())).line;
    QCOMPARE(endLine.top(), first.top());
    QVERIFY(endLine.left() > second.right() && endLine.right() < view->viewport()->width());
    const QRect startLine = view->getDropTarget(QPoint(third.left() + 5, third.center().y())).line;
    QCOMPARE(startLine.top(), third.top());
    QVERIFY(startLine.left() >= 0);
}

void AppToolScanPagesTest::dragMovesSelection()
{
    PagesFixture fixture(6);
    QVERIFY(fixture.showList());

    // The page under the pointer, not selected before
    fixture.drag(4, fixture.tile(0).center() - QPoint(40, 0));
    QCOMPARE(fixture.order(), (Ids{ 5, 1, 2, 3, 4, 6 }));
    QCOMPARE(fixture.selected(), (Ids{ 5 }));
    QCOMPARE(fixture.current(), 5);
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Move Page"));

    // More selected pages go together and stay selected
    fixture.click(1);
    fixture.click(3, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1, 3 }));
    fixture.pressMouse(fixture.tile(3).center());
    fixture.moveMouse(fixture.tile(3).center() + QPoint(QApplication::startDragDistance() + 1, 0));
    QVERIFY(fixture.view()->isToolDragActive());
    const QPoint target = fixture.tile(5).center() + QPoint(40, 0);
    fixture.moveMouse(target);

    // The line at the target is drawn
    const QRect line = fixture.view()->getDropTarget(target).line;
    const QImage picture = fixture.view()->viewport()->grab().toImage();
    QCOMPARE(picture.pixelColor(line.center()).rgb(), pdf::PDFThemeManager::getInstance()->getColor(pdf::PDFThemeColors::BgAccent).rgb());
    fixture.releaseMouse(target);
    QVERIFY(!fixture.view()->isToolDragActive());
    QCOMPARE(fixture.order(), (Ids{ 5, 2, 4, 6, 1, 3 }));
    QCOMPARE(fixture.selected(), (Ids{ 1, 3 }));
    QCOMPARE(fixture.workspace->getUndoText(), QStringLiteral("Move 2 Pages"));
}

void AppToolScanPagesTest::dragEndsWithoutMove()
{
    PagesFixture fixture(4);
    QVERIFY(fixture.showList());
    const Ids order = fixture.order();
    const QPoint target = fixture.tile(3).center() + QPoint(40, 0);

    // Esc (the shell cancels the drag source)
    fixture.pressMouse(fixture.tile(0).center());
    fixture.moveMouse(target);
    QVERIFY(fixture.view()->isToolDragActive());
    QCOMPARE(pdf::IPDFAppToolDragSource::findActive(fixture.listWindow), static_cast<pdf::IPDFAppToolDragSource*>(fixture.view()));
    fixture.view()->cancelToolDrag();
    QVERIFY(!fixture.view()->isToolDragActive());
    fixture.releaseMouse(target);
    QCOMPARE(fixture.order(), order);

    // The release was lost: the next move has no button
    fixture.pressMouse(fixture.tile(0).center());
    fixture.moveMouse(target);
    fixture.moveMouse(target, Qt::NoButton);
    QVERIFY(!fixture.view()->isToolDragActive());
    fixture.releaseMouse(target);
    QCOMPARE(fixture.order(), order);

    // The pages change under the drag (another part, a page of a scan)
    fixture.pressMouse(fixture.tile(0).center());
    fixture.moveMouse(target);
    QVERIFY(fixture.edits->execute(Command::TurnRight));
    QVERIFY(!fixture.view()->isToolDragActive());
    fixture.releaseMouse(target);
    QCOMPARE(fixture.order(), order);

    // Nothing to move while the PDF is made
    fixture.workspace->setEditing(false);
    fixture.pressMouse(fixture.tile(0).center());
    fixture.moveMouse(target);
    QVERIFY(!fixture.view()->isToolDragActive());
    fixture.releaseMouse(target);
    QCOMPARE(fixture.order(), order);
    fixture.workspace->setEditing(true);

    // A shorter move than a drag is a click
    fixture.pressMouse(fixture.tile(1).center());
    fixture.moveMouse(fixture.tile(1).center() + QPoint(1, 1));
    QVERIFY(!fixture.view()->isToolDragActive());
    fixture.releaseMouse(fixture.tile(1).center() + QPoint(1, 1));
    QCOMPARE(fixture.current(), 2);
    QCOMPARE(fixture.order(), order);
}

void AppToolScanPagesTest::dragScrollsAtEdge()
{
    // The pointer stays at the lower edge: the list goes on to its end and the page goes there
    PagesFixture fixture(20);
    QVERIFY(fixture.showList());
    QScrollBar* bar = fixture.view()->verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    const QPoint edge(fixture.tile(0).center().x() - 40, fixture.view()->viewport()->height() - 5);
    fixture.pressMouse(fixture.tile(0).center());
    fixture.moveMouse(edge);
    QTRY_COMPARE(bar->value(), bar->maximum());

    // In the middle it stands
    fixture.moveMouse(QPoint(edge.x(), fixture.view()->viewport()->height() / 2));
    const int value = bar->value();
    QTest::qWait(4 * pdf::PDFAppScanPageView::AUTO_SCROLL_INTERVAL);
    QCOMPARE(bar->value(), value);
    fixture.moveMouse(QPoint(edge.x(), 5));
    QTRY_VERIFY(bar->value() < value);
    fixture.moveMouse(edge);
    QTRY_COMPARE(bar->value(), bar->maximum());
    fixture.releaseMouse(QPoint(fixture.tile(19).right() - 5, fixture.tile(19).center().y()));
    QCOMPARE(fixture.order().back(), quint64(1));
    QVERIFY(fixture.view()->viewport()->rect().contains(fixture.tile(19)));
}

void AppToolScanPagesTest::contextMenu()
{
    PagesFixture fixture;
    QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(4, { 3 }), QStringLiteral("Test pages")));
    QVERIFY(fixture.showList());
    fixture.select(1, { 1, 2 });

    // The right button on a page of the selection keeps it, the page under the pointer is the current one
    const auto openMenu = [&fixture](int row) -> QMenu*
    {
        const QPoint position = fixture.tile(row).center();
        QTest::mouseClick(fixture.view()->viewport(), Qt::RightButton, Qt::NoModifier, position);
        QContextMenuEvent event(QContextMenuEvent::Mouse, position, fixture.view()->viewport()->mapToGlobal(position));
        QApplication::sendEvent(fixture.view()->viewport(), &event);
        PagesFixture::settle();
        return qobject_cast<QMenu*>(QApplication::activePopupWidget());
    };
    QPointer<QMenu> menu = openMenu(1);
    QVERIFY(menu);
    QCOMPARE(fixture.selected(), (Ids{ 1, 2 }));
    QCOMPARE(fixture.current(), 2);
    const auto findAction = [&menu](const char* name) { return menu->findChild<QAction*>(QLatin1String(name)); };
    QCOMPARE(findAction("scanPagesTurnRight")->text(), QStringLiteral("Turn Right"));
    QCOMPARE(findAction("scanPagesTurnRight")->shortcut(), QKeySequence(Qt::Key_F4));
    QCOMPARE(findAction("scanPagesRemoveBlank")->text(), QStringLiteral("Remove Blank Pages (1)"));
    QVERIFY(findAction("scanPagesRemove")->isEnabled());
    QVERIFY(!findAction("scanPagesMoveBackward")->isEnabled());
    QVERIFY(findAction("scanPagesMoveForward")->isEnabled());

    // No scanner is ready
    QVERIFY(!findAction("scanPagesReplace")->isEnabled());
    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(findAction("scanPagesTurnRight")).center());
    PagesFixture::settle();
    QVERIFY(!menu);
    QCOMPARE(fixture.workspace->getPages()[0].turn, pdf::PageRotation::Rotate90);
    QCOMPARE(fixture.workspace->getPages()[1].turn, pdf::PageRotation::Rotate90);
    QCOMPARE(fixture.workspace->getPages()[2].turn, pdf::PageRotation::None);

    // A page outside of the selection is selected
    menu = openMenu(2);
    QVERIFY(menu);
    QCOMPARE(fixture.selected(), (Ids{ 3 }));

    // The pages may not be changed any more, when the item is chosen
    fixture.workspace->setEditing(false);
    findAction("scanPagesRemove")->trigger();
    menu->close();
    PagesFixture::settle();
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4 }));
    fixture.workspace->setEditing(true);

    // The key of the menu: at the page with the focus
    QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(0, 0), QPoint(0, 0));
    QApplication::sendEvent(fixture.view(), &event);
    PagesFixture::settle();
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    QVERIFY(menu);
    const QRect tile(fixture.view()->viewport()->mapToGlobal(fixture.tile(2).topLeft()), fixture.tile(2).size());
    QVERIFY(tile.contains(menu->geometry().topLeft()) || tile.contains(menu->geometry().bottomLeft()));
    menu->close();
    PagesFixture::settle();
}

void AppToolScanPagesTest::removeBlankPagesButton()
{
    // convert-scan-blank-pages (QS.6): offered with the number, only while there is one
    PagesFixture fixture;
    QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(10, { 2, 6, 8 }), QStringLiteral("Test pages")));
    pdf::PDFAppScanPageList* list = fixture.showList();
    QVERIFY(list);
    QPushButton* button = list->getRemoveBlankPagesButton();
    QVERIFY(button->isVisible());
    QCOMPARE(button->text(), QStringLiteral("Remove Blank Pages (3)"));

    // The badge stands in the middle of the page
    const QRectF tag = list->getDelegate()->getTagRect(QRectF(fixture.tile(1)), list->getModel()->index(1));
    QVERIFY(qAbs(tag.center().x() - fixture.tile(1).center().x()) <= 1.5);
    QVERIFY(QRectF(fixture.tile(1)).contains(tag));
    QVERIFY(list->getDelegate()->getTagRect(QRectF(fixture.tile(0)), list->getModel()->index(0)).isEmpty());

    fixture.workspace->setEditing(false);
    QVERIFY(button->isVisible());
    QVERIFY(!button->isEnabled());
    fixture.workspace->setEditing(true);
    button->setFocus();
    QTest::mouseClick(button, Qt::LeftButton);
    PagesFixture::settle();
    QCOMPARE(fixture.order(), (Ids{ 1, 3, 4, 5, 7, 9, 10 }));
    QVERIFY(!button->isVisible());

    // The keyboard stays in the list
    QVERIFY(fixture.view()->hasFocus());
    fixture.workspace->undo();
    QVERIFY(button->isVisible());
}

void AppToolScanPagesTest::commandShowsCurrentPage()
{
    // The bar above the page (another part) and Undo act on the current page, which may be out of the view
    PagesFixture fixture(40);
    QVERIFY(fixture.showList());
    QScrollBar* bar = fixture.view()->verticalScrollBar();
    const auto isCurrentShown = [&fixture]()
    {
        const int row = fixture.workspace->getPageIndex(fixture.workspace->getCurrentPageId());
        return fixture.view()->viewport()->rect().contains(fixture.tile(row));
    };
    fixture.select(30, { 30 });
    PagesFixture::settle();
    QVERIFY(isCurrentShown());
    bar->setValue(0);
    QVERIFY(!isCurrentShown());
    QVERIFY(fixture.edits->execute(Command::TurnLeft));
    PagesFixture::settle();
    QVERIFY(isCurrentShown());
    bar->setValue(0);
    fixture.workspace->undo();
    PagesFixture::settle();
    QVERIFY(isCurrentShown());

    // A step to another place of the list
    QVERIFY(fixture.edits->movePages({ 1030 }, 0));
    PagesFixture::settle();
    QVERIFY(isCurrentShown());
    QCOMPARE(bar->value(), 0);
    fixture.workspace->undo();
    PagesFixture::settle();
    QVERIFY(isCurrentShown());

    // The view stays, when the page is seen already
    const int value = bar->value();
    QVERIFY(fixture.edits->execute(Command::TurnRight));
    PagesFixture::settle();
    QCOMPARE(bar->value(), value);
}

void AppToolScanPagesTest::newPagesKeepScrollPosition()
{
    // Eleven pages, two of a scan come one by one
    PagesFixture fixture(11);
    QVERIFY(fixture.startScanner());
    QVERIFY(fixture.showList());
    QScrollBar* bar = fixture.view()->verticalScrollBar();
    const auto isEndShown = [&fixture]() { return fixture.view()->viewport()->rect().contains(fixture.tile(fixture.list->getModel()->rowCount() - 1)); };

    // The user looks at the beginning: nothing moves, though the first new page becomes the current one
    bar->setValue(40);
    fixture.scanner->setFeederSheetCount(5);
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    PagesFixture::settle();
    QCOMPARE(bar->value(), 40);
    fixture.scanner->letPages(1);
    QTRY_COMPARE(fixture.workspace->getPages().size(), size_t(12));
    PagesFixture::settle();
    QCOMPARE(fixture.workspace->getCurrentPageId(), fixture.workspace->getPages().back().id);
    QCOMPARE(bar->value(), 40);

    // At the end the list goes on with the pages
    bar->setValue(bar->maximum());
    fixture.scanner->letPages(1);
    QTRY_COMPARE(fixture.workspace->getPages().size(), size_t(13));
    PagesFixture::settle();
    QVERIFY(isEndShown());
    fixture.scanner->letPages(2);
    QTRY_COMPARE(fixture.workspace->getPages().size(), size_t(15));
    PagesFixture::settle();
    QVERIFY(isEndShown());
    bar->setValue(60);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    PagesFixture::settle();
    QCOMPARE(fixture.workspace->getPages().size(), size_t(16));
    QCOMPARE(bar->value(), 60);
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanPagesTest::pageInWork()
{
    PagesFixture fixture(2);
    QVERIFY(fixture.startScanner());
    pdf::PDFAppScanPageList* list = fixture.showList();
    QVERIFY(list);
    QCOMPARE(list->getModel()->rowCount(), 2);
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startScan());
    PagesFixture::settle();
    QCOMPARE(list->getModel()->rowCount(), 3);
    QCOMPARE(list->getModel()->index(2).data().toString(), QStringLiteral("3"));
    QCOMPARE(list->getHeader()->getSubtitleLabel()->text(), QStringLiteral("2 pages · 300 dpi, color"));

    // It is no page yet: no selection, no end of the keys
    fixture.click(2);
    QCOMPARE(fixture.selected(), (Ids{ 1 }));
    fixture.key(Qt::Key_End);
    QCOMPARE(fixture.current(), 2);
    fixture.key(Qt::Key_Right);
    QCOMPARE(fixture.current(), 2);
    fixture.key(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(fixture.selected(), (Ids{ 1, 2 }));

    // The page is there, the next one is in work; Stop ends it
    fixture.scanner->letPages(1);
    QTRY_COMPARE(fixture.workspace->getPages().size(), size_t(3));
    QCOMPARE(list->getModel()->rowCount(), 4);
    QCOMPARE(list->getModel()->index(2).data(pdf::PDFAppScanPageModel::TagTextRole).toString(), QString());
    fixture.workspace->stopScan();
    QCOMPARE(list->getModel()->rowCount(), 3);
    QTRY_VERIFY(!fixture.workspace->isScanning());
    fixture.scanner->releasePages();

    // A replaced page is in work at its place
    fixture.select(2, { 2 });
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(fixture.edits->execute(Command::Replace));
    QCOMPARE(list->getModel()->rowCount(), 3);
    QVERIFY(list->getModel()->index(1).data(pdf::PDFAppScanPageModel::WorkRole).toBool());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    PagesFixture::settle();
    QVERIFY(!list->getModel()->index(1).data(pdf::PDFAppScanPageModel::WorkRole).toBool());
    QCOMPARE(list->getModel()->rowCount(), 3);

    // A preview of the glass brings no page
    pdf::PDFAppScanSettings settings = fixture.workspace->getSettings();
    settings.source = pdf::PDFScanSource::Flatbed;
    fixture.workspace->setSettings(settings);
    fixture.scanner->holdPages();
    QVERIFY(fixture.workspace->startPreview());
    QCOMPARE(list->getModel()->rowCount(), 3);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!fixture.workspace->isScanning());
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanPagesTest::rightToLeft()
{
    // The pages go from the right edge: Left goes on, Alt + Left moves forward, the drop places are mirrored
    QApplication::setLayoutDirection(Qt::RightToLeft);
    PagesFixture fixture(4);
    QVERIFY(fixture.showList());
    QVERIFY(fixture.tile(0).left() > fixture.tile(1).right());
    fixture.key(Qt::Key_Left);
    QCOMPARE(fixture.current(), 2);
    fixture.key(Qt::Key_Left, Qt::AltModifier);
    QCOMPARE(fixture.order(), (Ids{ 1, 3, 2, 4 }));
    fixture.key(Qt::Key_Right, Qt::AltModifier);
    QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4 }));
    QCOMPARE(fixture.view()->getDropTarget(fixture.tile(0).center() + QPoint(40, 0)).row, 0);
    const pdf::PDFAppScanPageView::DropTarget target = fixture.view()->getDropTarget(fixture.tile(0).center() - QPoint(40, 0));
    QCOMPARE(target.row, 1);
    QVERIFY(target.line.right() < fixture.tile(0).left() && target.line.left() > fixture.tile(1).right());
}

void AppToolScanPagesTest::screenReader()
{
    // "Page 3 of 12, blank", selected: the name and the state of the item, as the assistive technologies read them
    PagesFixture fixture;
    QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(12, { 3 }), QStringLiteral("Test pages")));
    QVERIFY(fixture.showList());
    fixture.click(2);
    QAccessibleInterface* accessible = QAccessible::queryAccessibleInterface(fixture.view());
    QVERIFY(accessible);
    QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Scanned pages"));
    QCOMPARE(accessible->childCount(), 12);
    QAccessibleInterface* page = accessible->child(2);
    QVERIFY(page);
    QCOMPARE(page->text(QAccessible::Name), QStringLiteral("Page 3 of 12, blank"));
    QVERIFY(page->state().selected);
    QVERIFY(page->state().focused);
    page = accessible->child(3);
    QVERIFY(page);
    QCOMPARE(page->text(QAccessible::Name), QStringLiteral("Page 4 of 12"));
    QVERIFY(!page->state().selected);
}

void AppToolScanPagesTest::manyPages()
{
    // 500 pages: no widget per page, only the visible pages get a picture, a hundred commands without a wait
    PagesFixture fixture(500);
    pdf::PDFAppScanPageList* list = fixture.showList();
    QVERIFY(list);
    const qsizetype widgetCount = list->findChildren<QWidget*>().size();
    QElapsedTimer timer;
    timer.start();
    fixture.select(250, { 250 });
    for (int i = 0; i < 50; ++i)
    {
        QVERIFY(fixture.edits->execute(Command::MoveForward));
        QVERIFY(fixture.edits->execute(Command::TurnRight));
    }
    fixture.key(Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(fixture.selected().size(), size_t(500));
    PagesFixture::settle();
    QVERIFY2(timer.elapsed() < 5000 * PagesFixture::getTimeoutFactor(), qPrintable(QString::number(timer.elapsed())));
    QCOMPARE(fixture.workspace->getPageIndex(1250), 299);
    QCOMPARE(list->findChildren<QWidget*>().size(), widgetCount);
}

void AppToolScanPagesTest::deletedBySlots()
{
    // A slot of the workspace closes the list, while the list runs a selection or a command
    using Signal = void (pdf::PDFAppScanWorkspace::*)();
    for (const Signal signal : { Signal(&pdf::PDFAppScanWorkspace::selectionChanged), Signal(&pdf::PDFAppScanWorkspace::pagesChanged) })
    {
        for (const bool isWorkspaceDeleted : { false, true })
        {
            PagesFixture fixture(5);
            QVERIFY(fixture.showList());
            connect(fixture.workspace, signal, fixture.listWindow, [&fixture, isWorkspaceDeleted]()
            {
                PagesFixture::deleteNow(fixture.list.data());
                if (isWorkspaceDeleted)
                {
                    fixture.host.reset();
                }
            });
            if (signal == Signal(&pdf::PDFAppScanWorkspace::selectionChanged))
            {
                fixture.click(3);
            }
            else
            {
                fixture.key(Qt::Key_F4);
            }
            QVERIFY(!fixture.list);
            QCOMPARE(fixture.workspace.isNull(), isWorkspaceDeleted);
            QCOMPARE(fixture.edits.isNull(), isWorkspaceDeleted);
        }
    }

    // Remove selects the next page first: the workspace ends there, its pages stay
    PagesFixture fixture(5);
    connect(fixture.workspace, &pdf::PDFAppScanWorkspace::selectionChanged, fixture.workspace, [&fixture]() { fixture.host.reset(); });
    QVERIFY(!fixture.edits->execute(Command::Remove));
    QVERIFY(!fixture.workspace);

    // A menu, whose list goes
    PagesFixture menuFixture(3);
    QVERIFY(menuFixture.showList());
    QPointer<QMenu> menu = menuFixture.list->createContextMenu();
    menu->popup(menuFixture.view()->mapToGlobal(QPoint(10, 10)));
    PagesFixture::settle();
    menu->findChild<QAction*>(QStringLiteral("scanPagesRemove"))->trigger();
    pdf::PDFDeferredDeletion::retire(menuFixture.list.data());
    PagesFixture::settle();
    QVERIFY(!menu);
    QVERIFY(!menuFixture.list);
    QCOMPARE(menuFixture.order(), (Ids{ 1, 2, 3 }));
}

void AppToolScanPagesTest::deletionOrder()
{
    // The workspace, the commands and the list go in any order; what stays, works on or does nothing
    enum class Part { Workspace, Edits, List };
    const std::vector<std::vector<Part>> orders = {
        { Part::Workspace, Part::Edits, Part::List }, { Part::Workspace, Part::List, Part::Edits }, { Part::Edits, Part::Workspace, Part::List },
        { Part::Edits, Part::List, Part::Workspace }, { Part::List, Part::Workspace, Part::Edits }, { Part::List, Part::Edits, Part::Workspace },
    };
    for (const std::vector<Part>& order : orders)
    {
        PagesFixture fixture;
        QVERIFY(fixture.workspace->commitPages(PagesFixture::createPages(4, { 4 }), QStringLiteral("Test pages")));
        QVERIFY(fixture.showList());
        for (const Part part : order)
        {
            switch (part)
            {
                case Part::Workspace:
                    PagesFixture::deleteNow(fixture.workspace.data());
                    break;
                case Part::Edits:
                    PagesFixture::deleteNow(fixture.edits.data());
                    break;
                case Part::List:
                    PagesFixture::deleteNow(fixture.list.data());
                    break;
            }
            if (fixture.list)
            {
                fixture.click(2);
                fixture.key(Qt::Key_Delete);
                fixture.drag(0, fixture.tile(3).center());
                fixture.list->getRemoveBlankPagesButton()->click();
                QMenu* menu = fixture.list->createContextMenu();
                QVERIFY(!menu->findChild<QAction*>(QStringLiteral("scanPagesRemove"))->isEnabled());
                delete menu;
            }
            if (fixture.edits && !fixture.workspace)
            {
                QVERIFY(!fixture.edits->execute(Command::Remove));
            }
            PagesFixture::settle();
        }
        if (fixture.workspace)
        {
            QCOMPARE(fixture.order(), (Ids{ 1, 2, 3, 4 }));
        }
    }
}

/// The application with the fake scanner and the open tool in its own tab
class ScanToolFixture : public pdftest::AppToolOwnTabFixture
{
public:
    ScanToolFixture() :
        scanner(TestScannerBackend::createStandard())
    {
        context->setScannerBackend(scanner);
        tab = createToolTab(QString::fromLatin1(pdf::PDFDocumentToolScan::TOOL_ID));
        pdf::PDFDocumentToolShell* shell = getShell(tab.data());
        gui = shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
        list = window->findChild<pdf::PDFAppScanPageList*>();
    }

    bool prepare()
    {
        pdf::PDFAppScanWorkspace* workspace = gui ? gui->getWorkspace() : nullptr;
        if (!workspace || !list || !waitFor([workspace]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return false;
        }
        pdf::PDFAppScanSettings settings = workspace->getSettings();
        settings.source = pdf::PDFScanSource::Feeder;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace->setSettings(settings);
        return workspace->canScan();
    }

    std::shared_ptr<TestScannerBackend> scanner;
    QPointer<pdf::PDFAppToolTab> tab;
    QPointer<pdf::PDFAppScanToolGUI> gui;
    QPointer<pdf::PDFAppScanPageList> list;
};

void AppToolScanPagesTest::keysInTheTool()
{
    // In the shell: the keys of the list against the shortcuts of the window, Undo of the shell, the change of the language
    ScanToolFixture fixture;
    QVERIFY(fixture.prepare());
    pdf::PDFAppScanWorkspace* workspace = fixture.gui->getWorkspace();
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(3));
    QTRY_VERIFY(!workspace->isScanning());
    ScanToolFixture::settle();
    pdf::PDFAppScanPageView* view = fixture.list->getView();
    QCOMPARE(view->getSelectedRows(), std::vector<int>{ 0 });
    view->setFocus();
    const quint64 firstPageId = workspace->getPages()[0].id;
    QTest::keyClick(view, Qt::Key_Right, Qt::AltModifier);
    ScanToolFixture::settle();
    QVERIFY(fixture.tab);
    QCOMPARE(workspace->getPageIndex(firstPageId), 1);
    QTest::keyClick(view, Qt::Key_Delete);
    ScanToolFixture::settle();
    QCOMPARE(workspace->getPages().size(), size_t(2));
    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    ScanToolFixture::settle();
    QCOMPARE(workspace->getPages().size(), size_t(3));
    QTest::keyClick(view, Qt::Key_Z, Qt::ControlModifier);
    ScanToolFixture::settle();
    QCOMPARE(workspace->getPageIndex(firstPageId), 0);

    // Esc in a drag leaves the pages in place, the tool stays without a question
    const QPoint start = view->visualRect(view->model()->index(0, 0)).center();
    const QPoint target = view->visualRect(view->model()->index(2, 0)).center();
    QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    QMouseEvent moveEvent(QEvent::MouseMove, QPointF(target), QPointF(view->viewport()->mapToGlobal(target)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &moveEvent);
    QVERIFY(view->isToolDragActive());
    QTest::keyClick(view, Qt::Key_Escape);
    QVERIFY(!view->isToolDragActive());
    QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, target);
    ScanToolFixture::settle();
    QVERIFY(fixture.tab);
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(workspace->getPageIndex(firstPageId), 0);

    // The list is made again and shows the pages and the selection
    workspace->setSelection(workspace->getPages()[1].id, { workspace->getPages()[1].id, workspace->getPages()[2].id });
    QPointer<pdf::PDFAppScanPageList> oldList = fixture.list;
    QEvent languageEvent(QEvent::LanguageChange);
    QApplication::sendEvent(fixture.window, &languageEvent);
    ScanToolFixture::settle();
    QVERIFY(!oldList);
    pdf::PDFAppScanPageList* newList = fixture.window->findChild<pdf::PDFAppScanPageList*>();
    QVERIFY(newList);
    QCOMPARE(newList->getModel()->rowCount(), 3);
    QCOMPARE(newList->getView()->getSelectedRows(), (std::vector<int>{ 1, 2 }));
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanPagesTest::screenshots()
{
    // Pictures for the eyes (PDF4QT_APP_SCREENSHOTS=<folder>) and no pixel of the leak color
    for (const QString& theme : { QStringLiteral("light"), QStringLiteral("dark") })
    {
        // The fixture gives the light scheme back at its end
        ScanToolFixture fixture;
        pdf::PDFThemeManager::getInstance()->setScheme(theme == QStringLiteral("dark") ? pdf::PDFThemeColors::Scheme::Dark : pdf::PDFThemeColors::Scheme::Light);
        QVERIFY(fixture.prepare());
        pdf::PDFAppScanWorkspace* workspace = fixture.gui->getWorkspace();
        const auto check = [&fixture, &theme](const QString& name)
        {
            ScanToolFixture::settle();
            fixture.screenshot(QStringLiteral("scan-pages-%1-%2").arg(name, theme));
            return ScanToolFixture::countLeakPixels(ScanToolFixture::render(fixture.list, 2.0));
        };
        QCOMPARE(check(QStringLiteral("empty")), 0);
        QVERIFY(workspace->commitPages(PagesFixture::createPages(3), QStringLiteral("Test pages")));
        fixture.list->getView()->setFocus(Qt::TabFocusReason);
        QTest::keyClick(fixture.list->getView(), Qt::Key_Right);
        QTest::keyClick(fixture.list->getView(), Qt::Key_Left);
        QCOMPARE(check(QStringLiteral("scanned")), 0);
        workspace->setSelection(1002, { 1002 });
        QVERIFY(workspace->commitPages({ workspace->getPages()[0], [workspace]() { Item item = workspace->getPages()[1]; item.turn = pdf::PageRotation::Rotate270; return item; }(), workspace->getPages()[2] }, QStringLiteral("Turn")));
        QCOMPARE(check(QStringLiteral("page")), 0);
        QVERIFY(workspace->commitPages(PagesFixture::createPages(10, { 2, 6, 8 }), QStringLiteral("Test pages")));
        workspace->setSelection(1001, { 1001, 1002, 1003 });
        QCOMPARE(check(QStringLiteral("blank")), 0);

        QMenu* menu = fixture.list->createContextMenu();
        menu->popup(fixture.list->getView()->mapToGlobal(QPoint(60, 60)));
        QCOMPARE(check(QStringLiteral("menu")), 0);
        QCOMPARE(ScanToolFixture::countLeakPixels(ScanToolFixture::render(menu, 2.0)), 0);
        menu->close();
        ScanToolFixture::settle();

        // The drag with its line
        pdf::PDFAppScanPageView* view = fixture.list->getView();
        QTest::mousePress(view->viewport(), Qt::LeftButton, Qt::NoModifier, view->visualRect(view->model()->index(0, 0)).center());
        const QPoint target = view->visualRect(view->model()->index(3, 0)).center() + QPoint(40, 0);
        QMouseEvent moveEvent(QEvent::MouseMove, QPointF(target), QPointF(view->viewport()->mapToGlobal(target)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &moveEvent);
        QVERIFY(view->isToolDragActive());
        QCOMPARE(check(QStringLiteral("drag")), 0);
        view->cancelToolDrag();
        QTest::mouseRelease(view->viewport(), Qt::LeftButton, Qt::NoModifier, target);
        ScanToolFixture::settle();

        QVERIFY(workspace->commitPages(PagesFixture::createPages(1), QStringLiteral("Test pages")));
        fixture.scanner->holdPages();
        QVERIFY(workspace->startScan());
        QCOMPARE(check(QStringLiteral("scanning")), 0);
        fixture.scanner->releasePages();
        QTRY_VERIFY(!workspace->isScanning());
    }
}

QTEST_MAIN(AppToolScanPagesTest)

#include "tst_apptoolscanpagestest.moc"
