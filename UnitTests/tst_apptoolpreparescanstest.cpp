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

// Prepare Scanned Pages (pages.prepare-scans) in the application, joint stage O5 + O6 + O8, the skeleton of K12: the
// tool is registered with the others (stage O7), its page opens in the document tab and closes, the hooks of the shell
// follow the session of the tool (a scripted session stands in for the core, as the tests of the packages PREPPAGE and
// PREPVIEWS do), a run gets its own tool with the plan of the session, an assistant is not offered the tool. The
// expected texts are the texts of the frames convert-prepare-scans*. The package PREPPAGE adds its rows here (frames
// r1.0, r1.1, r1.4, r1.5, the lists of r1.6): the canvas host, the current page, the toolbar and its menus, the
// detection, the page list, the canvas with its drags and keys, the right panel, the status texts and the deletion
// order. No row reads a model or a file outside of its temporary folder.

#include "apptoolshellfixture.h"
#include "toolkeystester.h"

#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappplaintext.h"
#include "pdfapppreparefacts.h"
#ifndef PDF4QT_NO_MCP
#include "pdfappmcpcatalogtools.h"
#endif
#include "pdfappocrpagedelegate.h"
#include "pdfappocrrecognitioncard.h"
#include "pdfapppreparecanvas.h"
#include "pdfapppreparelist.h"
#include "pdfapppreparepage.h"
#include "pdfapppreparepanel.h"
#include "pdfapppreparelayer.h"
#include "pdfappprepareresult.h"
#include "pdfapppreparetable.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappocrengine.h"
#include "pdfappocrworkspace.h"
#include "pdfapptoolresultdialog.h"
#include "pdfappworkspace.h"
#include "pdfcomponentpanels.h"
#include "pdfappundostack.h"
#include "pdfdocumenttoolusage.h"
#include "pdfmessagebox.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptooltoolbar.h"
#include "pdfapptoolundotarget.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolshell.h"
#include "pdffluentwidgets.h"
#include "pdfsettingdefinitions.h"

#include "pdfcatalog.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumenttoolsuggestions.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrmodel.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfpage.h"
#include "pdfscanpreparationsession.h"
#include "pdfsecurityhandler.h"
#include "pdfappcommand.h"

#include <QtTest>
#include <QAction>
#include <QCheckBox>
#include <QFocusEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <memory>

using pdftest::AppToolShellFixture;

/// A session the row scripts: what its forecast says, whether a detection runs, the plan it gives, what it was asked.
/// PREPPAGE: the pages of the revision with their settings and facts, the checked pages, the defaults, the check of a
/// setting by a hand-written rule, the undo of the writes, the detection by hand (finishDetection), the copy and the
/// reset as calls the row reads.
class ScriptedPreparationSession : public pdf::PDFScanPreparationSession
{
    Q_OBJECT

public:
    explicit ScriptedPreparationSession(QObject* parent) : pdf::PDFScanPreparationSession(parent) { }

    using Settings = pdf::PDFScanPreparationPageSettings;
    using Facts = pdf::PDFScanPreparationPageFacts;

    virtual pdf::PDFScanPreparationForecast getForecast() const override { return forecast; }
    virtual bool isDetecting() const override { return isDetectionRunning; }
    virtual void stopDetection() override { ++stops; }
    virtual void cancel() override { ++*cancels; }

    virtual pdf::PDFScanPreparationToolPlan createPlan(pdf::PDFScanPreparation::LayerAction layerAction) const override
    {
        lastLayerAction = layerAction;
        ++plans;
        planSettings = settings;
        return plan;
    }

    // ---- PREPPAGE: the revision and the pages
    virtual pdf::PDFOCRPartOutcome setRevision(pdf::PDFOCRRevisionEnvironmentPointer environment, const pdf::PDFOCRDocumentFacts& documentFacts) override
    {
        Q_UNUSED(documentFacts);
        ++revision;
        setPageCount(scriptedPageCount >= 0 ? scriptedPageCount : (environment ? environment->getPageCount() : 0));
        Q_EMIT revisionChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual quint64 getRevision() const override { return revision; }
    virtual pdf::PDFInteger getPageCount() const override { return pdf::PDFInteger(settings.size()); }

    virtual pdf::PDFScanPreparationDefaults getDefaults() const override { return defaults; }
    virtual pdf::PDFOCRPartOutcome setDefaults(const pdf::PDFScanPreparationDefaults& value) override
    {
        ++defaultsWrites;
        if (value.deskewMinimum > pdf::PDFScanPreparationDefaults::MAXIMUM_DESKEW_MINIMUM)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("The minimum angle is too large."));
        }
        defaults = value;
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual std::set<pdf::PDFInteger> getCheckedPages() const override { return checked; }
    virtual bool isPageChecked(pdf::PDFInteger pageIndex) const override { return checked.count(pageIndex) > 0; }
    virtual pdf::PDFOCRPartOutcome setCheckedPages(const std::set<pdf::PDFInteger>& pages) override
    {
        ++checkWrites;
        checked = pages;
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual Settings getPageSettings(pdf::PDFInteger pageIndex) const override
    {
        ++settingsReads;
        return pageIndex >= 0 && pageIndex < getPageCount() ? settings[size_t(pageIndex)] : Settings();
    }

    /// The hand-written rule of the row: an angle above 5° is refused, Manual for a split page is refused, a manual
    /// crop narrower than minimumCropWidth is refused, a split line nearer than 1 point to an edge is refused
    virtual pdf::PDFOCRPartOutcome checkPageSettings(pdf::PDFInteger pageIndex, const Settings& value) const override
    {
        ++checks;
        if (pageIndex < 0 || pageIndex >= getPageCount())
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("No such page."));
        }
        if (std::abs(value.deskewAngle) > 5.0)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("The angle is too large."));
        }
        if (value.cropMode == Settings::CropMode::Manual && value.splitMode != Settings::SplitMode::None)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("A split page cannot be cropped by hand."));
        }
        if (value.cropMode == Settings::CropMode::Manual && value.manualCrop.width() < minimumCropWidth)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("The crop is too narrow."));
        }
        if (value.splitMode != Settings::SplitMode::None && value.splitPosition < 1.0)
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("The split line is out of the page."));
        }
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFOCRPartOutcome setPageSettings(pdf::PDFInteger pageIndex, const Settings& value) override
    {
        ++writes;
        const pdf::PDFOCRPartOutcome outcome = refuseWrites ? pdf::PDFOCRPartOutcome::refused(QStringLiteral("The session refuses the write.")) : checkPageSettings(pageIndex, value);
        if (!outcome.isDone())
        {
            return outcome;
        }
        undoStack.emplace_back(pageIndex, settings[size_t(pageIndex)]);
        settings[size_t(pageIndex)] = value;
        lastWrite = value;
        Q_EMIT pageChanged(pageIndex);
        Q_EMIT undoChanged();
        return outcome;
    }

    virtual pdf::PDFOCRPartOutcome copyToCheckedPages(pdf::PDFInteger sourcePage, pdf::PDFScanPreparationCopy what, int* changedPages, int* refusedPages) override
    {
        copies.emplace_back(sourcePage, what);
        if (changedPages)
        {
            *changedPages = copyChanged;
        }
        if (refusedPages)
        {
            *refusedPages = copyRefused;
        }
        for (const pdf::PDFInteger pageIndex : checked)
        {
            if (pageIndex != sourcePage && pageIndex < getPageCount())
            {
                settings[size_t(pageIndex)] = settings[size_t(sourcePage)];
            }
        }
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFOCRPartOutcome resetPages(const std::vector<pdf::PDFInteger>& pages) override
    {
        resets.push_back(pages);
        Q_EMIT pagesChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual bool canUndo() const override { return !undoStack.empty(); }
    virtual pdf::PDFOCRPartOutcome undo() override
    {
        if (undoStack.empty())
        {
            return pdf::PDFOCRPartOutcome::refused(QStringLiteral("Nothing to undo."));
        }
        const auto [pageIndex, value] = undoStack.back();
        undoStack.pop_back();
        settings[size_t(pageIndex)] = value;
        Q_EMIT pagesChanged();
        Q_EMIT undoChanged();
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual Facts getPageFacts(pdf::PDFInteger pageIndex) const override
    {
        ++factsReads;
        return pageIndex >= 0 && pageIndex < getPageCount() ? facts[size_t(pageIndex)] : Facts();
    }

    virtual bool hasChanges() const override { return isChanged; }

    // WIRE: the changed pages with a text layer from PDF4QT (the question r1.7); FX13c: with layerCandidates, the
    // candidates whose angle is not 0 (the hand-written rule of R13c-3: a typed angle makes the page a changed one)
    virtual std::vector<pdf::PDFInteger> getChangedPagesWithTextLayer() const override
    {
        if (layerCandidates.empty())
        {
            return layerPages;
        }
        std::vector<pdf::PDFInteger> pages;
        for (const pdf::PDFInteger pageIndex : layerCandidates)
        {
            if (pageIndex >= 0 && pageIndex < getPageCount() && settings[size_t(pageIndex)].deskewAngle != 0.0)
            {
                pages.push_back(pageIndex);
            }
        }
        return pages;
    }

    virtual pdf::PDFOCRPartOutcome startDetection(const std::vector<pdf::PDFInteger>& pages) override
    {
        ++*detectionCalls;
        detections.push_back(pages);
        if (!detectionRefusal.isEmpty())
        {
            return pdf::PDFOCRPartOutcome::refused(detectionRefusal);
        }
        isDetectionRunning = true;
        progress = pdf::PDFScanPreparationDetectionProgress();
        progress.isRunning = true;
        progress.totalPages = int(pages.size());
        return pdf::PDFOCRPartOutcome::done();
    }

    virtual pdf::PDFScanPreparationDetectionProgress getDetectionProgress() const override { return progress; }

    /// The pages of a revision of the row: A4 portrait in points, nothing detected
    void setPageCount(pdf::PDFInteger count)
    {
        settings.assign(size_t(count), Settings());
        facts.assign(size_t(count), Facts());
        for (pdf::PDFInteger i = 0; i < count; ++i)
        {
            facts[size_t(i)].pageIndex = i;
            facts[size_t(i)].visibleSize = QSizeF(595.0, 842.0);
            facts[size_t(i)].outputRects[0] = QRectF(0.0, 0.0, 595.0, 842.0);
        }
    }

    /// The end of the detection, as the session tells it
    void finishDetection()
    {
        isDetectionRunning = false;
        progress = pdf::PDFScanPreparationDetectionProgress();
        Q_EMIT detectionFinished();
    }

    pdf::PDFScanPreparationForecast forecast;
    pdf::PDFScanPreparationToolPlan plan;
    bool isDetectionRunning = false;
    int stops = 0;
    std::shared_ptr<int> cancels = std::make_shared<int>(0);    ///< Outlives the session: the row reads it after the deletion
    mutable int plans = 0;
    mutable pdf::PDFScanPreparation::LayerAction lastLayerAction = pdf::PDFScanPreparation::LayerAction::RemoveLayer;

    // PREPPAGE
    pdf::PDFInteger scriptedPageCount = -1;     ///< -1 = the pages of the document
    quint64 revision = 0;
    std::vector<Settings> settings;
    std::vector<Facts> facts;
    std::set<pdf::PDFInteger> checked;
    pdf::PDFScanPreparationDefaults defaults;
    pdf::PDFScanPreparationDetectionProgress progress;
    std::vector<std::vector<pdf::PDFInteger>> detections;
    QString detectionRefusal;
    std::vector<std::pair<pdf::PDFInteger, pdf::PDFScanPreparationCopy>> copies;
    int copyChanged = 0;
    int copyRefused = 0;
    std::vector<std::vector<pdf::PDFInteger>> resets;
    std::vector<std::pair<pdf::PDFInteger, Settings>> undoStack;
    Settings lastWrite;
    double minimumCropWidth = 5.0;
    bool refuseWrites = false;
    bool isChanged = false;
    std::vector<pdf::PDFInteger> layerPages;
    std::vector<pdf::PDFInteger> layerCandidates;               ///< FX13c: see getChangedPagesWithTextLayer
    mutable std::vector<Settings> planSettings;                 ///< FX13c: the settings at the last createPlan
    std::shared_ptr<int> detectionCalls = std::make_shared<int>(0);    ///< FX13c: outlives the session
    int writes = 0;
    int checkWrites = 0;
    int defaultsWrites = 0;
    mutable int checks = 0;
    mutable int settingsReads = 0;
    mutable int factsReads = 0;
};

class AppToolPrepareScansTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void listedKeys();
    void cleanupTestCase();
    void cleanup();

    void registeredWithoutDeveloperMode();
    void pageOpensAndCloses();
    void hooksFollowTheSession();
#ifndef PDF4QT_NO_MCP
    void notOfferedToAssistant();
#endif

    // PREPPAGE
    void statusTextsOfTheFrames();
    void hostTakesOneViewPerKind();
    void currentPageIsShared();
    void toolbarTextsAndMenus();
    void copyAndResetReachTheSession();
    void gridMenuWritesAndStoresDefaults();
    void detectionOfCheckedPagesCurrentFirst();
    void detectionRefusalIsShown();
    void listAsksOnlyForVisibleRows();
    void listChecksAndFilters();
    void canvasDragIsOneUndoStep();
    void canvasRefusedValueSnapsBack();
    void canvasDragEndsWithNewRevision();
    void canvasSplitLineDrag();
    void canvasKeysRotateByStep();
    void canvasAccessibleDescription();
    void panelShowsTheSession();
    void panelEntryIsOneStepAndRefusalShown();
    void panelSplitModeStartsAtSpine();
    void confirmSaysItsReason();
    void closeQuestionOfChangedPages();
    void closedDuringWork_data();
    void closedDuringWork();

    // WIRE: the real parts connected
    void viewsOfPrepareViewsInTheHost();
    void confirmAsksAboutTheTextLayer_data();
    void confirmAsksAboutTheTextLayer();
    void detectionOfManyPagesInCalls();
    void detectionEndUpdatesTheShellOnce();
    void successorsOfTheTool();
    void writeShowsWhatWasWritten_data();
    void writeShowsWhatWasWritten();

    // FX13c: the fix wave of the reviews R13a / R13c and the build B-1
    void detectThisPageIsTheOneEntry();
    void runPermissionsAskForAssemble();
    void typedValueIsAValueOfTheRun_data();
    void typedValueIsAValueOfTheRun();
    void canvasDragEndsWithoutTheButton();
    void canvasDragBackToItsStartWritesNothing();
    void skewFilterFollowsThreshold();
    void detectionLockIsOnePredicate();
    void canvasZoomKeysAndCommands();
    void canvasCtrlWheelZoomsAtThePointer();
    void canvasDragAtZoomWritesThePageRectangle();

    // FX13d (review R13d)
    void skippedSplitLayerPageNeedsNoAssemble_data();
    void skippedSplitLayerPageNeedsNoAssemble();
    void runPermissionsFollowThePlan();
    void refusedDeskewKeepsTheLayer();
    void listAndPanelTellTheDetectionNote();

private:
    /// FX13d: a document of a spread (600 x 400 points, page 1, with a text layer from PDF4QT; with \p isStrayEt its
    /// content has an "ET" without its "BT") and a page of 420 x 320 points; encrypted with the owner password only and
    /// \p permissions when they are not 0
    static QString writeSpreadLayerDocument(const QString& folder, const QString& name, bool isStrayEt, uint32_t permissions);

    /// FX13d: opens the REAL tool on \p path (the default session); \p tabResult (may be nullptr) gets the tab
    QPointer<pdf::PDFDocumentToolShell> openRealOn(AppToolShellFixture& fixture, const QString& path, pdf::PDFAppDocumentTab** tabResult);

    /// A document of two pages encrypted with the owner password only (opens without a password) with the permissions
    /// \p permissions (the bits of /P, ISO 32000-2 Table 22)
    static QString writeRestrictedDocument(const QString& folder, const QString& name, uint32_t permissions);

    /// The tool opened with a scripted session on the document \p path
    QPointer<pdf::PDFDocumentToolShell> openScriptedOn(AppToolShellFixture& fixture, QPointer<ScriptedPreparationSession>* scripted, const QString& path);

    /// A mouse move of the canvas without a button held (a release given to another window)
    static void moveWithoutButton(QWidget* widget, const QPoint& position);

    /// A document of three pages (the sample of the fixture) whose third page has a text layer from PDF4QT (written by
    /// PDFOCRTextLayerWriter, so it carries the marker of the own layer)
    static QString writeLayerDocument(const QString& folder);

    /// The keys of the rows of the facts of a result dialog
    static QStringList factKeys(const pdf::PDFAppToolResultDialog* dialog);

    static QString toolId() { return QString::fromLatin1(pdf::PDFDocumentToolPrepareScans::TOOL_ID); }
    /// Registers or unregisters the tools of the recognition under the open window of the fixture
    static bool setRegistered(AppToolShellFixture& fixture, bool isRegistered);
    static pdf::PDFAppDocumentTab* openDocument(AppToolShellFixture& fixture);
    static pdf::PDFAppToolGUIPrepareScans* gui(pdf::PDFDocumentToolShell* shell);

    /// The tool opened with a scripted session; the session by \p scripted
    QPointer<pdf::PDFDocumentToolShell> openScripted(AppToolShellFixture& fixture, QPointer<ScriptedPreparationSession>* scripted, pdf::PDFInteger pageCount = -1);

    static pdf::PDFAppPreparePageToolbar* toolbar(pdf::PDFAppToolGUIPrepareScans* gui) { return gui ? qobject_cast<pdf::PDFAppPreparePageToolbar*>(gui->getToolbarZone()) : nullptr; }
    static pdf::PDFAppPreparePagesPanel* pages(pdf::PDFAppToolGUIPrepareScans* gui) { return gui ? qobject_cast<pdf::PDFAppPreparePagesPanel*>(gui->getPagesZone()) : nullptr; }
    static pdf::PDFAppPrepareSettingsPanel* panel(pdf::PDFAppToolGUIPrepareScans* gui) { return gui ? qobject_cast<pdf::PDFAppPrepareSettingsPanel*>(gui->getPanelZone()) : nullptr; }

    /// The texts of the items of a menu (separators left out)
    static QStringList menuTexts(const QMenu* menu);
    static QAction* menuAction(const QMenu* menu, const QString& text);

    /// The time limit of a wait in milliseconds (scaled by PDF4QT_TEST_TIMEOUT_FACTOR)
    static int timeout(int milliseconds);

    QTemporaryDir m_temporaryDirectory;
    QLocale m_previousLocale;
};

void AppToolPrepareScansTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());

    // The numbers of the frames are English (United States)
    m_previousLocale = pdf::PDFAppLocale::getUiLocale();
    pdf::PDFAppLocale::setUiLocale(QLocale(QLocale::English, QLocale::UnitedStates));
}

void AppToolPrepareScansTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
    pdf::PDFAppLocale::setUiLocale(m_previousLocale);
}

void AppToolPrepareScansTest::cleanup()
{
    pdf::PDFAppToolGUIPrepareScans::setSessionFactory(pdf::PDFAppToolGUIPrepareScans::SessionFactory());
}

bool AppToolPrepareScansTest::setRegistered(AppToolShellFixture& fixture, bool isRegistered)
{
    Q_UNUSED(fixture);
    pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
    AppToolShellFixture::settle();
    return pdf::PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered() == isRegistered;
}

