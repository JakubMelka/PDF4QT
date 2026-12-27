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

// NO WAY OUT OF SCAN TO PDF LOSES SCANNED PAGES WITHOUT BEING TOLD: the pages exist nowhere but in the tool. The close of
// the tab, the quit and the end of the session of the system x the tool edits, scans, makes the PDF, its result waits, the
// save writes; in the own tab and in the tab of a document. The numbers of pages come from the sheets of the fake scanner.

#include "appasyncdialogs.h"
#include "apptoolowntabfixture.h"
#include "testscannerbackend.h"

#include "pdfappautorefresh.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentview.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#include "pdfappnavigator.h"
#include "pdfapproute.h"
#include "pdfappscansave.h"
#include "pdfappsessionend.h"
#include "pdfapptooldocumentpage.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptoolgui_merge.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltab.h"
#include "pdfcomponentpanels.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttoolrunner.h"
#include "pdfscannerservice.h"
#include "pdfwidgetstyle.h"
#include "testpoolblocker.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QThread>
#include <QtTest>

#include <functional>
#include <memory>

using Dialogs = pdftest::AppAsyncDialogs;
using Outcome = pdf::PDFAppSessionEnd::Outcome;
using Phase = pdf::PDFAppScanWorkspace::Phase;
using ShellState = pdf::PDFDocumentToolShell::State;

class AppToolScanLeaveTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    // The close of the tab
    void closeWhileRunning_data();
    void closeWhileRunning();
    void closeWhileResultWaits_data();
    void closeWhileResultWaits();
    void closeWhileScanning_data();
    void closeWhileScanning();
    void questionFollowsPages_data();
    void questionFollowsPages();
    void saveTakesFinishedPage_data();
    void saveTakesFinishedPage();
    void toolClosedWhileRunning();
    void otherToolWhileScanning();
    void closeWhileSaveDialogIsOpen_data();
    void closeWhileSaveDialogIsOpen();
    void closeWithMessage_data();
    void closeWithMessage();

    // The quit
    void quitCanceledAfterMorePages();
    void quitCanceledAfterSaveAnswer();
    void quitWaitsForFirstPage_data();
    void quitWaitsForFirstPage();
    void quitWhileRunning();

    // The end of the session of the system
    void sessionEndOfOwnTab_data();
    void sessionEndOfOwnTab();
    void sessionEndSaves();
    void sessionEndSaveAll();
    void sessionEndQuitWithoutSaving();
    void sessionEndAsksEachTool();
    void sessionEndOfOtherTools();

    // The save
    void saveWaitsForCanceledWrite();
    void canceledSecondWrite();
    void canceledBeforeSecondWrite();

    // What the tab says
    void tabOfDocument();
    void tabProgress_data();
    void tabProgress();
    void statusItemsOfDocument();
    void documentIsNotReloaded();
};

/// The session manager of the system, which allows an interaction
class ScanSessionManager : public pdf::PDFAppSessionManager
{
public:
    virtual bool allowsInteraction() override { return true; }
    virtual void release() override { }
    virtual void cancel() override { ++cancelCount; }

    int cancelCount = 0;
};

/// The application with the fake scanner; the tool in its own tab or in the tab of a document of two pages
class LeaveFixture : public pdftest::AppToolOwnTabFixture
{
public:
    /// One open tool
    struct ScanTab
    {
        QPointer<pdf::PDFAppTab> tab;
        QPointer<pdf::PDFAppScanToolGUI> gui;
        bool isInDocument = false;

        bool isOpen() const { return tab && gui; }
        pdf::PDFAppScanWorkspace* workspace() const { return gui ? gui->getWorkspace() : nullptr; }
        size_t pageCount() const { return gui ? gui->getWorkspace()->getPages().size() : 0; }
        pdf::PDFAppDocumentTab* documentTab() const { return qobject_cast<pdf::PDFAppDocumentTab*>(tab.data()); }
        pdf::PDFAppToolTab* toolTab() const { return qobject_cast<pdf::PDFAppToolTab*>(tab.data()); }
        pdf::PDFDocumentToolShell* shell() const { return isInDocument ? LeaveFixture::getShell(documentTab()) : LeaveFixture::getShell(toolTab()); }

        QString questionName() const { return isInDocument ? QStringLiteral("toolCloseQuestion") : QStringLiteral("toolTabCloseDialog"); }
        QString keepName() const { return isInDocument ? QStringLiteral("toolCloseKeep") : QStringLiteral("cancelButton"); }
        QString saveName() const { return isInDocument ? QStringLiteral("toolCloseAction") : QStringLiteral("toolTabActionButton"); }
        QString discardName() const { return isInDocument ? QStringLiteral("toolCloseDiscard") : QStringLiteral("closeTabButton"); }

        QDialog* question() const { return Dialogs::findOpenDialog(questionName()); }
        bool keep() const { return Dialogs::answer(questionName(), keepName()); }
        bool save() const { return Dialogs::answer(questionName(), saveName()); }
        bool discard() const { return Dialogs::answer(questionName(), discardName()); }
    };

    LeaveFixture()
    {
        context->setScannerBackend(scanner);
    }

