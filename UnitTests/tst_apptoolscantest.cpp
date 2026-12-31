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

// The page of Scan to PDF (convert.scan) over the fake scanner: the whole way from the search to the document in both
// hosts, the workspace of the parts (settings, pages, history, preview), two tabs, the leave during a scan, the changes
// of the language and of the document meanwhile. The packages S4 - S6 add their rows here.

#include "appasyncdialogs.h"
#include "apptoolowntabfixture.h"
#include "testscannerbackend.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappleaveflow.h"
#include "pdfappmainwindow.h"
#ifndef PDF4QT_NO_MCP
#include "pdfappmcpcatalogtools.h"
#endif
#include "pdfappscanworkspace.h"
#include "pdfappundostack.h"
#include "pdfapptoolgui_scan.h"
#include "pdfapptoolresultdialog.h"
#include "pdfapptooltab.h"
#include "pdfapptooltoolbar.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfscannerservice.h"
#include "pdfwidgetstyle.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QPushButton>
#include <QSignalSpy>
#include <QThread>
#include <QtTest>

#include <memory>

using Phase = pdf::PDFAppScanWorkspace::Phase;
using Kind = pdf::PDFScannerError::Kind;
using Tool = pdf::PDFDocumentToolScan;
using ShellState = pdf::PDFDocumentToolShell::State;

class AppToolScanTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void toolIsRegistered();
    void ownTabScansIntoNewDocument();
    void documentTabAddsPages();
    void phasesOfSearch();
    void unavailable();
    void settingsFollowScanner();
    void offeredPapers();
    void lastValues();
    void historyOfPages();
    void replacedPage();
    void previewIsNoPage();
    void stopKeepsPages();
    void stopOfSilentPreview();
    void errorKeepsPages();
    void scannerUsedInAnotherTab();
    void leaveAsksForPages();
    void ownTabAsksForPages();
    void closeWhileDriverHangs();
    void tryAgainScansTheRest_data();
    void tryAgainScansTheRest();
    void tryAgainAfterTwoErrors();
    void newSearchAfterNothing();
    void usedScannerStays();
    void libraryInstalledMeanwhile();
    void reloadDuringOtherScan();
    void tooLargePageIsRefused();
    void stoppedScanIsStopping();
    void workspaceDeletedByBusyChange();
    void languageChangedWhileScanning();
    void documentLockedWhileScanning();
    void screenshots();

private:
    static QString toolId() { return QString::fromLatin1(Tool::TOOL_ID); }
};

/// The application with the fake scanner and the open tool
class ScanFixture : public pdftest::AppToolOwnTabFixture
{
public:
    explicit ScanFixture(std::shared_ptr<TestScannerBackend> backend = TestScannerBackend::createStandard()) :
        scanner(std::move(backend))
    {
        context->setScannerBackend(scanner);
    }

    static QString toolId() { return QString::fromLatin1(Tool::TOOL_ID); }

    static pdf::PDFAppScanToolGUI* getGUI(const pdf::PDFDocumentToolShell* shell)
    {
        return shell ? qobject_cast<pdf::PDFAppScanToolGUI*>(shell->getGUI()) : nullptr;
    }

    /// The tool in its own tab with the first scanner ready, 75 dpi and A5 (437 x 620 pixels a page)
    pdf::PDFAppScanToolGUI* openOwnTab(QPointer<pdf::PDFAppToolTab>* tab)
    {
        *tab = createToolTab(toolId());
        return prepare(getGUI(getShell(tab->data())));
    }

    /// The tool in the tab of a document of \p pageCount pages
    pdf::PDFAppScanToolGUI* openInDocument(int pageCount, QPointer<pdf::PDFAppDocumentTab>* tab)
    {
        *tab = openDocument(pageCount);
        return prepare(tab->data() ? getGUI(openTool(tab->data(), toolId())) : nullptr);
    }

    static pdf::PDFAppScanToolGUI* prepare(pdf::PDFAppScanToolGUI* gui)
    {
        pdf::PDFAppScanWorkspace* workspace = gui ? gui->getWorkspace() : nullptr;
        if (!workspace || !waitFor([workspace]() { return workspace->getPhase() == Phase::Ready; }))
        {
            return nullptr;
        }
        pdf::PDFAppScanSettings settings = workspace->getSettings();
        settings.source = pdf::PDFScanSource::Feeder;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace->setSettings(settings);
        return workspace->getSettings() == settings ? gui : nullptr;
    }

    /// Scans and waits for the end
    static bool scan(pdf::PDFAppScanWorkspace* workspace)
    {
        return workspace->startScan() && waitFor([workspace]() { return !workspace->isScanning(); });
    }

    static std::vector<int> getNumbers(const pdf::PDFAppScanWorkspace* workspace)
    {
        std::vector<int> numbers;
        for (const pdf::PDFAppScanPageItem& item : workspace->getPages())
        {
            numbers.push_back(TestScannerBackend::getPageNumber(item.page.getThumbnail()));
        }
        return numbers;
    }

    std::shared_ptr<TestScannerBackend> scanner;
};

void AppToolScanTest::initTestCase()
{
    QVERIFY2(pdf::PDFScannerBackendFactory::isRealBackendRefused(), "testscannerguard.cpp is not a part of this test");
    QApplication::setStyle(new pdf::PDFWidgetStyle());
}

void AppToolScanTest::cleanup()
{
    QTRY_VERIFY(!QApplication::activeModalWidget());
}