pdf::PDFAppDocumentTab* AppToolPrepareScansTest::openDocument(AppToolShellFixture& fixture)
{
    pdf::PDFAppDocumentTab* tab = fixture.open(pdftest::AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Scan.pdf"), 3));
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    return tab;
}

pdf::PDFAppToolGUIPrepareScans* AppToolPrepareScansTest::gui(pdf::PDFDocumentToolShell* shell)
{
    return shell ? qobject_cast<pdf::PDFAppToolGUIPrepareScans*>(shell->getGUI()) : nullptr;
}

void AppToolPrepareScansTest::registeredWithoutDeveloperMode()
{
    // Released in stage O7 (owner 2026-12-22): registered by the context as every other tool, the developer mode has no
    // part in it. Removed first, so only the context of the fixture can register it
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = openDocument(fixture);
    QVERIFY(tab);
    QVERIFY(pdf::PDFDocumentToolCatalog::findTool(toolId()));
    QVERIFY(!fixture.context->getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(pdf::PDFAppToolGUIPrepareScans::isPrepareScansToolRegistered());
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    QVERIFY(shell);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);

    // The switch on and off again changes neither the registration nor the open tool
    for (const bool isOn : { true, false })
    {
        QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError());
        AppToolShellFixture::settle();
        QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
        QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
        QVERIFY(shell && prepare);
        QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    }

    // Removed by a test while the tool is open: the registration goes, the open tool lives on
    QVERIFY(setRegistered(fixture, false));
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QVERIFY(!pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
    QVERIFY(shell && prepare);
    QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    QCOMPARE(prepare->getConfirmText(), QStringLiteral("Prepare Pages"));

    // It closes as every tool; a new entry of its route finds no tool
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!prepare);
    QVERIFY(!fixture.openTool(tab, toolId()));
}

void AppToolPrepareScansTest::pageOpensAndCloses()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = openDocument(fixture);
    QVERIFY(tab);
    QVERIFY(setRegistered(fixture, true));
    const quint64 version = tab->getDocument()->getVersion();

    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    QVERIFY(shell);
    QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);

    // The three zones and the place of the toolbar actions: the widgets of the GUI in the places of the shell
    QVERIFY(prepare->getToolbarZone() && prepare->getPagesZone() && prepare->getCanvasZone() && prepare->getPanelZone());
    QCOMPARE(prepare->getToolbarZone()->objectName(), QStringLiteral("prepareScansToolbar"));
    QCOMPARE(prepare->getPagesZone()->objectName(), QStringLiteral("prepareScansPages"));
    QCOMPARE(prepare->getCanvasZone()->objectName(), QStringLiteral("prepareScansCanvas"));
    QCOMPARE(prepare->getPanelZone()->objectName(), QStringLiteral("prepareScansPanel"));
    QCOMPARE(shell->getCanvasPage(), prepare->getCanvasZone());
    QCOMPARE(shell->getToolActions(), prepare->getToolbarZone());
    QVERIFY(shell->getLeftPanel() && shell->getLeftPanel()->isAncestorOf(prepare->getPagesZone()));
    QVERIFY(shell->getRightPanel() && shell->getRightPanel()->isAncestorOf(prepare->getPanelZone()));

    // ONE session per open tool, a child of the GUI; nothing runs
    QPointer<pdf::PDFScanPreparationSession> session = prepare->getSession();
    QVERIFY(session);
    QCOMPARE(session->parent(), prepare.data());
    QVERIFY(!prepare->isOwnRunActive());

    // Frames convert-prepare-scans*: confirm "Prepare Pages", Disabled while no page would change
    QCOMPARE(prepare->getConfirmText(), QStringLiteral("Prepare Pages"));
    QVERIFY(!prepare->isConfirmEnabled());
    QVERIFY(!prepare->getStatusText().isEmpty());
    QVERIFY(shell->getToolbar() && shell->getToolbar()->getConfirmButton());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Prepare Pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // Closing: the shell, the GUI and the session go; the document is as it was
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!shell && !prepare && !session);
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppToolPrepareScansTest::hooksFollowTheSession()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = openDocument(fixture);
    QVERIFY(tab);
    QVERIFY(setRegistered(fixture, true));

    // The session of the tool comes from the factory of the test; whatever parent the factory gives it, it is a child
    // of the GUI
    QPointer<ScriptedPreparationSession> scripted;
    QObject foreignParent;
    pdf::PDFAppToolGUIPrepareScans::setSessionFactory([&scripted, &foreignParent](QObject*) -> pdf::PDFScanPreparationSession*
    {
        scripted = new ScriptedPreparationSession(&foreignParent);
        return scripted.data();
    });
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    QVERIFY(shell);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QCOMPARE(prepare->getSession(), scripted.data());
    QCOMPARE(scripted->parent(), prepare.data());

    // "Prepare Pages" is enabled when the forecast says that a page changes - and never while a detection runs
    scripted->forecast.changedPages = 2;
    QVERIFY(!scripted->forecast.outcome.isDone());
    QVERIFY(!prepare->isConfirmEnabled());      // a forecast that is no answer enables nothing
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.changedPages = 0;
    QVERIFY(!prepare->isConfirmEnabled());      // nothing changes
    scripted->forecast.changedPages = 2;
    QVERIFY(prepare->isConfirmEnabled());
    QVERIFY(!prepare->isOwnRunActive());
    scripted->isDetectionRunning = true;
    QVERIFY(!prepare->isConfirmEnabled());
    QVERIFY(prepare->isOwnRunActive());

    // The Stop of the shell is the stop of the detection ("Stop keeps the detected values")
    QCOMPARE(scripted->stops, 0);
    prepare->stopOwnRun();
    QCOMPARE(scripted->stops, 1);
    scripted->isDetectionRunning = false;

    // A run of the shell gets its OWN tool with the plan of the session of now; until the question of the frame
    // convert-prepare-scans-ocr-layer is wired, the changed pages with a text layer are skipped (the safe answer:
    // nothing of them is removed)
    scripted->plan.ticket.revision = 7;
    scripted->plan.ticket.document = tab->getDocument()->getDocument();
    pdf::PDFScanPreparation::OutputPage page;
    page.sourcePageIndex = 1;
    page.deskewAngle = 1.84;
    scripted->plan.plan.pages.push_back(page);
    pdf::PDFAppToolRunEnvironment environment;
    prepare->prepareEnvironment(&environment);
    QCOMPARE(scripted->plans, 1);
    QCOMPARE(scripted->lastLayerAction, pdf::PDFScanPreparation::LayerAction::Skip);
    const std::shared_ptr<const pdf::PDFDocumentToolPrepareScans> runTool = std::dynamic_pointer_cast<const pdf::PDFDocumentToolPrepareScans>(environment.runTool);
    QVERIFY(runTool);
    QCOMPARE(runTool->getPlan().ticket.revision, quint64(7));
    QCOMPARE(runTool->getPlan().plan.pages.size(), size_t(1));
    QCOMPARE(runTool->getPlan().plan.pages.front().deskewAngle, 1.84);
    QVERIFY(runTool != pdf::PDFDocumentToolRegistry::getTool(toolId()));

    // Closing the tool cancels the session - once, by the retire hook of the GUI - and the deferred deletion takes it
    const std::shared_ptr<int> cancels = scripted->cancels;
    QCOMPARE(*cancels, 0);
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!shell && !prepare && !scripted);
    QCOMPARE(*cancels, 1);
}

#ifndef PDF4QT_NO_MCP
void AppToolPrepareScansTest::notOfferedToAssistant()
{
    // Until stage O7 the tool has no action of an assistant: the ONE list of the tools no assistant sees names it,
    // also while the tool is implemented for the user
    QVERIFY(pdf::PDFAppMcpCatalogTools::isExcluded(toolId()));
    QVERIFY(pdf::PDFAppMcpCatalogTools::getExcludedToolIds().contains(toolId()));

    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QStringList offered;
    for (const pdf::PDFDocumentToolCatalogEntry* entry : pdf::PDFAppMcpCatalogTools::getImplementedTools(pdf::PDFDocumentToolCategory::Pages))
    {
        offered << entry->getId();
    }
    QVERIFY(!offered.contains(toolId()));
    QVERIFY(offered.contains(QStringLiteral("pages.rotate")));
}
#endif

// -------------------------------------------------------------------------
// PREPPAGE
// -------------------------------------------------------------------------

int AppToolPrepareScansTest::timeout(int milliseconds)
{
    bool isValid = false;
    const double factor = qEnvironmentVariable("PDF4QT_TEST_TIMEOUT_FACTOR").toDouble(&isValid);
    return isValid && factor > 0.0 ? int(milliseconds * factor) : milliseconds;
}

QPointer<pdf::PDFDocumentToolShell> AppToolPrepareScansTest::openScripted(AppToolShellFixture& fixture, QPointer<ScriptedPreparationSession>* scripted, pdf::PDFInteger pageCount)
{
    pdf::PDFAppDocumentTab* tab = openDocument(fixture);
    if (!tab || !setRegistered(fixture, true))
    {
        return nullptr;
    }

    pdf::PDFAppToolGUIPrepareScans::setSessionFactory([scripted, pageCount](QObject* parent) -> pdf::PDFScanPreparationSession*
    {
        ScriptedPreparationSession* session = new ScriptedPreparationSession(parent);
        session->scriptedPageCount = pageCount;
        *scripted = session;
        return session;
    });
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    return shell;
}

QStringList AppToolPrepareScansTest::menuTexts(const QMenu* menu)
{
    QStringList texts;
    for (const QAction* action : menu ? menu->actions() : QList<QAction*>())
    {
        if (!action->isSeparator())
        {
            texts << action->text();
        }
    }
    return texts;
}

QAction* AppToolPrepareScansTest::menuAction(const QMenu* menu, const QString& text)
{
    for (QAction* action : menu ? menu->actions() : QList<QAction*>())
    {
        if (action->text() == text)
        {
            return action;
        }
    }
    return nullptr;
}

void AppToolPrepareScansTest::statusTextsOfTheFrames()
{
    using Settings = pdf::PDFScanPreparationPageSettings;
    constexpr double MM = 72.0 / 25.4;

    // r1.0: page 3, the skew detected, the crop to content with 5 mm margin
    Settings settings;
    settings.cropMode = Settings::CropMode::Automatic;
    settings.cropMargin = 5.0 * MM;
    pdf::PDFScanPreparationPageFacts facts;
    facts.isDetected = true;
    facts.detectedSkew = 1.84;
    facts.skewConfidence = 92.0;
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getPageStatusText(2, settings, facts),
             QStringLiteral("Page 3: skew 1.84° detected · crop to content with 5 mm margin · drag the handles or the split line on the page"));

    // r1.4: a two-page spread
    settings.splitMode = Settings::SplitMode::SideBySide;
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getPageStatusText(3, settings, facts),
             QStringLiteral("Page 4: a two-page spread · drag the orange split line, the gutter band is left out of both pages"));

    // r1.5: the grid of 10 mm; r1.1: the detection, its Stop button
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getGridStatusText(10.0 * MM), QStringLiteral("Grid 10 mm · keys [ and ] rotate by 0.05°, with Shift by 0.5°"));
    pdf::PDFScanPreparationDetectionProgress progress;
    progress.isRunning = true;
    progress.totalPages = 48;
    progress.finishedPages = 31;
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getDetectingStatusText(progress), QStringLiteral("Detecting the skew, the content and the spine of the checked pages… 31 of 48"));
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getDetectionStopText(progress), QStringLiteral("Stop (31/48)"));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getProgressTitle(progress), QStringLiteral("Detecting on 48 checked pages"));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getProgressStep(progress), QStringLiteral("Skew, content and spine · page 31 of 48 · Stop keeps the detected values"));
    progress.isStopping = true;
    QCOMPARE(pdf::PDFAppToolGUIPrepareScans::getDetectionStopText(progress), QStringLiteral("Stopping…"));

    // The left panel: the header, the legend
    QCOMPARE(pdf::PDFAppPrepareListTexts::getHeaderText(48, 48, 24, false), QStringLiteral("48 pages · 48 checked · 24 changed"));
    QCOMPARE(pdf::PDFAppPrepareListTexts::getHeaderText(48, 48, 24, true), QStringLiteral("48 pages · 48 checked · detecting"));
    QCOMPARE(pdf::PDFAppPrepareListTexts::getLegendText(), QStringLiteral("⟲ straightened · ▯▯ split · ✂ cropped · ⚠ warning · keys [ and ] rotate by 0.05°, with Shift by 0.5°"));

    // The right panel: r1.0 detected, r1.4 below the ignored angle, r1.3 the spine, the summary, the callout
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getDetectedSkewText(facts, 0.10),
             QStringLiteral("Detected 1.84°, confidence 0.92 · positive = lines descend to the right; the page is rotated by the opposite angle."));
    facts.detectedSkew = 0.08;
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getDetectedSkewText(facts, 0.10), QStringLiteral("Detected 0.08°, below the ignored angle 0.10° – not straightened."));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getSpineText(facts, Settings::SplitMode::None), QStringLiteral("No spine was detected."));
    facts.gutterSideBySide = pdf::PDFScanPreparation::GutterCandidate{ 148.0 * MM, 88.0, true };
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getSpineText(facts, Settings::SplitMode::SideBySide), QStringLiteral("Spine side by side detected at 148 mm (shadow of the spine, confidence 0.88)."));

    pdf::PDFScanPreparationForecast forecast;
    forecast.outcome = pdf::PDFOCRPartOutcome::done();
    forecast.changedPages = 24;
    forecast.straightenedPages = 12;
    forecast.splitPages = 4;
    forecast.outputPages = 52;
    forecast.croppedPages = 40;
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getSummaryText(forecast), QStringLiteral("12 pages straightened, 4 split (the document will have 52 pages), 40 cropped. The content is not re-encoded."));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getLayerCalloutTitle(3, true, 24), QStringLiteral("3 changed pages have a text layer from PDF4QT"));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getLayerCalloutText(3, true, 24), QStringLiteral("You will be asked what to do with them on Apply. The document is signed; the change of the pages invalidates the signatures."));
    QVERIFY(pdf::PDFAppPreparePanelTexts::getLayerCalloutTitle(0, false, 24).isEmpty());

    // The toolbar and the size chip
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getDetectText(false), QStringLiteral("Detect on checked"));
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getDetectText(true), QStringLiteral("Detecting…"));
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getGridText(10.0 * MM), QStringLiteral("Grid 10 mm"));
    QCOMPARE(pdf::PDFAppPreparePageCanvas::getSizeText(QSizeF(198.0 * MM, 285.0 * MM)), QStringLiteral("198 × 285 mm"));

    // REZ: the texts of the frames with a count of one page say it in the singular (English has its singular in the
    // source, as the facts of r1.8: no translation file is loaded for it)
    progress.totalPages = 1;
    progress.finishedPages = 0;
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getProgressTitle(progress), QStringLiteral("Detecting on 1 checked page"));
    QCOMPARE(pdf::PDFAppPrepareListTexts::getHeaderText(1, 1, 1, false), QStringLiteral("1 page · 1 checked · 1 changed"));
    forecast.changedPages = 1;
    forecast.straightenedPages = 1;
    forecast.splitPages = 0;
    forecast.outputPages = 1;
    forecast.croppedPages = 1;
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getSummaryText(forecast), QStringLiteral("1 page straightened, 0 split (the document will have 1 page), 1 cropped. The content is not re-encoded."));
    QCOMPARE(pdf::PDFAppPreparePanelTexts::getLayerCalloutTitle(1, false, 1), QStringLiteral("1 changed page has a text layer from PDF4QT"));
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getCopyMessage(1, 1), QStringLiteral("Copied to 1 page · 1 page kept its own values"));
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getCopyMessage(2, 0), QStringLiteral("Copied to 2 pages"));
    QCOMPARE(pdf::PDFAppPreparePageToolbar::getResetMessage(1), QStringLiteral("1 page reset"));
}

void AppToolPrepareScansTest::hostTakesOneViewPerKind()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);

    // The canvas zone is the host; the page view is the default kind
    pdf::PDFAppPrepareCanvasHost* host = prepare->getCanvasHost();
    QVERIFY(host);
    QCOMPARE(static_cast<QWidget*>(host), prepare->getCanvasZone());
    QCOMPARE(host->getCurrentKind(), pdf::PDFAppPrepareViewKind::Page);
    QCOMPARE(host->getView(pdf::PDFAppPrepareViewKind::Page), static_cast<QWidget*>(prepare->getPageCanvas()));

    // WIRE: the table view and the result view of PREPVIEWS are the views of their kinds; their buttons are enabled
    pdf::PDFAppPreparePageToolbar* bar = toolbar(prepare.data());
    QVERIFY(bar);
    QToolButton* tableButton = bar->getButton(pdf::PDFAppPreparePageToolbar::Button::TableView);
    QToolButton* resultButton = bar->getButton(pdf::PDFAppPreparePageToolbar::Button::ResultView);
    QVERIFY(prepare->getTableView() && prepare->getResultView());
    QCOMPARE(host->getView(pdf::PDFAppPrepareViewKind::Table), static_cast<QWidget*>(prepare->getTableView()));
    QCOMPARE(host->getView(pdf::PDFAppPrepareViewKind::Result), static_cast<QWidget*>(prepare->getResultView()));
    QVERIFY(tableButton->isEnabled() && resultButton->isEnabled());
    QPointer<QWidget> realTable = host->getView(pdf::PDFAppPrepareViewKind::Table);
    host->setView(pdf::PDFAppPrepareViewKind::Table, nullptr);
    host->setView(pdf::PDFAppPrepareViewKind::Result, nullptr);
    AppToolShellFixture::settle();
    QVERIFY(!realTable);

    // A kind without a view: its button is disabled with the reason, the kind is refused
    QVERIFY(!tableButton->isEnabled() && !resultButton->isEnabled());
    QCOMPARE(tableButton->toolTip(), pdf::PDFAppPrepareCanvasHost::getNoViewReason(pdf::PDFAppPrepareViewKind::Table));
    QCOMPARE(resultButton->accessibleDescription(), pdf::PDFAppPrepareCanvasHost::getNoViewReason(pdf::PDFAppPrepareViewKind::Result));
    QVERIFY(!host->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
    QCOMPARE(host->getCurrentKind(), pdf::PDFAppPrepareViewKind::Page);

    // One function takes the widget of a kind; the button of the kind follows
    QPointer<QWidget> table = new QWidget();
    QSignalSpy viewsSpy(host, &pdf::PDFAppPrepareCanvasHost::viewsChanged);
    host->setView(pdf::PDFAppPrepareViewKind::Table, table);
    QCOMPARE(viewsSpy.count(), 1);
    QCOMPARE(table->parentWidget(), static_cast<QWidget*>(host));
    QVERIFY(tableButton->isEnabled());
    QVERIFY(!resultButton->isEnabled());

    // The button toggles between its view and the page view
    QSignalSpy kindSpy(host, &pdf::PDFAppPrepareCanvasHost::currentKindChanged);
    tableButton->click();
    QCOMPARE(host->getCurrentKind(), pdf::PDFAppPrepareViewKind::Table);
    QCOMPARE(kindSpy.count(), 1);
    QVERIFY(tableButton->isChecked());
    QCOMPARE(prepare->getStatusText(), pdf::PDFAppPrepareCanvasHost::getViewName(pdf::PDFAppPrepareViewKind::Table));
    tableButton->click();
    QCOMPARE(host->getCurrentKind(), pdf::PDFAppPrepareViewKind::Page);
    QVERIFY(!tableButton->isChecked());

    // A view replaced while it is shown: the host falls back to the page, the old widget is retired
    QVERIFY(host->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
    host->setView(pdf::PDFAppPrepareViewKind::Table, nullptr);
    QCOMPARE(host->getCurrentKind(), pdf::PDFAppPrepareViewKind::Page);
    QVERIFY(!tableButton->isEnabled());
    AppToolShellFixture::settle();
    QVERIFY(!table);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!prepare);
}