    ~LeaveFixture()
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler(pdf::PDFAppFileDialogs::SaveFileHandler());
    }

    /// The feeder, small sheets (437 x 620 pixels)
    ScanTab openScan(bool isInDocument)
    {
        const QString toolId = QString::fromLatin1(pdf::PDFDocumentToolScan::TOOL_ID);
        ScanTab scan;
        scan.isInDocument = isInDocument;
        if (isInDocument)
        {
            ++documentNumber;
            pdf::PDFAppDocumentTab* tab = open(pdftest::AppDocumentSamples::simple(folder(), QStringLiteral("report%1.pdf").arg(documentNumber), 2));
            scan.tab = tab;
            openTool(tab, toolId);
        }
        else
        {
            scan.tab = createToolTab(toolId);
        }
        const pdf::PDFDocumentToolShell* shell = scan.tab ? scan.shell() : nullptr;
        scan.gui = shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
        pdf::PDFAppScanWorkspace* workspace = scan.workspace();
        if (!workspace || !waitFor([workspace]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return ScanTab();
        }
        pdf::PDFAppScanSettings settings = workspace->getSettings();
        settings.source = pdf::PDFScanSource::Feeder;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace->setSettings(settings);
        return scan;
    }

    bool scanSheets(const ScanTab& scan, int count)
    {
        scanner->setFeederSheetCount(count);
        return scan.workspace()->startScan() && waitFor([&scan]() { return !scan.workspace()->isScanning(); });
    }

    /// A scan, which has given \p count pages and waits for more
    bool holdScan(const ScanTab& scan, int count)
    {
        scanner->setFeederSheetCount(20);
        scanner->holdPages();
        const size_t oldCount = scan.pageCount();
        if (!scan.workspace()->startScan() || !scanner->waitForGate())
        {
            return false;
        }
        scanner->letPages(count);
        return waitFor([&scan, oldCount, count]() { return scan.pageCount() == oldCount + size_t(count); });
    }

    /// All texts of the dialog
    static QString getTexts(const QDialog* dialog)
    {
        QStringList texts;
        for (const QLabel* label : dialog ? dialog->findChildren<QLabel*>() : QList<QLabel*>())
        {
            texts << label->text();
        }
        return texts.join(QLatin1Char('\n'));
    }

    static bool asksAbout(const ScanTab& scan, int pageCount)
    {
        return getTexts(scan.question()).contains(QStringLiteral("Discard the %1 scanned pages?").arg(pageCount));
    }

    void answerSaveBy(const QString& file)
    {
        pdf::PDFAppFileDialogs::setSaveFileHandler([this, file](QWidget*, const QString& proposedFile)
        {
            proposedFiles << proposedFile;
            return file;
        });
    }

    static int getPageCount(const QString& file)
    {
        pdf::PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
        const pdf::PDFDocument document = reader.readFromFile(file);
        return reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK ? int(document.getCatalog()->getPageCount()) : -1;
    }

    /// The end of the session of the system and the question, which follows from the event loop
    static Outcome endSession(int* cancelCount = nullptr)
    {
        ScanSessionManager manager;
        const Outcome outcome = pdf::PDFAppSessionEnd::commitData(&manager);
        settle();
        if (cancelCount)
        {
            *cancelCount = manager.cancelCount;
        }
        return outcome;
    }

    static void addTabKinds()
    {
        QTest::addColumn<bool>("isInDocument");
        QTest::newRow("own tab") << false;
        QTest::newRow("tab of a document") << true;
    }

    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    QStringList proposedFiles;
    int documentNumber = 0;
};

using ScanTab = LeaveFixture::ScanTab;

void AppToolScanLeaveTest::initTestCase()
{
    QVERIFY2(pdf::PDFScannerBackendFactory::isRealBackendRefused(), "testscannerguard.cpp is not a part of this test");
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolScanLeaveTest::cleanup()
{
    QTRY_VERIFY(!QApplication::activeModalWidget());
}

// ------------------------------------------------------------------ the close of the tab

void AppToolScanLeaveTest::closeWhileRunning_data()
{
    QTest::addColumn<bool>("isInDocument");
    QTest::addColumn<int>("answer");
    for (const bool isInDocument : { false, true })
    {
        const char* kind = isInDocument ? "tab of a document" : "own tab";
        QTest::addRow("%s, keep", kind) << isInDocument << 0;
        QTest::addRow("%s, save", kind) << isInDocument << 1;
        QTest::addRow("%s, discard", kind) << isInDocument << 2;
    }
}

void AppToolScanLeaveTest::closeWhileRunning()
{
    // The PDF is being made: the run can be made again, the pages cannot be scanned again. The question names the pages,
    // not the run.
    QFETCH(bool, isInDocument);
    QFETCH(int, answer);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 6));
    QPointer<pdf::PDFDocumentToolShell> shell = scan.shell();
    pdftest::NestedEventLoopGuard loopGuard;
    shell->confirm();
    QCOMPARE(shell->getState(), ShellState::Running);
    QVERIFY(scan.tab->getPage()->hasUnsavedWork());
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY2(LeaveFixture::asksAbout(scan, 6), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    switch (answer)
    {
        case 0:
            // Back in editing with all pages, a new run makes the PDF
            QVERIFY(scan.keep());
            QVERIFY(scan.isOpen() && shell);
            QVERIFY(Dialogs::isNothingOpen());
            QCOMPARE(shell->getState(), ShellState::Editing);
            QCOMPARE(scan.pageCount(), size_t(6));
            QVERIFY(scan.gui->isConfirmEnabled());
            shell->confirm();
            QVERIFY(LeaveFixture::waitForState(shell, ShellState::Deciding));
            shell->getResultDialog()->confirm();
            QTRY_VERIFY(!scan.gui);
            break;

        case 1:
            fixture.answerSaveBy(file);
            QVERIFY(scan.save());
            QTRY_VERIFY(!scan.tab);
            QCOMPARE(LeaveFixture::getPageCount(file), 6);
            break;

        default:
            QVERIFY(scan.discard());
            QTRY_VERIFY(!scan.tab);
            break;
    }
}