void AppToolScanTest::toolIsRegistered()
{
    // The catalog (plan 6.5, QS.11): its own tab and the tab of a document, the three tools after it; no assistant sees it
    const pdf::PDFDocumentToolCatalogEntry* entry = pdf::PDFDocumentToolCatalog::findTool(toolId());
    QVERIFY(entry);
    QVERIFY(entry->hasOwnTab());
    QVERIFY(entry->hasDocumentHost());
    QCOMPARE(entry->getExternalDependency(), pdf::PDFDocumentToolExternalDependency::Scanner);
    QCOMPARE(entry->getDefaultSuccessors(), (QStringList{ QStringLiteral("convert.ocr"), QStringLiteral("pages.prepare-scans"), QStringLiteral("optimize.compress") }));
    QCOMPARE(entry->getPossibleResultKinds(), (std::vector<pdf::PDFDocumentToolResultKind>{ pdf::PDFDocumentToolResultKind::NewDocument, pdf::PDFDocumentToolResultKind::ChangeDocument }));

    ScanFixture fixture;
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
#ifndef PDF4QT_NO_MCP
    QVERIFY(pdf::PDFAppMcpCatalogTools::isExcluded(toolId()));
#endif
    QCOMPARE(fixture.scanner->getSearchCount(), 0);
}

void AppToolScanTest::ownTabScansIntoNewDocument()
{
    // End to end: Home -> own tab -> Scan -> Create PDF -> the document takes the place of the tab
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFDocumentToolShell* shell = ScanFixture::getShell(tab);
    QCOMPARE(tab->getTabTitle(), QStringLiteral("New document"));
    QVERIFY(!gui->isConfirmEnabled());
    QCOMPARE(gui->getConfirmRefusalReason(), QStringLiteral("Scan a page first"));
    QVERIFY(!gui->getDestination().hasDocument);
    QVERIFY(!tab->isTabUnsaved());

    fixture.scanner->holdPages();
    fixture.scanner->letPages(2);
    QVERIFY(gui->getScanButton());
    QVERIFY(gui->getScanButton()->isEnabled());
    gui->getScanButton()->click();
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QTRY_COMPARE(workspace->getPages().size(), size_t(2));

    // The scan is the work of the tool: Stop with the number of the pages in the place of the main button
    QCOMPARE(workspace->getPhase(), Phase::Scanning);
    QCOMPARE(gui->getToolbar()->getMode(), pdf::PDFAppToolToolbar::Mode::Running);
    QTRY_COMPARE(gui->getStopText(), QStringLiteral("Stop (2)"));
    QCOMPARE(gui->getConfirmRefusalReason(), QStringLiteral("The scanner is working"));
    QVERIFY(!gui->getScanButton()->isEnabled());
    QVERIFY(tab->isTabUnsaved());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(gui->getToolbar()->getMode(), pdf::PDFAppToolToolbar::Mode::Editing);
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3 }));
    QCOMPARE(gui->getScanButton()->text(), QStringLiteral("Scan More"));
    QCOMPARE(workspace->getCurrentPageId(), workspace->getPages().front().id);

    QVERIFY(gui->isConfirmEnabled());
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Create PDF"));
    shell->confirm();
    QVERIFY(ScanFixture::waitForState(shell, ShellState::Deciding));
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->getResultKind(), pdf::PDFAppToolResultDialog::ResultKind::NewDocument);
    QVERIFY(!workspace->isEditable());
    dialog->confirm();
    QTRY_VERIFY(!tab);
    pdf::PDFAppDocumentTab* documentTab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab());
    QVERIFY(documentTab);
    QTRY_VERIFY(documentTab->getDocument()->isReady());
    QCOMPARE(documentTab->getDocument()->getPageCount(), pdf::PDFInteger(3));

    // A5 by its pixels: 437 x 620 at 75 dpi in points
    const QSizeF size = documentTab->getDocument()->getDocument()->getCatalog()->getPage(0)->getMediaBox().size();
    QVERIFY(qAbs(size.width() - 437 * 72.0 / 75.0) < 0.01);
    QVERIFY(qAbs(size.height() - 620 * 72.0 / 75.0) < 0.01);
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanTest::documentTabAddsPages()
{
    // The pages are added after the last page of the document as one step of its Undo
    ScanFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(2, &tab);
    QVERIFY(gui);
    QVERIFY(gui->getDestination().hasDocument);
    QCOMPARE(gui->getDestination().documentPageCount, pdf::PDFInteger(2));
    QVERIFY(gui->getDestination().addRefusal.isEmpty());
    QVERIFY(!gui->getDestination().isAddedToDocument);
    QVERIFY(ScanFixture::scan(gui->getWorkspace()));
    gui->setAddedToDocument(true);
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Add 3 Pages"));

    pdf::PDFDocumentToolShell* shell = ScanFixture::getShell(tab.data());
    shell->confirm();
    QVERIFY(ScanFixture::waitForState(shell, ShellState::Deciding));
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::Keep);
    dialog->confirm();
    QTRY_COMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(5));
    ScanFixture::settle();
    QVERIFY(!ScanFixture::getShell(tab.data()));
    QVERIFY(tab->getDocument()->getUndoStack()->canUndo());
    tab->getDocument()->getUndoStack()->undo();
    QCOMPARE(tab->getDocument()->getPageCount(), pdf::PDFInteger(2));
    QVERIFY(!tab->getDocument()->getUndoStack()->canUndo());
}

void AppToolScanTest::phasesOfSearch()
{
    // The tool opens at once, the search runs beside it; a scanner connected later is found by Reload devices
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setDevices({ });
    scanner->holdSearch();
    ScanFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    pdf::PDFAppScanToolGUI* gui = ScanFixture::getGUI(ScanFixture::getShell(tab));
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QCOMPARE(workspace->getPhase(), Phase::Searching);
    QVERIFY(!workspace->canScan());
    QVERIFY(!workspace->startScan());
    scanner->releaseSearch();
    QTRY_COMPARE(workspace->getPhase(), Phase::NoScanner);

    pdf::PDFScannerDevice device;
    device.id = QString::fromLatin1(TestScannerBackend::GLASS_ID);
    device.name = QStringLiteral("Glass scanner");
    scanner->setDevices({ device });
    workspace->refreshDevices();
    QCOMPARE(workspace->getPhase(), Phase::Searching);
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    QCOMPARE(workspace->getDevice().name, QStringLiteral("Glass scanner"));
    QVERIFY(gui->getScanButton()->isEnabled());

    // The scanner is switched off: the scan says so and the list is read again
    scanner->setVanished(device.id, true);
    scanner->setDevices({ });
    QVERIFY(workspace->startScan());
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(workspace->getScanError().kind, Kind::DeviceNotFound);
    QTRY_COMPARE(workspace->getPhase(), Phase::NoScanner);
}