void AppToolPrepareScansTest::currentPageIsShared()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QCOMPARE(scripted->getPageCount(), pdf::PDFInteger(3));
    QCOMPARE(prepare->getCurrentPage(), pdf::PDFInteger(0));

    // The setter tells the views; the canvas and the list show the page
    QSignalSpy spy(prepare.data(), &pdf::PDFAppToolGUIPrepareScans::currentPageChanged);
    prepare->setCurrentPage(2);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(prepare->getCurrentPage(), pdf::PDFInteger(2));
    QCOMPARE(prepare->getPageCanvas()->getShownPage(), pdf::PDFInteger(2));
    pdf::PDFAppPreparePagesPanel* pagesPanel = pages(prepare.data());
    QVERIFY(pagesPanel);
    QCOMPARE(pagesPanel->getModel()->getPageIndex(pagesPanel->getView()->currentIndex()), pdf::PDFInteger(2));

    // A page the session does not have is refused, nothing is told
    prepare->setCurrentPage(3);
    prepare->setCurrentPage(-1);
    prepare->setCurrentPage(2);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(prepare->getCurrentPage(), pdf::PDFInteger(2));

    // A row chosen in the list: the page follows from the event loop
    pagesPanel->getView()->setCurrentIndex(pagesPanel->getModel()->getIndex(0));
    QCOMPARE(prepare->getCurrentPage(), pdf::PDFInteger(2));
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getCurrentPage(), pdf::PDFInteger(0), timeout(5000));
    QCOMPARE(prepare->getPageCanvas()->getShownPage(), pdf::PDFInteger(0));

    // A new revision with fewer pages keeps the page by its index within the pages
    prepare->setCurrentPage(2);
    scripted->scriptedPageCount = 2;
    scripted->setRevision(prepare->getEnvironment(), prepare->getFacts());
    QCOMPARE(prepare->getCurrentPage(), pdf::PDFInteger(1));
    QCOMPARE(prepare->getPageCanvas()->getShownPage(), pdf::PDFInteger(1));
    QCOMPARE(pagesPanel->getModel()->rowCount(), 2);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::toolbarTextsAndMenus()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageToolbar* bar = toolbar(prepare.data());
    QVERIFY(bar);
    QCOMPARE(bar->objectName(), QStringLiteral("prepareScansToolbar"));

    // Frame r1.0: the texts of the buttons
    using Button = pdf::PDFAppPreparePageToolbar::Button;
    QCOMPARE(bar->getButton(Button::Detect)->text(), QStringLiteral("Detect on checked"));
    QCOMPARE(bar->getButton(Button::Grid)->text(), QStringLiteral("Grid 10 mm"));
    QCOMPARE(bar->getButton(Button::Copy)->text(), QStringLiteral("Copy to checked"));
    QCOMPARE(bar->getButton(Button::Reset)->text(), QStringLiteral("Reset page"));

    // Frame r1.6: Copy to checked, its items with the second lines as tooltips
    QPointer<QMenu> menu = bar->openMenu(Button::Copy);
    QVERIFY(menu && menu->isVisible());
    QCOMPARE(menuTexts(menu), QStringList({ QStringLiteral("Straightening"), QStringLiteral("Split"), QStringLiteral("Crop"), QStringLiteral("All settings") }));
    QCOMPARE(menuAction(menu, QStringLiteral("Straightening"))->toolTip(), QStringLiteral("Angle and the switch of this page"));
    QCOMPARE(menuAction(menu, QStringLiteral("Split"))->toolTip(), QStringLiteral("Mode, position, gutter and order"));
    QCOMPARE(menuAction(menu, QStringLiteral("Crop"))->toolTip(), QStringLiteral("Mode and margin"));

    // One menu at a time: the next one closes it
    QPointer<QMenu> grid = bar->openMenu(Button::Grid);
    QVERIFY(grid);
    QCOMPARE(bar->getOpenMenu(), grid.data());
    QCOMPARE(menuTexts(grid), QStringList({ QStringLiteral("Off"), QStringLiteral("5 mm"), QStringLiteral("10 mm"), QStringLiteral("20 mm") }));
    QVERIFY(menuAction(grid, QStringLiteral("Off"))->isChecked());
    AppToolShellFixture::settle();
    QVERIFY(!menu);
    QPointer<QMenu> reset = bar->openMenu(Button::Reset);
    QCOMPARE(menuTexts(reset), QStringList({ QStringLiteral("This page"), QStringLiteral("The checked pages") }));
    QPointer<QMenu> detect = bar->openMenu(Button::Detect);
    QCOMPARE(menuTexts(detect), QStringList({ QStringLiteral("Checked pages"), QStringLiteral("This page") }));
    detect->close();
    AppToolShellFixture::settle();

    // The lists of r1.6: the page filter, Split mode, Crop mode
    pdf::PDFAppOcrChoiceBox* filter = pages(prepare.data())->getFilterBox();
    QCOMPARE(filter->count(), 4);
    QCOMPARE(filter->itemText(0), QStringLiteral("All pages"));
    QCOMPARE(filter->itemText(1), QStringLiteral("Pages with changes"));
    QCOMPARE(filter->itemText(2), QStringLiteral("Skew above 0.5°"));
    QCOMPARE(filter->itemText(3), QStringLiteral("Pages with warnings"));
    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());
    QCOMPARE(settings->getSplitModeBox()->itemText(0), QStringLiteral("None"));
    QCOMPARE(settings->getSplitModeBox()->itemText(1), QStringLiteral("Two pages side by side"));
    QCOMPARE(settings->getSplitModeBox()->itemText(2), QStringLiteral("Two pages one above another"));
    QCOMPARE(settings->getCropModeBox()->itemText(0), QStringLiteral("None"));
    QCOMPARE(settings->getCropModeBox()->itemText(1), QStringLiteral("Automatic to content"));
    QCOMPARE(settings->getCropModeBox()->itemText(2), QStringLiteral("Manual"));
    QCOMPARE(settings->getCropModeBox()->itemText(3), QStringLiteral("Same size on all pages"));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::copyAndResetReachTheSession()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageToolbar* bar = toolbar(prepare.data());
    prepare->setCurrentPage(1);

    // An item of the menu reaches the session from the event loop with the current page; the counts go to the status
    using Button = pdf::PDFAppPreparePageToolbar::Button;
    scripted->copyChanged = 4;
    scripted->copyRefused = 2;
    QPointer<QMenu> menu = bar->openMenu(Button::Copy);
    menuAction(menu, QStringLiteral("Crop"))->trigger();
    QVERIFY(scripted->copies.empty());
    QTRY_COMPARE_WITH_TIMEOUT(scripted->copies.size(), size_t(1), timeout(5000));
    QCOMPARE(scripted->copies.back().first, pdf::PDFInteger(1));
    QCOMPARE(scripted->copies.back().second, pdf::PDFScanPreparationCopy::Crop);
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Copied to 4 pages · 2 pages kept their own values"));

    menu = bar->openMenu(Button::Copy);
    menuAction(menu, QStringLiteral("All settings"))->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->copies.size(), size_t(2), timeout(5000));
    QCOMPARE(scripted->copies.back().second, pdf::PDFScanPreparationCopy::All);

    // Reset: this page, the checked pages
    menu = bar->openMenu(Button::Reset);
    menuAction(menu, QStringLiteral("This page"))->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->resets.size(), size_t(1), timeout(5000));
    QCOMPARE(scripted->resets.back(), std::vector<pdf::PDFInteger>({ 1 }));
    scripted->checked = { 0, 2 };
    menu = bar->openMenu(Button::Reset);
    menuAction(menu, QStringLiteral("The checked pages"))->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->resets.size(), size_t(2), timeout(5000));
    QCOMPARE(scripted->resets.back(), std::vector<pdf::PDFInteger>({ 0, 2 }));
    QCOMPARE(prepare->getStatusText(), QStringLiteral("2 pages reset"));

    // The message goes with the page
    prepare->setCurrentPage(0);
    QVERIFY(prepare->getMessage().isEmpty());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::gridMenuWritesAndStoresDefaults()
{
    constexpr double MM = 72.0 / 25.4;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageToolbar* bar = toolbar(prepare.data());

    // "20 mm" switches the grid on with its step (frame r1.5: the status says the keys)
    QPointer<QMenu> menu = bar->openMenu(pdf::PDFAppPreparePageToolbar::Button::Grid);
    menuAction(menu, QStringLiteral("20 mm"))->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(scripted->defaults.isGridShown, timeout(5000));
    QVERIFY(std::abs(scripted->defaults.gridSpacing - 20.0 * MM) < 1.0e-9);
    QCOMPARE(bar->getButton(pdf::PDFAppPreparePageToolbar::Button::Grid)->text(), QStringLiteral("Grid 20 mm"));
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Grid 20 mm · keys [ and ] rotate by 0.05°, with Shift by 0.5°"));

    // The defaults are stored: a new page of the tool starts with them
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!scripted);
    pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.currentTab());
    QVERIFY(tab);
    shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QVERIFY(scripted->defaults.isGridShown);
    QVERIFY(std::abs(scripted->defaults.gridSpacing - 20.0 * MM) < 1.0e-6);

    // "Off" switches it off; a refused default is not stored and the reason is shown
    menu = toolbar(prepare.data())->openMenu(pdf::PDFAppPreparePageToolbar::Button::Grid);
    menuAction(menu, QStringLiteral("Off"))->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(!scripted->defaults.isGridShown, timeout(5000));
    pdf::PDFScanPreparationDefaults refused = scripted->defaults;
    refused.deskewMinimum = 3.0;
    QVERIFY(!prepare->setDefaults(refused).isDone());
    QCOMPARE(scripted->defaults.deskewMinimum, pdf::PDFScanPreparationDefaults().deskewMinimum);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::detectionOfCheckedPagesCurrentFirst()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    scripted->checked = { 0, 1, 2 };
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 3;
    scripted->forecast.checkedPages = 3;
    scripted->forecast.changedPages = 1;
    prepare->setCurrentPage(1);
    QVERIFY(!prepare->isDetectionPolled());

    // The checked pages, the current page first; the poll runs only while the session detects
    QVERIFY(prepare->startDetection().isDone());
    QCOMPARE(scripted->detections.size(), size_t(1));
    QCOMPARE(scripted->detections.back(), std::vector<pdf::PDFInteger>({ 1, 0, 2 }));
    QVERIFY(prepare->isDetectionPolled());
    QVERIFY(prepare->isOwnRunActive());
    QVERIFY(!prepare->isConfirmEnabled());
    QCOMPARE(prepare->getStopText(), QStringLiteral("Stop (0/3)"));

    // Frame r1.1: the polled values reach the Stop button, the status, the header, the card; the sections are disabled
    scripted->progress.finishedPages = 2;
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getStopText(), QStringLiteral("Stop (2/3)"), timeout(5000));
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Detecting the skew, the content and the spine of the checked pages… 2 of 3"));
    QCOMPARE(shell->getToolbar()->getStopButton()->text(), QStringLiteral("Stop (2/3)"));
    QCOMPARE(pages(prepare.data())->getHeader()->getSubtitleLabel()->text(), QStringLiteral("3 pages · 3 checked · detecting"));
    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());
    QVERIFY(!settings->getProgressCard()->isHidden());
    QCOMPARE(settings->getProgressCard()->getTitleLabel()->text(), QStringLiteral("Detecting on 3 checked pages"));
    QCOMPARE(settings->getProgressCard()->getStepLabel()->text(), QStringLiteral("Skew, content and spine · page 2 of 3 · Stop keeps the detected values"));
    QVERIFY(!settings->getSections()->isEnabled());
    QCOMPARE(settings->getSections()->accessibleDescription(), pdf::PDFAppPreparePanelTexts::getDetectingReason());
    QToolButton* detectButton = toolbar(prepare.data())->getButton(pdf::PDFAppPreparePageToolbar::Button::Detect);
    QCOMPARE(detectButton->text(), QStringLiteral("Detecting…"));
    QVERIFY(!detectButton->isEnabled());

    // Stop: the session stops; "Stopping…" cannot be pressed again
    prepare->stopOwnRun();
    QCOMPARE(scripted->stops, 1);
    scripted->progress.isStopping = true;
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getStopText(), QStringLiteral("Stopping…"), timeout(5000));
    QVERIFY(!prepare->isStopEnabled());

    // The end restores everything; the poll stops
    scripted->finishDetection();
    QVERIFY(!prepare->isDetectionPolled());
    QVERIFY(!prepare->isOwnRunActive());
    QVERIFY(settings->getProgressCard()->isHidden());
    QVERIFY(settings->getSections()->isEnabled());
    QCOMPARE(detectButton->text(), QStringLiteral("Detect on checked"));
    QVERIFY(detectButton->isEnabled());
    QCOMPARE(pages(prepare.data())->getHeader()->getSubtitleLabel()->text(), QStringLiteral("3 pages · 3 checked · 1 changed"));
    QVERIFY(prepare->isConfirmEnabled());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::detectionRefusalIsShown()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);

    // No page checked: nothing is asked, the status says why
    scripted->checked.clear();
    QVERIFY(!prepare->startDetection().isDone());
    QVERIFY(scripted->detections.empty());
    QCOMPARE(prepare->getStatusText(), QStringLiteral("No page is checked."));

    // The session refuses (more pages than a detection takes): its reason, no poll
    scripted->checked = { 0, 1 };
    scripted->detectionRefusal = QStringLiteral("At most 2,000 pages are detected at once.");
    QVERIFY(!prepare->startDetection().isDone());
    QCOMPARE(scripted->detections.size(), size_t(1));
    QCOMPARE(prepare->getStatusText(), scripted->detectionRefusal);
    QVERIFY(!prepare->isDetectionPolled());
    QVERIFY(!prepare->isOwnRunActive());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::listAsksOnlyForVisibleRows()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted, 2000);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePagesPanel* pagesPanel = pages(prepare.data());
    QVERIFY(pagesPanel && pagesPanel->isVisible());
    QCOMPARE(pagesPanel->getModel()->rowCount(), 2000);

    // One viewport reads the rows it shows, not the document (a row is 35 px high: far fewer than 2 000)
    AppToolShellFixture::settle();
    const quint64 shown = pagesPanel->getModel()->getRowReadCount();
    QVERIFY2(shown > 0 && shown < 400, qPrintable(QString::number(shown)));

    // A change of a page out of the viewport reads nothing; a change of all pages reads the visible rows again
    const int factsBefore = scripted->factsReads;
    Q_EMIT scripted->pageChanged(1500);
    AppToolShellFixture::settle();
    QVERIFY2(scripted->factsReads - factsBefore < 10, qPrintable(QString::number(scripted->factsReads - factsBefore)));
    const quint64 before = pagesPanel->getModel()->getRowReadCount();
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();
    QVERIFY(pagesPanel->getModel()->getRowReadCount() - before < 400);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::listChecksAndFilters()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePagesPanel* pagesPanel = pages(prepare.data());
    pdf::PDFAppPreparePageListModel* model = pagesPanel->getModel();

    // All / None / Invert: one write of the checked pages each
    pagesPanel->getAllButton()->click();
    QCOMPARE(scripted->checked, std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    pagesPanel->getNoneButton()->click();
    QVERIFY(scripted->checked.empty());
    scripted->checked = { 0 };
    const int writesBefore = scripted->checkWrites;
    pagesPanel->getInvertButton()->click();
    QCOMPARE(scripted->checked, std::set<pdf::PDFInteger>({ 1, 2 }));
    QCOMPARE(scripted->checkWrites, writesBefore + 1);

    // The check box of a row writes the checked pages; the row says it
    QVERIFY(model->setData(model->getIndex(0), int(Qt::Checked), Qt::CheckStateRole));
    QCOMPARE(scripted->checked, std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(model->data(model->getIndex(0), Qt::CheckStateRole).toInt(), int(Qt::Checked));
    QVERIFY(model->setData(model->getIndex(1), int(Qt::Unchecked), Qt::CheckStateRole));
    QCOMPARE(scripted->checked, std::set<pdf::PDFInteger>({ 0, 2 }));

    // Space checks the current row as the check box does
    pagesPanel->getView()->setCurrentIndex(model->getIndex(1));
    pagesPanel->getView()->setFocus();
    QTest::keyClick(pagesPanel->getView(), Qt::Key_Space);
    QCOMPARE(scripted->checked, std::set<pdf::PDFInteger>({ 0, 1, 2 }));

    // The tags of a row come from the facts of its page
    scripted->facts[2].isStraightened = true;
    scripted->settings[2].deskewAngle = 1.2;
    scripted->facts[2].isCropped = true;
    scripted->facts[2].warnings = quint32(pdf::PDFScanPreparationWarning::AnnotationsNotRotated);
    const pdf::PDFAppPreparePageRow row = model->getRow(2);
    QCOMPARE(row.title, QStringLiteral("Page 3"));
    QVERIFY(row.isStraightened && row.isCropped && row.hasWarning && !row.isSplit);
    QCOMPARE(row.angleText, QStringLiteral("1.2°"));
    QCOMPARE(row.toolTip, QStringLiteral("Annotations are not rotated"));

    // The filter "Pages with warnings": the rows are the pages of the filter; a page that enters it comes in the next
    // turn of the event loop
    pdf::PDFAppOcrChoiceBox* filter = pagesPanel->getFilterBox();
    Q_EMIT filter->activated(filter->findValue(int(pdf::PDFAppPreparePageListModel::Filter::Warnings)));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->getPageIndex(model->index(0)), pdf::PDFInteger(2));
    scripted->facts[0].warnings = quint32(pdf::PDFScanPreparationWarning::OwnTextLayer);
    Q_EMIT scripted->pageChanged(0);
    QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 2, timeout(5000));
    QCOMPARE(model->getPageIndex(model->index(0)), pdf::PDFInteger(0));

    // "Skew above" with the threshold of its field
    scripted->facts[1].isDetected = true;
    scripted->facts[1].detectedSkew = -0.8;
    scripted->facts[2].isDetected = true;
    scripted->facts[2].detectedSkew = 0.3;
    Q_EMIT filter->activated(filter->findValue(int(pdf::PDFAppPreparePageListModel::Filter::Skew)));
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->getPageIndex(model->index(0)), pdf::PDFInteger(1));
    pdf::PDFDoubleSpinBox* threshold = pagesPanel->getThresholdSpin();
    threshold->setFocus();
    threshold->selectAll();
    QTest::keyClicks(threshold, QStringLiteral("0.2"));
    QTest::keyClick(threshold, Qt::Key_Return);
    QCOMPARE(model->rowCount(), 2);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasDragIsOneUndoStep()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas && canvas->isVisible() && !canvas->getPageRect().isEmpty());

    // Without a crop the rectangle is the whole page with its handles; the bottom right handle is dragged in two moves
    QCOMPARE(canvas->getCropRect(), QRectF(0.0, 0.0, 595.0, 842.0));
    const QTransform pageToWidget = canvas->getPageToWidget();
    const QPoint start = pageToWidget.map(QPointF(595.0, 842.0)).toPoint();
    QCOMPARE(canvas->getPartAt(start), pdf::PDFAppPreparePageCanvas::Part::BottomRight);
    const QPoint middle = start - QPoint(30, 40);
    const QPoint end = start - QPoint(60, 90);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, middle);
    QTest::mouseMove(canvas, end);
    QVERIFY(canvas->isDragging());
    QCOMPARE(scripted->writes, 0);
    QVERIFY(scripted->checks >= 2);
    QCOMPARE(canvas->getShownSettings().cropMode, pdf::PDFScanPreparationPageSettings::CropMode::Manual);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, end);

    // ONE write at the release: a manual crop of the dragged rectangle
    QCOMPARE(scripted->writes, 1);
    const QTransform widgetToPage = pageToWidget.inverted();
    const QPointF delta = widgetToPage.map(QPointF(end)) - widgetToPage.map(QPointF(start));
    const QRectF expected(0.0, 0.0, 595.0 + delta.x(), 842.0 + delta.y());
    QCOMPARE(scripted->lastWrite.cropMode, pdf::PDFScanPreparationPageSettings::CropMode::Manual);
    QVERIFY(scripted->lastWrite.isCropEdited);
    QVERIFY(std::abs(scripted->lastWrite.manualCrop.width() - expected.width()) < 1.0e-6);
    QVERIFY(std::abs(scripted->lastWrite.manualCrop.height() - expected.height()) < 1.0e-6);
    QCOMPARE(scripted->lastWrite.manualCrop.topLeft(), QPointF(0.0, 0.0));
    QCOMPARE(canvas->getCropRect(), scripted->settings[0].manualCrop);

    // The undo of the shell takes the drag back in one step
    pdf::PDFAppToolUndoTarget* undo = prepare->getOwnUndoTarget();
    QVERIFY(undo && undo->canUndo());
    undo->undo();
    QCOMPARE(scripted->settings[0].cropMode, pdf::PDFScanPreparationPageSettings::CropMode::None);
    QCOMPARE(canvas->getCropRect(), QRectF(0.0, 0.0, 595.0, 842.0));
    QVERIFY(!undo->canUndo());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasRefusedValueSnapsBack()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas && !canvas->getPageRect().isEmpty());

    // A candidate the check refuses keeps the last accepted one shown and says why
    scripted->minimumCropWidth = 500.0;
    const QTransform pageToWidget = canvas->getPageToWidget();
    const qreal scale = pageToWidget.m11();
    const QPoint start = pageToWidget.map(QPointF(595.0, 842.0)).toPoint();
    const QPoint accepted = start - QPoint(qRound(40.0 * scale), 0);       // 555 points wide
    const QPoint refused = start - QPoint(qRound(200.0 * scale), 0);       // 395 points wide
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, accepted);
    const QRectF acceptedRect = canvas->getShownSettings().manualCrop;
    QVERIFY(acceptedRect.width() >= 500.0);
    QTest::mouseMove(canvas, refused);
    QCOMPARE(canvas->getShownSettings().manualCrop, acceptedRect);
    QCOMPARE(prepare->getStatusText(), QStringLiteral("The crop is too narrow."));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, refused);
    QCOMPARE(scripted->writes, 1);
    QCOMPARE(scripted->lastWrite.manualCrop, acceptedRect);

    // A write the session refuses snaps back to the session's values; the reason goes to the status bar
    scripted->refuseWrites = true;
    const pdf::PDFScanPreparationPageSettings before = scripted->settings[0];
    const QPoint handle = pageToWidget.map(acceptedRect.bottomRight()).toPoint();
    QCOMPARE(canvas->getPartAt(handle), pdf::PDFAppPreparePageCanvas::Part::BottomRight);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, handle);
    QTest::mouseMove(canvas, handle - QPoint(0, 30));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, handle - QPoint(0, 30));
    QCOMPARE(scripted->writes, 2);
    QCOMPARE(scripted->settings[0], before);
    QCOMPARE(canvas->getShownSettings(), before);
    QCOMPARE(prepare->getStatusText(), QStringLiteral("The session refuses the write."));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasDragEndsWithNewRevision()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas && !canvas->getPageRect().isEmpty());

    // A new revision during a drag: nothing of the old revision is written
    const QPoint start = canvas->getPageToWidget().map(QPointF(595.0, 842.0)).toPoint();
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, start - QPoint(40, 40));
    QVERIFY(canvas->isDragging());
    scripted->setRevision(prepare->getEnvironment(), prepare->getFacts());
    QVERIFY(!canvas->isDragging());
    QCOMPARE(canvas->getShownSettings(), scripted->settings[0]);
    QTest::mouseMove(canvas, start - QPoint(60, 60));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start - QPoint(60, 60));
    QCOMPARE(scripted->writes, 0);

    // A detection that starts ends a drag too; Esc of the shell ends one
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, start - QPoint(40, 40));
    scripted->checked = { 0 };
    QVERIFY(prepare->startDetection().isDone());
    QVERIFY(!canvas->isDragging());
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start - QPoint(40, 40));
    scripted->finishDetection();
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, start - QPoint(40, 40));
    QVERIFY(prepare->handleEscape());
    QVERIFY(!canvas->isDragging());
    QVERIFY(!prepare->handleEscape());
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start - QPoint(40, 40));
    QCOMPARE(scripted->writes, 0);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasSplitLineDrag()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas && !canvas->getPageRect().isEmpty());

    // A spread: the split line in the middle, the two output pages
    scripted->settings[0].splitMode = pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide;
    scripted->settings[0].splitPosition = 297.5;
    scripted->facts[0].isSplit = true;
    scripted->facts[0].outputPageCount = 2;
    scripted->facts[0].outputRects[0] = QRectF(0.0, 0.0, 297.5, 842.0);
    scripted->facts[0].outputRects[1] = QRectF(297.5, 0.0, 297.5, 842.0);
    Q_EMIT scripted->pageChanged(0);
    QVERIFY(canvas->getCropRect().isNull());
    QCOMPARE(canvas->getSizeChipText(), QStringLiteral("105 × 297 mm"));

    const QTransform pageToWidget = canvas->getPageToWidget();
    const QPoint line = pageToWidget.map(QPointF(297.5, 421.0)).toPoint();
    QCOMPARE(canvas->getPartAt(line), pdf::PDFAppPreparePageCanvas::Part::SplitLine);
    QCOMPARE(canvas->getPartAt(pageToWidget.map(QPointF(595.0, 842.0)).toPoint()), pdf::PDFAppPreparePageCanvas::Part::None);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, line);
    QTest::mouseMove(canvas, line + QPoint(40, 0));
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, line + QPoint(40, 0));

    // One write of the moved position
    QCOMPARE(scripted->writes, 1);
    const QTransform widgetToPage = pageToWidget.inverted();
    const double expected = 297.5 + widgetToPage.map(QPointF(line + QPoint(40, 0))).x() - widgetToPage.map(QPointF(line)).x();
    QVERIFY(std::abs(scripted->lastWrite.splitPosition - expected) < 1.0e-6);
    QVERIFY(scripted->lastWrite.isSplitEdited);
    QCOMPARE(scripted->lastWrite.splitMode, pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasKeysRotateByStep()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas);
    canvas->setFocus();

    // "]" turns by ANGLE_STEP and switches the straightening on; with Shift by ten steps; "[" back
    QTest::keyClick(canvas, Qt::Key_BracketRight);
    QCOMPARE(scripted->writes, 1);
    QVERIFY(scripted->lastWrite.isDeskewOn && scripted->lastWrite.isDeskewEdited);
    QVERIFY(std::abs(scripted->lastWrite.deskewAngle - 0.05) < 1.0e-9);
    QTest::keyClick(canvas, Qt::Key_BracketRight, Qt::ShiftModifier);
    QVERIFY(std::abs(scripted->lastWrite.deskewAngle - 0.55) < 1.0e-9);
    QTest::keyClick(canvas, Qt::Key_BracketLeft);
    QVERIFY(std::abs(scripted->lastWrite.deskewAngle - 0.50) < 1.0e-9);
    QCOMPARE(scripted->writes, 3);

    // A refused angle keeps the session's value and says why
    scripted->settings[0].deskewAngle = 4.95;
    Q_EMIT scripted->pageChanged(0);
    QTest::keyClick(canvas, Qt::Key_BracketRight, Qt::ShiftModifier);
    QCOMPARE(scripted->writes, 4);
    QVERIFY(std::abs(scripted->settings[0].deskewAngle - 4.95) < 1.0e-9);
    QCOMPARE(prepare->getStatusText(), QStringLiteral("The angle is too large."));
    QCOMPARE(pdf::PDFAppPreparePageCanvas::getSteppedAngle(0.12, 1), 0.15);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasAccessibleDescription()
{
    constexpr double MM = 72.0 / 25.4;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();

    scripted->settings[0].isDeskewOn = true;
    scripted->settings[0].deskewAngle = 1.8;
    scripted->settings[0].cropMode = pdf::PDFScanPreparationPageSettings::CropMode::Manual;
    scripted->settings[0].manualCrop = QRectF(10.0, 10.0, 198.0 * MM, 285.0 * MM);
    Q_EMIT scripted->pageChanged(0);
    QCOMPARE(canvas->accessibleName(), QStringLiteral("Page 1 of 3"));
    QCOMPARE(canvas->accessibleDescription(), QStringLiteral("straightened by 1.80° · not split · cropped to 198 × 285 mm"));
    QCOMPARE(canvas->getSizeChipText(), QStringLiteral("198 × 285 mm"));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::panelShowsTheSession()
{
    constexpr double MM = 72.0 / 25.4;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());
    QVERIFY(settings);
    QCOMPARE(settings->objectName(), QStringLiteral("prepareScansPanel"));

    // Frame r1.0, page 1: straightened 1.80°, detected 1.84°, cropped to content with 5 mm, the summary and the callout
    scripted->settings[0].isDeskewOn = true;
    scripted->settings[0].deskewAngle = 1.8;
    scripted->settings[0].cropMode = pdf::PDFScanPreparationPageSettings::CropMode::Automatic;
    scripted->settings[0].cropMargin = 5.0 * MM;
    scripted->facts[0].isDetected = true;
    scripted->facts[0].detectedSkew = 1.84;
    scripted->facts[0].skewConfidence = 92.0;
    scripted->facts[0].outputRects[0] = QRectF(20.0, 20.0, 198.0 * MM, 285.0 * MM);
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.changedPages = 24;
    scripted->forecast.straightenedPages = 12;
    scripted->forecast.splitPages = 4;
    scripted->forecast.outputPages = 52;
    scripted->forecast.croppedPages = 40;
    scripted->forecast.changedPagesWithTextLayer = 3;
    Q_EMIT scripted->pagesChanged();

    QVERIFY(settings->getDeskewCheck()->isChecked());
    QCOMPARE(settings->getAngleSpin()->value(), 1.8);
    QCOMPARE(settings->getDetectedLabel()->text(), QStringLiteral("Detected 1.84°, confidence 0.92 · positive = lines descend to the right; the page is rotated by the opposite angle."));
    QVERIFY(settings->getUseDetectedButton()->isEnabled());
    QCOMPARE(settings->getMinimumSpin()->value(), 0.1);
    QCOMPARE(settings->getSplitModeBox()->getValue(-1), int(pdf::PDFScanPreparationPageSettings::SplitMode::None));
    QVERIFY(!settings->getPositionSpin()->isEnabled());
    QCOMPARE(settings->getPositionSpin()->parentWidget()->parentWidget()->accessibleDescription(), pdf::PDFAppPreparePanelTexts::getSplitOffReason());
    QCOMPARE(settings->getSpineLabel()->text(), QStringLiteral("No spine was detected."));
    QCOMPARE(settings->getCropHeader()->getHintLabel()->text(), QStringLiteral("198 × 285 mm"));
    QCOMPARE(settings->getCropModeBox()->getValue(-1), int(pdf::PDFScanPreparationPageSettings::CropMode::Automatic));
    QCOMPARE(settings->getMarginSpin()->value(), 5.0);
    QVERIFY(settings->getMarginSpin()->isEnabled());
    QVERIFY(!settings->getOddEvenCheck()->isEnabled());
    QCOMPARE(settings->getOddEvenCheck()->toolTip(), pdf::PDFAppPreparePanelTexts::getOddEvenReason());
    QCOMPARE(settings->getSummaryLabel()->text(), QStringLiteral("12 pages straightened, 4 split (the document will have 52 pages), 40 cropped. The content is not re-encoded."));
    QVERIFY(!settings->getCallout()->isHidden());
    QCOMPARE(settings->getCallout()->getTitleLabel()->text(), QStringLiteral("3 changed pages have a text layer from PDF4QT"));

    // The other page: what the session answers for it
    prepare->setCurrentPage(1);
    QVERIFY(!settings->getDeskewCheck()->isChecked());
    QCOMPARE(settings->getDetectedLabel()->text(), QStringLiteral("Not detected yet."));
    QVERIFY(!settings->getUseDetectedButton()->isEnabled());
    QCOMPARE(settings->getUseDetectedButton()->accessibleDescription(), pdf::PDFAppPreparePanelTexts::getUseDetectedReason());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::panelEntryIsOneStepAndRefusalShown()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());
    pdf::PDFDoubleSpinBox* angle = settings->getAngleSpin();

    // The straightening switched on: one write
    settings->getDeskewCheck()->click();
    QCOMPARE(scripted->writes, 1);
    QVERIFY(scripted->settings[0].isDeskewOn);
    QVERIFY(angle->isEnabled());

    // A spin commits on Enter: one write per entry
    angle->setFocus();
    angle->selectAll();
    QTest::keyClicks(angle, QStringLiteral("2.5"));
    QCOMPARE(scripted->writes, 1);
    QTest::keyClick(angle, Qt::Key_Return);
    QCOMPARE(scripted->writes, 2);
    QCOMPARE(scripted->settings[0].deskewAngle, 2.5);

    // A refused value is never shown as set: the session's value again, its reason in the status bar
    angle->selectAll();
    QTest::keyClicks(angle, QStringLiteral("7"));
    QTest::keyClick(angle, Qt::Key_Return);
    QCOMPARE(scripted->writes, 3);
    QCOMPARE(scripted->settings[0].deskewAngle, 2.5);
    QCOMPARE(angle->value(), 2.5);
    QCOMPARE(prepare->getStatusText(), QStringLiteral("The angle is too large."));

    // An undo shows what the session answers
    prepare->getOwnUndoTarget()->undo();
    QCOMPARE(angle->value(), 0.0);

    // "Ignore angles below" is a default of the session
    pdf::PDFDoubleSpinBox* minimum = settings->getMinimumSpin();
    minimum->setFocus();
    minimum->selectAll();
    QTest::keyClicks(minimum, QStringLiteral("0.3"));
    QTest::keyClick(minimum, Qt::Key_Return);
    QCOMPARE(scripted->defaults.deskewMinimum, 0.3);

    // Copy to checked: the panel shows the values the copy gave the current page
    scripted->checked = { 0, 1 };
    scripted->settings[0].deskewAngle = 3.0;
    toolbar(prepare.data())->copyToChecked(pdf::PDFScanPreparationCopy::Straightening);
    prepare->setCurrentPage(1);
    QCOMPARE(angle->value(), 3.0);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::panelSplitModeStartsAtSpine()
{
    constexpr double MM = 72.0 / 25.4;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());

    // A spine detected with enough confidence: the split starts on it (frame r1.4: "148 mm")
    scripted->facts[0].isDetected = true;
    scripted->facts[0].gutterSideBySide = pdf::PDFScanPreparation::GutterCandidate{ 148.0 * MM, 88.0, true };
    scripted->facts[1].gutterSideBySide = pdf::PDFScanPreparation::GutterCandidate{ 100.0, 20.0, false };
    pdf::PDFAppOcrChoiceBox* mode = settings->getSplitModeBox();
    Q_EMIT mode->activated(mode->findValue(int(pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide)));
    QCOMPARE(scripted->writes, 1);
    QCOMPARE(scripted->lastWrite.splitMode, pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide);
    QVERIFY(std::abs(scripted->lastWrite.splitPosition - 148.0 * MM) < 1.0e-9);
    QVERIFY(settings->getPositionSpin()->isEnabled());
    QCOMPARE(settings->getPositionSpin()->value(), 148.0);
    QCOMPARE(settings->getOrderBox()->itemText(0), QStringLiteral("Left page first"));

    // A spine below the confidence of a proposal: the middle of the page
    prepare->setCurrentPage(1);
    Q_EMIT mode->activated(mode->findValue(int(pdf::PDFScanPreparationPageSettings::SplitMode::SideBySide)));
    QCOMPARE(scripted->writes, 2);
    QCOMPARE(scripted->lastWrite.splitPosition, 297.5);
    QCOMPARE(pdf::PDFAppPrepareSettingsPanel::getStartSplitPosition(scripted->facts[1], pdf::PDFScanPreparationPageSettings::SplitMode::OneAboveAnother), 421.0);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::confirmSaysItsReason()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QPushButton* confirm = shell->getToolbar()->getConfirmButton();

    // Nothing changes: disabled with the reason
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.changedPages = 0;
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();
    QVERIFY(!confirm->isEnabled());
    QCOMPARE(confirm->accessibleDescription(), QStringLiteral("No page would change. Detect the checked pages or change the settings of a page."));
    QCOMPARE(prepare->getConfirmDisabledReason(), confirm->accessibleDescription());

    // R13c-6 (owner 2026-12-19: the confirm button of the shell gets no tooltip from the tool): the reason is the status
    // text of the tool while it is disabled
    QCOMPARE(prepare->getStatusText(), QStringLiteral("No page would change. Detect the checked pages or change the settings of a page."));
    QVERIFY(!confirm->toolTip().contains(QStringLiteral("No page would change")));

    // A page changes: enabled, no reason; the status is the text of the page again
    scripted->forecast.changedPages = 2;
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();
    QVERIFY(confirm->isEnabled());
    QVERIFY(confirm->accessibleDescription().isEmpty());
    QCOMPARE(prepare->getConfirmIconName(), QStringLiteral("check"));
    QVERIFY(prepare->getStatusText().startsWith(QStringLiteral("Page 1: ")));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::closeQuestionOfChangedPages()
{
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);

    // No change: no work, the tool closes without a question
    QVERIFY(!prepare->hasUnsavedWork());

    // Changed pages: the question names their count
    scripted->isChanged = true;
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.changedPages = 3;
    QVERIFY(prepare->hasUnsavedWork());
    const pdf::PDFAppToolCloseQuestion question = prepare->getCloseQuestion();
    QVERIFY(question.isValid());
    QCOMPARE(question.title, QStringLiteral("Discard the settings of 3 changed pages?"));
    QVERIFY(!question.keepText.isEmpty() && !question.discardText.isEmpty());

    // REZ: one changed page, in the singular
    scripted->forecast.changedPages = 1;
    QCOMPARE(prepare->getCloseQuestion().title, QStringLiteral("Discard the settings of 1 changed page?"));

    scripted->isChanged = false;
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::closedDuringWork_data()
{
    QTest::addColumn<QString>("work");
    // FX13c (R13c-4): "chainGap" - closed between two calls of the chain of a detection
    for (const char* work : { "drag", "detection", "menuDetect", "menuGrid", "menuCopy", "menuReset", "image", "chainGap" })
    {
        QTest::newRow(work) << QString::fromLatin1(work);
    }
}