void AppToolScanLeaveTest::closeWhileResultWaits_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::closeWhileResultWaits()
{
    // The result dialog decides about the finished PDF first: nothing closes under it
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    pdf::PDFDocumentToolShell* shell = scan.shell();
    shell->confirm();
    QVERIFY(LeaveFixture::waitForState(shell, ShellState::Deciding));
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Refused);
    QVERIFY(!fixture.window->close());
    LeaveFixture::settle();
    QVERIFY(scan.isOpen());
    QVERIFY(shell->getResultDialog());
    QCOMPARE(scan.pageCount(), size_t(3));

    // The end of the session is canceled too, the PDF is in no file yet
    int cancelCount = 0;
    QCOMPARE(LeaveFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    QVERIFY(scan.isOpen());
    QVERIFY(shell->getResultDialog());
    QCOMPARE(scan.pageCount(), size_t(3));
}

void AppToolScanLeaveTest::closeWhileScanning_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::closeWhileScanning()
{
    // Keep Scanning means it: the scan goes on; Discard Pages stops it and the scanner is free
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 2));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(LeaveFixture::asksAbout(scan, 2));
    QVERIFY(scan.keep());
    QCOMPARE(scan.workspace()->getPhase(), Phase::Scanning);
    fixture.scanner->letPages(1);
    QTRY_COMPARE(scan.pageCount(), size_t(3));
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.tab);
    QTRY_VERIFY(!fixture.context->getScannerService()->isInUse());
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::questionFollowsPages_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::questionFollowsPages()
{
    // The scanner works on below the question: Discard Pages says how many it throws away
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 1));
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QPointer<QDialog> question = scan.question();
    QVERIFY(question);
    const QPushButton* discardButton = question->findChild<QPushButton*>(scan.discardName());
    QCOMPARE(discardButton->text(), QStringLiteral("Discard Page"));
    fixture.scanner->letPages(3);
    QTRY_COMPARE(scan.pageCount(), size_t(4));
    QCOMPARE(scan.question(), question.data());
    QVERIFY2(LeaveFixture::asksAbout(scan, 4), qPrintable(LeaveFixture::getTexts(question)));
    QCOMPARE(discardButton->text(), QStringLiteral("Discard Pages"));

    // The answer has seen all of them: no second question
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.tab);
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::saveTakesFinishedPage_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::saveTakesFinishedPage()
{
    // A sheet, which the scanner finishes while the user confirms the name of the file, is in the file
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 1));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    int finishedCount = 0;
    pdf::PDFAppFileDialogs::setSaveFileHandler([&](QWidget*, const QString&)
    {
        // No event of the application runs between the end of the page and the answer
        fixture.scanner->letPages(1);
        QElapsedTimer timer;
        timer.start();
        while (scan.workspace()->getScanSnapshot().pageCount < 2 && timer.elapsed() < 5000 * LeaveFixture::getTimeoutFactor())
        {
            QThread::msleep(1);
        }
        finishedCount = scan.workspace()->getScanSnapshot().pageCount;
        return file;
    });
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(scan.save());
    QTRY_VERIFY(!scan.tab);
    QCOMPARE(finishedCount, 2);
    QCOMPARE(LeaveFixture::getPageCount(file), 2);
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::toolClosedWhileRunning()
{
    // Back leaves the tool in the tab of a document: the same question as the close of the tab
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 4));
    QPointer<pdf::PDFDocumentToolShell> shell = scan.shell();
    shell->confirm();
    QCOMPARE(shell->getState(), ShellState::Running);
    pdftest::NestedEventLoopGuard loopGuard;
    fixture.window->getNavigator()->goBack(scan.tab);
    LeaveFixture::settle();
    QVERIFY2(LeaveFixture::asksAbout(scan, 4), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(scan.keep());
    QVERIFY(scan.isOpen() && shell);
    QCOMPARE(scan.pageCount(), size_t(4));
    QTRY_COMPARE(shell->getState(), ShellState::Editing);
}

void AppToolScanLeaveTest::otherToolWhileScanning()
{
    // Another tool of the document takes the place of this one: Keep Scanning stays, Save as PDF… goes there after the save
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 2));
    const pdf::PDFAppRoute route = pdf::PDFAppRoutes::documentTool(scan.documentTab()->getDocument()->getId(), QStringLiteral("pages.rotate"));
    pdftest::NestedEventLoopGuard loopGuard;
    fixture.window->getNavigator()->navigate(route, pdf::PDFAppNavigationMode::Push, scan.tab);
    LeaveFixture::settle();
    QVERIFY(LeaveFixture::asksAbout(scan, 2));
    QVERIFY(scan.keep());
    QVERIFY(scan.isOpen());
    QCOMPARE(scan.workspace()->getPhase(), Phase::Scanning);
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    fixture.window->getNavigator()->navigate(route, pdf::PDFAppNavigationMode::Push, scan.tab);
    LeaveFixture::settle();
    QVERIFY(scan.save());
    QTRY_VERIFY(!scan.gui);
    QCOMPARE(LeaveFixture::getPageCount(file), 2);
    QVERIFY(scan.tab);
    QTRY_VERIFY(scan.shell());
    QCOMPARE(qobject_cast<pdf::PDFAppToolDocumentPage*>(scan.tab->getPage())->getToolId(), QStringLiteral("pages.rotate"));
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::closeWhileSaveDialogIsOpen_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::closeWhileSaveDialogIsOpen()
{
    // The save has failed and its dialog waits: a quit and the end of the session do not go around it, no second question
    // lies over it
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 2));
    fixture.answerSaveBy(fixture.path(QStringLiteral("missing folder/saved.pdf")));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(scan.save());
    const auto isFailureShown = []()
    {
        const QDialog* dialog = Dialogs::findOpenDialog(QStringLiteral("scanSaveDialog"));
        const QPushButton* button = dialog ? dialog->findChild<QPushButton*>(QStringLiteral("scanSaveAnotherFile")) : nullptr;
        return button && button->isVisible();
    };
    QTRY_VERIFY(isFailureShown());
    QVERIFY(!fixture.window->close());
    LeaveFixture::settle();
    int cancelCount = 0;
    QCOMPARE(LeaveFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    QVERIFY(isFailureShown());
    QCOMPARE(Dialogs::getOpenDialogs().size(), qsizetype(1));
    QVERIFY(Dialogs::answer(QStringLiteral("scanSaveDialog"), QStringLiteral("scanSaveCancel")));
    QVERIFY(scan.isOpen());
    QCOMPARE(scan.pageCount(), size_t(2));
    QVERIFY(Dialogs::isNothingOpen());

    // The next close asks as before
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(LeaveFixture::asksAbout(scan, 2));
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.tab);
}