void AppToolScanTest::unavailable()
{
    // A build or a system without scanning: the tool opens and says why, it looks for nothing
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    ScanFixture fixture(scanner);
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    pdf::PDFAppScanToolGUI* gui = ScanFixture::getGUI(ScanFixture::getShell(tab));
    QVERIFY(gui);
    QCOMPARE(gui->getWorkspace()->getPhase(), Phase::Unavailable);
    QCOMPARE(gui->getWorkspace()->getUnavailability().kind, Kind::LibraryMissing);
    QVERIFY(!gui->getScanButton()->isEnabled());
    QCOMPARE(scanner->getSearchCount(), 0);
}

void AppToolScanTest::settingsFollowScanner()
{
    // The settings are always what the chosen source can do: its nearest resolution, a mode it has (black and white is
    // made by the coder), a paper which fits
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::Flatbed;
    settings.resolution = 1200;
    workspace->setSettings(settings);
    QCOMPARE(workspace->getSettings().resolution, 1200);
    settings.source = pdf::PDFScanSource::Feeder;
    settings.paper = pdf::PDFAppScanPaper::Legal;
    workspace->setSettings(settings);
    QCOMPARE(workspace->getSettings().resolution, 300);
    QCOMPARE(workspace->getSettings().paper, pdf::PDFAppScanPaper::Legal);

    // Another scanner has only a glass of 297 mm and no black and white mode
    QSignalSpy settingsSpy(workspace, &pdf::PDFAppScanWorkspace::settingsChanged);
    settings = workspace->getSettings();
    settings.deviceId = QString::fromLatin1(TestScannerBackend::GLASS_ID);
    settings.mode = pdf::PDFScanMode::BlackAndWhite;
    workspace->setSettings(settings);
    QCOMPARE(workspace->getPhase(), Phase::Connecting);
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    QCOMPARE(workspace->getSettings().source, pdf::PDFScanSource::Flatbed);
    QCOMPARE(workspace->getSettings().mode, pdf::PDFScanMode::BlackAndWhite);
    QCOMPARE(workspace->getSettings().paper, pdf::PDFAppScanSettings::getRegionalPaper());
    QVERIFY(settingsSpy.size() >= 1);
    settings = workspace->getSettings();
    settings.resolution = 75;
    settings.paper = pdf::PDFAppScanPaper::A5;
    workspace->setSettings(settings);
    QVERIFY(ScanFixture::scan(workspace));
    QCOMPARE(workspace->getPages().size(), size_t(1));
    QCOMPARE(workspace->getPages().front().page.getColor(), pdf::PDFScannedPage::Color::BlackAndWhite);

    // The frame of the preview is the custom area, bounded by the glass
    workspace->setCustomArea(QRectF(20.0, 30.0, 500.0, 100.0));
    QCOMPARE(workspace->getSettings().paper, pdf::PDFAppScanPaper::Custom);
    QCOMPARE(workspace->getScanArea(), QRectF(20.0, 30.0, 215.9 - 20.0, 100.0));
}

void AppToolScanTest::offeredPapers()
{
    // QS.3: only what the source can scan; Letter is 215.9 mm, a glass may be a little narrower
    using Paper = pdf::PDFAppScanPaper;
    using Settings = pdf::PDFAppScanSettings;
    pdf::PDFScanSourceCapabilities source = TestScannerBackend::createOfficeCapabilities().sources.front();
    QCOMPARE(Settings::getOfferedPapers(source), (std::vector<Paper>{ Paper::A4, Paper::A5, Paper::Letter, Paper::WholeArea, Paper::Custom }));
    source.maximumSize = QSizeF(215.0, 355.6);
    source.hasPreview = false;
    source.hasAutomaticSize = true;
    QCOMPARE(Settings::getOfferedPapers(source), (std::vector<Paper>{ Paper::Automatic, Paper::A4, Paper::A5, Paper::Letter, Paper::Legal, Paper::WholeArea }));
    source.maximumSize = QSizeF(150.0, 220.0);
    source.hasAutomaticSize = false;
    QCOMPARE(Settings::getOfferedPapers(source), (std::vector<Paper>{ Paper::A5, Paper::WholeArea }));
}

void AppToolScanTest::lastValues()
{
    // An accepted result remembers the scanner and its settings; the custom area and the sheets belong to one scan
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::FeederBothSides;
    settings.mode = pdf::PDFScanMode::Grayscale;
    settings.resolution = 100;
    settings.quality = pdf::PDFScannedPageCoder::Quality::High;
    settings.sheetCount = 1;
    workspace->setSettings(settings);
    QVERIFY(ScanFixture::scan(workspace));
    QCOMPARE(workspace->getPages().size(), size_t(2));
    pdf::PDFDocumentToolShell* shell = ScanFixture::getShell(tab);
    shell->confirm();
    QVERIFY(ScanFixture::waitForState(shell, ShellState::Deciding));
    shell->getResultDialog()->confirm();
    QTRY_VERIFY(!tab);

    tab = fixture.createToolTab(toolId());
    workspace = ScanFixture::getGUI(ScanFixture::getShell(tab))->getWorkspace();
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
    settings.sheetCount = 0;
    QCOMPARE(workspace->getSettings(), settings);
    QVERIFY(workspace->getPages().empty());

    // The application has searched already: a second tool does not search again
    QCOMPARE(fixture.scanner->getSearchCount(), 1);
}