void AppToolPrepareScansTest::closedDuringWork()
{
    QFETCH(QString, work);
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    const bool isChainGap = work == QLatin1String("chainGap");
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted, isChainGap ? pdf::PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES + 1 : -1);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QPointer<pdf::PDFAppPreparePageCanvas> canvas = prepare->getPageCanvas();
    QPointer<pdf::PDFAppPreparePageToolbar> bar = toolbar(prepare.data());
    QPointer<QMenu> menu;
    const std::shared_ptr<int> cancels = scripted->cancels;
    const std::shared_ptr<int> detectionCalls = scripted->detectionCalls;

    if (isChainGap)
    {
        // The first call of the chain has ended, the next one is queued: the tool closes in the gap
        for (pdf::PDFInteger pageIndex = 0; pageIndex < scripted->getPageCount(); ++pageIndex)
        {
            scripted->checked.insert(pageIndex);
        }
        QVERIFY(prepare->startDetection().isDone());
        scripted->finishDetection();
        QVERIFY(prepare->isOwnRunActive() && !scripted->isDetecting());
    }
    else if (work == QLatin1String("drag"))
    {
        const QPoint start = canvas->getPageToWidget().map(QPointF(595.0, 842.0)).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas, start - QPoint(40, 40));
        QVERIFY(canvas->isDragging());
    }
    else if (work == QLatin1String("detection"))
    {
        scripted->checked = { 0, 1, 2 };
        QVERIFY(prepare->startDetection().isDone());
        QVERIFY(prepare->isDetectionPolled());
    }
    else if (work == QLatin1String("image"))
    {
        // A new size asks for a new image; the page closes while it is awaited
        canvas->resize(canvas->size() - QSize(37, 23));
        QVERIFY(canvas->isImageAwaited());
    }
    else
    {
        using Button = pdf::PDFAppPreparePageToolbar::Button;
        const Button button = work == QLatin1String("menuDetect") ? Button::Detect : (work == QLatin1String("menuGrid") ? Button::Grid : (work == QLatin1String("menuCopy") ? Button::Copy : Button::Reset));
        menu = bar->openMenu(button);
        QVERIFY(menu && menu->isVisible());
        if (QAction* first = menu->actions().value(0))
        {
            // An item chosen just before the end: its queued slot meets a page that is gone
            first->trigger();
        }
    }

    // The page closes: the session is canceled once, nothing is written, every part and menu goes; no call of a chain
    // starts after the close. The gap: the tool is retired inside of it (the close by the navigation of the tab retires
    // the page from the event loop, after the queued call, which then still starts - the retire cancels it)
    const int writes = scripted->writes;
    const int calls = *detectionCalls;
    if (isChainGap)
    {
        pdf::PDFDeferredDeletion::retire(shell.data());
    }
    else
    {
        QVERIFY(fixture.retire(shell.data()));
    }
    AppToolShellFixture::settle();
    QVERIFY(!shell && !prepare && !scripted && !canvas && !bar && !menu);
    QCOMPARE(*cancels, 1);
    QCOMPARE(writes, 0);
    QCOMPARE(*detectionCalls, calls);
}