void AppToolScanLeaveTest::closeWithMessage_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::closeWithMessage()
{
    // The message of a jam lies over the page: the pages before it are asked about
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen());
    fixture.scanner->setError(3, pdf::PDFScannerError::Kind::PaperJam);
    QVERIFY(fixture.scanSheets(scan, 5));
    QVERIFY(scan.gui->getCanvas()->getMessageView()->isVisible());
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(LeaveFixture::asksAbout(scan, 2));
    QVERIFY(scan.keep());
    QVERIFY(scan.gui->getCanvas()->getMessageView()->isVisible());
    QCOMPARE(scan.pageCount(), size_t(2));
}

// ------------------------------------------------------------------ the quit

void AppToolScanLeaveTest::quitCanceledAfterMorePages()
{
    // The first tab scans on after its answer. The quit is canceled at the second tab: the answer was about two pages, so
    // the first tab stays with five.
    LeaveFixture fixture;
    ScanTab first = fixture.openScan(false);
    ScanTab second = fixture.openScan(false);
    QVERIFY(first.isOpen() && second.isOpen());
    QVERIFY(fixture.scanSheets(second, 1));
    QVERIFY(fixture.holdScan(first, 2));
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QVERIFY(LeaveFixture::asksAbout(first, 2));
    QVERIFY(first.discard());
    QVERIFY(LeaveFixture::getTexts(second.question()).contains(QStringLiteral("Discard the scanned page?")));
    fixture.scanner->letPages(3);
    QTRY_COMPARE(first.pageCount(), size_t(5));
    QVERIFY(second.keep());
    LeaveFixture::settle();
    QVERIFY(second.isOpen());
    QVERIFY2(first.isOpen(), "the first tab has closed with 5 pages, its answer has seen 2");
    QCOMPARE(first.pageCount(), size_t(5));

    // The quit, which is not canceled, stops the scan and asks about the pages, which no answer has seen
    QVERIFY(!fixture.window->close());
    QVERIFY(LeaveFixture::asksAbout(first, 5));
    QVERIFY(first.discard());
    fixture.scanner->letPages(2);
    QTRY_COMPARE(first.pageCount(), size_t(7));
    QVERIFY(second.discard());
    QTRY_VERIFY(first.question());
    QVERIFY2(LeaveFixture::asksAbout(first, 7), qPrintable(LeaveFixture::getTexts(first.question())));
    QVERIFY(first.isOpen() && fixture.window->isVisible());
    QVERIFY(first.workspace()->getPhase() != Phase::Scanning);
    QVERIFY(first.keep());
    LeaveFixture::settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(first.isOpen());
    QCOMPARE(first.pageCount(), size_t(7));
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::quitCanceledAfterSaveAnswer()
{
    // Save as PDF… of the first tool, then the quit is canceled at the second one: the answer is honored (owner
    // 2026-11-24) - with the pages, which have come since, the choice was about all of them
    LeaveFixture fixture;
    ScanTab other = fixture.openScan(false);
    QVERIFY(other.isOpen() && fixture.scanSheets(other, 3));
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 2));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QVERIFY(LeaveFixture::asksAbout(scan, 2));
    QVERIFY(scan.save());
    QVERIFY(LeaveFixture::asksAbout(other, 3));
    fixture.scanner->letPages(2);
    QTRY_COMPARE(scan.pageCount(), size_t(4));
    QVERIFY(other.keep());
    QTRY_VERIFY(!scan.gui);
    QCOMPARE(LeaveFixture::getPageCount(file), 4);
    QVERIFY(scan.tab && other.isOpen());
    QVERIFY(fixture.window->isVisible());
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::quitWaitsForFirstPage_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::quitWaitsForFirstPage()
{
    // A quit with a running scan, which has no page yet: there is nothing to ask about. The first pages come while another
    // tab is asked - they are asked about at the end.
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    ScanTab other = fixture.openScan(false);        // Asked after the scanning one
    QVERIFY(other.isOpen() && fixture.scanSheets(other, 3));
    QVERIFY(scan.isOpen() && fixture.holdScan(scan, 0));
    pdftest::NestedEventLoopGuard loopGuard;
    QVERIFY(!fixture.window->close());
    QVERIFY(LeaveFixture::asksAbout(other, 3));
    fixture.scanner->letPages(2);
    QTRY_COMPARE(scan.pageCount(), size_t(2));
    QVERIFY(other.discard());
    QTRY_VERIFY(scan.question());
    QVERIFY2(LeaveFixture::asksAbout(scan, 2), qPrintable(LeaveFixture::getTexts(scan.question())));
    const QString file = fixture.path(QStringLiteral("late.pdf"));
    fixture.answerSaveBy(file);
    QPointer<pdf::PDFAppMainWindow> window = fixture.window;
    QVERIFY(scan.save());
    QTRY_VERIFY(!window || !window->isVisible());
    QCOMPARE(LeaveFixture::getPageCount(file), 2);
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::quitWhileRunning()
{
    // The quit asks both kinds of tabs about their pages while their PDFs are made
    LeaveFixture fixture;
    ScanTab ownTab = fixture.openScan(false);
    QVERIFY(ownTab.isOpen() && fixture.scanSheets(ownTab, 5));
    ScanTab documentTab = fixture.openScan(true);
    QVERIFY(documentTab.isOpen() && fixture.scanSheets(documentTab, 4));
    ownTab.shell()->confirm();
    documentTab.shell()->confirm();
    QVERIFY(!fixture.window->close());
    QVERIFY2(LeaveFixture::asksAbout(documentTab, 4), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(documentTab.discard());
    QTRY_VERIFY(ownTab.question());
    QVERIFY(LeaveFixture::asksAbout(ownTab, 5));
    QVERIFY(ownTab.keep());
    LeaveFixture::settle();
    QVERIFY(fixture.window->isVisible());
    QVERIFY(ownTab.isOpen());
    QCOMPARE(ownTab.pageCount(), size_t(5));

    // The answer of the first one is honored: its tool is closed, its document is open
    QTRY_VERIFY(!documentTab.gui);
    QVERIFY(documentTab.tab);
}

// ------------------------------------------------------------------ the end of the session of the system

void AppToolScanLeaveTest::sessionEndOfOwnTab_data()
{
    QTest::addColumn<int>("moment");
    QTest::newRow("editing") << 0;
    QTest::newRow("scanning") << 1;
    QTest::newRow("the PDF is made") << 2;
}

void AppToolScanLeaveTest::sessionEndOfOwnTab()
{
    // The log off is canceled and the tool asks its own question; until the pages are saved or thrown away the next one is
    // canceled again
    QFETCH(int, moment);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen());
    if (moment == 1)
    {
        QVERIFY(fixture.holdScan(scan, 3));
    }
    else
    {
        QVERIFY(fixture.scanSheets(scan, 3));
    }
    // The job waits for a thread until the question is open, otherwise the PDF may be finished before it
    std::unique_ptr<pdftest::TestPoolBlocker> blocker;
    if (moment == 2)
    {
        blocker = std::make_unique<pdftest::TestPoolBlocker>();
        scan.shell()->confirm();
        QCOMPARE(scan.shell()->getState(), ShellState::Running);
    }
    pdftest::NestedEventLoopGuard loopGuard;
    int cancelCount = 0;
    ScanSessionManager manager;
    QCOMPARE(pdf::PDFAppSessionEnd::commitData(&manager), Outcome::Canceled);
    QCOMPARE(manager.cancelCount, 1);
    QVERIFY2(Dialogs::isNothingOpen(), "no question inside of the handler of the system");
    LeaveFixture::settle();
    QVERIFY2(LeaveFixture::asksAbout(scan, 3), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    blocker.reset();

    // The system asks once more over the open question: the same one, not a second
    const QDialog* question = scan.question();
    QCOMPARE(LeaveFixture::endSession(&cancelCount), Outcome::Canceled);
    QCOMPARE(cancelCount, 1);
    QCOMPARE(scan.question(), question);
    QCOMPARE(Dialogs::getOpenDialogs().size(), qsizetype(1));

    QVERIFY(scan.keep());
    QVERIFY(scan.isOpen());
    QCOMPARE(scan.pageCount(), size_t(3));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.gui);
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(LeaveFixture::endSession(&cancelCount), Outcome::NoChanges);
    QCOMPARE(cancelCount, 0);
    fixture.scanner->releasePages();
}

void AppToolScanLeaveTest::sessionEndSaves()
{
    // Save as PDF… of the question after the canceled log off: the pages are in the file, the next one goes through
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QVERIFY(scan.save());
    QTRY_VERIFY(!scan.gui);
    QCOMPARE(LeaveFixture::getPageCount(file), 3);
    QVERIFY(fixture.window->isVisible());
    QTRY_VERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(LeaveFixture::endSession(), Outcome::NoChanges);
}

void AppToolScanLeaveTest::sessionEndSaveAll()
{
    // Save All saves the documents, the scanned pages are in none of them: the tool asks its own question
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("saveAllButton")));
    QTRY_VERIFY(scan.question());
    QVERIFY(LeaveFixture::asksAbout(scan, 3));
    QVERIFY(scan.keep());
    QVERIFY(scan.isOpen());
    QCOMPARE(scan.pageCount(), size_t(3));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));

    // Not answered, so asked again
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::answer(QStringLiteral("quitUnsavedDialog"), QStringLiteral("saveAllButton")));
    QTRY_VERIFY(scan.question());
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QVERIFY(scan.save());
    QTRY_VERIFY(!scan.gui);
    QCOMPARE(LeaveFixture::getPageCount(file), 3);
    QVERIFY(scan.tab);
    QTRY_VERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(LeaveFixture::endSession(), Outcome::NoChanges);
}