void AppToolScanTest::historyOfPages()
{
    // The pages of one scan are one step; a command is one step; Undo and Redo of the tool act on the pages
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(!workspace->canUndo());
    QVERIFY(ScanFixture::scan(workspace));
    fixture.scanner->setFeederSheetCount(1);
    QVERIFY(ScanFixture::scan(workspace));
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3, 4 }));

    // The page 2 turned and moved to the end
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    pdf::PDFAppScanPageItem moved = pages[1];
    moved.turn = pdf::PageRotation::Rotate90;
    pages.erase(pages.begin() + 1);
    pages.push_back(moved);
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Move")));
    QVERIFY(!workspace->commitPages(pages, QStringLiteral("Nothing")));
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 3, 4, 2 }));
    QCOMPARE(workspace->createToolPages().back().turn, pdf::PageRotation::Rotate90);
    QCOMPARE(workspace->getUndoTarget()->getUndoText(), QStringLiteral("Move"));

    // All pages removed: the current page and the selection go with them, Undo brings them back with their files
    workspace->setSelection(pages[2].id, { pages[0].id, pages[2].id });
    QVERIFY(workspace->commitPages({ }, QStringLiteral("Remove")));
    QCOMPARE(workspace->getCurrentPageId(), quint64(0));
    QVERIFY(workspace->getSelectedPageIds().empty());
    QVERIFY(!gui->isConfirmEnabled());
    QVERIFY(tab->executeCommand(pdf::PDFAppCommands::undo()));
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 3, 4, 2 }));
    QVERIFY(workspace->getPages().front().page.createFrame(nullptr));
    QVERIFY(gui->isConfirmEnabled());
    workspace->undo();
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3, 4 }));
    workspace->undo();
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3 }));
    workspace->undo();
    QVERIFY(workspace->getPages().empty());
    QVERIFY(!workspace->canUndo());
    workspace->redo();
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3 }));

    // A new scan ends Redo; while it runs, the history stands
    fixture.scanner->setFeederSheetCount(1);
    fixture.scanner->holdPages();
    QVERIFY(workspace->startScan());
    QVERIFY(fixture.scanner->waitForGate());
    QVERIFY(!workspace->canUndo());
    QVERIFY(!workspace->canRedo());
    QVERIFY(!workspace->commitPages({ }, QStringLiteral("Remove")));
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QVERIFY(!workspace->canRedo());
    QVERIFY(workspace->canUndo());
}

void AppToolScanTest::replacedPage()
{
    // A bad page is scanned again: it keeps its place and its identity, loses its turn, one sheet is taken
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(ScanFixture::scan(workspace));
    std::vector<pdf::PDFAppScanPageItem> pages = workspace->getPages();
    pages[1].turn = pdf::PageRotation::Rotate180;
    QVERIFY(workspace->commitPages(pages, QStringLiteral("Turn")));
    fixture.scanner->setFeederSheetCount(5);
    QVERIFY(!workspace->startReplacement(12345));
    QVERIFY(workspace->startReplacement(pages[1].id));
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 4, 3 }));
    QCOMPARE(workspace->getPages()[1].id, pages[1].id);
    QCOMPARE(workspace->getPages()[1].turn, pdf::PageRotation::None);
    QCOMPARE(fixture.scanner->getFeederSheetCount(), 4);
    workspace->undo();
    QCOMPARE(workspace->getPages(), pages);

    // One sheet of a feeder for both sides has two pages: the front side replaces the page, the back side (6) nothing
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::FeederBothSides;
    workspace->setSettings(settings);
    QCOMPARE(workspace->getSettings().source, pdf::PDFScanSource::FeederBothSides);
    QVERIFY(workspace->startReplacement(pages[1].id));
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 5, 3 }));
}

void AppToolScanTest::previewIsNoPage()
{
    // QS.4: only the glass has a preview - its lowest resolution over the whole glass, no page, no step of Undo
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QVERIFY(!workspace->canPreview());
    QVERIFY(!workspace->startPreview());
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::Flatbed;
    settings.resolution = 600;
    workspace->setSettings(settings);
    QVERIFY(workspace->startPreview());
    QCOMPARE(workspace->getPhase(), Phase::Previewing);
    QTRY_VERIFY(!workspace->isScanning());
    QVERIFY(workspace->getPreview().isValid());
    QVERIFY(workspace->isPreviewShown());
    QVERIFY(workspace->getPages().empty());
    QVERIFY(!workspace->canUndo());
    QVERIFY(!gui->hasUnsavedWork());
    const pdf::PDFScanRequest request = fixture.scanner->getRequests().back();
    QVERIFY(request.isPreview);
    QCOMPARE(request.settings.resolution, 75);
    QCOMPARE(request.settings.area, QRectF(0.0, 0.0, 215.9, 297.0));
    QCOMPARE(workspace->getSettings().resolution, 600);

    // The scan hides it, the picture stays for the next look
    settings.resolution = 75;
    workspace->setSettings(settings);
    QVERIFY(ScanFixture::scan(workspace));
    QVERIFY(!workspace->isPreviewShown());
    workspace->setPreviewShown(true);
    QVERIFY(workspace->isPreviewShown());
}

void AppToolScanTest::stopKeepsPages()
{
    // The Stop button of the shell: the finished page stays, the tool can scan again
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    fixture.scanner->setCancelIgnored(true);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    ScanFixture::getShell(tab)->stop();
    QCOMPARE(workspace->getPhase(), Phase::Stopping);
    QCOMPARE(gui->getStopText(), QStringLiteral("Stopping…"));
    QVERIFY(!gui->isStopEnabled());
    fixture.scanner->setCancelIgnored(false);
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(ScanFixture::getNumbers(workspace), std::vector<int>{ 1 });
    QCOMPARE(workspace->getScanError().kind, Kind::None);
    QVERIFY(ScanFixture::scan(workspace));
    QVERIFY(workspace->getPages().size() > 1);
}