// -------------------------------------------------------------------------
// WIRE
// -------------------------------------------------------------------------

QString AppToolPrepareScansTest::writeLayerDocument(const QString& folder)
{
    const QString samplePath = pdftest::AppDocumentSamples::simple(folder, QStringLiteral("Sample.pdf"), 3);
    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument sample = reader.readFromFile(samplePath);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        return QString();
    }

    // One recognized word on the third page, written as the text layer of Recognize Text (its marker /PieceInfo)
    pdf::PDFOCRPageResult result;
    result.pageIndex = 2;
    result.state = pdf::PDFOCRPageState::Done;
    result.provenance.engineId = QStringLiteral("test");
    pdf::PDFOCRBlock block;
    block.id = result.allocateId();
    pdf::PDFOCRLine line;
    line.id = result.allocateId();
    pdf::PDFOCRWord word;
    word.id = result.allocateId();
    word.text = QStringLiteral("Layer");
    word.originalText = word.text;
    word.quad = pdf::PDFOCRQuad::fromRect(QRectF(40, 40, 60, 20));
    line.words.push_back(word);
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);

    pdf::PDFDocumentModifier modifier(&sample);
    pdf::PDFOCRTextLayerWriter::PageRequest request;
    request.pageIndex = 2;
    request.result = result;
    pdf::PDFOCRTextLayerWriter::apply(modifier.getBuilder(), &sample, { request }, pdf::PDFOCRTextLayerWriter::Options());
    modifier.finalize();
    pdf::PDFDocument layered = *modifier.getDocument();
    const QString path = QDir(folder).filePath(QStringLiteral("Scan_Contract.pdf"));
    return pdftest::AppDocumentSamples::write(layered, path) ? path : QString();
}

QStringList AppToolPrepareScansTest::factKeys(const pdf::PDFAppToolResultDialog* dialog)
{
    QStringList keys;
    const pdf::PDFKeyValueList* facts = dialog ? dialog->getFacts() : nullptr;
    for (int i = 0; facts && i < facts->getRowCount(); ++i)
    {
        keys << facts->getKey(i) + QStringLiteral(" = ") + facts->getValue(i);
    }
    return keys;
}

void AppToolPrepareScansTest::viewsOfPrepareViewsInTheHost()
{
    // C1: the table view (r1.2) and the result view (r1.3) of PREPVIEWS are the views of the canvas host over the
    // session of the tool; the current page goes both ways without a loop; the status text of a shown view is its own;
    // the host and the views belong to the subtree the shell retires with the tool
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();

    // A page would change ("Prepare Pages" enabled): the page view says the text of its page (R13c-6: with the confirm
    // disabled it says the reason)
    scripted->forecast.changedPages = 1;
    QPointer<pdf::PDFAppPrepareCanvasHost> host = prepare->getCanvasHost();
    QPointer<pdf::PDFAppPrepareTableView> table = prepare->getTableView();
    QPointer<pdf::PDFAppPrepareResultView> result = prepare->getResultView();
    QVERIFY(host && table && result);
    QCOMPARE(table->parentWidget(), static_cast<QWidget*>(host.data()));
    QCOMPARE(result->parentWidget(), static_cast<QWidget*>(host.data()));
    QCOMPARE(table->getCurrentPage(), prepare->getCurrentPage());
    QCOMPARE(result->getCurrentPage(), prepare->getCurrentPage());

    // The tool page sets the page: each view shows it and emits nothing back
    QSignalSpy tableSpy(table.data(), &pdf::PDFAppPrepareTableView::currentPageChanged);
    QSignalSpy toolSpy(prepare.data(), &pdf::PDFAppToolGUIPrepareScans::currentPageChanged);
    prepare->setCurrentPage(1);
    QCOMPARE(toolSpy.count(), 1);
    QCOMPARE(table->getCurrentPage(), pdf::PDFInteger(1));
    QCOMPARE(result->getCurrentPage(), pdf::PDFInteger(1));
    QCOMPARE(tableSpy.count(), 0);

    // The user chooses a row of the table (read from the event loop): the page of the tool and of the result view
    QVERIFY(host->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
    pdf::PDFAppPrepareTableTree* tree = table->getTree();
    tree->setCurrentIndex(table->getModel()->index(2, 0));
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getCurrentPage(), pdf::PDFInteger(2), timeout(5000));
    QCOMPARE(toolSpy.count(), 2);
    QCOMPARE(tableSpy.count(), 1);
    QCOMPARE(result->getCurrentPage(), pdf::PDFInteger(2));
    QCOMPARE(prepare->getPageCanvas()->getShownPage(), pdf::PDFInteger(2));

    // The status text of the shown view is the view's (frames r1.2, r1.3); the page view has the text of the page
    QVERIFY(table->getStatusText().startsWith(QStringLiteral("Table view")));
    QCOMPARE(prepare->getStatusText(), table->getStatusText());
    QVERIFY(host->setCurrentKind(pdf::PDFAppPrepareViewKind::Result));
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Result view · output pages of page 3"));
    QCOMPARE(prepare->getStatusText(), result->getStatusText());
    QVERIFY(host->setCurrentKind(pdf::PDFAppPrepareViewKind::Page));
    QVERIFY(prepare->getStatusText().startsWith(QStringLiteral("Page 3: ")));

    // Closing the tool (the tab stays): the shell owns its canvas page, so the host and both views go with the tool
    QPointer<pdf::PDFAppDocumentTab> tab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab());
    QVERIFY(tab);
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
    QVERIFY(!prepare && !host && !table && !result);
    QVERIFY(tab);
}

void AppToolPrepareScansTest::confirmAsksAboutTheTextLayer_data()
{
    QTest::addColumn<QString>("answer");

    QTest::newRow("noLayer") << QStringLiteral("noLayer");
    QTest::newRow("cancel") << QStringLiteral("cancel");
    QTest::newRow("skip") << QStringLiteral("skip");
    QTest::newRow("remove") << QStringLiteral("remove");
    QTest::newRow("newRevision") << QStringLiteral("newRevision");

    // FX13c (R13c-12): the re-checks of the revision - no page with a layer and a new revision before the event loop
    // runs (the queued Skip meets it); a new revision between the answer and the queued run
    QTest::newRow("noLayerNewRevision") << QStringLiteral("noLayerNewRevision");
    QTest::newRow("revisionAfterAnswer") << QStringLiteral("revisionAfterAnswer");
}

void AppToolPrepareScansTest::confirmAsksAboutTheTextLayer()
{
    // C2: "Prepare Pages" asks r1.7 first (no nested event loop); every answer is honored - Cancel runs nothing, Skip and
    // Remove run the shell with the plan of their answer; a new revision while the question is open runs nothing
    QFETCH(QString, answer);

    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 3;
    scripted->forecast.changedPages = 2;
    scripted->forecast.outputPages = 3;
    scripted->isChanged = true;
    const bool hasLayer = answer != QLatin1String("noLayer") && answer != QLatin1String("noLayerNewRevision");
    if (hasLayer)
    {
        scripted->layerPages = { 1 };
        scripted->forecast.changedPagesWithTextLayer = 1;
    }
    QVERIFY(prepare->isConfirmEnabled());

    shell->confirm();
    QCOMPARE(scripted->plans, 0);   // never a run inside of the press
    if (answer == QLatin1String("noLayerNewRevision"))
    {
        // The Skip of the question waits in the event loop; a new version of the document comes first: nothing runs
        scripted->setRevision(nullptr, pdf::PDFOCRDocumentFacts());
        AppToolShellFixture::settle();
        QCOMPARE(scripted->plans, 0);
        QVERIFY(!prepare->getLayerQuestion());
    }
    else if (answer == QLatin1String("revisionAfterAnswer"))
    {
        // Skip is answered; the run is queued - a new version of the document comes before it: nothing runs
        QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
        QVERIFY(question);
        QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
        QPointer<ScriptedPreparationSession> session = scripted;
        connect(question.data(), &pdf::PDFAppPrepareLayerQuestion::answered, prepare.data(), [session]()
        {
            // After the slot of the GUI (connected before): the answer is taken, onConfirmQueued waits in the event loop
            if (session)
            {
                session->setRevision(nullptr, pdf::PDFOCRDocumentFacts());
            }
        });
        const quint64 revision = scripted->getRevision();
        QPushButton* skip = question->getDialog()->findChild<QPushButton*>(QLatin1String(pdf::PDFAppPrepareLayerQuestion::SKIP_NAME));
        QVERIFY(skip);
        skip->click();
        QTRY_VERIFY_WITH_TIMEOUT(!question, timeout(5000));
        AppToolShellFixture::settle();
        QCOMPARE(scripted->getRevision(), revision + 1);
        QCOMPARE(scripted->plans, 0);
    }
    else if (answer == QLatin1String("noLayer"))
    {
        // Nothing to ask: the run with Skip from the event loop, no dialog
        QTRY_COMPARE_WITH_TIMEOUT(scripted->plans, 1, timeout(5000));
        QCOMPARE(scripted->lastLayerAction, pdf::PDFScanPreparation::LayerAction::Skip);
        QVERIFY(!prepare->getLayerQuestion());
    }
    else
    {
        QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
        QVERIFY(question);
        QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
        QPointer<pdf::PDFAppDocumentChoiceDialog> dialog = question->getDialog();
        QCOMPARE(dialog->objectName(), QLatin1String(pdf::PDFAppPrepareLayerQuestion::DIALOG_NAME));

        // While it is open the confirm button is disabled: a second press asks nothing more
        QVERIFY(!prepare->isConfirmEnabled());
        shell->confirm();
        QCOMPARE(prepare->getLayerQuestion(), question.data());

        if (answer == QLatin1String("newRevision"))
        {
            scripted->setRevision(nullptr, pdf::PDFOCRDocumentFacts());
        }
        else
        {
            const char* name = answer == QLatin1String("cancel") ? pdf::PDFAppPrepareLayerQuestion::CANCEL_NAME
                                                                 : (answer == QLatin1String("skip") ? pdf::PDFAppPrepareLayerQuestion::SKIP_NAME : pdf::PDFAppPrepareLayerQuestion::REMOVE_NAME);
            QPushButton* button = dialog->findChild<QPushButton*>(QLatin1String(name));
            QVERIFY(button);
            button->click();
        }

        if (answer == QLatin1String("skip") || answer == QLatin1String("remove"))
        {
            QTRY_COMPARE_WITH_TIMEOUT(scripted->plans, 1, timeout(5000));
            QCOMPARE(scripted->lastLayerAction, answer == QLatin1String("skip") ? pdf::PDFScanPreparation::LayerAction::Skip : pdf::PDFScanPreparation::LayerAction::RemoveLayer);
        }
        else
        {
            // Cancel, a new revision: the question goes, nothing runs
            QTRY_VERIFY_WITH_TIMEOUT(!question, timeout(5000));
            AppToolShellFixture::settle();
            QCOMPARE(scripted->plans, 0);
            QVERIFY(!prepare->getLayerQuestion());
        }
    }
    AppToolShellFixture::settle();

    // One run at most per press; the tool is usable again
    QVERIFY(scripted->plans <= 1);
    QVERIFY(prepare && shell);
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::detectionEndUpdatesTheShellOnce()
{
    // Stage O7: the end of a detection reports each of its pages and then the end, in one turn of the event loop. The
    // confirm button, the status text and the page item of the view (which walks the pages of the document) are updated
    // by the end alone, not once per page; a page changed without a detection updates them at once
    constexpr int PAGE_COUNT = 300;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted, PAGE_COUNT);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        scripted->checked.insert(i);
    }
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = PAGE_COUNT;
    scripted->forecast.checkedPages = PAGE_COUNT;
    QVERIFY(prepare->startDetection().isDone());

    QSignalSpy statusSpy(prepare.data(), &pdf::PDFDocumentToolGUI::statusTextChanged);
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        Q_EMIT scripted->pageChanged(i);
    }
    QCOMPARE(statusSpy.size(), qsizetype(0));
    scripted->forecast.changedPages = PAGE_COUNT;
    scripted->finishDetection();
    QVERIFY(!prepare->isOwnRunActive());
    QVERIFY(statusSpy.size() > 0);
    QVERIFY(statusSpy.size() < PAGE_COUNT);

    statusSpy.clear();
    Q_EMIT scripted->pageChanged(0);
    QVERIFY(statusSpy.size() > 0);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::detectionOfManyPagesInCalls()
{
    // C6: a document of more checked pages than MAXIMUM_DETECTION_PAGES is detected with ONE click: calls of the session
    // of at most that many pages, the next after detectionFinished; the progress and "Stop (n/N)" count over all of
    // them; Stop ends the chain and keeps what was detected; a new revision ends it too (the scripted session has no
    // document: 4 500 pages are numbers only)
    constexpr int PAGE_COUNT = 4500;
    constexpr int CALL_PAGES = pdf::PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted, PAGE_COUNT);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QCOMPARE(scripted->getPageCount(), pdf::PDFInteger(PAGE_COUNT));
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        scripted->checked.insert(i);
    }
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = PAGE_COUNT;
    scripted->forecast.checkedPages = PAGE_COUNT;
    prepare->setCurrentPage(10);

    // The first call: the current page first, then the others in their order
    QVERIFY(prepare->startDetection().isDone());
    QCOMPARE(scripted->detections.size(), size_t(1));
    QCOMPARE(scripted->detections[0].size(), size_t(CALL_PAGES));
    QCOMPARE(scripted->detections[0][0], pdf::PDFInteger(10));
    QCOMPARE(scripted->detections[0][1], pdf::PDFInteger(0));
    QCOMPARE(scripted->detections[0].back(), pdf::PDFInteger(CALL_PAGES - 1));
    QCOMPARE(prepare->getDetectionProgress().totalPages, PAGE_COUNT);
    QCOMPARE(prepare->getStopText(), QStringLiteral("Stop (0/4,500)"));

    // Its end queues the next call; the tool detects all the time (the toolbar stays in its run)
    scripted->progress.finishedPages = CALL_PAGES;
    scripted->finishDetection();
    QVERIFY(prepare->isOwnRunActive());
    QCOMPARE(prepare->getStopText(), QStringLiteral("Stop (2,000/4,500)"));
    QVERIFY(!toolbar(prepare.data())->getButton(pdf::PDFAppPreparePageToolbar::Button::Detect)->isEnabled());
    QCOMPARE(pages(prepare.data())->getHeader()->getSubtitleLabel()->text(), QStringLiteral("4,500 pages · 4,500 checked · detecting"));
    QTRY_COMPARE_WITH_TIMEOUT(scripted->detections.size(), size_t(2), timeout(5000));
    QCOMPARE(scripted->detections[1].size(), size_t(CALL_PAGES));
    QCOMPARE(scripted->detections[1].front(), pdf::PDFInteger(CALL_PAGES));
    QCOMPARE(scripted->detections[1].back(), pdf::PDFInteger(2 * CALL_PAGES - 1));
    scripted->progress.finishedPages = 500;
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getStopText(), QStringLiteral("Stop (2,500/4,500)"), timeout(5000));
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Detecting the skew, the content and the spine of the checked pages… 2,500 of 4,500"));

    // Stop: the session stops; no further call when the stopped one ends
    prepare->stopOwnRun();
    QCOMPARE(scripted->stops, 1);
    scripted->finishDetection();
    AppToolShellFixture::settle();
    QCOMPARE(scripted->detections.size(), size_t(2));
    QVERIFY(!prepare->isOwnRunActive());
    QVERIFY(!prepare->isDetectionPolled());

    // Again: a new revision between two calls ends the chain (the session cancels the work itself)
    QVERIFY(prepare->startDetection().isDone());
    QCOMPARE(scripted->detections.size(), size_t(3));
    scripted->finishDetection();
    QVERIFY(prepare->isOwnRunActive());
    scripted->setRevision(nullptr, pdf::PDFOCRDocumentFacts());
    QVERIFY(!prepare->isOwnRunActive());
    AppToolShellFixture::settle();
    QCOMPARE(scripted->detections.size(), size_t(3));
    QVERIFY(!prepare->isOwnRunActive());

    // The last call of a chain takes the rest
    QVERIFY(prepare->startDetection().isDone());
    scripted->finishDetection();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->detections.size(), size_t(5), timeout(5000));
    scripted->finishDetection();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->detections.size(), size_t(6), timeout(5000));
    QCOMPARE(scripted->detections[5].size(), size_t(PAGE_COUNT - 2 * CALL_PAGES));
    scripted->finishDetection();
    AppToolShellFixture::settle();
    QCOMPARE(scripted->detections.size(), size_t(6));
    QVERIFY(!prepare->isOwnRunActive());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::successorsOfTheTool()
{
    // C4: "Then continue with" of r1.8 are the successors of the row of the catalog - Recognize Text, then Compress;
    // without an OCR engine only Compress
    const pdf::PDFDocumentToolCatalogEntry* tool = pdf::PDFDocumentToolCatalog::findTool(toolId());
    QVERIFY(tool);
    QCOMPARE(tool->getDefaultSuccessors(), QStringList({ QStringLiteral("convert.ocr"), QStringLiteral("optimize.compress") }));
    QVERIFY(pdf::PDFDocumentToolUsage::isOfferingSuccessors(toolId()));

    AppToolShellFixture fixture;
    const pdf::PDFDocumentToolUsage usage(fixture.context->getDatabase());
    pdf::PDFDocumentToolAvailability availability;
    availability.hasDocument = true;
    availability.isTesseractAvailable = true;
    QCOMPARE(usage.getSuggestions(toolId(), availability), QStringList({ QStringLiteral("convert.ocr"), QStringLiteral("optimize.compress") }));
    availability.isTesseractAvailable = false;
    QCOMPARE(usage.getSuggestions(toolId(), availability), QStringList({ QStringLiteral("optimize.compress") }));
}

void AppToolPrepareScansTest::writeShowsWhatWasWritten_data()
{
    QTest::addColumn<QString>("answer");

    QTest::newRow("skip") << QStringLiteral("skip");
    QTest::newRow("remove") << QStringLiteral("remove");
    QTest::newRow("discard") << QStringLiteral("discard");
}