void AppToolScanLeaveTest::sessionEndQuitWithoutSaving()
{
    // Quit Without Saving is an answer, which has named the work of the tool: the next log off goes through - unless more
    // pages have come since
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 2));
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QDialog* dialog = Dialogs::findOpenDialog(QStringLiteral("quitUnsavedDialog"));
    QVERIFY(dialog);
    qobject_cast<pdf::PDFAppDocumentChoiceDialog*>(dialog)->getChoiceButton(pdf::PDFAppDocumentChoice::Discard)->click();
    LeaveFixture::settle();
    QVERIFY2(Dialogs::isNothingOpen(), qPrintable(Dialogs::describeOpen().join(QLatin1Char(' '))));
    QVERIFY(scan.isOpen());
    QCOMPARE(LeaveFixture::endSession(), Outcome::NoChanges);
    QVERIFY(fixture.scanSheets(scan, 1));
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(Dialogs::reject(QStringLiteral("quitUnsavedDialog")));
}

void AppToolScanLeaveTest::sessionEndAsksEachTool()
{
    // Two own tabs: one after the other; the second one keeps, the first one is closed as its user has said
    LeaveFixture fixture;
    ScanTab first = fixture.openScan(false);
    QVERIFY(first.isOpen() && fixture.scanSheets(first, 2));
    ScanTab second = fixture.openScan(false);
    QVERIFY(second.isOpen() && fixture.scanSheets(second, 3));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(LeaveFixture::asksAbout(first, 2));
    QVERIFY(first.discard());
    QTRY_VERIFY(LeaveFixture::asksAbout(second, 3));
    QVERIFY(second.keep());
    QTRY_VERIFY(!first.gui);
    QVERIFY(second.isOpen());
    QCOMPARE(second.pageCount(), size_t(3));
    QVERIFY(!pdf::PDFAppLeaveFlow::isRunningIn(fixture.window));
    QCOMPARE(LeaveFixture::endSession(), Outcome::Canceled);
    QVERIFY(LeaveFixture::asksAbout(second, 3));
    QVERIFY(second.discard());
}