void AppToolScanTest::stopOfSilentPreview()
{
    // The try-out of the owner: the scanner takes the preview and sends nothing, the driver does not hear Stop. The tool
    // can be used after a moment and the next preview comes, when the driver has returned.
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.source = pdf::PDFScanSource::Flatbed;
    workspace->setSettings(settings);
    fixture.scanner->setHanging(false);
    fixture.scanner->setCancelIgnored(true);
    QVERIFY(workspace->startPreview());
    QVERIFY(fixture.scanner->waitForGate());
    ScanFixture::getShell(tab)->stop();
    QCOMPARE(workspace->getPhase(), Phase::Stopping);
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getPhase(), Phase::Ready, 30000);
    QVERIFY(!workspace->isPreviewShown());
    QCOMPARE(workspace->getScanError().kind, Kind::None);
    QVERIFY(workspace->canPreview());

    QVERIFY(workspace->startPreview());
    QCOMPARE(fixture.scanner->getScanCount(), 1);
    fixture.scanner->releaseHanging();
    QTRY_VERIFY(!workspace->isScanning());
    QVERIFY(workspace->isPreviewShown());
    QCOMPARE(fixture.scanner->getScanCount(), 2);
}

void AppToolScanTest::errorKeepsPages()
{
    // A jam on the third sheet: two pages stay, Try Again goes on with the next page and the error is gone
    ScanFixture fixture;
    fixture.scanner->setError(3, Kind::PaperJam);
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    QSignalSpy finishedSpy(workspace, &pdf::PDFAppScanWorkspace::scanFinished);
    QVERIFY(ScanFixture::scan(workspace));
    QTRY_COMPARE(finishedSpy.size(), 1);
    QCOMPARE(workspace->getScanError().kind, Kind::PaperJam);
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2 }));
    QVERIFY(gui->isConfirmEnabled());
    fixture.scanner->setError(0, Kind::None);
    QVERIFY(ScanFixture::scan(workspace));
    QCOMPARE(workspace->getScanError().kind, Kind::None);
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3 }));
}

void AppToolScanTest::scannerUsedInAnotherTab()
{
    // One scan of the application: the other tab says it and can scan as soon as the first one has ended
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> firstTab;
    QPointer<pdf::PDFAppToolTab> secondTab;
    pdf::PDFAppScanWorkspace* first = fixture.openOwnTab(&firstTab)->getWorkspace();
    pdf::PDFAppScanToolGUI* secondGui = fixture.openOwnTab(&secondTab);
    pdf::PDFAppScanWorkspace* second = secondGui->getWorkspace();
    QVERIFY(first != second);
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(first->startScan());
    QTRY_COMPARE(first->getPages().size(), size_t(1));
    QVERIFY(!first->isScannerUsedElsewhere());
    QVERIFY(second->isScannerUsedElsewhere());
    QVERIFY(!second->isScanning());
    QVERIFY(!second->startScan());
    QVERIFY(!secondGui->getScanButton()->isEnabled());
    QVERIFY(second->getPages().empty());

    // The first tab closes in the middle: the scanner is free for the second one, the page of the first is its own
    pdf::PDFDeferredDeletion::retire(firstTab.data());
    ScanFixture::settle();
    QVERIFY(!firstTab);
    QVERIFY(!second->isScannerUsedElsewhere());
    QVERIFY(secondGui->getScanButton()->isEnabled());
    fixture.scanner->releasePages();
    QVERIFY(ScanFixture::scan(second));
    QCOMPARE(ScanFixture::getNumbers(second), (std::vector<int>{ 2, 3 }));
}

void AppToolScanTest::leaveAsksForPages()
{
    // The tab of a document (plan 7): the scanned pages ask in every way of leaving, also during the scan; without a
    // page the tool closes at once
    ScanFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(1, &tab);
    QVERIFY(gui);
    QVERIFY(!gui->hasUnsavedWork());
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QPointer<QDialog> question = fixture.window->findChild<QDialog*>(QStringLiteral("toolCloseQuestion"));
    QVERIFY(question && question->isVisible());
    QVERIFY(question->findChild<QPushButton*>(QStringLiteral("toolCloseAction")));
    question->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"))->click();
    ScanFixture::settle();
    QVERIFY(tab);
    QVERIFY(gui->getWorkspace()->isScanning());
    QCOMPARE(gui->getWorkspace()->getPages().size(), size_t(1));

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    question = nullptr;
    for (QDialog* dialog : fixture.window->findChildren<QDialog*>(QStringLiteral("toolCloseQuestion")))
    {
        question = dialog->isVisible() ? dialog : question.data();
    }
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"))->click();
    ScanFixture::settle();
    QVERIFY(!tab);
    QVERIFY(!fixture.context->getScannerService()->isInUse());
}

void AppToolScanTest::ownTabAsksForPages()
{
    // The own tab: the dot and the same question
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(!tab->isTabUnsaved());
    QVERIFY(ScanFixture::scan(gui->getWorkspace()));
    QVERIFY(tab->isTabUnsaved());
    QCOMPARE(gui->getOwnTabCloseQuestion(true).title, QStringLiteral("Discard the 3 scanned pages?"));
    pdftest::NestedEventLoopGuard loopGuard;
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QDialog* question = fixture.window->findChild<QDialog*>(QStringLiteral("toolTabCloseDialog"));
    QVERIFY(question);
    QPushButton* discard = question->findChild<QPushButton*>(QStringLiteral("closeTabButton"));
    QCOMPARE(discard->text(), QStringLiteral("Discard Pages"));
    discard->click();
    ScanFixture::settle();
    QVERIFY(!tab);
}