void AppToolPrepareScansTest::writeShowsWhatWasWritten()
{
    // C3, C4, C5, C7 with the REAL session and the REAL write through the shell: page 1 straightened, page 2 split, page 3
    // (with a text layer from PDF4QT) cropped by hand. The result dialog r1.8 shows what the written document holds - for
    // Skip and for Remove the Text Layer; Keep in This Tab changes the document of the tab and closes the tool (the
    // session never sees the prepared pages); Undo of the tab restores the document. Discard result leaves the document
    // as it was and the tool keeps its settings.
    QFETCH(QString, answer);
    const bool isRemove = answer == QLatin1String("remove");

    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString path = writeLayerDocument(fixture.folder());
    QVERIFY(!path.isEmpty());
    pdf::PDFAppDocumentTab* tab = fixture.open(path);
    QVERIFY(tab && AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    AppToolShellFixture::settle();
    const pdf::PDFDocumentPointer original = tab->getDocument()->getDocument();
    QVERIFY(pdf::PDFOCRTextLayerWriter::readLayerInfo(original.data(), 2).isPresent);
    const size_t originalContents = pdf::PDFOCRTextLayerWriter::getPageContentReferences(original.data(), 0).size();
    const quint64 version = tab->getDocument()->getVersion();

    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);
    pdf::PDFScanPreparationSession* session = prepare->getSession();
    QVERIFY(session);
    QCOMPARE(session->getPageCount(), pdf::PDFInteger(3));

    using Settings = pdf::PDFScanPreparationPageSettings;
    Settings straighten = session->getPageSettings(0);
    straighten.isDeskewOn = true;
    straighten.deskewAngle = 1.5;
    QVERIFY(session->setPageSettings(0, straighten).isDone());
    Settings split = session->getPageSettings(1);
    split.splitMode = Settings::SplitMode::SideBySide;
    split.splitPosition = session->getPageFacts(1).visibleSize.width() / 2.0;
    QVERIFY(session->setPageSettings(1, split).isDone());
    Settings crop = session->getPageSettings(2);
    crop.cropMode = Settings::CropMode::Manual;
    const QSizeF thirdSize = session->getPageFacts(2).visibleSize;
    crop.manualCrop = QRectF(thirdSize.width() * 0.1, thirdSize.height() * 0.1, thirdSize.width() * 0.6, thirdSize.height() * 0.6);
    const pdf::PDFOCRPartOutcome cropOutcome = session->setPageSettings(2, crop);
    QVERIFY2(cropOutcome.isDone(), qPrintable(cropOutcome.reason));
    QCOMPARE(session->getChangedPagesWithTextLayer(), std::vector<pdf::PDFInteger>({ 2 }));
    QVERIFY(prepare->isConfirmEnabled());

    // "Prepare Pages": the question r1.7, then the run of the answer
    shell->confirm();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
    QVERIFY(question);
    QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
    QPushButton* button = question->getDialog()->findChild<QPushButton*>(QLatin1String(isRemove ? pdf::PDFAppPrepareLayerQuestion::REMOVE_NAME : pdf::PDFAppPrepareLayerQuestion::SKIP_NAME));
    QVERIFY(button);
    button->click();
    QVERIFY(AppToolShellFixture::waitForState(shell.data(), pdf::PDFDocumentToolShell::State::Deciding));
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QVERIFY(dialog);

    // r1.8 of what was written (pdfdocumenttool_preparescans.h: a deskew of page 1, a split of page 2 into two pages; with
    // Remove page 3 loses its layer and gets its crop box, with Skip it stays as it is) - the document has 4 pages
    const pdf::PDFAppParagraph* title = dialog->findChild<pdf::PDFAppParagraph*>(QStringLiteral("toolResultTitle"));
    QVERIFY(title);
    if (isRemove)
    {
        QCOMPARE(title->text(), QStringLiteral("3 pages prepared – the document has 4 pages"));
        QCOMPARE(factKeys(dialog).join(QStringLiteral("; ")), QStringList({ QStringLiteral("Straightened = 1 page"), QStringLiteral("Split = 1 spread → 2 pages"), QStringLiteral("Cropped = 1 page"),
                                                 QStringLiteral("Text layer from PDF4QT removed = 1 page – recognize it again"), QStringLiteral("Content = Not re-encoded") }).join(QStringLiteral("; ")));
    }
    else
    {
        // FX13c (the owner's row "Not changed" of 2026-12-20): the skipped page 3 is a page the settings change that the
        // write left as it is (PDFDocumentToolPrepareScans::DATA_NOT_CHANGED_PAGES)
        QCOMPARE(title->text(), QStringLiteral("2 pages prepared – the document has 4 pages"));
        QCOMPARE(factKeys(dialog).join(QStringLiteral("; ")), QStringList({ QStringLiteral("Straightened = 1 page"), QStringLiteral("Split = 1 spread → 2 pages"), QStringLiteral("Not changed = 1 page"),
                                                                           QStringLiteral("Content = Not re-encoded") }).join(QStringLiteral("; ")));
    }
    const pdf::PDFAppParagraph* subtitle = dialog->findChild<pdf::PDFAppParagraph*>(QStringLiteral("toolResultSubtitle"));
    QVERIFY(subtitle && subtitle->text().startsWith(QStringLiteral("Nothing has been written yet – choose what to do with the result.")));

    // C4: Then continue with - Recognize Text, then Compress (only Compress without an OCR engine)
    const bool hasEngine = pdf::PDFAppOcrEngine::isEngineAvailable();
    QCOMPARE(dialog->getContinueToolIds(), hasEngine ? QStringList({ QStringLiteral("convert.ocr"), QStringLiteral("optimize.compress") }) : QStringList({ QStringLiteral("optimize.compress") }));

    if (answer == QLatin1String("discard"))
    {
        // Discard result: the generic question of the settings; Keep Preparing - the document is as it was, the tool
        // keeps its session on the same revision with its settings
        dialog->reject();
        QTRY_VERIFY_WITH_TIMEOUT(prepare && prepare->getGenericCloseQuestion() && prepare->getGenericCloseQuestion()->isVisible(), timeout(5000));
        prepare->getGenericCloseQuestion()->reject();
        QVERIFY(AppToolShellFixture::waitForState(shell.data(), pdf::PDFDocumentToolShell::State::Editing));
        AppToolShellFixture::settle();
        QVERIFY(prepare && prepare->getSession() == session);
        QCOMPARE(tab->getDocument()->getVersion(), version);
        QCOMPARE(session->getPageCount(), pdf::PDFInteger(3));
        QCOMPARE(session->getForecast().changedPages, 3);
        QCOMPARE(session->getPageSettings(1).splitMode, Settings::SplitMode::SideBySide);
        QVERIFY(fixture.retire(shell.data()));
        AppToolShellFixture::settle();
        return;
    }

    // Keep in This Tab (with Recognize Text after it for Remove): one undo step of the tab; the tool closes
    if (isRemove && hasEngine)
    {
        dialog->getContinueWith()->setSelectedChoice(0);
    }
    dialog->selectChoice(pdf::PDFAppToolResultDialog::Choice::Keep);
    dialog->confirm();
    QTRY_VERIFY_WITH_TIMEOUT(!prepare, timeout(10000));
    QVERIFY(tab->getDocument()->getVersion() > version);

    const pdf::PDFDocumentPointer written = tab->getDocument()->getDocument();
    QCOMPARE(written->getCatalog()->getPageCount(), size_t(4));
    QCOMPARE(pdf::PDFOCRTextLayerWriter::getPageContentReferences(written.data(), 0).size(), originalContents + 2);
    const pdf::PDFPage* third = written->getCatalog()->getPage(3);
    QVERIFY(third);
    QCOMPARE(pdf::PDFOCRTextLayerWriter::readLayerInfo(written.data(), 3).isPresent, !isRemove);
    QCOMPARE(third->getCropBox() != third->getMediaBox(), isRemove);

    if (isRemove && hasEngine)
    {
        // Then continue with Recognize Text: the tool opens on the prepared document of the tab (its pages are the new
        // ones; a result of the pages before the preparation would be outdated by its fingerprints - PREPCORE's row)
        QTRY_VERIFY_WITH_TIMEOUT(AppToolShellFixture::getShell(tab) && AppToolShellFixture::getShell(tab)->getTool()->getId() == QStringLiteral("convert.ocr"), timeout(10000));
        QPointer<pdf::PDFDocumentToolShell> ocrShell = AppToolShellFixture::getShell(tab);
        const pdf::PDFAppToolGUIOcr* ocr = qobject_cast<const pdf::PDFAppToolGUIOcr*>(ocrShell->getGUI());
        QVERIFY(ocr && ocr->getWorkspace());
        QTRY_COMPARE_WITH_TIMEOUT(ocr->getWorkspace()->getState()->getPageCount(), pdf::PDFInteger(4), timeout(10000));
        QVERIFY(fixture.retire(ocrShell.data()));
        AppToolShellFixture::settle();
    }

    // C7: Undo of the tab restores the document as it was
    QVERIFY(tab->getDocument()->getUndoStack()->undo());
    AppToolShellFixture::settle();
    const pdf::PDFDocumentPointer restored = tab->getDocument()->getDocument();
    QCOMPARE(restored->getCatalog()->getPageCount(), size_t(3));
    QVERIFY(pdf::PDFOCRTextLayerWriter::readLayerInfo(restored.data(), 2).isPresent);
    QCOMPARE(pdf::PDFOCRTextLayerWriter::getPageContentReferences(restored.data(), 0).size(), originalContents);
}

// -------------------------------------------------------------------------
// FX13c: the fix wave of the reviews R13a / R13c and the build B-1
// -------------------------------------------------------------------------

QString AppToolPrepareScansTest::writeRestrictedDocument(const QString& folder, const QString& name, uint32_t permissions)
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 595, 842));
    builder.appendPage(QRectF(0, 0, 595, 842));
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
    settings.permissions = permissions;
    builder.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
    pdf::PDFDocument document = builder.build();
    const QString path = QDir(folder).filePath(name);
    return pdftest::AppDocumentSamples::write(document, path) ? path : QString();
}

QPointer<pdf::PDFDocumentToolShell> AppToolPrepareScansTest::openScriptedOn(AppToolShellFixture& fixture, QPointer<ScriptedPreparationSession>* scripted, const QString& path)
{
    pdf::PDFAppDocumentTab* tab = path.isEmpty() ? nullptr : fixture.open(path);
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }) || !setRegistered(fixture, true))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();

    pdf::PDFAppToolGUIPrepareScans::setSessionFactory([scripted](QObject* parent) -> pdf::PDFScanPreparationSession*
    {
        ScriptedPreparationSession* session = new ScriptedPreparationSession(parent);
        *scripted = session;
        return session;
    });
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    return shell;
}

QString AppToolPrepareScansTest::writeSpreadLayerDocument(const QString& folder, const QString& name, bool isStrayEt, uint32_t permissions)
{
    pdf::PDFDocumentBuilder builder;
    const QSizeF sizes[2] = { QSizeF(600, 400), QSizeF(420, 320) };
    for (const QSizeF& size : sizes)
    {
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(QPointF(0, 0), size));
        QByteArray content = "0 g 60 80 200 120 re f\n";
        if (isStrayEt && size.width() > 500)
        {
            content += "ET\n";     // ISO 32000-2, 9.4.1: ET without its BT - the deskew of the page is refused
        }
        pdf::PDFDictionaryBuilder streamDictionary;
        streamDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
        const pdf::PDFObjectReference stream = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(streamDictionary), QByteArray(content))));
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << stream;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(page, factory.takeObject());
    }
    const pdf::PDFDocument plain = builder.build();

    // The text layer of Recognize Text on the spread (its marker /PieceInfo)
    pdf::PDFOCRPageResult result;
    result.pageIndex = 0;
    result.state = pdf::PDFOCRPageState::Done;
    result.provenance.engineId = QStringLiteral("test");
    pdf::PDFOCRBlock block;
    block.id = result.allocateId();
    pdf::PDFOCRLine line;
    line.id = result.allocateId();
    pdf::PDFOCRWord word;
    word.id = result.allocateId();
    word.text = QStringLiteral("Layer");
    word.originalText = word.text;
    word.quad = pdf::PDFOCRQuad::fromRect(QRectF(40, 40, 60, 20));
    line.words.push_back(word);
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);
    pdf::PDFDocumentModifier modifier(&plain);
    pdf::PDFOCRTextLayerWriter::PageRequest request;
    request.pageIndex = 0;
    request.result = result;
    pdf::PDFOCRTextLayerWriter::apply(modifier.getBuilder(), &plain, { request }, pdf::PDFOCRTextLayerWriter::Options());
    modifier.finalize();
    pdf::PDFDocument layered = *modifier.getDocument();
    if (!pdf::PDFOCRTextLayerWriter::getOwnLayerContentReference(&layered, 0).isValid())
    {
        return QString();
    }

    if (permissions != 0)
    {
        pdf::PDFDocumentBuilder encryptor(&layered);
        pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
        settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
        settings.ownerPassword = pdftest::AppDocumentSamples::getOwnerPassword();
        settings.permissions = permissions;
        encryptor.setSecurityHandler(pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings));
        layered = encryptor.build();
    }
    const QString path = QDir(folder).filePath(name);
    return pdftest::AppDocumentSamples::write(layered, path) ? path : QString();
}

QPointer<pdf::PDFDocumentToolShell> AppToolPrepareScansTest::openRealOn(AppToolShellFixture& fixture, const QString& path, pdf::PDFAppDocumentTab** tabResult)
{
    pdf::PDFAppDocumentTab* tab = path.isEmpty() ? nullptr : fixture.open(path);
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }) || !setRegistered(fixture, true))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    if (tabResult)
    {
        *tabResult = tab;
    }
    QPointer<pdf::PDFDocumentToolShell> shell = fixture.openTool(tab, toolId());
    AppToolShellFixture::settle();
    return shell;
}

void AppToolPrepareScansTest::skippedSplitLayerPageNeedsNoAssemble_data()
{
    QTest::addColumn<bool>("isRemove");
    QTest::newRow("skip") << false;
    QTest::newRow("remove") << true;
}