void AppToolScanLeaveTest::sessionEndOfOtherTools()
{
    // A list of files does not hold the log off (the files are on the disk), and a tool without a page neither
    LeaveFixture fixture;
    pdf::PDFAppToolTab* list = fixture.createToolTab(QStringLiteral("pages.merge"));
    pdf::PDFAppMergeToolGUI* merge = list ? qobject_cast<pdf::PDFAppMergeToolGUI*>(LeaveFixture::getShell(list)->getGUI()) : nullptr;
    QVERIFY(merge);
    merge->addFiles({ pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("a.pdf"), 1), pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("b.pdf"), 1) });
    LeaveFixture::settle();
    QVERIFY(!list->getLossText().isEmpty());
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen());
    int cancelCount = 0;
    QCOMPARE(LeaveFixture::endSession(&cancelCount), Outcome::NoChanges);
    QCOMPARE(cancelCount, 0);
}

// ------------------------------------------------------------------ the save

/// Rejects the dialog of a save at the moment, when its bytes go into the file (the write cannot be stopped)
class CancelDuringWrite : public QObject
{
    Q_OBJECT

public:
    explicit CancelDuringWrite(pdf::PDFAppScanSave* save) :
        m_save(save)
    {
        save->getDialog()->findChild<QProgressBar*>(QStringLiteral("scanSaveProgress"))->installEventFilter(this);
    }

    bool isCanceled() const { return m_isCanceled; }

    /// Runs right after the cancel, before the end of the write is told
    std::function<void()> function;

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Show && !m_isHooked)
        {
            // The runner is made after the show of the bar; its end comes from another thread, so later than this slot
            m_isHooked = true;
            QMetaObject::invokeMethod(this, &CancelDuringWrite::hookRunner, Qt::QueuedConnection);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void hookRunner()
    {
        const pdf::PDFDocumentToolRunner* runner = m_save ? m_save->findChild<pdf::PDFDocumentToolRunner*>() : nullptr;
        if (runner)
        {
            // Connected after the save: the write has begun in its slot
            connect(runner, &pdf::PDFDocumentToolRunner::runFinished, this, &CancelDuringWrite::cancel);
        }
    }

    void cancel()
    {
        if (QDialog* dialog = m_save ? m_save->getDialog() : nullptr)
        {
            m_isCanceled = true;
            dialog->reject();
            if (function)
            {
                function();
            }
        }
    }

    QPointer<pdf::PDFAppScanSave> m_save;
    bool m_isHooked = false;
    bool m_isCanceled = false;
};

void AppToolScanLeaveTest::saveWaitsForCanceledWrite()
{
    // Save as PDF… again, while the write of the canceled save still runs: the dialog says that it waits, then the save
    // goes on - never a choice, which does nothing
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    pdf::PDFAppScanSave save(scan.workspace(), nullptr);
    QSignalSpy finishedSpy(&save, &pdf::PDFAppScanSave::finished);
    const QString firstFile = fixture.path(QStringLiteral("first.pdf"));
    const QString secondFile = fixture.path(QStringLiteral("second.pdf"));
    fixture.answerSaveBy(firstFile);
    QVERIFY(save.start(fixture.window, fixture.folder()));
    CancelDuringWrite hook(&save);
    bool isStarted = false;
    QString waitingText;
    hook.function = [&]()
    {
        fixture.answerSaveBy(secondFile);
        isStarted = save.start(fixture.window, fixture.folder());
        waitingText = LeaveFixture::getTexts(save.getDialog());
    };
    QTRY_COMPARE(finishedSpy.size(), qsizetype(1));
    QVERIFY(hook.isCanceled());
    QVERIFY(isStarted);
    QVERIFY2(waitingText.contains(QStringLiteral("Finishing the last save…")), qPrintable(waitingText));
    QCOMPARE(finishedSpy.front().front().value<pdf::PDFAppScanSave::Result>(), pdf::PDFAppScanSave::Result::Saved);
    QCOMPARE(save.getFilePath(), secondFile);
    QCOMPARE(LeaveFixture::getPageCount(firstFile), 3);
    QCOMPARE(LeaveFixture::getPageCount(secondFile), 3);

    // The runner of the save is retired from the event loop: before the save of this test goes with the scope
    LeaveFixture::settle();
}