void AppToolScanTest::closeWhileDriverHangs()
{
    // Plan 6.2: the close never waits for a driver; what comes later is heard by nobody and its files are gone
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QPointer<pdf::PDFAppScanWorkspace> workspace = gui->getWorkspace();
    fixture.scanner->setHanging(true);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    QVERIFY(fixture.scanner->waitForGate());
    const QDir folder(fixture.context->getToolTemporaryFolder());
    QCOMPARE(folder.entryList(QDir::Files).size(), qsizetype(1));
    QElapsedTimer timer;
    timer.start();
    pdf::PDFDeferredDeletion::retire(tab.data());
    ScanFixture::settle();
    QVERIFY(timer.elapsed() < 3000 * ScanFixture::getTimeoutFactor());
    QVERIFY(!tab);
    QVERIFY(!workspace);
    QCOMPARE(folder.entryList(QDir::Files).size(), qsizetype(0));
    QVERIFY(!fixture.context->getScannerService()->isInUse());

    // A new tool scans after the driver has come back
    gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QVERIFY(gui->getWorkspace()->startScan());
    QVERIFY(gui->getWorkspace()->getPages().empty());
    fixture.scanner->releaseHanging();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    QVERIFY(!gui->getWorkspace()->getPages().empty());
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanTest::tryAgainScansTheRest_data()
{
    QTest::addColumn<bool>("isBothSides");
    QTest::addColumn<int>("sheetCount");
    QTest::addColumn<int>("errorSheet");
    QTest::addColumn<int>("firstPageCount");
    QTest::addColumn<int>("restSheetCount");
    QTest::addColumn<int>("pageCount");
    QTest::newRow("one side") << false << 5 << 4 << 3 << 2 << 5;
    QTest::newRow("both sides") << true << 3 << 2 << 2 << 2 << 6;
    QTest::newRow("no sheet yet") << false << 5 << 1 << 0 << 5 << 5;
    QTest::newRow("all sheets") << false << 0 << 4 << 3 << 0 << 11;     // 12 sheets, the jammed one is not put back
}

void AppToolScanTest::tryAgainScansTheRest()
{
    // Sheets = 5, a jam on the fourth one: Try Again scans the two, which are missing, not five more
    QFETCH(bool, isBothSides);
    QFETCH(int, sheetCount);
    QFETCH(int, errorSheet);
    QFETCH(int, firstPageCount);
    QFETCH(int, restSheetCount);
    QFETCH(int, pageCount);
    ScanFixture fixture;
    pdf::PDFAppScanWorkspace workspace(fixture.context.get(), nullptr);
    workspace.start(pdf::PDFAppScanSettings());
    QTRY_COMPARE(workspace.getPhase(), Phase::Ready);
    pdf::PDFAppScanSettings settings = workspace.getSettings();
    settings.source = isBothSides ? pdf::PDFScanSource::FeederBothSides : pdf::PDFScanSource::Feeder;
    settings.resolution = 75;
    settings.paper = pdf::PDFAppScanPaper::A5;
    settings.sheetCount = sheetCount;
    workspace.setSettings(settings);
    fixture.scanner->setFeederSheetCount(12);
    fixture.scanner->setError(errorSheet, Kind::PaperJam);
    QVERIFY(ScanFixture::scan(&workspace));
    QCOMPARE(workspace.getScanError().kind, Kind::PaperJam);
    QCOMPARE(int(workspace.getPages().size()), firstPageCount);
    fixture.scanner->setError(0, Kind::None);
    QVERIFY(workspace.repeatScan());
    QTRY_VERIFY(!workspace.isScanning());
    QCOMPARE(fixture.scanner->getRequests().back().settings.sheetCount, restSheetCount);
    QVERIFY(sheetCount == 0 || int(workspace.getPages().size()) == pageCount);

    // The number of the panel is the wish of the user for the next scan
    QCOMPARE(workspace.getSettings().sheetCount, sheetCount);
}

void AppToolScanTest::tryAgainAfterTwoErrors()
{
    // The rest of the rest: five sheets with two jams are five pages
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppScanSettings settings = workspace->getSettings();
    settings.sheetCount = 5;
    workspace->setSettings(settings);
    fixture.scanner->setFeederSheetCount(20);
    fixture.scanner->setError(3, Kind::PaperJam);
    QVERIFY(ScanFixture::scan(workspace));
    QCOMPARE(workspace->getPages().size(), size_t(2));
    fixture.scanner->setError(2, Kind::PaperJam);
    QVERIFY(workspace->repeatScan());
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(workspace->getPages().size(), size_t(3));
    fixture.scanner->setError(0, Kind::None);
    QVERIFY(workspace->repeatScan());
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(workspace->getPages().size(), size_t(5));
}

void AppToolScanTest::newSearchAfterNothing()
{
    // The scanner is turned on after the first look: the tool opened again looks again. A search, which has found one, is
    // enough for the next tool.
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerDevice device;
    device.id = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
    device.name = QStringLiteral("Office scanner A4");
    for (const bool isError : { false, true })
    {
        ScanFixture fixture(scanner);
        scanner->setDevices({ });
        scanner->setListError(pdf::PDFScannerError(isError ? Kind::ServiceDisabled : Kind::None));
        const int searchCount = scanner->getSearchCount();
        pdf::PDFAppScanWorkspace first(fixture.context.get(), nullptr);
        first.start(pdf::PDFAppScanSettings());
        QTRY_COMPARE(first.getPhase(), Phase::NoScanner);
        QCOMPARE(first.getSearchError().isError(), isError);
        QCOMPARE(scanner->getSearchCount(), searchCount + 1);
        scanner->setDevices({ device });
        scanner->setListError(pdf::PDFScannerError());
        pdf::PDFAppScanWorkspace second(fixture.context.get(), nullptr);
        second.start(pdf::PDFAppScanSettings());
        QCOMPARE(second.getPhase(), Phase::Searching);
        QTRY_COMPARE(second.getPhase(), Phase::Ready);
        QCOMPARE(scanner->getSearchCount(), searchCount + 2);
        pdf::PDFAppScanWorkspace third(fixture.context.get(), nullptr);
        third.start(pdf::PDFAppScanSettings());
        QCOMPARE(third.getPhase(), Phase::Ready);
        ScanFixture::settle();
        QCOMPARE(scanner->getSearchCount(), searchCount + 2);
    }
}

void AppToolScanTest::usedScannerStays()
{
    // The remembered scanner is off, the pages come from the other one. The remembered one, which is turned on then, does
    // not take its place in the middle of the document.
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerDevice office;
    office.id = QString::fromLatin1(TestScannerBackend::OFFICE_ID);
    office.name = QStringLiteral("Office scanner A4");
    pdf::PDFScannerDevice glass;
    glass.id = QString::fromLatin1(TestScannerBackend::GLASS_ID);
    glass.name = QStringLiteral("Glass scanner");
    for (const bool isScanned : { false, true })
    {
        scanner->setDevices({ office });
        ScanFixture fixture(scanner);
        pdf::PDFAppScanWorkspace workspace(fixture.context.get(), nullptr);
        pdf::PDFAppScanSettings settings;
        settings.deviceId = glass.id;
        settings.resolution = 75;
        settings.paper = pdf::PDFAppScanPaper::A5;
        workspace.start(settings);
        QTRY_COMPARE(workspace.getPhase(), Phase::Ready);
        QCOMPARE(workspace.getDevice().id, office.id);
        if (isScanned)
        {
            QVERIFY(ScanFixture::scan(&workspace));
        }
        scanner->setDevices({ office, glass });
        workspace.refreshDevices();
        QTRY_VERIFY(!workspace.isSearching() && workspace.getPhase() == Phase::Ready);
        QCOMPARE(workspace.getDevices().size(), size_t(2));

        // Without a scan the wish of the user is still the remembered one
        QCOMPARE(workspace.getDevice().id, isScanned ? office.id : glass.id);
    }
}

void AppToolScanTest::libraryInstalledMeanwhile()
{
    // Linux: the library is installed while the tool is open; Try Again finds it without a new start of the application
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setAvailability(pdf::PDFScannerError(Kind::LibraryMissing));
    ScanFixture fixture(scanner);
    pdf::PDFAppScanWorkspace workspace(fixture.context.get(), nullptr);
    workspace.start(pdf::PDFAppScanSettings());
    QCOMPARE(workspace.getPhase(), Phase::Unavailable);
    QCOMPARE(workspace.getUnavailability().kind, Kind::LibraryMissing);
    QVERIFY(workspace.canRefreshDevices());
    workspace.refreshDevices();
    ScanFixture::settle();
    QCOMPARE(workspace.getPhase(), Phase::Unavailable);
    scanner->setAvailability(pdf::PDFScannerError());
    workspace.refreshDevices();
    QTRY_COMPARE(workspace.getPhase(), Phase::Ready);
}

void AppToolScanTest::reloadDuringOtherScan()
{
    // A system, which cannot search beside a scan: Reload devices of the other tab is disabled until the scan has ended,
    // not refused after a click
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    scanner->setSearchConcurrent(false);
    ScanFixture fixture(scanner);
    pdf::PDFAppScanWorkspace first(fixture.context.get(), nullptr);
    pdf::PDFAppScanWorkspace second(fixture.context.get(), nullptr);
    first.start(pdf::PDFAppScanSettings());
    second.start(pdf::PDFAppScanSettings());
    QTRY_COMPARE(first.getPhase(), Phase::Ready);
    QTRY_COMPARE(second.getPhase(), Phase::Ready);
    QVERIFY(first.canRefreshDevices() && second.canRefreshDevices());
    QSignalSpy stateSpy(&second, &pdf::PDFAppScanWorkspace::stateChanged);
    scanner->holdPages();
    QVERIFY(first.startScan());
    QVERIFY(!first.canRefreshDevices());
    QVERIFY(!second.canRefreshDevices());
    QVERIFY(!stateSpy.isEmpty());
    const int searchCount = scanner->getSearchCount();
    second.refreshDevices();
    ScanFixture::settle();
    QCOMPARE(scanner->getSearchCount(), searchCount);
    first.stopScan();
    scanner->releasePages();
    QTRY_VERIFY(!first.isScanning());
    QTRY_VERIFY(second.canRefreshDevices());
    QCOMPARE(scanner->getViolations(), QStringList());
}

void AppToolScanTest::tooLargePageIsRefused()
{
    // Legal at 1200 dpi has 171 million pixels, a page at most 160: Scan is refused before the scanner works on it for
    // minutes. The largest resolution, which fits, is 600 dpi (43 million).
    std::shared_ptr<TestScannerBackend> scanner = TestScannerBackend::createStandard();
    pdf::PDFScannerCapabilities capabilities = TestScannerBackend::createOfficeCapabilities();
    for (pdf::PDFScanSourceCapabilities& source : capabilities.sources)
    {
        source.resolutions = { 75, 300, 600, 1200 };
        source.maximumSize = QSizeF(215.9, 355.6);
    }
    scanner->setCapabilities(QString::fromLatin1(TestScannerBackend::OFFICE_ID), capabilities);
    ScanFixture fixture(scanner);
    pdf::PDFAppScanWorkspace workspace(fixture.context.get(), nullptr);
    workspace.start(pdf::PDFAppScanSettings());
    QTRY_COMPARE(workspace.getPhase(), Phase::Ready);
    pdf::PDFAppScanSettings settings = workspace.getSettings();
    settings.source = pdf::PDFScanSource::Flatbed;
    settings.paper = pdf::PDFAppScanPaper::Legal;
    settings.resolution = 1200;
    workspace.setSettings(settings);
    QVERIFY(workspace.isPageTooLarge());
    QCOMPARE(workspace.getLargestPossibleResolution(), 600);
    QVERIFY(!workspace.canScan());
    QVERIFY(!workspace.startScan());
    QVERIFY(!workspace.isScanning());
    QCOMPARE(scanner->getScanCount(), 0);

    // The preview may help: its frame makes the page smaller
    QVERIFY(workspace.canPreview());
    workspace.setCustomArea(QRectF(0.0, 0.0, 100.0, 100.0));
    QVERIFY(!workspace.isPageTooLarge());
    QVERIFY(workspace.canScan());
    settings.paper = pdf::PDFAppScanPaper::Legal;
    settings.resolution = 600;
    workspace.setSettings(settings);
    QVERIFY(!workspace.isPageTooLarge());
    QVERIFY(workspace.canScan());
}

void AppToolScanTest::stoppedScanIsStopping()
{
    // From Stop to the end the tool says that it stops, also when the scanner has ended before the tool hears of it: no
    // look at it says "Scanning" again
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    pdf::PDFAppScanWorkspace* workspace = gui->getWorkspace();
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    workspace->stopScan();
    QCOMPARE(workspace->getPhase(), Phase::Stopping);
    QElapsedTimer timer;
    timer.start();
    while (workspace->getScanSnapshot().state != pdf::PDFScanSnapshot::State::Finished && timer.elapsed() < 5000 * ScanFixture::getTimeoutFactor())
    {
        QThread::msleep(1);     // No event of the application: the end is not told yet
    }
    QCOMPARE(workspace->getScanSnapshot().state, pdf::PDFScanSnapshot::State::Finished);
    QCOMPARE(workspace->getPhase(), Phase::Stopping);
    QCOMPARE(gui->getStopText(), QStringLiteral("Stopping…"));
    fixture.scanner->releasePages();
    QTRY_COMPARE(workspace->getPhase(), Phase::Ready);
}

void AppToolScanTest::workspaceDeletedByBusyChange()
{
    // The service tells the other tools that the scanner is used from inside of the start (and that it is free from
    // inside of the end) of a scan. A slot, which closes the tool then, leaves no scan behind, which nobody could stop.
    ScanFixture fixture;
    pdf::PDFScannerService* service = fixture.context->getScannerService();
    for (const bool isAtEnd : { false, true })
    {
        QPointer<pdf::PDFAppScanWorkspace> workspace = new pdf::PDFAppScanWorkspace(fixture.context.get(), nullptr);
        workspace->start(pdf::PDFAppScanSettings());
        QTRY_COMPARE(workspace->getPhase(), Phase::Ready);

        // Connected after the workspace, so its own slots have run
        QObject context;
        connect(service, &pdf::PDFScannerService::busyChanged, &context, [service, workspace, isAtEnd]()
        {
            if (service->isInUse() != isAtEnd)
            {
                delete workspace.data();
            }
        });
        QCOMPARE(workspace->startScan(), isAtEnd);
        QTRY_VERIFY(!workspace);
        QVERIFY(!service->isInUse());
    }
    QCOMPARE(fixture.scanner->getViolations(), QStringList());
}

void AppToolScanTest::languageChangedWhileScanning()
{
    // The parts are made again (the canvas stays), the workspace and the scan go on
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    QPointer<pdf::PDFAppScanWorkspace> workspace = gui->getWorkspace();
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(workspace->startScan());
    QTRY_COMPARE(workspace->getPages().size(), size_t(1));
    QPointer<pdf::PDFAppScanPageList> list = gui->getPageList();
    QPointer<pdf::PDFAppScanCanvas> canvas = gui->getCanvas();
    QVERIFY(list && canvas);
    QEvent event(QEvent::LanguageChange);
    QCoreApplication::sendEvent(fixture.window, &event);
    ScanFixture::settle();
    QVERIFY(gui->getPageList() && gui->getPageList() != list);
    QCOMPARE(gui->getCanvas(), canvas.data());
    QCOMPARE(gui->getWorkspace(), workspace.data());
    QVERIFY(workspace->isScanning());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!workspace->isScanning());
    QCOMPARE(ScanFixture::getNumbers(workspace), (std::vector<int>{ 1, 2, 3 }));
    QCOMPARE(gui->getPageList()->getModel()->rowCount(), 3);
    QCOMPARE(gui->getPageList()->getHeader()->getSubtitleLabel()->text(), QStringLiteral("3 pages · 75 dpi, color"));
}