void AppToolPrepareScansTest::skippedSplitLayerPageNeedsNoAssemble()
{
    // R13d-2 with the REAL session and the REAL run: a document that allows Modify (bit 4) and not Assemble (bit 11,
    // ISO 32000-2 Table 22); its only split page (the spread) has a text layer from PDF4QT, the other page is cropped.
    // Skip writes the spread as it is - no page is inserted: no owner password dialog, the run is done and the document
    // keeps its 2 pages. Remove splits it: the owner password dialog of the shell is open and no run started.
    QFETCH(bool, isRemove);
    AppToolShellFixture fixture;
    const QString path = writeSpreadLayerDocument(fixture.folder(), QStringLiteral("Spread.pdf"), false, 0xFFFFFFFCu & ~0x400u);
    QVERIFY(!path.isEmpty());
    QPointer<pdf::PDFDocumentToolShell> shell = openRealOn(fixture, path, nullptr);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);
    pdf::PDFScanPreparationSession* session = prepare->getSession();
    QVERIFY(session && session->getPageCount() == 2);

    using Settings = pdf::PDFScanPreparationPageSettings;
    Settings split = session->getPageSettings(0);
    split.splitMode = Settings::SplitMode::SideBySide;
    split.splitPosition = 300.0;
    QVERIFY(session->setPageSettings(0, split).isDone());
    Settings crop = session->getPageSettings(1);
    crop.cropMode = Settings::CropMode::Manual;
    crop.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session->setPageSettings(1, crop).isDone());
    QCOMPARE(session->getChangedPagesWithTextLayer(), std::vector<pdf::PDFInteger>({ 0 }));
    QVERIFY(prepare->isConfirmEnabled());

    shell->confirm();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
    QVERIFY(question);
    QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
    QPushButton* button = question->getDialog()->findChild<QPushButton*>(QLatin1String(isRemove ? pdf::PDFAppPrepareLayerQuestion::REMOVE_NAME : pdf::PDFAppPrepareLayerQuestion::SKIP_NAME));
    QVERIFY(button);
    button->click();

    if (isRemove)
    {
        QTRY_VERIFY_WITH_TIMEOUT(shell->getRunPermissionDialog() && shell->getRunPermissionDialog()->isVisible(), timeout(5000));
        AppToolShellFixture::settle();
        QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
        QVERIFY(!shell->getResultDialog());
        shell->getRunPermissionDialog()->reject();
        AppToolShellFixture::settle();
        QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    }
    else
    {
        QVERIFY(AppToolShellFixture::waitForState(shell.data(), pdf::PDFDocumentToolShell::State::Deciding));
        QVERIFY(!shell->getRunPermissionDialog());
        QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
        QVERIFY(dialog);
        const pdf::PDFAppParagraph* title = dialog->findChild<pdf::PDFAppParagraph*>(QStringLiteral("toolResultTitle"));
        QVERIFY(title);
        QCOMPARE(title->text(), QStringLiteral("1 page prepared – the document has 2 pages"));
        QCOMPARE(factKeys(dialog).join(QStringLiteral("; ")), QStringLiteral("Cropped = 1 page; Not changed = 1 page; Content = Not re-encoded"));
        dialog->reject();
        AppToolShellFixture::settle();
    }
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::runPermissionsFollowThePlan()
{
    // R13d-2, one rule: the facts of an answer (what getRunPermissions asks) split a page exactly when the plan of that
    // answer does (PDFScanPreparationToolPlan::hasSplitPage, the rule of getRequiredPermissions of the core). By hand:
    // only the spread with the text layer split - Skip splits nothing, Remove splits it; the other page split too - both
    // split; no page split (a deskew only) - neither.
    AppToolShellFixture fixture;
    const QString path = writeSpreadLayerDocument(fixture.folder(), QStringLiteral("Spread.pdf"), false, 0);
    QVERIFY(!path.isEmpty());
    QPointer<pdf::PDFDocumentToolShell> shell = openRealOn(fixture, path, nullptr);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);
    pdf::PDFScanPreparationSession* session = prepare->getSession();
    QVERIFY(session);

    using Settings = pdf::PDFScanPreparationPageSettings;
    using Action = pdf::PDFScanPreparation::LayerAction;
    using Permission = pdf::PDFSecurityHandler::Permission;
    auto verify = [session, &prepare](const char* state, bool isSkipSplit, bool isRemoveSplit)
    {
        for (const auto& [action, expected] : { std::pair<Action, bool>(Action::Skip, isSkipSplit), std::pair<Action, bool>(Action::RemoveLayer, isRemoveSplit) })
        {
            const QByteArray where = QByteArray(state) + (action == Action::Skip ? " / skip" : " / remove");
            QVERIFY2(session->createPlan(action).hasSplitPage() == expected, where.constData());
            QVERIFY2((pdf::PDFAppPrepareFacts::create(session, action).getSplitPages() > 0) == expected, where.constData());
        }

        // No answer yet: the run of Skip (prepareEnvironment), its permissions
        const std::vector<Permission> permissions = prepare->getRunPermissions();
        QVERIFY2((std::find(permissions.cbegin(), permissions.cend(), Permission::Assemble) != permissions.cend()) == isSkipSplit, state);
    };

    Settings split = session->getPageSettings(0);
    split.splitMode = Settings::SplitMode::SideBySide;
    split.splitPosition = 300.0;
    QVERIFY(session->setPageSettings(0, split).isDone());
    verify("the spread with the layer", false, true);

    Settings other = session->getPageSettings(1);
    other.splitMode = Settings::SplitMode::OneAboveAnother;
    other.splitPosition = 160.0;
    QVERIFY(session->setPageSettings(1, other).isDone());
    verify("both pages", true, true);

    QVERIFY(session->resetPages({ 0, 1 }).isDone());
    Settings deskew = session->getPageSettings(0);
    deskew.isDeskewOn = true;
    deskew.deskewAngle = 1.0;
    QVERIFY(session->setPageSettings(0, deskew).isDone());
    verify("no split", false, false);

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::refusedDeskewKeepsTheLayer()
{
    // R13d-1 with the REAL session and the REAL run: the spread has a text layer from PDF4QT and a stray "ET"; it is
    // only straightened (no detection: the forecast does not know the content is not balanced, so r1.7 asks), the other
    // page is cropped; the answer is Remove. The write refuses the deskew and leaves the spread as it is - with its layer:
    // r1.8 says "Not changed: 1 page" and nothing of a removed layer.
    AppToolShellFixture fixture;
    const QString path = writeSpreadLayerDocument(fixture.folder(), QStringLiteral("Stray.pdf"), true, 0);
    QVERIFY(!path.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFDocumentToolShell> shell = openRealOn(fixture, path, &tab);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare);
    pdf::PDFScanPreparationSession* session = prepare->getSession();
    QVERIFY(session);

    using Settings = pdf::PDFScanPreparationPageSettings;
    Settings deskew = session->getPageSettings(0);
    deskew.isDeskewOn = true;
    deskew.deskewAngle = 1.5;
    QVERIFY(session->setPageSettings(0, deskew).isDone());
    Settings crop = session->getPageSettings(1);
    crop.cropMode = Settings::CropMode::Manual;
    crop.manualCrop = QRectF(20, 20, 300, 200);
    QVERIFY(session->setPageSettings(1, crop).isDone());
    QCOMPARE(session->getChangedPagesWithTextLayer(), std::vector<pdf::PDFInteger>({ 0 }));

    shell->confirm();
    QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
    QVERIFY(question);
    QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
    QPushButton* remove = question->getDialog()->findChild<QPushButton*>(QLatin1String(pdf::PDFAppPrepareLayerQuestion::REMOVE_NAME));
    QVERIFY(remove);
    remove->click();
    QVERIFY(AppToolShellFixture::waitForState(shell.data(), pdf::PDFDocumentToolShell::State::Deciding));
    QPointer<pdf::PDFAppToolResultDialog> dialog = shell->getResultDialog();
    QVERIFY(dialog);

    const pdf::PDFAppParagraph* title = dialog->findChild<pdf::PDFAppParagraph*>(QStringLiteral("toolResultTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("1 page prepared – the document has 2 pages"));
    QCOMPARE(factKeys(dialog).join(QStringLiteral("; ")), QStringLiteral("Cropped = 1 page; Not changed = 1 page; Content = Not re-encoded"));
    const pdf::PDFAppParagraph* subtitle = dialog->findChild<pdf::PDFAppParagraph*>(QStringLiteral("toolResultSubtitle"));
    QVERIFY(subtitle);
    QVERIFY2(subtitle->text().contains(QStringLiteral("A page whose content is not balanced was not straightened.")), qPrintable(subtitle->text()));

    // Keep in This Tab: the spread is written with its layer (the tab is watched across the event loop - REZ)
    QPointer<pdf::PDFAppDocumentTab> keptTab = tab;
    QVERIFY(keptTab);
    dialog->selectChoice(pdf::PDFAppToolResultDialog::Choice::Keep);
    dialog->confirm();
    QTRY_VERIFY_WITH_TIMEOUT(!prepare, timeout(10000));
    QVERIFY(keptTab && keptTab->getDocument());
    QVERIFY(pdf::PDFOCRTextLayerWriter::getOwnLayerContentReference(keptTab->getDocument()->getDocument().data(), 0).isValid());
}

void AppToolPrepareScansTest::listAndPanelTellTheDetectionNote()
{
    // R13a-14 (b), (c): the sentence of the detection of a page (PDFScanPreparationPageFacts::detectionNote) is told with
    // its warnings - the tooltip of its row in the left list - and beside the crop mode when Automatic or Same size, which
    // need the detection, are chosen on that page; with Manual or None the reason is not shown
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    const QString userUnit = pdf::PDFScanPreparationSession::getUserUnitDetectionText();
    const QString tooLarge = pdf::PDFScanPreparationSession::getTooLargeDetectionText();
    using Crop = pdf::PDFScanPreparationPageSettings::CropMode;
    scripted->facts[0].isDetected = true;
    scripted->facts[0].detectionNote = userUnit;
    scripted->settings[0].cropMode = Crop::Automatic;
    scripted->facts[1].warnings = quint32(pdf::PDFScanPreparationWarning::DetectionFailed);
    scripted->facts[1].detectionNote = tooLarge;
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();

    pdf::PDFAppPreparePageListModel* model = pages(prepare.data())->getModel();
    QCOMPARE(model->getRow(0).toolTip, userUnit);
    QCOMPARE(model->data(model->getIndex(0), Qt::ToolTipRole).toString(), pdf::PDFAppPlainText::toToolTip(userUnit));
    QCOMPARE(model->getRow(1).toolTip, QStringLiteral("The page could not be rendered for the detection\n") + tooLarge);
    QVERIFY(model->getRow(1).accessibleText.contains(tooLarge));
    QVERIFY(!model->data(model->getIndex(2), Qt::ToolTipRole).isValid());

    pdf::PDFAppPrepareSettingsPanel* settings = panel(prepare.data());
    prepare->setCurrentPage(0);
    pdf::PDFLabel* note = settings->getCropNoteLabel();
    QVERIFY(note && !note->isHidden());
    QCOMPARE(note->text(), userUnit);
    QCOMPARE(note->textFormat(), Qt::PlainText);

    for (const auto& [mode, isShown] : { std::pair<Crop, bool>(Crop::SameSize, true), std::pair<Crop, bool>(Crop::Manual, false), std::pair<Crop, bool>(Crop::None, false) })
    {
        scripted->settings[0].cropMode = mode;
        Q_EMIT scripted->pageChanged(0);
        AppToolShellFixture::settle();
        QCOMPARE(!note->isHidden(), isShown);
        QCOMPARE(note->text(), isShown ? userUnit : QString());
    }

    // A page without a note, Automatic: nothing beside the mode
    scripted->settings[2].cropMode = Crop::Automatic;
    prepare->setCurrentPage(2);
    AppToolShellFixture::settle();
    QVERIFY(note->isHidden());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::moveWithoutButton(QWidget* widget, const QPoint& position)
{
    QMouseEvent event(QEvent::MouseMove, QPointF(position), QPointF(widget->mapToGlobal(position)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(widget, &event);
}

void AppToolPrepareScansTest::detectThisPageIsTheOneEntry()
{
    // R13c-1: Detect > "This page" is the chain of one page of the ONE entry of the GUI - the poll runs, the toolbar, the
    // panel and the shell are in the run, "Stop (0/1)" counts that one page (nothing of the chain before stays); a second
    // detection while it runs is refused with its reason
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    scripted->checked = { 0, 1, 2 };
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 3;
    scripted->forecast.checkedPages = 3;
    scripted->forecast.changedPages = 1;

    // A chain of the three checked pages, finished
    QVERIFY(prepare->startDetection().isDone());
    scripted->progress.finishedPages = 3;
    QTRY_COMPARE_WITH_TIMEOUT(prepare->getStopText(), QStringLiteral("Stop (3/3)"), timeout(5000));
    scripted->finishDetection();
    QVERIFY(!prepare->isOwnRunActive());
    prepare->setCurrentPage(2);

    // Detect > This page (its slot is queued after the menu)
    using Button = pdf::PDFAppPreparePageToolbar::Button;
    pdf::PDFAppPreparePageToolbar* bar = toolbar(prepare.data());
    QPointer<QMenu> menu = bar->openMenu(Button::Detect);
    QVERIFY(menu);
    QAction* thisPage = menuAction(menu.data(), QStringLiteral("This page"));
    QVERIFY(thisPage);
    thisPage->trigger();
    if (menu)
    {
        menu->close();
    }
    QTRY_COMPARE_WITH_TIMEOUT(scripted->detections.size(), size_t(2), timeout(5000));
    QCOMPARE(scripted->detections.back(), std::vector<pdf::PDFInteger>({ 2 }));
    QVERIFY(prepare->isDetectionPolled());
    QVERIFY(prepare->isOwnRunActive());
    QCOMPARE(prepare->getDetectionTotalPages(), 1);
    QCOMPARE(prepare->getStopText(), QStringLiteral("Stop (0/1)"));
    QTRY_COMPARE_WITH_TIMEOUT(shell->getToolbar()->getStopButton()->text(), QStringLiteral("Stop (0/1)"), timeout(5000));
    QVERIFY(!prepare->isConfirmEnabled());
    for (const Button button : { Button::Detect, Button::Copy, Button::Reset })
    {
        QVERIFY(!bar->getButton(button)->isEnabled());
    }
    QVERIFY(!panel(prepare.data())->getSections()->isEnabled());
    QCOMPARE(prepare->getStatusText(), QStringLiteral("Detecting the skew, the content and the spine of the checked pages… 0 of 1"));

    // A second detection while it runs: refused with the reason of the disabled controls, nothing asked
    bar->detectCheckedPages();
    QCOMPARE(scripted->detections.size(), size_t(2));
    QCOMPARE(prepare->getMessage(), QStringLiteral("Wait until the detection ends or stop it."));

    scripted->finishDetection();
    QVERIFY(!prepare->isOwnRunActive());
    QVERIFY(!prepare->isDetectionPolled());
    QCOMPARE(prepare->getDetectionTotalPages(), 0);
    QVERIFY(bar->getButton(Button::Detect)->isEnabled());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::runPermissionsAskForAssemble()
{
    // R13c-2 (ISO 32000-2 Table 22, owner 2026-11-08): a document that allows Modify (bit 4) but not Assemble (bit 11) -
    // the Split section says before the run that a split needs it; a run that splits a page opens the owner password
    // dialog of the shell and starts nothing. A document that allows both: no dialog, the run starts.
    AppToolShellFixture fixture;
    const QString noAssemble = writeRestrictedDocument(fixture.folder(), QStringLiteral("NoAssemble.pdf"), 0xFFFFFFFCu & ~0x400u);
    QVERIFY(!noAssemble.isEmpty());
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScriptedOn(fixture, &scripted, noAssemble);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    QVERIFY(!shell->isPermissionRefused());

    pdf::PDFLabel* label = panel(prepare.data())->getSplitPermissionLabel();
    QVERIFY(label && !label->isHidden());
    QCOMPARE(label->text(), QStringLiteral("The document does not allow assembling pages: a split asks for its owner password when the pages are prepared."));

    // One split page (no page with a text layer: the question answers Skip from the event loop)
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 2;
    scripted->forecast.changedPages = 1;
    scripted->forecast.splitPages = 1;
    scripted->forecast.outputPages = 3;
    scripted->isChanged = true;
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();
    QVERIFY(prepare->isConfirmEnabled());
    using Permission = pdf::PDFSecurityHandler::Permission;
    QCOMPARE(prepare->getRunPermissions(), std::vector<Permission>({ Permission::Modify, Permission::Assemble }));

    shell->confirm();
    QTRY_VERIFY_WITH_TIMEOUT(shell->getRunPermissionDialog() && shell->getRunPermissionDialog()->isVisible(), timeout(5000));
    AppToolShellFixture::settle();
    QCOMPARE(scripted->plans, 0);
    QCOMPARE(shell->getState(), pdf::PDFDocumentToolShell::State::Editing);
    shell->getRunPermissionDialog()->reject();
    AppToolShellFixture::settle();
    QVERIFY(!shell->getRunPermissionDialog());
    QCOMPARE(scripted->plans, 0);
    scripted->isChanged = false;    // the tool closes without its question
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();

    // Modify and Assemble allowed (printing is not): the Split section says nothing, the run starts without a question
    const QString both = writeRestrictedDocument(fixture.folder(), QStringLiteral("Both.pdf"), 0xFFFFFFFCu & ~0x4u);
    QVERIFY(!both.isEmpty());
    shell = openScriptedOn(fixture, &scripted, both);
    QVERIFY(shell);
    prepare = gui(shell.data());
    QVERIFY(prepare);
    QVERIFY(scripted);
    QVERIFY(panel(prepare.data())->getSplitPermissionLabel()->isHidden());
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 2;
    scripted->forecast.changedPages = 1;
    scripted->forecast.splitPages = 1;
    scripted->forecast.outputPages = 3;
    Q_EMIT scripted->pagesChanged();
    AppToolShellFixture::settle();
    shell->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(scripted->plans, 1, timeout(5000));
    QVERIFY(!shell->getRunPermissionDialog());
    AppToolShellFixture::settle();
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::typedValueIsAValueOfTheRun_data()
{
    QTest::addColumn<QString>("where");
    QTest::newRow("panel") << QStringLiteral("panel");
    QTest::newRow("layerPage") << QStringLiteral("layerPage");
    QTest::newRow("table") << QStringLiteral("table");
}

void AppToolPrepareScansTest::typedValueIsAValueOfTheRun()
{
    // R13c-3: a value typed and not confirmed (the angle of the right panel, the editor of the applied skew of the table)
    // is a value of the run of "Prepare Pages" (Ctrl+Enter does not move the focus); with a page whose typed change makes
    // it a changed page with a text layer, the question r1.7 is computed after the commit and names it
    QFETCH(QString, where);
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = 3;
    scripted->forecast.changedPages = 1;
    scripted->forecast.outputPages = 3;
    scripted->isChanged = true;
    scripted->settings[0].isDeskewOn = true;
    if (where == QLatin1String("layerPage"))
    {
        scripted->layerCandidates = { 0 };
    }
    Q_EMIT scripted->pageChanged(0);
    AppToolShellFixture::settle();

    double expected = 0.0;
    if (where == QLatin1String("table"))
    {
        QVERIFY(prepare->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
        AppToolShellFixture::settle();
        pdf::PDFAppPrepareTableTree* tree = prepare->getTableView()->getTree();
        const pdf::PDFAppPrepareTableModel* model = prepare->getTableView()->getModel();
        const QModelIndex index = model->index(model->getRow(0), pdf::PDFAppPrepareTableModel::AppliedSkewColumn);
        tree->setCurrentIndex(index);
        tree->edit(index);
        pdf::PDFDoubleSpinBox* editor = tree->viewport()->findChild<pdf::PDFDoubleSpinBox*>(QStringLiteral("prepareTableSkewEditor"));
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, QStringLiteral("1.75"));
        expected = 1.75;
    }
    else
    {
        pdf::PDFDoubleSpinBox* angle = panel(prepare.data())->getAngleSpin();
        QVERIFY(angle->isEnabled());
        angle->setFocus();
        angle->selectAll();
        QTest::keyClicks(angle, QStringLiteral("2.5"));
        expected = 2.5;
    }
    QCOMPARE(scripted->writes, 0);   // typed only

    shell->confirm();
    if (where == QLatin1String("layerPage"))
    {
        // The question of the typed change: page 1 has the layer now
        QPointer<pdf::PDFAppPrepareLayerQuestion> question = prepare->getLayerQuestion();
        QVERIFY(question);
        QTRY_VERIFY_WITH_TIMEOUT(question && question->getDialog() && question->getDialog()->isVisible(), timeout(5000));
        bool isPageNamed = false;
        for (const QLabel* label : question->getDialog()->findChildren<QLabel*>())
        {
            isPageNamed = isPageNamed || label->text().startsWith(QStringLiteral("Page 1. "));
        }
        QVERIFY(isPageNamed);
        QPushButton* skip = question->getDialog()->findChild<QPushButton*>(QLatin1String(pdf::PDFAppPrepareLayerQuestion::SKIP_NAME));
        QVERIFY(skip);
        skip->click();
    }

    // The run has the typed value
    QTRY_COMPARE_WITH_TIMEOUT(scripted->plans, 1, timeout(5000));
    QCOMPARE(scripted->planSettings.size(), size_t(3));
    QVERIFY(scripted->planSettings[0].isDeskewOn);
    QVERIFY(std::abs(scripted->planSettings[0].deskewAngle - expected) < 1.0e-9);
    AppToolShellFixture::settle();
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasDragEndsWithoutTheButton()
{
    // R13c-7: a drag ends without a write when the left button is no longer held (its release went elsewhere), when the
    // canvas loses the focus and when its window is deactivated; a later release writes nothing
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QVERIFY(canvas && !canvas->getPageRect().isEmpty());
    const QRectF wholePage(0.0, 0.0, 595.0, 842.0);
    const QPoint start = canvas->getPageToWidget().map(QPointF(595.0, 842.0)).toPoint();

    for (int way = 0; way < 3; ++way)
    {
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas, start - QPoint(40, 40));
        QVERIFY(canvas->isDragging());
        QVERIFY(canvas->getCropRect() != wholePage);
        switch (way)
        {
            case 0:
                moveWithoutButton(canvas, start - QPoint(60, 60));
                break;
            case 1:
            {
                QFocusEvent focusOut(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
                QApplication::sendEvent(canvas, &focusOut);
                break;
            }
            default:
            {
                QEvent deactivate(QEvent::WindowDeactivate);
                QApplication::sendEvent(canvas, &deactivate);
                break;
            }
        }
        QVERIFY2(!canvas->isDragging(), qPrintable(QString::number(way)));
        QCOMPARE(canvas->getCropRect(), wholePage);

        // The release that comes later is no drag
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start - QPoint(60, 60));
        QCOMPARE(scripted->writes, 0);
    }

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasDragBackToItsStartWritesNothing()
{
    // R13c-8: a drag that ends where it began is no step - no undo step, the crop mode "Automatic to content" stays; the
    // same for the split line
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    using Settings = pdf::PDFScanPreparationPageSettings;

    scripted->settings[0].cropMode = Settings::CropMode::Automatic;
    scripted->facts[0].isCropped = true;
    scripted->facts[0].outputRects[0] = QRectF(50.0, 60.0, 480.0, 700.0);
    Q_EMIT scripted->pageChanged(0);
    QCOMPARE(canvas->getCropRect(), QRectF(50.0, 60.0, 480.0, 700.0));
    QPoint start = canvas->getPageToWidget().map(QPointF(530.0, 760.0)).toPoint();
    QCOMPARE(canvas->getPartAt(start), pdf::PDFAppPreparePageCanvas::Part::BottomRight);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, start - QPoint(40, 30));
    QCOMPARE(canvas->getShownSettings().cropMode, Settings::CropMode::Manual);
    QTest::mouseMove(canvas, start);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QCOMPARE(scripted->writes, 0);
    QCOMPARE(scripted->settings[0].cropMode, Settings::CropMode::Automatic);
    QCOMPARE(canvas->getShownSettings().cropMode, Settings::CropMode::Automatic);
    QVERIFY(!prepare->getOwnUndoTarget()->canUndo());

    // The split line moved and back
    scripted->settings[1].splitMode = Settings::SplitMode::SideBySide;
    scripted->settings[1].splitPosition = 297.5;
    prepare->setCurrentPage(1);
    start = canvas->getPageToWidget().map(QPointF(297.5, 421.0)).toPoint();
    QCOMPARE(canvas->getPartAt(start), pdf::PDFAppPreparePageCanvas::Part::SplitLine);
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(canvas, start + QPoint(30, 0));
    QVERIFY(canvas->getShownSettings().splitPosition != 297.5);
    QTest::mouseMove(canvas, start);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, start);
    QCOMPARE(scripted->writes, 0);
    QVERIFY(!prepare->getOwnUndoTarget()->canUndo());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::skewFilterFollowsThreshold()
{
    // R13c-9: the item "Skew above 0.5°" of the page filter (frame r1.6) says the threshold of its field
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePagesPanel* pagesPanel = pages(prepare.data());
    pdf::PDFAppOcrChoiceBox* filter = pagesPanel->getFilterBox();
    const int index = filter->findValue(int(pdf::PDFAppPreparePageListModel::Filter::Skew));
    QVERIFY(index >= 0);
    QCOMPARE(filter->itemText(index), QStringLiteral("Skew above 0.5°"));

    pdf::PDFDoubleSpinBox* threshold = pagesPanel->getThresholdSpin();
    threshold->setFocus();
    threshold->selectAll();
    QTest::keyClicks(threshold, QStringLiteral("1.2"));
    QTest::keyClick(threshold, Qt::Key_Return);
    QCOMPARE(filter->itemText(index), QStringLiteral("Skew above 1.2°"));
    threshold->selectAll();
    QTest::keyClicks(threshold, QStringLiteral("0.25"));
    QTest::keyClick(threshold, Qt::Key_Return);
    QCOMPARE(filter->itemText(index), QStringLiteral("Skew above 0.25°"));
    QCOMPARE(pdf::PDFAppPrepareListTexts::getSkewFilterText(1.0), QStringLiteral("Skew above 1°"));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::detectionLockIsOnePredicate()
{
    // R13c-10: ONE predicate of the lock of the detection (PDFAppToolGUIPrepareScans::isOwnRunActive) also in the gap
    // between two calls of a chain: no undo, no drag, no key write, no edit of the table; Undo / Redo of the shell are told
    // when the lock changes
    constexpr int PAGE_COUNT = pdf::PDFScanPreparationSession::MAXIMUM_DETECTION_PAGES + 1;
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted, PAGE_COUNT);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        scripted->checked.insert(i);
    }
    scripted->forecast.outcome = pdf::PDFOCRPartOutcome::done();
    scripted->forecast.sourcePages = PAGE_COUNT;
    scripted->forecast.checkedPages = PAGE_COUNT;

    // An undo step to take back
    pdf::PDFScanPreparationPageSettings settings = scripted->settings[0];
    settings.isDeskewOn = true;
    settings.deskewAngle = 1.0;
    QVERIFY(scripted->setPageSettings(0, settings).isDone());
    pdf::PDFAppToolUndoTarget* undo = prepare->getOwnUndoTarget();
    QVERIFY(undo->canUndo());
    QSignalSpy undoState(undo, &pdf::PDFAppToolUndoTarget::undoStateChanged);

    QVERIFY(prepare->startDetection().isDone());
    QVERIFY(undoState.count() > 0);
    QVERIFY(!undo->canUndo());

    // The first call ends: the next one is queued - the gap of the chain
    scripted->finishDetection();
    QVERIFY(prepare->isOwnRunActive());
    QVERIFY(!scripted->isDetecting());
    QVERIFY(!undo->canUndo());

    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    const QPoint corner = canvas->getPageToWidget().map(QPointF(595.0, 842.0)).toPoint();
    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, corner);
    QVERIFY(!canvas->isDragging());
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, corner);
    const int writes = scripted->writes;
    QTest::keyClick(canvas, Qt::Key_BracketRight);
    QCOMPARE(scripted->writes, writes);

    pdf::PDFAppPrepareTableModel* model = prepare->getTableView()->getModel();
    const QModelIndex cell = model->index(model->getRow(0), pdf::PDFAppPrepareTableModel::AppliedSkewColumn);
    QVERIFY(!model->flags(cell).testFlag(Qt::ItemIsEditable));
    QVERIFY(!model->setData(cell, 2.0, Qt::EditRole));
    QCOMPARE(scripted->writes, writes);
    QCOMPARE(prepare->getTableView()->getRefusalText(), pdf::PDFAppPreparePanelTexts::getDetectingReason());

    // The chain ends: everything is free again
    QTRY_COMPARE_WITH_TIMEOUT(scripted->detections.size(), size_t(2), timeout(5000));
    scripted->finishDetection();
    QVERIFY(!prepare->isOwnRunActive());
    QVERIFY(undo->canUndo());
    QVERIFY(model->flags(cell).testFlag(Qt::ItemIsEditable));

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasZoomKeysAndCommands()
{
    // B-1 (the rules of the canvas of Recognize Text): Fit is the start; "+" / "−" zoom by ZOOM_STEP,
    // "0" fits the page; the zoom commands of the application act on the page view, the zoom item of the status bar shows
    // its factor; a page larger than the view has scroll bars; the bounds hold; the keys of the page work at a zoom; the
    // table view has no zoom; a new revision fits the page again
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    QScrollBar* horizontal = canvas->getHorizontalScrollBar();
    QScrollBar* vertical = canvas->getVerticalScrollBar();
    QVERIFY(canvas->isFitPage());
    QVERIFY(horizontal->isHidden() && vertical->isHidden());
    const qreal fitZoom = canvas->getZoom();
    QVERIFY(fitZoom > 0.0);
    QVERIFY(prepare->hasOwnStatusItems());
    QCOMPARE(prepare->getOwnTabZoomText(), canvas->getZoomText());
    QCOMPARE(prepare->getOwnTabPageText(), QStringLiteral("Page 1 of 3"));

    QTest::keyClick(canvas, Qt::Key_Plus);
    QVERIFY(!canvas->isFitPage());
    QVERIFY(std::abs(canvas->getZoom() - fitZoom * pdf::PDFAppPreparePageCanvas::ZOOM_STEP) < 1.0e-9);
    QTest::keyClick(canvas, Qt::Key_Minus);
    QVERIFY(std::abs(canvas->getZoom() - fitZoom) < 1.0e-9);
    QTest::keyClick(canvas, Qt::Key_0);
    QVERIFY(canvas->isFitPage());

    // Actual Size of the application: 100 % (a point is 1/72 inch at 96 dpi)
    QCOMPARE(prepare->getDocumentCommandState(pdf::PDFAppCommands::actualSize()), pdf::PDFAppToolCommandState::Enabled);
    QCOMPARE(prepare->getDocumentCommandState(pdf::PDFAppCommands::fitWidth()), pdf::PDFAppToolCommandState::NeverHere);     // Not listed in Keyboard shortcuts
    QVERIFY(prepare->handleDocumentCommand(pdf::PDFAppCommands::actualSize()));
    QCOMPARE(canvas->getZoom(), 1.0);
    QCOMPARE(canvas->getZoomText(), QStringLiteral("100 %"));
    QCOMPARE(prepare->getOwnTabZoomText(), QStringLiteral("100 %"));
    QCOMPARE(canvas->getPageRect().size(), QSizeF(595.0 * 96.0 / 72.0, 842.0 * 96.0 / 72.0));

    // 400 %: the page with its margins is larger than the view in both directions - the scroll bars cover the rest
    canvas->setZoom(4.0);
    QVERIFY(!horizontal->isHidden() && !vertical->isHidden());
    const QRectF viewport = canvas->getViewportRect();
    const double contentHeight = 842.0 * 4.0 * 96.0 / 72.0 + 2.0 * pdf::PDFAppPreparePageCanvas::MARGIN;
    QCOMPARE(vertical->maximum(), int(std::ceil(contentHeight - viewport.height())));
    vertical->setValue(vertical->maximum());
    QVERIFY(std::abs(canvas->getPageRect().bottom() + pdf::PDFAppPreparePageCanvas::MARGIN - viewport.bottom()) < 1.0 + 1.0e-9);

    // The keys of the page at a zoom: "]" turns it by a step
    const int writes = scripted->writes;
    QTest::keyClick(canvas, Qt::Key_BracketRight);
    QCOMPARE(scripted->writes, writes + 1);
    QVERIFY(std::abs(scripted->lastWrite.deskewAngle - pdf::PDFScanPreparationSession::ANGLE_STEP) < 1.0e-9);

    // The bound of the zoom; Zoom In is disabled at it
    for (int i = 0; i < 30; ++i)
    {
        canvas->zoomIn();
    }
    QCOMPARE(canvas->getZoom(), pdf::PDFAppPreparePageCanvas::MAXIMUM_ZOOM);
    QCOMPARE(prepare->getDocumentCommandState(pdf::PDFAppCommands::zoomIn()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(prepare->getDocumentCommandState(pdf::PDFAppCommands::zoomOut()), pdf::PDFAppToolCommandState::Enabled);

    // The table view: no zoom item, the zoom commands disabled (they would zoom the hidden view of the tab)
    QVERIFY(prepare->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Table));
    QVERIFY(prepare->getOwnTabZoomText().isEmpty());
    QCOMPARE(prepare->getDocumentCommandState(pdf::PDFAppCommands::zoomOut()), pdf::PDFAppToolCommandState::Disabled);
    QVERIFY(!prepare->handleDocumentCommand(pdf::PDFAppCommands::zoomOut()));
    QVERIFY(prepare->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Page));

    // A new revision: Fit again
    scripted->setRevision(prepare->getEnvironment(), prepare->getFacts());
    QVERIFY(canvas->isFitPage());
    QVERIFY(horizontal->isHidden() && vertical->isHidden());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasCtrlWheelZoomsAtThePointer()
{
    // B-1: Ctrl+wheel zooms by a step at the pointer - the point of the page under it stays there; the wheel alone
    // scrolls the page larger than the view
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    canvas->setZoom(4.0);
    canvas->getHorizontalScrollBar()->setValue(canvas->getHorizontalScrollBar()->maximum() / 3);
    canvas->getVerticalScrollBar()->setValue(canvas->getVerticalScrollBar()->maximum() / 2);

    const QPoint position = (canvas->getViewportRect().center() + QPointF(37.0, -23.0)).toPoint();
    const QPointF pagePoint = canvas->getPageToWidget().inverted().map(QPointF(position));
    QWheelEvent zoomWheel(QPointF(position), QPointF(canvas->mapToGlobal(position)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &zoomWheel);
    QVERIFY(std::abs(canvas->getZoom() - 4.0 * pdf::PDFAppPreparePageCanvas::ZOOM_STEP) < 1.0e-9);
    const QPointF after = canvas->getPageToWidget().map(pagePoint);
    QVERIFY2(std::abs(after.x() - position.x()) <= 0.5 + 1.0e-9 && std::abs(after.y() - position.y()) <= 0.5 + 1.0e-9,
             qPrintable(QStringLiteral("%1 %2 / %3 %4").arg(after.x()).arg(after.y()).arg(position.x()).arg(position.y())));

    auto turnWheel = [canvas, position](int angle, Qt::KeyboardModifiers modifiers)
    {
        QWheelEvent wheel(QPointF(position), QPointF(canvas->mapToGlobal(position)), QPoint(), QPoint(0, angle), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &wheel);
    };

    // The wheel alone scrolls: towards the user down the page, away from the user back; how far a notch goes is a choice
    // of the code - a notch back undoes a notch, two halves of a notch (a fine wheel) are a whole one. The zoom stays
    QScrollBar* vertical = canvas->getVerticalScrollBar();
    const int value = vertical->value();
    turnWheel(-120, Qt::NoModifier);
    const int notch = vertical->value() - value;
    QVERIFY(notch > 0);
    turnWheel(120, Qt::NoModifier);
    QCOMPARE(vertical->value(), value);
    turnWheel(-60, Qt::NoModifier);
    QVERIFY(vertical->value() > value && vertical->value() < value + notch);
    turnWheel(-60, Qt::NoModifier);
    QCOMPARE(vertical->value(), value + notch);
    QVERIFY(std::abs(canvas->getZoom() - 4.0 * pdf::PDFAppPreparePageCanvas::ZOOM_STEP) < 1.0e-9);

    // The bounds of the scrolling: the top and the bottom of the page
    turnWheel(120 * 1000, Qt::NoModifier);
    QCOMPARE(vertical->value(), vertical->minimum());
    turnWheel(-120 * 1000, Qt::NoModifier);
    QCOMPARE(vertical->value(), vertical->maximum());

    // Ctrl+wheel: a notch back returns the zoom, two halves are a whole notch; however long the wheel turns, the zoom
    // stops at its bounds
    turnWheel(-120, Qt::ControlModifier);
    QVERIFY(std::abs(canvas->getZoom() - 4.0) < 1.0e-9);
    turnWheel(60, Qt::ControlModifier);
    QVERIFY(canvas->getZoom() > 4.0 && canvas->getZoom() < 4.0 * pdf::PDFAppPreparePageCanvas::ZOOM_STEP);
    turnWheel(60, Qt::ControlModifier);
    QVERIFY(std::abs(canvas->getZoom() - 4.0 * pdf::PDFAppPreparePageCanvas::ZOOM_STEP) < 1.0e-9);
    for (int i = 0; i < 40; ++i)
    {
        turnWheel(120, Qt::ControlModifier);
        QVERIFY(canvas->getZoom() <= canvas->getMaximumZoom());
    }
    QCOMPARE(canvas->getZoom(), canvas->getMaximumZoom());
    for (int i = 0; i < 60; ++i)
    {
        turnWheel(-120, Qt::ControlModifier);
        QVERIFY(canvas->getZoom() >= canvas->getMinimumZoom());
    }
    QCOMPARE(canvas->getZoom(), canvas->getMinimumZoom());

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::canvasDragAtZoomWritesThePageRectangle()
{
    // B-1: the handles work at every zoom - a drag of the bottom right handle to the same point of the page writes the
    // same page rectangle at Fit and at 200 % (within the rounding of the pointer to whole pixels)
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    const QPointF corner(595.0, 842.0);
    const QPointF target(565.0, 800.0);

    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass == 1)
        {
            canvas->setZoom(2.0);
            canvas->getHorizontalScrollBar()->setValue(canvas->getHorizontalScrollBar()->maximum());
            canvas->getVerticalScrollBar()->setValue(canvas->getVerticalScrollBar()->maximum());
        }
        const QTransform pageToWidget = canvas->getPageToWidget();
        const QPoint start = pageToWidget.map(corner).toPoint();
        const QPoint end = pageToWidget.map(target).toPoint();
        QVERIFY(canvas->getViewportRect().contains(start) && canvas->getViewportRect().contains(end));
        QCOMPARE(canvas->getPartAt(start), pdf::PDFAppPreparePageCanvas::Part::BottomRight);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(canvas, (start + end) / 2);
        QTest::mouseMove(canvas, end);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, end);
        QCOMPARE(scripted->writes, pass + 1);

        // The rounding of each end of the drag to a pixel: at most one pixel of the widget in the page
        const double tolerance = 1.0 / pageToWidget.m11() + 1.0e-9;
        const QRectF written = scripted->lastWrite.manualCrop;
        QCOMPARE(written.topLeft(), QPointF(0.0, 0.0));
        QVERIFY2(std::abs(written.right() - target.x()) <= tolerance && std::abs(written.bottom() - target.y()) <= tolerance,
                 qPrintable(QStringLiteral("pass %1: %2 x %3").arg(pass).arg(written.right()).arg(written.bottom())));
        prepare->getOwnUndoTarget()->undo();
        QCOMPARE(canvas->getCropRect(), QRectF(0.0, 0.0, 595.0, 842.0));
    }

    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

void AppToolPrepareScansTest::listedKeys()
{
    // The keys of the manual (tool-pages-prepare-scans.md) in the dialog Keyboard shortcuts: the page view, the table (its
    // keys are sent in UnitTestsAppToolPrepareViews), the list of the pages; the state with its reason
    using K = pdftest::ToolKeysTester;
    using Settings = pdf::PDFScanPreparationPageSettings;
    using C = pdf::PDFAppCommands;
    const QString toolGroup = QStringLiteral("In the tool");
    const QString pageGroup = QStringLiteral("On the page");
    const QString tableGroup = QStringLiteral("In the table");
    const QString listGroup = QStringLiteral("In the list of the pages");
    AppToolShellFixture fixture;
    QPointer<ScriptedPreparationSession> scripted;
    QPointer<pdf::PDFDocumentToolShell> shell = openScripted(fixture, &scripted);
    QPointer<pdf::PDFAppToolGUIPrepareScans> prepare = gui(shell.data());
    QVERIFY(prepare && scripted);
    const auto rows = [&shell](const QString& group) { return K::getRows(shell->getKeyGroups(), group); };

    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()), QStringList({ toolGroup, pageGroup, listGroup }));
    const QStringList cropKeys = { "Move the manual crop by 1 pt | Arrows", "Change the size of the manual crop | Shift+Arrows" };
    QCOMPARE(rows(pageGroup), QStringList({ QStringLiteral("Zoom in | +"), QStringLiteral("Zoom out | -"), QStringLiteral("Fit the page | 0"), QStringLiteral("Turn the page by 0.05° | [ or ]"),
                                            QStringLiteral("Turn the page by 0.5° | Shift+[ or Shift+]"), cropKeys[0] + QStringLiteral(" | Choose the crop Manual first"),
                                            cropKeys[1] + QStringLiteral(" | Choose the crop Manual first") }));
    QCOMPARE(rows(listGroup), QStringList({ "Check or uncheck the page | Space" }));

    Settings settings = scripted->settings[0];
    settings.cropMode = Settings::CropMode::Manual;
    settings.manualCrop = QRectF(100.0, 100.0, 200.0, 300.0);
    QVERIFY(scripted->setPageSettings(0, settings).isDone());
    AppToolShellFixture::settle();
    QCOMPARE(rows(pageGroup).mid(5), cropKeys);

    pdf::PDFAppPreparePageCanvas* canvas = prepare->getPageCanvas();
    const auto press = [canvas](const QKeySequence& sequence)
    {
        QVERIFY(K::focus(canvas));
        K::press(canvas, sequence);
        AppToolShellFixture::settle();
    };
    const auto turn = [&](const QKeySequence& sequence, double step)
    {
        const double angle = scripted->settings[0].isDeskewOn ? scripted->settings[0].deskewAngle : 0.0;
        press(sequence);
        const double expected = angle + (sequence[0].key() == Qt::Key_BracketRight ? step : -step);
        QVERIFY(scripted->settings[0].isDeskewOn && std::abs(scripted->settings[0].deskewAngle - expected) < 1.0e-9);
    };
    const auto getStep = [](const QKeySequence& sequence)
    {
        // The page space of a preparation has its origin at the top
        const std::map<Qt::Key, QPointF> steps = { { Qt::Key_Left, QPointF(-1, 0) }, { Qt::Key_Right, QPointF(1, 0) }, { Qt::Key_Up, QPointF(0, -1) }, { Qt::Key_Down, QPointF(0, 1) } };
        return steps.at(sequence[0].key());
    };
    std::map<QString, K::Check> checks;
    checks[QStringLiteral("Zoom in")] = [&](const QKeySequence& sequence)
    {
        const qreal zoom = canvas->getZoom();
        press(sequence);
        QVERIFY(canvas->getZoom() > zoom);
    };
    checks[QStringLiteral("Zoom out")] = [&](const QKeySequence& sequence)
    {
        const qreal zoom = canvas->getZoom();
        press(sequence);
        QVERIFY(canvas->getZoom() < zoom);
    };
    checks[QStringLiteral("Fit the page")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(!canvas->isFitPage());
        press(sequence);
        QVERIFY(canvas->isFitPage());
    };
    checks[QStringLiteral("Turn the page by 0.05°")] = [&](const QKeySequence& sequence) { turn(sequence, 0.05); };
    checks[QStringLiteral("Turn the page by 0.5°")] = [&](const QKeySequence& sequence) { turn(sequence, 0.5); };
    checks[QStringLiteral("Move the manual crop by 1 pt")] = [&](const QKeySequence& sequence)
    {
        const QRectF crop = scripted->settings[0].manualCrop;
        press(sequence);
        QCOMPARE(scripted->settings[0].manualCrop, crop.translated(getStep(sequence)));
    };
    checks[QStringLiteral("Change the size of the manual crop")] = [&](const QKeySequence& sequence)
    {
        const QRectF crop = scripted->settings[0].manualCrop;
        press(sequence);
        QCOMPARE(scripted->settings[0].manualCrop, QRectF(crop.topLeft(), crop.bottomRight() + getStep(sequence)));
    };
    QAbstractItemView* pageList = fixture.window->findChild<QAbstractItemView*>(QStringLiteral("preparePagesList"));
    QVERIFY(pageList);
    checks[QStringLiteral("Check or uncheck the page")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(K::focus(pageList));
        const bool isChecked = scripted->isPageChecked(0);
        K::press(pageList, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(scripted->isPageChecked(0), !isChecked);
    };
    const QString error = K::run(K::withoutShellKeys(shell->getKeyGroups()), checks);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Fit page of the application: its key is installed on the hidden canvas of the document, so the page view has its own
    press(QKeySequence(Qt::Key_Plus));
    QVERIFY(!canvas->isFitPage());
    press(QKeySequence(Qt::Key_P));
    QVERIFY(canvas->isFitPage());

    // A shortcut changed in the settings while the tool is open works at once, the old key no longer
    QVERIFY(!fixture.context->getShortcuts().setShortcut(C::fitPage(), QStringLiteral("Ctrl+Alt+J")).isError());
    AppToolShellFixture::settle();
    press(QKeySequence(Qt::Key_Plus));
    QVERIFY(!canvas->isFitPage());
    press(QKeySequence(Qt::Key_P));
    QVERIFY(!canvas->isFitPage());
    press(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_J));
    QVERIFY(canvas->isFitPage());

    // The table: its own keys, the zoom of the page waits
    prepare->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Table);
    AppToolShellFixture::settle();
    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()), QStringList({ toolGroup, tableGroup, listGroup }));
    QCOMPARE(rows(tableGroup), QStringList({ "Change the applied skew | F2", "Sort by another column | Ctrl+Left or Ctrl+Right", "Sort in ascending order | Ctrl+Up", "Sort in descending order | Ctrl+Down" }));
    QCOMPARE(prepare->getDocumentCommandState(C::zoomIn()), pdf::PDFAppToolCommandState::Disabled);
    QCOMPARE(prepare->getDocumentCommandReason(C::zoomIn()), QStringLiteral("Return to the page view first"));
    prepare->getCanvasHost()->setCurrentKind(pdf::PDFAppPrepareViewKind::Page);

    // The detection locks the values, not the view and not the check boxes
    for (int i = 0; i < scripted->getPageCount(); ++i)
    {
        scripted->checked.insert(i);
    }
    QVERIFY(prepare->startDetection().isDone());
    AppToolShellFixture::settle();
    QCOMPARE(rows(pageGroup)[2], QStringLiteral("Fit the page | 0"));
    QCOMPARE(rows(listGroup), QStringList({ "Check or uncheck the page | Space" }));
    for (const QString& row : rows(pageGroup).mid(3) + rows(toolGroup).mid(0, 1))
    {
        QVERIFY2(row.endsWith(QStringLiteral(" | Operation running")), qPrintable(row));
    }
    scripted->finishDetection();
    AppToolShellFixture::settle();
    QVERIFY(fixture.retire(shell.data()));
    AppToolShellFixture::settle();
}

QTEST_MAIN(AppToolPrepareScansTest)

#include "tst_apptoolpreparescanstest.moc"