void AppToolScanLeaveTest::canceledSecondWrite()
{
    // A page came after the write of the file has begun, the file is written once more and that one is canceled: the user
    // is told that the file has only the first pages, the tool does not think that all are saved
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    const std::vector<pdf::PDFAppScanPageItem> allPages = scan.workspace()->getPages();
    std::vector<pdf::PDFAppScanPageItem> firstPages = allPages;
    firstPages.pop_back();
    QVERIFY(scan.workspace()->commitPages(firstPages, QStringLiteral("Remove")));
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QCOMPARE(fixture.window->requestCloseTab(scan.tab), pdf::PDFAppLeaveResult::Pending);
    QVERIFY(Dialogs::clickButton(scan.question(), scan.saveName()));
    pdf::PDFAppScanSave* save = scan.gui->findChild<pdf::PDFAppScanSave*>();
    QVERIFY(save && save->isRunning());
    CancelDuringWrite hook(save);
    hook.function = [&]() { scan.workspace()->commitPages(allPages, QStringLiteral("Late page")); };
    QTRY_VERIFY(hook.isCanceled());
    QTRY_VERIFY(!save->isRunning());
    LeaveFixture::settle();
    QCOMPARE(LeaveFixture::getPageCount(file), 2);
    QVERIFY(scan.isOpen());
    QCOMPARE(scan.pageCount(), size_t(3));
    QVERIFY(scan.gui->hasUnsavedWork());
    const QString message = scan.toolTab()->getToolPage()->getTabView()->getStatusBar()->getMessage();
    QVERIFY2(message.contains(QStringLiteral("has only the first 2 pages")), qPrintable(message));
    fixture.window->requestCloseTab(scan.tab);
    QVERIFY(LeaveFixture::asksAbout(scan, 3));
    QVERIFY(scan.keep());
}

/// Calls a function from the event loop after each new child of an object
class ChildHook : public QObject
{
    Q_OBJECT

public:
    ChildHook(QObject* object, std::function<void()> function) : m_function(std::move(function)) { object->installEventFilter(this); }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ChildAdded)
        {
            QMetaObject::invokeMethod(this, [this]() { m_function(); }, Qt::QueuedConnection);
        }
        return QObject::eventFilter(watched, event);
    }

private:
    std::function<void()> m_function;
};

void AppToolScanLeaveTest::canceledBeforeSecondWrite()
{
    // The file with two pages is written, a page has come meanwhile, the user cancels while the PDF with it is made: the
    // file is there, so "not saved" would not be true
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(false);
    QVERIFY(scan.isOpen() && fixture.scanSheets(scan, 3));
    const std::vector<pdf::PDFAppScanPageItem> allPages = scan.workspace()->getPages();
    std::vector<pdf::PDFAppScanPageItem> firstPages = allPages;
    firstPages.pop_back();
    QVERIFY(scan.workspace()->commitPages(firstPages, QStringLiteral("Remove")));
    pdf::PDFAppScanSave save(scan.workspace(), nullptr);
    QSignalSpy finishedSpy(&save, &pdf::PDFAppScanSave::finished);
    const QString file = fixture.path(QStringLiteral("saved.pdf"));
    fixture.answerSaveBy(file);
    QVERIFY(save.start(fixture.window, fixture.folder()));
    int runnerCount = 0;
    ChildHook hook(&save, [&]()
    {
        if (!save.findChild<pdf::PDFDocumentToolRunner*>() || !save.isRunning())
        {
            return;
        }
        ++runnerCount;
        if (runnerCount == 1)
        {
            scan.workspace()->commitPages(allPages, QStringLiteral("Late page"));
        }
        else if (save.getDialog())
        {
            save.getDialog()->reject();
        }
    });
    QTRY_COMPARE(finishedSpy.size(), qsizetype(1));
    QCOMPARE(runnerCount, 2);
    QCOMPARE(finishedSpy.front().front().value<pdf::PDFAppScanSave::Result>(), pdf::PDFAppScanSave::Result::PartlySaved);
    QCOMPARE(save.getFilePath(), file);
    QCOMPARE(save.getSavedPages(), firstPages);
    QCOMPARE(LeaveFixture::getPageCount(file), 2);

    // The runner of the save is retired from the event loop: before the save of this test goes with the scope
    LeaveFixture::settle();
}

// ------------------------------------------------------------------ what the tab says

void AppToolScanLeaveTest::tabOfDocument()
{
    // The dot of the tab of a document belongs to the pages of the tool, the document itself is not changed: no save, no
    // question about it
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen());
    pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const int index = tabBar->currentIndex();
    QVERIFY(!tabBar->isTabUnsaved(index));
    QVERIFY(fixture.scanSheets(scan, 2));
    LeaveFixture::settle();
    QVERIFY(scan.tab->getPage()->hasUnsavedWork());
    QVERIFY(tabBar->isTabUnsaved(index));
    QVERIFY(!scan.documentTab()->getDocument()->isModified());

    // The dot stays while the PDF is made, and goes with the pages
    scan.shell()->confirm();
    LeaveFixture::settle();
    QVERIFY(tabBar->isTabUnsaved(index));
    QVERIFY(LeaveFixture::waitForState(scan.shell(), ShellState::Deciding));
    scan.shell()->getResultDialog()->reject();
    LeaveFixture::settle();
    QVERIFY(scan.keep());
    QVERIFY(scan.workspace()->commitPages({ }, QStringLiteral("Remove")));
    LeaveFixture::settle();
    QVERIFY(!tabBar->isTabUnsaved(index));
    scan.workspace()->undo();
    LeaveFixture::settle();
    QVERIFY(tabBar->isTabUnsaved(index));
    scan.shell()->cancel();
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.gui);
    LeaveFixture::settle();
    QVERIFY(!tabBar->isTabUnsaved(index));
}