void AppToolScanTest::documentLockedWhileScanning()
{
    // The scan does not depend on the document; only the destination does: a locked document takes no pages, a new
    // document is possible
    ScanFixture fixture;
    QPointer<pdf::PDFAppDocumentTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openInDocument(1, &tab);
    QVERIFY(gui);
    gui->setAddedToDocument(true);
    fixture.scanner->holdPages();
    fixture.scanner->letPages(1);
    QVERIFY(gui->getWorkspace()->startScan());
    QTRY_COMPARE(gui->getWorkspace()->getPages().size(), size_t(1));
    tab->getDocument()->setLocked(true);
    ScanFixture::settle();
    QPointer<pdf::PDFAppScanToolGUI> guard(gui);
    QVERIFY(guard);
    QVERIFY(!gui->getDestination().addRefusal.isEmpty());
    fixture.scanner->releasePages();
    QTRY_VERIFY(!gui->getWorkspace()->isScanning());
    QVERIFY(!gui->isConfirmEnabled());
    QCOMPARE(gui->getConfirmRefusalReason(), gui->getDestination().addRefusal);
    gui->setAddedToDocument(false);
    QVERIFY(gui->isConfirmEnabled());
    gui->setAddedToDocument(true);
    QVERIFY(!gui->getDestination().isAddedToDocument);
}

void AppToolScanTest::screenshots()
{
    // Pictures for the eyes (PDF4QT_APP_SCREENSHOTS=<folder>)
    ScanFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab;
    pdf::PDFAppScanToolGUI* gui = fixture.openOwnTab(&tab);
    QVERIFY(gui);
    fixture.screenshot(QStringLiteral("scan-ready"));
    QVERIFY(ScanFixture::scan(gui->getWorkspace()));
    ScanFixture::settle();
    fixture.screenshot(QStringLiteral("scan-scanned"));
}

QTEST_MAIN(AppToolScanTest)

#include "tst_apptoolscantest.moc"