void AppToolScanLeaveTest::tabProgress_data()
{
    LeaveFixture::addTabKinds();
}

void AppToolScanLeaveTest::tabProgress()
{
    // The frame -scanning: the line below the title of the tab during a scan; the tab bar hears of a new percent only
    QFETCH(bool, isInDocument);
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(isInDocument);
    QVERIFY(scan.isOpen());
    const pdf::PDFDocumentTabBar* tabBar = fixture.window->getTabBar();
    const int index = tabBar->currentIndex();
    QVERIFY(tabBar->getTabProgress(index) < 0.0);
    QVERIFY(fixture.holdScan(scan, 1));
    LeaveFixture::settle();
    const double progress = tabBar->getTabProgress(index);
    QVERIFY2(progress >= 0.0 && progress <= 1.0, qPrintable(QString::number(progress)));
    QCOMPARE(progress, scan.workspace()->getScanSnapshot().percentage / 100.0);

    // The messages of the driver without a new percent
    QSignalSpy titleSpy(scan.tab->getPage(), &pdf::PDFAppPage::titleChanged);
    QSignalSpy stateSpy(scan.gui.data(), &pdf::PDFDocumentToolGUI::ownTabStateChanged);
    for (int i = 0; i < 5; ++i)
    {
        Q_EMIT scan.workspace()->scanProgressChanged();
    }
    QCOMPARE(titleSpy.size(), qsizetype(0));
    QCOMPARE(stateSpy.size(), qsizetype(0));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!scan.workspace()->isScanning());
    LeaveFixture::settle();
    QVERIFY(tabBar->getTabProgress(index) < 0.0);
}

void AppToolScanLeaveTest::statusItemsOfDocument()
{
    // In the tab of a document the status bar says the page and the zoom of the canvas, not of the hidden document
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen());
    const pdf::PDFAppDocumentStatusBar* statusBar = scan.documentTab()->getView()->getStatusBar();
    QVERIFY2(statusBar->getPageText().isEmpty(), qPrintable(statusBar->getPageText()));
    QVERIFY(!statusBar->getZoomItem()->isVisible() || statusBar->getZoomText().isEmpty());
    QVERIFY(fixture.scanSheets(scan, 3));
    LeaveFixture::settle();
    QCOMPARE(statusBar->getPageText(), QStringLiteral("Page 1 / 3"));
    scan.gui->getCanvas()->findChild<QAbstractButton*>(QStringLiteral("scanZoomActual"))->click();
    LeaveFixture::settle();
    QCOMPARE(statusBar->getZoomText(), QStringLiteral("100 %"));

    // During the next scan no page is shown
    QVERIFY(fixture.holdScan(scan, 3));
    LeaveFixture::settle();
    QVERIFY2(statusBar->getPageText().isEmpty(), qPrintable(statusBar->getPageText()));
    scan.workspace()->stopScan();
    fixture.scanner->releasePages();
    QTRY_VERIFY(!scan.workspace()->isScanning());

    // They go with the tool
    LeaveFixture::settle();
    QCOMPARE(statusBar->getPageText(), QStringLiteral("Page 4 / 6"));
    scan.shell()->cancel();
    QVERIFY(scan.discard());
    QTRY_VERIFY(!scan.gui);
    LeaveFixture::settle();
    QVERIFY(!scan.documentTab()->getView()->hasToolStatusItems());
    QVERIFY2(statusBar->getPageText().isEmpty() && statusBar->getZoomText().isEmpty(), qPrintable(statusBar->getPageText() + statusBar->getZoomText()));
}

void AppToolScanLeaveTest::documentIsNotReloaded()
{
    // Another program writes the file of the document: a reload may close the tool (a password, a damaged file), so it
    // waits until the pages are saved or thrown away
    LeaveFixture fixture;
    ScanTab scan = fixture.openScan(true);
    QVERIFY(scan.isOpen());
    QVERIFY(!scan.tab->getPage()->isDocumentReloadDeferred());
    QVERIFY(fixture.holdScan(scan, 0));
    QVERIFY(scan.tab->getPage()->isDocumentReloadDeferred());
    fixture.scanner->letPages(1);
    QTRY_COMPARE(scan.pageCount(), size_t(1));
    scan.workspace()->stopScan();
    fixture.scanner->releasePages();
    QTRY_VERIFY(!scan.workspace()->isScanning());
    QVERIFY(scan.tab->getPage()->isDocumentReloadDeferred());
    scan.shell()->confirm();
    QCOMPARE(scan.shell()->getState(), ShellState::Running);
    QVERIFY(scan.tab->getPage()->isDocumentReloadDeferred());
    QVERIFY(LeaveFixture::waitForState(scan.shell(), ShellState::Deciding));
    scan.shell()->getResultDialog()->reject();
    LeaveFixture::settle();
    QVERIFY(scan.keep());
    QVERIFY(scan.workspace()->commitPages({ }, QStringLiteral("Remove")));
    QVERIFY(!scan.tab->getPage()->isDocumentReloadDeferred());
}

QTEST_MAIN(AppToolScanLeaveTest)

#include "tst_apptoolscanleavetest.moc"
