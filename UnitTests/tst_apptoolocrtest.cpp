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

// Recognize Text (convert.ocr) in the application, stage O1: the skeleton of the page.
// The expected texts are the texts of the frames convert-ocr* (the table of the confirm
// button 3.2, the status texts 3.1, the frames 1 convert-ocr-tabs-tooltip, 111 convert-ocr-close-unsaved, 116
// convert-ocr-no-engine); the expected stages of the features are the stages of the plan. The rows of a real job use the
// test engine of the core (pdftest::TestOcrEngineFactory); no row reads a model or a file outside of its temporary folder
// (PDF4QT_OCR_USER_DIRECTORY and PDF4QT_OCR_DATA_DIRECTORY point into it).

#include "apptoolshellfixture.h"
#include "testocrengine.h"
#include "toolkeystester.h"

#include "pdfappcommandline.h"
#include "pdfappcontext.h"
#include "pdfappdocument.h"
#include "pdfappdocumenttab.h"
#include "pdfappdocumentstatusbar.h"
#include "pdfappdocumentview.h"
#include "pdfappmainwindow.h"
#include "pdfappocrcanvas.h"
#include "pdfappocrcontributions.h"
#include "pdfappocrengine.h"
#include "pdfappocrfeatures.h"
#include "pdfappocrfind.h"
#include "pdfappocrpagedelegate.h"
#include "pdfappocrpagelist.h"
#include "pdfappocrrerun.h"
#include "pdfappocrreviewfield.h"
#include "pdfappocrreviewpart.h"
#include "pdfappocrundo.h"
#include "pdfappocrwords.h"
#include "pdfapptoolmodelayout.h"
#include "pdfapptoolundotarget.h"
#include "pdfappviewstate.h"
#include "pdfcomponentrows.h"
#include "pdfocrpagepass.h"
#include "pdfocrrerun.h"
#include "pdfocrreviewcursor.h"
#include "pdfocrreviewedits.h"
#include "pdfocrsession.h"
#include "pdfwidgetstyle.h"
#include "pdfappcommand.h"
#include "pdfappocrpageselection.h"
#include "pdfappocrpanel.h"
#include "pdfappocrphase.h"
#include "pdfappocrremovelayer.h"
#include "pdfappocrresultcard.h"
#include "pdfappocrsettingsbinder.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrviewmenu.h"
#include "pdfappocrworkspace.h"
#include "pdfapppassworddialog.h"
#include "pdfapptoolresultdialog.h"
#include "pdfappworkspace.h"
#include "pdfapptooldocumentpage.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptooltoolbar.h"
#include <QCheckBox>     // pdfappdocumentmenus.h (reached by pdfappocrperspective.h) holds a QPointer<QCheckBox>
#include "pdfappdocumentpanels_common.h"
#include "pdfappocrimagesection.h"
#include "pdfappocroutputsection.h"
#include "pdfappocrpagesettings.h"
#include "pdfappocrperspective.h"
#include "pdfappocrexport.h"
#include "pdfappocrexportdialog.h"
#include "pdfappocrproject.h"
#include "pdfappocrprojectopener.h"
#include "pdfappdocumentdialogs.h"
#include "pdfocrproject.h"
#include "pdfocrpagepreparer.h"
#include "pdfappocrregionmodes.h"
#include "pdfappocrregions.h"
#include "pdfappocrwordsmodes.h"
#include "pdfcomponentbuttons.h"
#include "pdfocrregionedits.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfmessagebox.h"
#include "pdfocrrepository.h"
#include "pdfsettingdefinitions.h"

#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttool_preparescans.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrapplyplan.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrengine.h"
#include "pdfocrenvironment.h"
#include "pdfocrpagepass.h"
#include "pdfocrrun.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfconstants.h"
#include "pdfsecurityhandler.h"

#include "pdffluentwidgets.h"
#include "pdfsidetabrow.h"

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QElapsedTimer>
#include <QPainter>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTextEdit>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QThread>
#include <QToolButton>
#include <QTranslator>
#include <QtTest>

#include <array>
#include <atomic>
#include <map>
#include <memory>

using namespace pdftest;
using pdf::PDFAppOcrFeature;
using pdf::PDFAppOcrFeatures;
using pdf::PDFDocumentToolShell;
using pdf::PDFOCRPhase;

/// A mode of the canvas of the test: it counts its starts and ends
class AppToolOcrTestMode : public pdf::PDFAppOcrCanvasMode
{
public:
    explicit AppToolOcrTestMode(const QString& id, QStringList* log) : m_id(id), m_log(log) { }

    virtual QString getId() const override { return m_id; }
    virtual QString getHint() const override { return QStringLiteral("hint of ") + m_id; }
    virtual void activate() override { m_log->append(QStringLiteral("+") + m_id); }
    virtual void deactivate() override { m_log->append(QStringLiteral("-") + m_id); }

private:
    QString m_id;
    QStringList* m_log = nullptr;
};

/// A hit provider of the test: it answers one object of its kind at every point of the page 0
class AppToolOcrTestHits : public pdf::PDFAppOcrCanvasHitProvider
{
public:
    explicit AppToolOcrTestHits(pdf::PDFAppOcrHitKind kind, int id) : m_kind(kind), m_id(id) { }

    virtual pdf::PDFAppOcrCanvasHit hitTest(pdf::PDFInteger pageIndex, const QPointF& pagePoint) const override
    {
        Q_UNUSED(pagePoint);
        pdf::PDFAppOcrCanvasHit hit;
        if (pageIndex == 0)
        {
            hit.kind = m_kind;
            hit.pageIndex = pageIndex;
            hit.id = m_id;
        }
        return hit;
    }

private:
    pdf::PDFAppOcrHitKind m_kind;
    int m_id = 0;
};

/// A group of menu items of the test: \p count actions named by its name and the page of the target
class AppToolOcrTestMenu : public pdf::PDFAppOcrMenuContribution
{
public:
    explicit AppToolOcrTestMenu(int order, const QString& name, int count) : m_order(order), m_name(name), m_count(count) { }

    virtual int getOrder() const override { return m_order; }

    virtual int populate(QMenu* menu, pdf::PDFAppOcrWorkspace* workspace, const pdf::PDFAppOcrMenuTarget& target) const override
    {
        Q_UNUSED(workspace);
        for (int i = 0; i < m_count; ++i)
        {
            menu->addAction(QStringLiteral("%1-%2-page%3").arg(m_name).arg(i).arg(target.pageIndex));
        }
        return m_count;
    }

private:
    int m_order = 0;
    QString m_name;
    int m_count = 0;
};

/// A block of a section of the test
class AppToolOcrTestSection : public pdf::PDFAppOcrSectionContribution
{
public:
    explicit AppToolOcrTestSection(int order, const QString& name, bool isCreated = true) : m_order(order), m_name(name), m_isCreated(isCreated) { }

    virtual int getOrder() const override { return m_order; }

    virtual QWidget* createBlock(pdf::PDFAppOcrWorkspace* workspace, QWidget* parent) const override
    {
        Q_UNUSED(workspace);
        if (!m_isCreated)
        {
            return nullptr;
        }
        QWidget* block = new QWidget(parent);
        block->setObjectName(m_name);
        return block;
    }

private:
    int m_order = 0;
    QString m_name;
    bool m_isCreated = true;
};

/// A contribution to a button of the toolbar of the test: it counts its calls
class AppToolOcrTestToolbar : public pdf::PDFAppOcrToolbarContribution
{
public:
    explicit AppToolOcrTestToolbar(PDFAppOcrFeature feature, int* calls) : m_feature(feature), m_calls(calls) { }

    virtual PDFAppOcrFeature getFeature() const override { return m_feature; }

    virtual void attach(QToolButton* button, pdf::PDFDocumentToolGUI* gui, pdf::PDFAppOcrWorkspace* workspace) const override
    {
        Q_UNUSED(gui);
        Q_UNUSED(workspace);
        if (button)
        {
            ++*m_calls;
        }
    }

private:
    PDFAppOcrFeature m_feature;
    int* m_calls = nullptr;
};

/// A hit provider, which a tool contribution of the test creates for one open tool: it registers itself with the
/// arbiter and removes itself by the rule of the two sides (pdfappocrcanvas.h)
class AppToolOcrTestPartProvider : public QObject, public pdf::PDFAppOcrCanvasHitProvider
{
public:
    explicit AppToolOcrTestPartProvider(pdf::PDFAppOcrHitKind kind, int id, pdf::PDFAppOcrCanvasArbiter* arbiter, QObject* parent) :
        QObject(parent),
        m_kind(kind),
        m_id(id),
        m_arbiter(arbiter)
    {
        setObjectName(QStringLiteral("testProvider%1").arg(id));
        if (arbiter)
        {
            arbiter->setHitProvider(kind, this);
        }
    }

    virtual ~AppToolOcrTestPartProvider() override
    {
        if (pdf::PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
        {
            arbiter->removeHitProvider(this);
        }
    }

    virtual pdf::PDFAppOcrCanvasHit hitTest(pdf::PDFInteger pageIndex, const QPointF& pagePoint) const override
    {
        Q_UNUSED(pagePoint);
        pdf::PDFAppOcrCanvasHit hit;
        if (pageIndex == 0)
        {
            hit.kind = m_kind;
            hit.pageIndex = pageIndex;
            hit.id = m_id;
        }
        return hit;
    }

private:
    pdf::PDFAppOcrHitKind m_kind;
    int m_id = 0;
    QPointer<pdf::PDFAppOcrCanvasArbiter> m_arbiter;
};

/// A mode, which a tool contribution of the test creates for one open tool (the rule of the two sides); it logs its
/// starts and ends into \p log (may be nullptr)
class AppToolOcrTestPartMode : public QObject, public pdf::PDFAppOcrCanvasMode
{
public:
    explicit AppToolOcrTestPartMode(const QString& id, pdf::PDFAppOcrCanvasArbiter* arbiter, QStringList* log, QObject* parent) :
        QObject(parent),
        m_id(id),
        m_arbiter(arbiter),
        m_log(log)
    {
        setObjectName(QStringLiteral("testMode") + id);
    }

    virtual ~AppToolOcrTestPartMode() override
    {
        if (pdf::PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
        {
            arbiter->removeMode(this);
        }
    }

    virtual QString getId() const override { return m_id; }
    virtual QString getHint() const override { return QStringLiteral("hint of ") + m_id; }
    virtual void activate() override { addLog(QStringLiteral("+")); }
    virtual void deactivate() override { addLog(QStringLiteral("-")); }

private:
    void addLog(const QString& sign)
    {
        if (m_log)
        {
            m_log->append(sign + m_id);
        }
    }

    QString m_id;
    QPointer<pdf::PDFAppOcrCanvasArbiter> m_arbiter;
    QStringList* m_log = nullptr;
};

/// A tool contribution of the test, as stage O3 (\p kind Word) or O4 (\p kind Region) will have one in its own file: for
/// each open tool a hit provider of its kind on the canvas (Region also a mode), and a label in the pages Review and Find
class AppToolOcrTestTool : public pdf::PDFAppOcrToolContribution
{
public:
    explicit AppToolOcrTestTool(pdf::PDFAppOcrHitKind kind, int id, int* attachCalls, int* panelCalls) :
        m_kind(kind),
        m_id(id),
        m_attachCalls(attachCalls),
        m_panelCalls(panelCalls)
    {
    }

    virtual void attach(const pdf::PDFAppOcrToolParts& parts) const override
    {
        ++*m_attachCalls;
        if (parts.canvas)
        {
            new AppToolOcrTestPartProvider(m_kind, m_id, parts.arbiter, parts.canvas);
            if (m_kind == pdf::PDFAppOcrHitKind::Region)
            {
                new AppToolOcrTestPartMode(QStringLiteral("region"), parts.arbiter, nullptr, parts.canvas);
            }
        }
        fillPages(parts);
    }

    virtual void attachPanel(const pdf::PDFAppOcrToolParts& parts) const override
    {
        ++*m_panelCalls;
        fillPages(parts);
    }

private:
    void fillPages(const pdf::PDFAppOcrToolParts& parts) const
    {
        addLabel(parts.reviewPage, QStringLiteral("testReview%1").arg(m_id));
        addLabel(parts.findPage, QStringLiteral("testFind%1").arg(m_id));
    }

    static void addLabel(QWidget* page, const QString& name)
    {
        if (page)
        {
            QLabel* label = new QLabel(name, page);
            label->setObjectName(name);
            if (QLayout* layout = page->layout())
            {
                layout->addWidget(label);
            }
        }
    }

    pdf::PDFAppOcrHitKind m_kind;
    int m_id = 0;
    int* m_attachCalls = nullptr;
    int* m_panelCalls = nullptr;
};

/// A translator, which translates nothing: installed, it makes the application build its parts again (a change of the
/// language)
class AppToolOcrTestTranslator : public QTranslator
{
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        Q_UNUSED(context);
        Q_UNUSED(sourceText);
        Q_UNUSED(disambiguation);
        Q_UNUSED(n);
        return QString();
    }
};

class AppToolOcrTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void listedKeysOfThePage();
    void listedKeysOfTheModes();
    void listedKeysOfTheReview();
    void cleanupTestCase();
    void init();
    void cleanup();

    // Pure parts
    void phaseButtonTable_data();
    void phaseButtonTable();
    void statusTexts();
    void featureStagesAndHiddenRule();
    void contributionsOrderAndSeparators();
    void arbiterModesHitsEscape();
    void arbiterAndModesEitherFirst();
    void engineRegistration();

    // The parts over a workspace
    void toolbarButtonsByFeature();
    void panelSectionsFromContributions();
    void panelCardSlotAndNotice();

    // The page in the shell
    void registeredWithoutDeveloperMode();
    void registrationDoesNotFollowStorage();
    void pageFrame();
    void pageWithoutEngine();
    void pageListFollowsView();
    void pageListKeepsLastPage();
    void pageRowMenu();
    void toolContributionsAttachPerTool();
    void contributionsSurviveRegistration();
    void environmentHasTheTabColors();
    void leaveHooks();
    void confirmFollowsPhase();
    void settingsStoredAndLoaded();
    void newVersionIsNewRevision();
    void tabVersionReachesTheTool();

    // Lifetime
    void toolClosedWhileJobRuns();
    void tabClosedWhileJobRuns();
    void retireHookShutsTheWorkspaceDown();
    void applicationClosedWhileJobRuns();
    void contextCloseJoinsTheRuntime();
    void lateResultAfterRetire();
    void shutDownReleasesJobsAtOnce();
    void newVersionAbandonsTheRun();
    void workspaceEndOrder();

    // Stage O2: the whole path scan -> PDF on the page of the tool
    void stopIsTheShellsButton();
    void startRefusalsAndChosenPages();
    void keptPlanOf2000Pages();
    void wholePathKeep();
    void wholePathSaveCopy();
    void removalAfterApply();
    void declaredPdfaIsCopyOnly();
    void leaveDuringRecognition();
    void outsideChangesInEveryPhase();
    void unregisteredInEveryPhase();
    void zoomCommandsAndStatus();
    void resultQueuedWhileRetired();
    void newVersionReportsTheRunCanceled();
    void applyOutcomeOutlivesTheWorkspace();

    // The fixes after the reviews R10a / R10b and the items K1, K7
    void restrictedDocumentAsksOwnerPassword();
    void settingsReloadWaitsForNone();
    void removalKeepsResultsWritable();
    void applyRefusedWhileBusy();
    void writeProgressAndRetry();
    void ctrlEnterCommitsTypedValues();
    void leaveTabKeepRecognizing();
    void leaveTabStopAndLeave();
    void leaveWindowSecondCanceled();
    void leaveWithUnappliedResults();
    void stoppingNamesThePages();

    // The fixes after the control review R10c
    void retryOfTheOnlyCheckedPage();
    void retryWithNothingLeft();
    void retryAfterANewRevision();
    void applyErrorDialogTexts();
    void statusTextsOfTheFacts();
    void removalOnRestrictedDocument();

    // Stage O3 (WIRE): the wave connected, the owner's try-out list
    void reviewWiring();
    void toReviewNumbersOfTheCursor();
    void undoRedoOfTheSession();
    void leaveAfterACorrection();
    void rerunIsTheWorkOfTheTool();
    void correctedPagesCompared();
    void moreInPanelAndFind();
    void reviewStatusTexts();
    void pageProgressOfFrame50();
    void loadedLayerCallout();
    void pageCommands();
    void rightPanelStartWidth();
    void leftPanelNotClipped();

    // The fixes after the reviews R11a / R11b (stage O3, FX11a)
    void focusAtTheEndOfTheWindow();
    void windowPageCommandsFollowThePage();
    void pageKeysAnywhereInTheTool();
    void statusBarTextNotSelectable();
    void outdatedStepUndoneByTheTool();

    // The fixes after the review R11c (stage O3, FX11c)
    void findCommandWithTheFirstResult();
    void treeCopyRefusedSaysWhy();
    void printablePageKeyKeepsItsText();

    // Stage O4 (WIRE)
    void stageO4Registration();
    void leaveSavesTheProject();
    void leaveSaveRefusedOrFailed();
    void writtenWorkIsSafe();
    void reviewedWordsOnlyStayUnsaved();
    void compressionCalloutAndStatus();
    void regionConflictCard();
    void noEngineOpensAProject();
    void pageRowsOfStageO4();
    void projectMenuAndRemoval();
    void regionsInTheReview();
    void regionRerunItems();
    void stageO4StatusTexts();
    void stageO4PhaseTexts();
    void currentPageWithOwnSettingsStatus();

    // The control review R12c (FX12c)
    void projectAndExportMessagesReachTheHost();

    // Stage O5 + O6 + O8, package WIRE (F-3 of the review of O4)
    void projectRefusalIsTheLastCall();

    // A project opened from outside of the tool (a double click, the command line)
    void projectFileOpensItsDocument();
    void projectFileTwice_data();
    void projectFileTwice();
    void projectFileNamesAProject();
    void projectFileDroppedOnWindow();
    void projectFileOfOpenDialog();
    void projectFileOfRefusedLeave();

    // FX13d (R13a-5 through the real tool)
    void recognizeRefusedWhileModelsChange();

    // The Linux runs of stage O7 (LNX)
    void windowGoesWithAModeOfTheCanvas_data();
    void windowGoesWithAModeOfTheCanvas();

private:
    /// The words of the results of the test engine on the pages: each line "recognized line" of the handler has two
    /// words without a score of the engine - every one of them is to review (PDFOCRReview::requiresReview: no score)
    static int countWords(const pdf::PDFOCRDocumentState* state);

    /// A scan of one page written into the folder, encrypted with the owner password "owner" and opened by its empty user
    /// password, which does not allow changes (ISO 32000-2, Table 22, bit 4) - or, by \p denied, another permission
    /// (CopyContent: bit 5)
    static QString writeRestrictedScan(const QString& folder, pdf::PDFSecurityHandler::Permission denied = pdf::PDFSecurityHandler::Permission::Modify);

    /// A scan of \p pageCount pages written into the folder, whose page \p brokenPage has a literal string, which never
    /// ends, after its content (ISO 32000-2, 7.3.4.2): the validation of a text layer written on it fails (frame 94)
    static QString writeBrokenScan(const QString& folder, int pageCount, pdf::PDFInteger brokenPage);

    /// Results with one word of the pages, bound to the fingerprints the page pass delivers; \returns the phase is Result
    static bool setWordResults(pdf::PDFAppOcrWorkspace* workspace, const std::vector<pdf::PDFInteger>& pages);

    /// The write of the checked pages fails on a page: \returns the open dialog of frame 94
    static pdf::PDFMessageBox* applyAndFail(pdf::PDFAppToolGUIOcr* gui, PDFDocumentToolShell* shell);

    /// Opens the scan \p name of \p pageCount pages in a tab of its own and the tool on it
    static pdf::PDFAppToolGUIOcr* openOcrOn(AppToolShellFixture& fixture, const QString& filePath, pdf::PDFAppDocumentTab** tab, PDFDocumentToolShell** shell);

    /// The open owner password dialog of the document (nullptr = none)
    static pdf::PDFAppPasswordDialog* findOwnerDialog(const pdf::PDFAppDocument* document);

    /// The phase of the workspace is \p phase within the time of the row
    static bool waitForPhase(pdf::PDFAppOcrWorkspace* workspace, PDFOCRPhase phase);

    /// The confirm button of the toolbar of the shell clicked when it is enabled; \returns it was clicked
    static bool clickConfirm(PDFDocumentToolShell* shell);

    /// A whole recognition of the checked pages of the tool by the test engine (no gate): \returns the phase is Result
    bool recognize(PDFDocumentToolShell* shell, pdf::PDFAppOcrWorkspace* workspace);

    /// Apply to PDF pressed and the result dialog of the shell open: \returns the dialog
    static pdf::PDFAppToolResultDialog* applyAndWait(PDFDocumentToolShell* shell);
    static int timeout(int milliseconds = 30000);

    /// Registers or unregisters the tools of the recognition under the open window of the fixture (the application only
    /// registers them; a context made later registers them again); registered = with all of the parts
    static bool setRegistered(AppToolShellFixture& fixture, bool isRegistered);
    static inline bool s_hasParts = false;  ///< The row has registered the tools with their parts (setRegistered)

    /// Every tool of the recognition has its core tool and its page (true), or none has any (false)
    static bool areToolsRegistered(bool isRegistered);

    /// The tool registered and open on a document of \p pageCount pages
    static pdf::PDFAppToolGUIOcr* openOcr(AppToolShellFixture& fixture, int pageCount, pdf::PDFAppDocumentTab** tab = nullptr, PDFDocumentToolShell** shell = nullptr);

    /// The description of a job of the test engine over the pages
    static pdf::PDFOCRJobDescription createDescription(const std::vector<pdf::PDFInteger>& pages);

    /// A result of a page as a recognition delivers it
    static pdf::PDFOCRPageResult createResult(pdf::PDFInteger pageIndex);

    /// The handler of the test engine: with \p withGate it stays in the recognition until the gate
    /// opens; with \p obeysStop also until the job is stopped
    void setHandler(bool withGate, bool obeysStop);

    /// A job of the test engine on the held revision of the tool, started for its run
    QPointer<pdf::PDFOCRRuntimeJob> startJob(pdf::PDFAppOcrWorkspace* workspace);

    /// The session of the tool recognizes by the test engine (no model needed: the plan can start)
    static void useTestEngine(pdf::PDFAppOcrWorkspace* workspace);

    /// A scanned document of \p pageCount pages (each page one image, no text) written into the folder; \p conformance
    /// declares it in the metadata of the catalog ("PDF/A": pdfaid:part 2, conformance B), empty = none
    static QString writeScan(const QString& folder, const QString& name, int pageCount, const QString& conformance = QString());

    std::shared_ptr<pdftest::TestOcrEngineFactory> m_testEngine;
    QTemporaryDir m_temporaryDirectory;
    std::atomic<int> m_entered = { 0 };
    std::atomic<int> m_left = { 0 };
    std::atomic<bool> m_isGateOpen = { false };
};

int AppToolOcrTest::timeout(int milliseconds)
{
    return milliseconds * qMax(1, qEnvironmentVariableIntValue("PDF4QT_TEST_TIMEOUT_FACTOR"));
}

void AppToolOcrTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());

    m_testEngine = std::make_shared<pdftest::TestOcrEngineFactory>();
}

void AppToolOcrTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrTest::init()
{
    m_entered = 0;
    m_left = 0;
    m_isGateOpen = false;
    setHandler(false, true);
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_testEngine);

    // The tools are registered before the registry is cleared: the context of a row adds no parts. A row about one part
    // has only its own; a row about the tool registers it with all of its parts (setRegistered, openOcr)
    pdf::PDFAppToolGUIOcr::registerOcrTools(true);
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
    s_hasParts = false;
}

void AppToolOcrTest::cleanup()
{
    m_isGateOpen = true;
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

bool AppToolOcrTest::setRegistered(AppToolShellFixture& fixture, bool isRegistered)
{
    Q_UNUSED(fixture);
    if (isRegistered && !s_hasParts)
    {
        // The registration fills the registry of the contributions, which init has cleared
        pdf::PDFAppToolGUIOcr::registerOcrTools(false);
        s_hasParts = true;
    }
    pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
    AppToolShellFixture::settle();
    return pdf::PDFAppToolGUIOcr::isOcrToolRegistered() == isRegistered;
}

bool AppToolOcrTest::areToolsRegistered(bool isRegistered)
{
    // The three tools of the recognition: the core tool and the page of each
    for (const char* toolId : { pdf::PDFDocumentToolOcr::TOOL_ID, pdf::PDFDocumentToolOcrBatch::TOOL_ID, pdf::PDFDocumentToolPrepareScans::TOOL_ID })
    {
        const QString id = QString::fromLatin1(toolId);
        if (pdf::PDFDocumentToolRegistry::isImplemented(id) != isRegistered || bool(pdf::PDFDocumentToolGUIRegistry::getFactory(id)) != isRegistered)
        {
            return false;
        }
    }
    return true;
}

pdf::PDFAppToolGUIOcr* AppToolOcrTest::openOcr(AppToolShellFixture& fixture, int pageCount, pdf::PDFAppDocumentTab** tabResult, PDFDocumentToolShell** shellResult)
{
    if (!setRegistered(fixture, true))
    {
        return nullptr;
    }

    pdf::PDFAppDocumentTab* tab = fixture.open(writeScan(fixture.folder(), QStringLiteral("Scan.pdf"), pageCount));
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();

    PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    AppToolShellFixture::settle();
    if (tabResult)
    {
        *tabResult = tab;
    }
    if (shellResult)
    {
        *shellResult = shell;
    }
    return shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
}

pdf::PDFOCRJobDescription AppToolOcrTest::createDescription(const std::vector<pdf::PDFInteger>& pages)
{
    pdf::PDFOCRJobDescription description;
    description.configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    description.configuration.languages = { QStringLiteral("eng") };
    description.configuration.workerCount = 1;
    description.configuration.detectBlankPages = false;
    description.models.dataPath = QStringLiteral("/none");
    description.models.languages = { QStringLiteral("eng") };
    for (const pdf::PDFInteger pageIndex : pages)
    {
        pdf::PDFOCRPageTask task;
        task.pageIndex = pageIndex;
        task.configuration = description.configuration;
        task.generation = 1;
        description.pages.push_back(task);
    }
    return description;
}

pdf::PDFOCRPageResult AppToolOcrTest::createResult(pdf::PDFInteger pageIndex)
{
    pdf::PDFOCRPageResult result;
    result.pageIndex = pageIndex;
    result.state = pdf::PDFOCRPageState::Done;
    result.pageFingerprint = QByteArrayLiteral("fingerprint");
    return result;
}

void AppToolOcrTest::setHandler(bool withGate, bool obeysStop)
{
    m_testEngine->setRecognitionDelay(0);
    m_testEngine->setHandler([this, withGate, obeysStop](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
    {
        ++m_entered;
        if (withGate)
        {
            // Bounded: the gate opens, the job is stopped (when the handler obeys), or the limit of the test passes
            QElapsedTimer timer;
            timer.start();
            while (!m_isGateOpen.load() && !(obeysStop && pdf::PDFOperationControl::isOperationCanceled(control)) && timer.elapsed() < timeout())
            {
                QThread::msleep(2);
            }
        }

        pdf::PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        pdf::PDFOCRRawBlock block;
        block.rect = QRectF(0, 0, 100, 20);
        pdf::PDFOCRRawLine line;
        line.rect = QRectF(0, 0, 100, 20);
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        ++m_left;
        return output;
    });
}

QPointer<pdf::PDFOCRRuntimeJob> AppToolOcrTest::startJob(pdf::PDFAppOcrWorkspace* workspace)
{
    // As PDFOCRRun of stage O2 will: the job works for the run of the workspace on the environment of the held revision
    pdf::PDFOCRRuntime* runtime = workspace ? workspace->getRuntime() : nullptr;
    if (!runtime || !workspace->getState()->getEnvironment())
    {
        return nullptr;
    }
    return runtime->startJob(workspace->getState()->getEnvironment(), createDescription({ 0 }), workspace->getRun(), nullptr);
}

QString AppToolOcrTest::writeScan(const QString& folder, const QString& name, int pageCount, const QString& conformance)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        // A scan: one gray image over the whole page with a dark bar (no text, no vector content)
        const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 300, 400));
        pdf::PDFPageContentStreamBuilder content(&builder);
        QPainter* painter = content.begin(page);
        if (!painter)
        {
            return QString();
        }
        QImage image(150, 200, QImage::Format_RGB32);
        image.fill(QColor(240, 240, 240));
        for (int y = 30 + 5 * (i % 10); y < 50 + 5 * (i % 10); ++y)
        {
            for (int x = 20; x < 120; ++x)
            {
                image.setPixel(x, y, qRgb(20, 20, 20));
            }
        }
        painter->drawImage(QRectF(0, 0, 300, 400), image);
        content.end(painter);
    }

    if (conformance == QStringLiteral("PDF/A"))
    {
        builder.setCatalogMetadata("<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?><x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
                                   "<rdf:Description rdf:about=\"\" xmlns:pdfaid=\"http://www.aiim.org/pdfa/ns/id/\" pdfaid:part=\"2\" pdfaid:conformance=\"B\"/>"
                                   "</rdf:RDF></x:xmpmeta><?xpacket end=\"w\"?>");
    }

    pdf::PDFDocument document = builder.build();
    const QString filePath = QDir(folder).absoluteFilePath(name);
    return AppDocumentSamples::write(document, filePath) ? filePath : QString();
}

void AppToolOcrTest::useTestEngine(pdf::PDFAppOcrWorkspace* workspace)
{
    pdf::PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
    configuration.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    workspace->getState()->getSession()->setConfiguration(configuration);
}

// -------------------------------------------------------------------------
// Pure parts
// -------------------------------------------------------------------------

void AppToolOcrTest::phaseButtonTable_data()
{
    using Action = pdf::PDFAppOcrConfirmButton::Action;

    QTest::addColumn<int>("phase");
    QTest::addColumn<bool>("isEngineAvailable");
    QTest::addColumn<bool>("canStart");
    QTest::addColumn<int>("pagesToRecognize");
    QTest::addColumn<bool>("canApply");
    QTest::addColumn<int>("finishedPages");
    QTest::addColumn<int>("totalPages");
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("iconName");
    QTest::addColumn<bool>("isPrimary");
    QTest::addColumn<bool>("isEnabled");
    QTest::addColumn<bool>("isCancelShown");
    QTest::addColumn<int>("action");
    QTest::addColumn<bool>("isStopShown");
    QTest::addColumn<QString>("stopText");
    QTest::addColumn<bool>("isStopEnabled");

    // The confirm button of each phase: the text with its counts, the icon, Primary / the Secondary
    // variant while it reads Stop, Cancel hidden while a recognition or an apply runs. The Stop with its count is the
    // shell's own Stop button (owner 2026-12-16): the confirm button takes no press then
    const QString none;
    QTest::newRow("setup") << int(PDFOCRPhase::Setup) << true << true << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << true << true << int(Action::StartRecognition) << false << none << false;
    QTest::newRow("setup, the plan cannot start") << int(PDFOCRPhase::Setup) << true << false << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition) << false << none << false;
    QTest::newRow("setup, nothing to recognize") << int(PDFOCRPhase::Setup) << true << true << 0 << false << 0 << 0
                           << QStringLiteral("Recognize 0 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition) << false << none << false;
    QTest::newRow("setup, no engine") << int(PDFOCRPhase::Setup) << false << true << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition) << false << none << false;
    QTest::newRow("preparing") << int(PDFOCRPhase::Preparing) << true << false << 0 << false << 0 << 45
                           << QStringLiteral("Stop (0/45)") << QStringLiteral("stop") << false << false << false << int(Action::None) << true << QStringLiteral("Stop (0/45)") << true;
    QTest::newRow("recognizing") << int(PDFOCRPhase::Recognizing) << true << false << 0 << false << 5 << 45
                           << QStringLiteral("Stop (5/45)") << QStringLiteral("stop") << false << false << false << int(Action::None) << true << QStringLiteral("Stop (5/45)") << true;
    QTest::newRow("stopping") << int(PDFOCRPhase::Stopping) << true << false << 0 << false << 5 << 45
                           << QString::fromUtf8("Stopping\xE2\x80\xA6") << QStringLiteral("stop") << false << false << false << int(Action::None)
                           << true << QString::fromUtf8("Stopping\xE2\x80\xA6") << false;
    QTest::newRow("result") << int(PDFOCRPhase::Result) << true << false << 0 << true << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << true << true << int(Action::Apply) << false << none << false;
    QTest::newRow("result, nothing to write") << int(PDFOCRPhase::Result) << true << false << 0 << false << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << false << true << int(Action::Apply) << false << none << false;
    QTest::newRow("result, no engine") << int(PDFOCRPhase::Result) << false << false << 0 << true << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << true << true << int(Action::Apply) << false << none << false;
    // Frame 86, "Stop (31/43)": page 31 is being written, 30 are finished (R10c-5: the page of the status and of the card)
    QTest::newRow("applying") << int(PDFOCRPhase::Applying) << true << false << 0 << false << 30 << 43
                           << QStringLiteral("Stop (31/43)") << QStringLiteral("stop") << false << false << false << int(Action::None) << true << QStringLiteral("Stop (31/43)") << true;
}

void AppToolOcrTest::phaseButtonTable()
{
    QFETCH(int, phase);
    QFETCH(bool, isEngineAvailable);
    QFETCH(bool, canStart);
    QFETCH(int, pagesToRecognize);
    QFETCH(bool, canApply);
    QFETCH(int, finishedPages);
    QFETCH(int, totalPages);

    pdf::PDFAppOcrConfirmFacts facts;
    facts.phase = PDFOCRPhase(phase);
    facts.isEngineAvailable = isEngineAvailable;
    facts.canStart = canStart;
    facts.pagesToRecognize = pagesToRecognize;
    facts.canApply = canApply;
    facts.finishedPages = finishedPages;
    facts.totalPages = totalPages;

    const pdf::PDFAppOcrConfirmButton button = pdf::PDFAppOcrPhaseTexts::getConfirmButton(facts);
    QTEST(button.text, "text");
    QTEST(button.iconName, "iconName");
    QTEST(button.isPrimary, "isPrimary");
    QTEST(button.isEnabled, "isEnabled");
    QTEST(button.isCancelShown, "isCancelShown");
    QTEST(int(button.action), "action");
    QTEST(button.isStopShown, "isStopShown");
    QTEST(button.stopText, "stopText");
    QTEST(button.isStopEnabled, "isStopEnabled");
}

void AppToolOcrTest::statusTexts()
{
    // The status texts of setup and preparing, and frame 116 (no engine); the default text names
    // Review only while its tab is built (R10b-13)
    pdf::PDFAppOcrConfirmFacts facts;
    facts.isEngineAvailable = true;
    facts.isReviewShown = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer."));
    facts.isReviewShown = false;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("The document is not modified. Apply to PDF writes the invisible text layer."));

    // Frames 5, 46, 32 (R10b-13): why the run cannot start, what it does to large pages
    pdf::PDFAppOcrConfirmFacts setup = facts;
    setup.hasNoLanguage = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(setup), QStringLiteral("Recognition cannot be started: no language is checked"));
    setup.hasNoLanguage = false;
    setup.profileName = QStringLiteral("Quality");
    setup.missingLanguageNames = QStringList({ QStringLiteral("Czech"), QStringLiteral("English") });
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(setup), QStringLiteral("Quality models of Czech and English are not installed"));
    setup.missingLanguageNames.clear();
    setup.reducedResolutionPages = 3;
    setup.reducedRequestedDpi = 600.0;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(setup), QString::fromUtf8("3 pages are too large for 600 DPI \xE2\x80\x93 their resolution is reduced"));

    // Frames 53 - 57 (K7): the end of the last run, in Setup and in Result
    pdf::PDFAppOcrConfirmFacts lastRun = facts;
    lastRun.hasLastRun = true;
    lastRun.lastRunMilliseconds = 91600;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Recognition finished in 92 s"));
    lastRun.phase = PDFOCRPhase::Result;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Recognition finished in 92 s"));
    lastRun.lastRunMilliseconds = 95000;
    lastRun.lastRunFailedPages = 2;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Recognition finished in 95 s · 2 pages failed"));

    // One page is in the singular (O7, row 20)
    lastRun.lastRunFailedPages = 1;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Recognition finished in 95 s · 1 page failed"));
    lastRun.wasLastRunStopped = true;
    lastRun.lastRunMilliseconds = 16000;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Stopped after 16 s"));
    lastRun.lastRunKeptResults = 1;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Stopped after 16 s · previous results of 1 page were kept"));
    lastRun.lastRunKeptResults = 38;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Stopped after 16 s · previous results of 38 pages were kept"));

    // Frame 52 (K7): the pages the job still finishes
    pdf::PDFAppOcrConfirmFacts stopping = facts;
    stopping.phase = PDFOCRPhase::Stopping;
    stopping.activePages = { 8, 10 };
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(stopping), QStringLiteral("Stopping: pages 9 and 11 are being finished"));
    stopping.activePages = { 8 };
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(stopping), QStringLiteral("Stopping: page 9 is being finished"));

    facts.isEngineAvailable = false;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getNoEngineTitle(), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getNoEngineText(),
             QStringLiteral("This installation of PDF4QT has no OCR engine, so a new recognition cannot be started. You can still open a saved OCR project to review, export and apply it, and manage the language models."));

    facts.isEngineAvailable = true;
    facts.phase = PDFOCRPhase::Preparing;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QString::fromUtf8("Preparing the recognition: language models, checking the pages\xE2\x80\xA6"));

    // Frames 50 and 52 with the numbers the facts have (the pages of the job; before the job has its workers the text
    // has none, then frame 50 names them; not the pages being finished)
    facts.phase = PDFOCRPhase::Recognizing;
    facts.totalPages = 45;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Recognizing 45 pages · closing the tab stops the recognition"));
    facts.workerCount = 2;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Recognizing 45 pages with 2 workers · closing the tab stops the recognition"));
    facts.workerCount = 0;
    facts.phase = PDFOCRPhase::Stopping;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Stopping: the pages in work are being finished"));

    // A result has no text of its own; the write is the shell's run with its own status
    for (const PDFOCRPhase phase : { PDFOCRPhase::Result, PDFOCRPhase::Applying })
    {
        facts.phase = phase;
        QVERIFY(pdf::PDFAppOcrPhaseTexts::getStatusText(facts).isEmpty());
    }
}

void AppToolOcrTest::featureStagesAndHiddenRule()
{
    using F = PDFAppOcrFeature;

    // The stages of the plan: O1 the frame, O2 scan -> PDF, O3 the review, O4 regions,
    // outputs, project and export, O5 the languages, O7 the release (the tutorial)
    const std::vector<std::pair<F, int>> stages =
    {
        { F::Frame, 1 }, { F::PageList, 1 }, { F::PanelTabs, 1 }, { F::NoEngineNotice, 1 },
        { F::Recognition, 2 }, { F::PageSelection, 2 }, { F::PageDetails, 2 }, { F::LanguagesMenu, 2 }, { F::ViewMenu, 2 },
        { F::RecognitionCard, 2 }, { F::ProfileMenu, 2 }, { F::CanvasImages, 2 }, { F::ApplyToPdf, 2 },
        { F::ReviewTab, 3 }, { F::FindTab, 3 }, { F::OnlyReviewedWords, 3 },
        { F::RegionsMenu, 4 }, { F::ProjectMenu, 4 }, { F::ExportMenu, 4 }, { F::ImageSection, 4 }, { F::OutputSection, 4 },
        { F::LanguageManager, 5 }, { F::Tutorial, 7 }
    };
    QCOMPARE(PDFAppOcrFeatures::getFeatures().size(), stages.size());
    for (const auto& [feature, stage] : stages)
    {
        QVERIFY2(PDFAppOcrFeatures::getStage(feature) == stage, PDFAppOcrFeatures::getName(feature));

        // After O1 exactly the features of O1 are built
        QVERIFY2(PDFAppOcrFeatures::isBuilt(feature) == (stage == 1), PDFAppOcrFeatures::getName(feature));
    }

    // THE rule: a control of a feature that is not built is hidden, and shown once its stage declares it built
    QWidget parent;
    QWidget* later = new QWidget(&parent);
    QWidget* built = new QWidget(&parent);
    parent.show();
    QVERIFY(!PDFAppOcrFeatures::apply(later, F::ExportMenu));
    QVERIFY(later->isHidden());
    QVERIFY(PDFAppOcrFeatures::apply(built, F::PageList));
    QVERIFY(!built->isHidden());

    PDFAppOcrFeatures::setBuilt(F::ExportMenu, true);
    QVERIFY(PDFAppOcrFeatures::isBuilt(F::ExportMenu));
    QVERIFY(PDFAppOcrFeatures::apply(later, F::ExportMenu));
    QVERIFY(!later->isHidden());

    // reset: back to the features of O1
    PDFAppOcrFeatures::reset();
    QVERIFY(!PDFAppOcrFeatures::isBuilt(F::ExportMenu));
    QVERIFY(PDFAppOcrFeatures::isBuilt(F::Frame));
    QVERIFY(!PDFAppOcrFeatures::apply(nullptr, F::ExportMenu));
}

void AppToolOcrTest::contributionsOrderAndSeparators()
{
    using Point = pdf::PDFAppOcrMenuPoint;
    using Slot = pdf::PDFAppOcrSectionSlot;

    // Registered out of order: the groups come ascending by their order, equal orders in the order of the registration
    pdf::PDFAppOcrContributions::addMenu(Point::PageRow, std::make_shared<AppToolOcrTestMenu>(300, QStringLiteral("regions"), 1));
    pdf::PDFAppOcrContributions::addMenu(Point::PageRow, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 2));
    pdf::PDFAppOcrContributions::addMenu(Point::PageRow, std::make_shared<AppToolOcrTestMenu>(200, QStringLiteral("nothing"), 0));
    pdf::PDFAppOcrContributions::addMenu(Point::PageRow, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages2"), 1));
    pdf::PDFAppOcrContributions::addMenu(Point::Region, std::make_shared<AppToolOcrTestMenu>(50, QStringLiteral("other-point"), 1));
    pdf::PDFAppOcrContributions::addMenu(Point::PageRow, nullptr);

    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 7;
    QMenu menu;
    QCOMPARE(pdf::PDFAppOcrContributions::populate(&menu, Point::PageRow, nullptr, target), 4);

    // A separator between two groups that added something; none for the group that added nothing, none at the end
    QStringList rows;
    for (const QAction* action : menu.actions())
    {
        rows << (action->isSeparator() ? QStringLiteral("|") : action->text());
    }
    QCOMPARE(rows, QStringList({ QStringLiteral("pages-0-page7"), QStringLiteral("pages-1-page7"), QStringLiteral("|"), QStringLiteral("pages2-0-page7"),
                                 QStringLiteral("|"), QStringLiteral("regions-0-page7") }));

    // A point without a contribution, and no menu
    QMenu empty;
    QCOMPARE(pdf::PDFAppOcrContributions::populate(&empty, Point::Export, nullptr, target), 0);
    QVERIFY(empty.actions().isEmpty());
    QCOMPARE(pdf::PDFAppOcrContributions::populate(nullptr, Point::PageRow, nullptr, target), 0);

    // Only a group that adds nothing: no separator stays
    pdf::PDFAppOcrContributions::addMenu(Point::More, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("a"), 1));
    pdf::PDFAppOcrContributions::addMenu(Point::More, std::make_shared<AppToolOcrTestMenu>(200, QStringLiteral("b"), 0));
    QMenu more;
    QCOMPARE(pdf::PDFAppOcrContributions::populate(&more, Point::More, nullptr, target), 1);
    QCOMPARE(more.actions().size(), 1);
    QVERIFY(!more.actions().constFirst()->isSeparator());

    // The sections and the buttons of the toolbar
    pdf::PDFAppOcrContributions::addSection(Slot::Output, std::make_shared<AppToolOcrTestSection>(20, QStringLiteral("second")));
    pdf::PDFAppOcrContributions::addSection(Slot::Output, std::make_shared<AppToolOcrTestSection>(10, QStringLiteral("first")));
    const auto sections = pdf::PDFAppOcrContributions::getSection(Slot::Output);
    QCOMPARE(sections.size(), size_t(2));
    QCOMPARE(sections[0]->getOrder(), 10);
    QCOMPARE(sections[1]->getOrder(), 20);
    QVERIFY(pdf::PDFAppOcrContributions::getSection(Slot::Image).empty());

    int calls = 0;
    pdf::PDFAppOcrContributions::addToolbar(std::make_shared<AppToolOcrTestToolbar>(PDFAppOcrFeature::ViewMenu, &calls));
    QCOMPARE(pdf::PDFAppOcrContributions::getToolbar(PDFAppOcrFeature::ViewMenu).size(), size_t(1));
    QVERIFY(pdf::PDFAppOcrContributions::getToolbar(PDFAppOcrFeature::RegionsMenu).empty());

    pdf::PDFAppOcrContributions::clear();
    QVERIFY(pdf::PDFAppOcrContributions::getMenu(Point::PageRow).empty());
    QVERIFY(pdf::PDFAppOcrContributions::getSection(Slot::Output).empty());
    QVERIFY(pdf::PDFAppOcrContributions::getToolbar(PDFAppOcrFeature::ViewMenu).empty());
}

void AppToolOcrTest::arbiterModesHitsEscape()
{
    using Kind = pdf::PDFAppOcrHitKind;
    using Arbiter = pdf::PDFAppOcrCanvasArbiter;

    Arbiter arbiter(nullptr);
    QSignalSpy spy(&arbiter, &Arbiter::activeModeChanged);
    QStringList log;
    AppToolOcrTestMode drawRegion(QStringLiteral("region"), &log);
    AppToolOcrTestMode moveBox(QStringLiteral("box"), &log);

    // ONE active mode: the old one ends before the new one starts
    QVERIFY(!arbiter.getActiveMode());
    QVERIFY(!arbiter.handleEscape());
    QVERIFY(arbiter.getEscapeHint().isEmpty());
    QVERIFY(arbiter.setActiveMode(&drawRegion));
    QVERIFY(arbiter.setActiveMode(&moveBox));
    QCOMPARE(log, QStringList({ QStringLiteral("+region"), QStringLiteral("-region"), QStringLiteral("+box") }));
    QCOMPARE(arbiter.getActiveMode(), &moveBox);
    QCOMPARE(arbiter.getEscapeHint(), QStringLiteral("hint of box"));
    QCOMPARE(spy.count(), 2);

    // The same mode again is nothing
    QVERIFY(arbiter.setActiveMode(&moveBox));
    QCOMPARE(log.size(), 3);
    QCOMPARE(spy.count(), 2);

    // Esc leaves the mode; a second Esc is not the arbiter's
    QVERIFY(arbiter.handleEscape());
    QCOMPARE(log.constLast(), QStringLiteral("-box"));
    QVERIFY(!arbiter.getActiveMode());
    QVERIFY(!arbiter.handleEscape());
    QCOMPARE(spy.count(), 3);

    // A mode that goes is forgotten without a call into it; another mode going changes nothing
    QVERIFY(arbiter.setActiveMode(&drawRegion));
    log.clear();
    arbiter.removeMode(&moveBox);
    QCOMPARE(arbiter.getActiveMode(), &drawRegion);
    QCOMPARE(spy.count(), 4);
    arbiter.removeMode(&drawRegion);
    QVERIFY(!arbiter.getActiveMode());
    QVERIFY(log.isEmpty());
    QCOMPARE(spy.count(), 5);

    // From the destructor of a mode the same without the signal
    QVERIFY(arbiter.setActiveMode(&drawRegion));
    log.clear();
    QCOMPARE(spy.count(), 6);
    QVERIFY(!arbiter.forgetMode(&moveBox));
    QCOMPARE(arbiter.getActiveMode(), &drawRegion);
    QVERIFY(arbiter.forgetMode(&drawRegion));
    QVERIFY(!arbiter.getActiveMode());
    QVERIFY(log.isEmpty());
    QCOMPARE(spy.count(), 6);

    // The order of the hit test: a handle over a word over a region over the page
    AppToolOcrTestHits regions(Kind::Region, 11);
    AppToolOcrTestHits words(Kind::Word, 22);
    AppToolOcrTestHits handles(Kind::Handle, 3);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::None);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).pageIndex, pdf::PDFInteger(0));

    arbiter.setHitProvider(Kind::Region, &regions);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Region);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).id, 11);
    arbiter.setHitProvider(Kind::Word, &words);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Word);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).id, 22);
    arbiter.setHitProvider(Kind::Handle, &handles);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Handle);

    // A page where the providers have nothing is the page itself
    QCOMPARE(arbiter.hitTest(1, QPointF(1, 1)).kind, Kind::None);
    QCOMPARE(arbiter.hitTest(1, QPointF(1, 1)).pageIndex, pdf::PDFInteger(1));

    // A provider that goes takes its kind with it
    arbiter.removeHitProvider(&handles);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Word);
    arbiter.setHitProvider(Kind::Word, nullptr);
    QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Region);

    // The context menu of a hit: a region its own menu, a word "More", the page (and a handle) the menu of the page row
    pdf::PDFAppOcrCanvasHit hit;
    hit.pageIndex = 4;
    hit.id = 9;
    hit.kind = Kind::Region;
    QCOMPARE(Arbiter::getMenuPoint(hit), pdf::PDFAppOcrMenuPoint::Region);
    QCOMPARE(Arbiter::createMenuTarget(hit).regionId, 9);
    QCOMPARE(Arbiter::createMenuTarget(hit).wordId, 0);
    QCOMPARE(Arbiter::createMenuTarget(hit).pageIndex, pdf::PDFInteger(4));
    hit.kind = Kind::Word;
    QCOMPARE(Arbiter::getMenuPoint(hit), pdf::PDFAppOcrMenuPoint::More);
    QCOMPARE(Arbiter::createMenuTarget(hit).wordId, 9);
    QCOMPARE(Arbiter::createMenuTarget(hit).regionId, 0);
    hit.kind = Kind::Handle;
    QCOMPARE(Arbiter::getMenuPoint(hit), pdf::PDFAppOcrMenuPoint::PageRow);
    hit.kind = Kind::None;
    QCOMPARE(Arbiter::getMenuPoint(hit), pdf::PDFAppOcrMenuPoint::PageRow);
    QCOMPARE(Arbiter::createMenuTarget(hit).wordId, 0);
}

void AppToolOcrTest::arbiterAndModesEitherFirst()
{
    // The rule of the two sides (pdfappocrcanvas.h): a mode and a provider hold the arbiter by QPointer and remove
    // themselves only while it is there; the arbiter calls none of them from its destructor. Either may go first.
    using Kind = pdf::PDFAppOcrHitKind;
    using Arbiter = pdf::PDFAppOcrCanvasArbiter;
    QStringList log;

    // The mode and the provider go first: the arbiter forgets them, the plain view is back without a call into them
    {
        Arbiter arbiter(nullptr);
        QSignalSpy spy(&arbiter, &Arbiter::activeModeChanged);
        AppToolOcrTestPartMode* mode = new AppToolOcrTestPartMode(QStringLiteral("box"), &arbiter, &log, nullptr);
        AppToolOcrTestPartProvider* provider = new AppToolOcrTestPartProvider(Kind::Word, 5, &arbiter, nullptr);
        QVERIFY(arbiter.setActiveMode(mode));
        QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::Word);
        log.clear();
        delete mode;
        delete provider;
        QVERIFY(!arbiter.getActiveMode());
        QVERIFY(arbiter.getEscapeHint().isEmpty());
        QCOMPARE(arbiter.hitTest(0, QPointF(1, 1)).kind, Kind::None);
        QVERIFY(log.isEmpty());
        QCOMPARE(spy.count(), 2);
    }

    // The arbiter goes first with an active mode: it does not end the mode (no call into a part, whose subtree may be
    // going too), and the mode and the provider going later do not reach it
    AppToolOcrTestPartMode* mode = nullptr;
    AppToolOcrTestPartProvider* provider = nullptr;
    {
        Arbiter* arbiter = new Arbiter(nullptr);
        mode = new AppToolOcrTestPartMode(QStringLiteral("region"), arbiter, &log, nullptr);
        provider = new AppToolOcrTestPartProvider(Kind::Region, 6, arbiter, nullptr);
        QVERIFY(arbiter->setActiveMode(mode));
        QCOMPARE(log, QStringList({ QStringLiteral("+region") }));
        delete arbiter;
    }
    QCOMPARE(log, QStringList({ QStringLiteral("+region") }));
    delete mode;
    delete provider;
    QCOMPARE(log, QStringList({ QStringLiteral("+region") }));
}

void AppToolOcrTest::engineRegistration()
{
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    const QString tesseractId = QStringLiteral("tesseract");

    // The test engine of init is available: the application has an engine
    QVERIFY(pdf::PDFAppOcrEngine::isEngineAvailable());

    // The registration is done once: a second call adds no second factory. An application built without the engine
    // registers none.
    const std::shared_ptr<pdf::PDFOCREngineFactory> before = registry->getFactory(tesseractId);
    auto restore = qScopeGuard([registry, before, tesseractId]()
    {
        registry->unregisterFactory(tesseractId);
        if (before)
        {
            registry->registerFactory(before);
        }
    });

    registry->unregisterFactory(tesseractId);
    pdf::PDFAppOcrEngine::registerEngines();
    const size_t count = registry->getFactories().size();
    QCOMPARE(registry->getFactory(tesseractId) != nullptr, pdf::PDFAppOcrEngine::isBuiltIn());
    pdf::PDFAppOcrEngine::registerEngines();
    QCOMPARE(registry->getFactories().size(), count);

    // Without any available engine the application says so (the engine of the adapter may be registered and
    // available: it is taken out for the check)
    registry->unregisterFactory(tesseractId);
    registry->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
    QVERIFY(!pdf::PDFAppOcrEngine::isEngineAvailable());
    registry->registerFactory(m_testEngine);
    QVERIFY(pdf::PDFAppOcrEngine::isEngineAvailable());
}

// -------------------------------------------------------------------------
// The parts over a workspace
// -------------------------------------------------------------------------

void AppToolOcrTest::toolbarButtonsByFeature()
{
    using F = PDFAppOcrFeature;
    using Toolbar = pdf::PDFAppOcrToolbarPart;

    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);

    // The frame, toolbar 5 - 9: languages | Regions | View | Project Export
    QCOMPARE(Toolbar::getButtonFeatures(), std::vector<F>({ F::LanguagesMenu, F::RegionsMenu, F::ViewMenu, F::ProjectMenu, F::ExportMenu }));
    QCOMPARE(Toolbar::getButtonText(F::RegionsMenu), QStringLiteral("Regions"));
    QCOMPARE(Toolbar::getButtonText(F::ViewMenu), QStringLiteral("View"));
    QCOMPARE(Toolbar::getButtonText(F::ProjectMenu), QStringLiteral("Project"));
    QCOMPARE(Toolbar::getButtonText(F::ExportMenu), QStringLiteral("Export"));
    QVERIFY(Toolbar::getButtonText(F::LanguagesMenu).isEmpty());
    QCOMPARE(Toolbar::getButtonIconName(F::LanguagesMenu), QStringLiteral("languages"));
    QCOMPARE(Toolbar::getButtonIconName(F::RegionsMenu), QStringLiteral("regions"));
    QCOMPARE(Toolbar::getButtonIconName(F::ViewMenu), QStringLiteral("view-split"));
    QCOMPARE(Toolbar::getButtonIconName(F::ProjectMenu), QStringLiteral("ocr-project"));
    QCOMPARE(Toolbar::getButtonIconName(F::ExportMenu), QStringLiteral("export"));

    // After O1 no button is built: every one exists and is hidden, with its divider
    QVERIFY(!Toolbar::hasBuiltButton());
    {
        QWidget host;
        Toolbar* toolbar = new Toolbar(nullptr, &workspace, &host);
        host.show();
        for (const F feature : Toolbar::getButtonFeatures())
        {
            QVERIFY2(toolbar->getButton(feature), PDFAppOcrFeatures::getName(feature));
            QVERIFY2(toolbar->getButton(feature)->isHidden(), PDFAppOcrFeatures::getName(feature));
            QVERIFY(!toolbar->getDivider(feature) || toolbar->getDivider(feature)->isHidden());
        }

        // A divider before Regions, View and Project; Project and Export share a group
        QVERIFY(!toolbar->getDivider(F::LanguagesMenu));
        QVERIFY(toolbar->getDivider(F::RegionsMenu));
        QVERIFY(toolbar->getDivider(F::ViewMenu));
        QVERIFY(toolbar->getDivider(F::ProjectMenu));
        QVERIFY(!toolbar->getDivider(F::ExportMenu));
    }

    // A stage builds View and Project: its contribution gets the button of View once, the buttons are shown, a
    // divider stands only between two shown groups
    int calls = 0;
    PDFAppOcrFeatures::setBuilt(F::ViewMenu, true);
    PDFAppOcrFeatures::setBuilt(F::ProjectMenu, true);
    pdf::PDFAppOcrContributions::addToolbar(std::make_shared<AppToolOcrTestToolbar>(F::ViewMenu, &calls));
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::Project, std::make_shared<AppToolOcrTestMenu>(400, QStringLiteral("project"), 2));
    QVERIFY(Toolbar::hasBuiltButton());

    QWidget host;
    Toolbar* toolbar = new Toolbar(nullptr, &workspace, &host);
    host.show();
    QCOMPARE(calls, 1);
    QVERIFY(!toolbar->getButton(F::ViewMenu)->isHidden());
    QVERIFY(!toolbar->getButton(F::ProjectMenu)->isHidden());
    QVERIFY(toolbar->getButton(F::LanguagesMenu)->isHidden());
    QVERIFY(toolbar->getButton(F::RegionsMenu)->isHidden());
    QVERIFY(toolbar->getButton(F::ExportMenu)->isHidden());
    QVERIFY(toolbar->getDivider(F::RegionsMenu)->isHidden());
    QVERIFY(toolbar->getDivider(F::ViewMenu)->isHidden());
    QVERIFY(!toolbar->getDivider(F::ProjectMenu)->isHidden());
    QCOMPARE(toolbar->getButton(F::ViewMenu)->text(), QStringLiteral("View"));
    QCOMPARE(toolbar->getButton(F::ProjectMenu)->accessibleName(), QStringLiteral("Project"));

    // "Project" opens the menu of its contribution point; "Export" has no item, so no menu
    toolbar->getButton(F::ProjectMenu)->click();
    QVERIFY(workspace.getMenu());
    QCOMPARE(workspace.getMenu()->actions().size(), 2);
    workspace.closeMenu();
    QVERIFY(!workspace.getMenu());
    toolbar->getButton(F::ExportMenu)->click();
    QVERIFY(!workspace.getMenu());
    AppToolShellFixture::settle();
}

void AppToolOcrTest::panelSectionsFromContributions()
{
    using Slot = pdf::PDFAppOcrSectionSlot;
    using Panel = pdf::PDFAppOcrPanelPart;

    AppToolShellFixture fixture;
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);

    QCOMPARE(Panel::getSectionText(Slot::Recognition), QStringLiteral("Recognition"));
    QCOMPARE(Panel::getSectionText(Slot::Image), QStringLiteral("Image"));
    QCOMPARE(Panel::getSectionText(Slot::Output), QStringLiteral("Output"));

    // After O1 no section has a block: no second level, no section
    {
        QWidget host;
        Panel* panel = new Panel(&workspace, &host);
        host.show();
        QVERIFY(panel->getSections().empty());
        QVERIFY(panel->getSectionControl()->isHidden());
        QVERIFY(!panel->getSection(Slot::Recognition));
    }

    // One decider (PDFAppOcrFeatures): a contribution to a section, whose feature is not built, makes no section
    QCOMPARE(Panel::getSectionFeature(Slot::Recognition), PDFAppOcrFeature::RecognitionCard);
    QCOMPARE(Panel::getSectionFeature(Slot::Image), PDFAppOcrFeature::ImageSection);
    QCOMPARE(Panel::getSectionFeature(Slot::Output), PDFAppOcrFeature::OutputSection);
    pdf::PDFAppOcrContributions::addSection(Slot::Recognition, std::make_shared<AppToolOcrTestSection>(10, QStringLiteral("card")));
    pdf::PDFAppOcrContributions::addSection(Slot::Image, std::make_shared<AppToolOcrTestSection>(10, QStringLiteral("no-block"), false));
    {
        QWidget host;
        Panel* panel = new Panel(&workspace, &host);
        host.show();
        QVERIFY(panel->getSections().empty());
        QVERIFY(!panel->getSection(Slot::Recognition));
        QVERIFY(!panel->findChild<QWidget*>(QStringLiteral("card")));
    }

    // One section (its feature built): shown without the second level (there is nothing to switch)
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::RecognitionCard, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ImageSection, true);
    {
        QWidget host;
        Panel* panel = new Panel(&workspace, &host);
        host.show();
        QCOMPARE(panel->getSections(), std::vector<Slot>({ Slot::Recognition }));
        QVERIFY(panel->getSectionControl()->isHidden());
        QVERIFY(panel->getSection(Slot::Recognition));
        QVERIFY(panel->getSection(Slot::Recognition)->findChild<QWidget*>(QStringLiteral("card")));
        QVERIFY(!panel->getSection(Slot::Image));
    }

    // Two sections: the second level "Recognition · Output" with the first one shown; the blocks in their order
    pdf::PDFAppOcrContributions::addSection(Slot::Output, std::make_shared<AppToolOcrTestSection>(20, QStringLiteral("later")));
    pdf::PDFAppOcrContributions::addSection(Slot::Output, std::make_shared<AppToolOcrTestSection>(10, QStringLiteral("sooner")));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::OutputSection, true);
    QWidget host;
    Panel* panel = new Panel(&workspace, &host);
    host.show();
    QCOMPARE(panel->getSections(), std::vector<Slot>({ Slot::Recognition, Slot::Output }));
    pdf::PDFSegmentedControl* control = panel->getSectionControl();
    QVERIFY(!control->isHidden());
    QCOMPARE(control->getCount(), 2);
    QCOMPARE(control->getCurrentIndex(), 0);
    QWidget* recognition = panel->getSection(Slot::Recognition);
    QWidget* output = panel->getSection(Slot::Output);
    QVERIFY(recognition && output);
    QVERIFY(recognition->isVisible());
    QVERIFY(!output->isVisible());

    const QWidget* sooner = output->findChild<QWidget*>(QStringLiteral("sooner"));
    const QWidget* later = output->findChild<QWidget*>(QStringLiteral("later"));
    QVERIFY(sooner && later);
    QVERIFY(output->layout()->indexOf(const_cast<QWidget*>(sooner)) < output->layout()->indexOf(const_cast<QWidget*>(later)));

    control->setCurrentIndex(1);
    QTRY_VERIFY_WITH_TIMEOUT(output->isVisible(), timeout());
    QVERIFY(!recognition->isVisible());
}

void AppToolOcrTest::panelCardSlotAndNotice()
{
    using Panel = pdf::PDFAppOcrPanelPart;

    // An installation without an engine
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    const QString tesseractId = QStringLiteral("tesseract");
    const std::shared_ptr<pdf::PDFOCREngineFactory> tesseract = registry->getFactory(tesseractId);
    auto restore = qScopeGuard([registry, tesseract]()
    {
        if (tesseract)
        {
            registry->registerFactory(tesseract);
        }
    });
    registry->unregisterFactory(tesseractId);
    registry->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));

    AppToolShellFixture fixture;
    registry->unregisterFactory(tesseractId);
    pdf::PDFAppOcrWorkspace workspace(fixture.context.get(), nullptr);
    QVERIFY(!workspace.isEngineAvailable());

    QWidget host;
    Panel* panel = new Panel(&workspace, &host);
    host.show();

    // Frame 116: the amber callout in the card slot; its button belongs to the project (stage O4): hidden
    pdf::PDFAppToolCallout* notice = panel->getNoEngineNotice();
    QVERIFY(notice);
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->getTitleLabel()->text(), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(notice->getTextLabel()->text(), pdf::PDFAppOcrPhaseTexts::getNoEngineText());
    QVERIFY(panel->getOpenProjectButton());
    QCOMPARE(panel->getOpenProjectButton()->text(), QString::fromUtf8("Open Project\xE2\x80\xA6"));
    QVERIFY(panel->getOpenProjectButton()->isHidden());
    QVERIFY(panel->getAgainSlot()->isHidden());

    // One card at a time: a card of a stage takes the slot, the notice gives way
    QPointer<QWidget> card = new QWidget();
    panel->setCard(card);
    QCOMPARE(panel->getCard(), card.data());
    QCOMPARE(card->parentWidget()->objectName(), QStringLiteral("ocrCardSlot"));
    QVERIFY(card->isVisible());
    QVERIFY(!notice->isVisible());

    // The next card replaces the previous one: hidden at once, retired and deleted from the event loop, never at once
    QPointer<QWidget> next = new QWidget();
    panel->setCard(next);
    QVERIFY(card);
    QVERIFY(card->isHidden());
    QCOMPARE(panel->getCard(), next.data());
    AppToolShellFixture::settle();
    QVERIFY(!card);
    QVERIFY(next);

    // A card replaced from a signal of its own button: the later receivers of that click still run (the old card goes
    // from the event loop, not inside of its own emission)
    QPointer<QPushButton> cardButton = new QPushButton(QStringLiteral("Replace"));
    QPointer<QWidget> replacement = new QWidget();
    panel->setCard(cardButton);
    AppToolShellFixture::settle();
    QVERIFY(!next);
    bool isLaterReceiverCalled = false;
    QObject::connect(cardButton.data(), &QPushButton::clicked, panel, [panel, replacement]() { panel->setCard(replacement); });
    QObject::connect(cardButton.data(), &QPushButton::clicked, cardButton.data(), [&isLaterReceiverCalled]() { isLaterReceiverCalled = true; });
    cardButton->click();
    QVERIFY(isLaterReceiverCalled);
    QCOMPARE(panel->getCard(), replacement.data());
    AppToolShellFixture::settle();
    QVERIFY(!cardButton);
    next = replacement;

    // An empty slot shows the notice again
    panel->setCard(nullptr);
    QVERIFY(!panel->getCard());
    QVERIFY(notice->isVisible());
    AppToolShellFixture::settle();
    QVERIFY(!next);

    // The list of the models the workspace asked for at its start has arrived and its change is told (a slow run,
    // ASan, delivered it after the change below once)
    if (pdf::PDFOCRRuntime* runtime = workspace.getRuntime())
    {
        QTRY_VERIFY_WITH_TIMEOUT(runtime->isModelListReady() && !runtime->isModelRefreshRunning(), timeout());
    }
    AppToolShellFixture::settle();

    // An engine appears: the workspace tells the panel, once per turn of the event loop
    QSignalSpy changedSpy(&workspace, &pdf::PDFAppOcrWorkspace::changed);
    registry->registerFactory(m_testEngine);
    workspace.updateEngine();
    workspace.invalidate();
    workspace.invalidate();
    QVERIFY(workspace.isEngineAvailable());
    QCOMPARE(changedSpy.count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(changedSpy.count(), 1, timeout());
    QVERIFY(!notice->isVisible());
    AppToolShellFixture::settle();
    QCOMPARE(changedSpy.count(), 1);
}

// -------------------------------------------------------------------------
// The page in the shell
// -------------------------------------------------------------------------

void AppToolOcrTest::registeredWithoutDeveloperMode()
{
    // Released in stage O7 (owner 2026-12-22): the three tools of the recognition are registered as every other tool and
    // advanced.developerMode has no part in it. The row does not depend on the rows before it: the tools are removed
    // first, so only the context of the fixture (PDFAppBuiltinTools::registerAll) can register them
    const QString toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    QVERIFY(areToolsRegistered(false));
    AppToolShellFixture fixture;

    // The switch is off (the default) and the tools are there
    QVERIFY(!fixture.context->getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(areToolsRegistered(true));

    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    QVERIFY(gui->getWorkspace());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QPointer<PDFDocumentToolShell> shellGuard(shell);

    // The switch on and off again: the registration and the open tool stay
    for (const bool isOn : { true, false })
    {
        QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError());
        AppToolShellFixture::settle();
        QCOMPARE(fixture.context->getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()), isOn);
        QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
        QVERIFY(areToolsRegistered(true));
        QVERIFY(shellGuard && gui);
        QCOMPARE(shellGuard->getState(), PDFDocumentToolShell::State::Editing);
    }

    // Removed by a test while the tool is open: the registration goes, the open tool lives on and works
    QVERIFY(setRegistered(fixture, false));
    QVERIFY(areToolsRegistered(false));
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId));
    QVERIFY(!pdf::PDFDocumentToolGUIRegistry::getFactory(toolId));
    QVERIFY(shellGuard && gui);
    QCOMPARE(shellGuard->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!gui->getWorkspace()->isShutDown());
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));   // the planner (stage O2): the pages not analyzed yet count (frame 0)

    // It closes as every tool; a new entry of its route finds no tool
    QVERIFY(fixture.retire(shellGuard.data()));
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!fixture.openTool(tab, toolId));

    // Registered again: the tool opens again
    QVERIFY(setRegistered(fixture, true));
    QVERIFY(areToolsRegistered(true));
    fixture.navigate(QStringLiteral("/home"));
    QVERIFY(fixture.openTool(tab, toolId));
}

void AppToolOcrTest::registrationDoesNotFollowStorage()
{
    // The constructor of the context registers the three tools with the others; the opening and the closing of the
    // storage and the stored value of advanced.developerMode change nothing
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    pdf::PDFDatabaseOptions options;
    options.filePath = directory.filePath(QStringLiteral("settings.db"));
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    QVERIFY(areToolsRegistered(false));
    {
        pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse({ QStringLiteral("PDF4QT") }, QDir::currentPath()));
        QVERIFY(areToolsRegistered(true));

        // ... with the parts of the page of the tool (init has cleared them)
        QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::LanguagesMenu));
        QVERIFY(!pdf::PDFAppOcrContributions::getMenu(pdf::PDFAppOcrMenuPoint::PageRow).empty());

        context.open(options);
        QVERIFY(!context.getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
        QVERIFY(areToolsRegistered(true));
        QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), true).isError());
        QVERIFY(areToolsRegistered(true));

        context.close();
        QVERIFY(areToolsRegistered(true));

        // The stored value (on) and its change to off
        context.open(options);
        QVERIFY(context.getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
        QVERIFY(areToolsRegistered(true));
        QVERIFY(!context.getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), false).isError());
        AppToolShellFixture::settle();
        QVERIFY(areToolsRegistered(true));
    }
    QVERIFY(areToolsRegistered(true));
}

void AppToolOcrTest::pageFrame()
{
    using Panel = pdf::PDFAppOcrPanelPart;

    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(workspace);
    QVERIFY(workspace->isEngineAvailable());

    // The held revision is the document of the tab
    QCOMPARE(workspace->getState()->getPageCount(), pdf::PDFInteger(3));
    QVERIFY(workspace->getState()->getEnvironment());
    QCOMPARE(workspace->getState()->getEnvironment()->getDocument(), tab->getDocument()->getDocument().data());
    QCOMPARE(workspace->getDocumentVersion(), tab->getDocument()->getVersion());
    QCOMPARE(workspace->getState()->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));

    // Left panel: one row per page (a model and a view), the places of the later stages hidden
    pdf::PDFAppOcrPageListPart* pageList = gui->getPageListPart();
    QVERIFY(pageList);
    QVERIFY(pageList->isVisible());
    QCOMPARE(pageList->getModel()->rowCount(), 3);
    QCOMPARE(pageList->getModel()->data(pageList->getModel()->index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("Page 1"));
    QCOMPARE(pageList->getModel()->data(pageList->getModel()->index(2, 0), Qt::DisplayRole).toString(), QStringLiteral("Page 3"));
    QCOMPARE(pageList->getModel()->data(pageList->getModel()->index(2, 0), pdf::PDFAppOcrPageListModel::PageIndexRole).toLongLong(), 2ll);
    QVERIFY(!pageList->getModel()->index(3, 0).isValid());
    QVERIFY(pageList->getView()->isVisible());
    QCOMPARE(pageList->getView()->currentIndex().row(), 0);
    QVERIFY(!pageList->getSelectionSlot()->isHidden());
    QVERIFY(!pageList->getFooterSlot()->isHidden());

    // Right panel: the pinned tabs Settings · Review · Find. Stage O3 builds Review and Find (the registration of the
    // tool): the two of the review are shown disabled with the tooltip of frame 1 before the first result
    Panel* panel = gui->getPanelPart();
    QVERIFY(panel);
    pdf::PDFSideTabRow* tabs = panel->getTabRow();
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ReviewTab));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::FindTab));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::OnlyReviewedWords));
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isVisible(), timeout());
    QVERIFY(tabs->getTabButton(Panel::TabReview)->isVisible());
    QVERIFY(tabs->getTabButton(Panel::TabFind)->isVisible());
    QCOMPARE(tabs->getTabCount(), 3);
    QCOMPARE(tabs->getTabLabel(Panel::TabSettings), QStringLiteral("Settings"));
    QCOMPARE(tabs->getTabLabel(Panel::TabReview), QStringLiteral("Review"));
    QCOMPARE(tabs->getTabLabel(Panel::TabFind), QStringLiteral("Find"));
    QCOMPARE(Panel::getTabIconName(Panel::TabSettings), QStringLiteral("ocr-settings"));
    QCOMPARE(Panel::getTabIconName(Panel::TabReview), QStringLiteral("ocr-review"));
    QCOMPARE(Panel::getTabIconName(Panel::TabFind), QStringLiteral("find-replace"));
    QVERIFY(tabs->isTabEnabled(Panel::TabSettings));
    QVERIFY(!tabs->isTabEnabled(Panel::TabReview));
    QVERIFY(!tabs->isTabEnabled(Panel::TabFind));
    QCOMPARE(tabs->getTabButton(Panel::TabReview)->toolTip(), QString::fromUtf8("Review \xE2\x80\x93 available after the recognition"));
    QCOMPARE(tabs->getTabButton(Panel::TabFind)->toolTip(), QString::fromUtf8("Find \xE2\x80\x93 available after the recognition"));
    QCOMPARE(panel->getCurrentTab(), int(Panel::TabSettings));
    QVERIFY(!panel->setCurrentTab(Panel::TabReview));
    QCOMPARE(panel->getCurrentTab(), int(Panel::TabSettings));
    // The pages are filled by the parts of stage O3 (the tab Review, the tab Find)
    QVERIFY(panel->getTabPage(Panel::TabReview));
    QVERIFY(!panel->getTabPage(Panel::TabReview)->layout()->isEmpty());
    QVERIFY(!panel->getTabPage(Panel::TabFind)->layout()->isEmpty());

    // A result enables them; without it they are disabled again
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), createResult(0)));
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isTabEnabled(Panel::TabReview), timeout());
    QVERIFY(tabs->isTabEnabled(Panel::TabFind));
    QVERIFY(tabs->getTabButton(Panel::TabReview)->toolTip().isEmpty());
    workspace->getState()->getSession()->clearPageResult(0);
    QTRY_VERIFY_WITH_TIMEOUT(!tabs->isTabEnabled(Panel::TabReview), timeout());
    // The rule of a control whose stage is not built (owner 2026-12-16): hidden, and a row of one tab is no row
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, false);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, false);
    workspace->invalidate();
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isHidden(), timeout());
    QVERIFY(tabs->getTabButton(Panel::TabReview)->isHidden());
    QVERIFY(tabs->getTabButton(Panel::TabFind)->isHidden());
    QVERIFY(!tabs->getTabButton(Panel::TabSettings)->isHidden());
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, true);
    workspace->invalidate();
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isVisible(), timeout());

    // An engine is there: no notice; in the card slot at most a notice of the settings of the panel (stage O2: the
    // models of the engine are not in the folders of the test); the second level of the three O2 sections
    QVERIFY(!panel->getNoEngineNotice()->isVisible());
    QVERIFY(!panel->getCard() || (panel->getPhaseCard() && panel->getPhaseCard()->getContent().kind == pdf::PDFAppOcrCardContent::Kind::Callout));
    QCOMPARE(panel->getSections().size(), size_t(3));
    QVERIFY(!panel->getSectionControl()->isHidden());

    // The toolbar: the confirm button reads the plan of the run (stage O2): every checked page counts, analyzed or not
    // (frame 0, "Recognize 45 Pages" enabled at once - the run analyzes a page the page pass has not visited yet). With
    // an engine that needs no model the plan can start.
    QVERIFY(gui->getToolbarPart());
    QVERIFY(!gui->getToolbarPart()->getButton(PDFAppOcrFeature::ViewMenu)->isHidden());  // the View menu of stage O2 (canvas package)
    useTestEngine(workspace);
    QTRY_VERIFY_WITH_TIMEOUT(shell->getToolbar()->getConfirmButton()->isEnabled(), timeout());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Recognize 3 Pages"));
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));
    QCOMPARE(gui->getConfirmIconName(), QStringLiteral("play"));
    QVERIFY(gui->isConfirmEnabled());
    QVERIFY(!shell->getToolbar()->getStopButton()->isVisible());
    QVERIFY(shell->getToolbar()->getCancelButton()->isVisible());
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Setup);

    // The status bar (frame 0: the tab Review is built since stage O3, the text names it)
    QCOMPARE(gui->getStatusText(), QStringLiteral("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer."));

    // The canvas of the tool (stage O2, UnitTestsAppToolOcrCanvas) shows the page in the place of the document of the
    // view of the tab (the view itself stays: its status bar is the status bar of the tool), with the status items of
    // the tool
    QVERIFY(gui->getCanvasPart());
    QVERIFY(gui->getCanvasPart()->isVisible());
    QVERIFY(gui->hasOwnStatusItems());
    QCOMPARE(gui->getOwnTabPageText(), QStringLiteral("Page 1 of 3"));
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(view->isToolCanvasPageShown());
    QVERIFY(view->isAncestorOf(gui->getCanvasPart()));
    QVERIFY(!view->getPdfWidget()->isVisible());

    // No pixel of the leak color anywhere in the window
    QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(fixture.window.data(), 1.0)), 0);

    // The tool closes: the document of the view comes back in the place of the canvas
    QPointer<pdf::PDFAppOcrCanvasPart> canvas = gui->getCanvasPart();
    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!canvas);
    QVERIFY(!view->isToolCanvasPageShown());
    QVERIFY(view->getPdfWidget()->isVisible());
}

void AppToolOcrTest::pageWithoutEngine()
{
    // An installation without an OCR engine (frame 116): the page opens, says so, and starts nothing
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    const QString tesseractId = QStringLiteral("tesseract");
    const std::shared_ptr<pdf::PDFOCREngineFactory> tesseract = registry->getFactory(tesseractId);
    auto restore = qScopeGuard([registry, tesseract, tesseractId]()
    {
        registry->unregisterFactory(tesseractId);
        if (tesseract)
        {
            registry->registerFactory(tesseract);
        }
    });

    AppToolShellFixture fixture;
    registry->unregisterFactory(tesseractId);
    registry->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
    QVERIFY(!pdf::PDFAppOcrEngine::isEngineAvailable());

    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(!workspace->isEngineAvailable());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    pdf::PDFAppToolCallout* notice = gui->getPanelPart()->getNoEngineNotice();
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->getTitleLabel()->text(), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(gui->getStatusText(), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));   // the planner (stage O2): the checked pages, the run cannot start
    QVERIFY(!gui->isConfirmEnabled());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // A start is refused with the reason of the installation, nothing changes
    const pdf::PDFOCRPartOutcome outcome = workspace->startRecognition();
    QCOMPARE(outcome.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Setup);

    // The pages are listed all the same (a saved project can be reviewed without an engine - stage O4)
    QCOMPARE(gui->getPageListPart()->getModel()->rowCount(), 3);
    QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(fixture.window.data(), 1.0)), 0);

    // An engine appears: the notice goes and the status is the one of the setup
    registry->registerFactory(m_testEngine);
    workspace->updateEngine();
    QTRY_VERIFY_WITH_TIMEOUT(!notice->isVisible(), timeout());
    QCOMPARE(gui->getStatusText(), QStringLiteral("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer."));
}

void AppToolOcrTest::pageListFollowsView()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    // The view of the tab shows the page only without the canvas of the tool (built in O2): the fallback of the GUI
    QVERIFY(setRegistered(fixture, true));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::CanvasImages, false);
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 5, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppOcrPageListPart* pageList = gui->getPageListPart();
    pdf::PDFAppDocumentView* view = tab->getView();
    QVERIFY(view);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));

    // A row chosen in the list is the current page of the tool and the page of the view (from the event loop)
    QSignalSpy pageSpy(workspace, &pdf::PDFAppOcrWorkspace::currentPageChanged);
    const QRect rowRect = pageList->getView()->visualRect(pageList->getModel()->index(3, 0));
    QVERIFY(rowRect.isValid());
    QTest::mouseClick(pageList->getView()->viewport(), Qt::LeftButton, Qt::NoModifier, rowRect.center());
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getCurrentPage(), pdf::PDFInteger(3), timeout());
    QCOMPARE(pageSpy.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(view->getCurrentPageIndex(), pdf::PDFInteger(3), timeout());

    // The page of the view is the current page of the tool and the current row of the list
    view->goToPage(1);
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getCurrentPage(), pdf::PDFInteger(1), timeout());
    QTRY_COMPARE_WITH_TIMEOUT(pageList->getView()->currentIndex().row(), 1, timeout());

    // The current page stays inside of the pages of the revision
    workspace->setCurrentPage(99);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(4));
    workspace->setCurrentPage(-5);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));
    AppToolShellFixture::settle();

    // ONE meaning of the current page, the page the user chose: two pages side by side, "Page 4" chosen in the list -
    // the view shows the row of the pages 3 and 4 (its first shown page is 3), the tool stays at page 4
    view->getPdfWidget()->getDrawWidgetProxy()->setPageLayout(pdf::PageLayout::TwoPagesLeft);
    AppToolShellFixture::settle();
    QTest::mouseClick(pageList->getView()->viewport(), Qt::LeftButton, Qt::NoModifier, pageList->getView()->visualRect(pageList->getModel()->index(3, 0)).center());
    QTRY_VERIFY_WITH_TIMEOUT(view->isPageShown(3), timeout());
    AppToolShellFixture::settle();
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(3));
    QCOMPARE(pageList->getView()->currentIndex().row(), 3);
}

void AppToolOcrTest::pageListKeepsLastPage()
{
    // The last page of a long document cannot become the first page the view shows: chosen in the list, it stays the
    // current page of the tool
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    // The view of the tab shows the page only without the canvas of the tool (built in O2): the fallback of the GUI
    QVERIFY(setRegistered(fixture, true));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::CanvasImages, false);
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 12, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppOcrPageListPart* pageList = gui->getPageListPart();
    pdf::PDFAppDocumentView* view = tab->getView();
    view->getPdfWidget()->getDrawWidgetProxy()->setPageLayout(pdf::PageLayout::OneColumn);
    AppToolShellFixture::settle();

    pageList->getView()->scrollTo(pageList->getModel()->index(11, 0));
    AppToolShellFixture::settle();
    QTest::mouseClick(pageList->getView()->viewport(), Qt::LeftButton, Qt::NoModifier, pageList->getView()->visualRect(pageList->getModel()->index(11, 0)).center());
    QTRY_VERIFY_WITH_TIMEOUT(view->isPageShown(11), timeout());
    AppToolShellFixture::settle();
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(11));
    QCOMPARE(pageList->getView()->currentIndex().row(), 11);

    // The user scrolls the view away from it: the tool follows the page the view displays for the user
    view->goToPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(!view->isPageShown(11), timeout());
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getCurrentPage(), view->getDisplayedPageIndex(), timeout());
}

void AppToolOcrTest::pageRowMenu()
{
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFListView* view = gui->getPageListPart()->getView();
    const QPoint rowPoint = view->visualRect(gui->getPageListPart()->getModel()->index(1, 0)).center();

    // From O2 the page list has its own items (the group of the checks: the page is checked); from O4 the page settings
    // of PAGESET come first (order 50: two items and a separator)
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QVERIFY(workspace->getMenu());
    QCOMPARE(workspace->getMenu()->actions().constFirst()->text(), QString::fromUtf8("Page settings\xE2\x80\xA6"));
    QVERIFY(workspace->getMenu()->actions().at(2)->isSeparator());
    QCOMPARE(workspace->getMenu()->actions().at(3)->text(), QStringLiteral("Uncheck this page"));

    // A stage registers its items: the menu of the row carries its page
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 2));
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QPointer<QMenu> menu = workspace->getMenu();
    QVERIFY(menu);
    QVERIFY(menu->isVisible());
    QCOMPARE(menu->actions().at(7)->text(), QStringLiteral("pages-1-page1"));
    QCOMPARE(menu->actions().at(6)->text(), QStringLiteral("pages-0-page1"));
    QCOMPARE(pdf::PDFDeferredDeletion::getOwner(menu.data()), static_cast<QObject*>(workspace));

    // One menu at a time: the next one closes the first
    Q_EMIT view->customContextMenuRequested(view->visualRect(gui->getPageListPart()->getModel()->index(2, 0)).center());
    QPointer<QMenu> second = workspace->getMenu();
    QVERIFY(second);
    QVERIFY(second != menu);
    QCOMPARE(second->actions().at(6)->text(), QStringLiteral("pages-0-page2"));
    AppToolShellFixture::settle();
    QVERIFY(!menu);

    // No row under the pointer, no menu (the open one stays)
    Q_EMIT view->customContextMenuRequested(QPoint(5, view->viewport()->height() - 2));
    QCOMPARE(workspace->getMenu(), second.data());

    // The end of the tool closes its menu and opens no other
    workspace->shutDown();
    QVERIFY(!workspace->getMenu());
    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 0;
    QVERIFY(!workspace->openMenu(pdf::PDFAppOcrMenuPoint::PageRow, target, QPoint(10, 10), view));
    AppToolShellFixture::settle();
    QVERIFY(!second);
}

void AppToolOcrTest::toolContributionsAttachPerTool()
{
    // What stages O3 and O4 create for EACH open tool comes from their own tool contributions (here two of the test, no
    // file of the library edited): once per tool, when its canvas and its right panel exist; the objects are children of
    // the canvas and of the pages of the panel and are in the arbiter of this tool
    using Kind = pdf::PDFAppOcrHitKind;
    using Panel = pdf::PDFAppOcrPanelPart;

    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::CanvasImages, true);
    int wordAttach = 0;
    int wordPanel = 0;
    int regionAttach = 0;
    int regionPanel = 0;
    pdf::PDFAppOcrContributions::addTool(std::make_shared<AppToolOcrTestTool>(Kind::Word, 22, &wordAttach, &wordPanel));
    pdf::PDFAppOcrContributions::addTool(std::make_shared<AppToolOcrTestTool>(Kind::Region, 11, &regionAttach, &regionPanel));

    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    QCOMPARE(wordAttach, 1);
    QCOMPARE(regionAttach, 1);
    QCOMPARE(wordPanel, 0);
    QCOMPARE(regionPanel, 0);

    pdf::PDFAppOcrCanvasPart* canvas = gui->getCanvasPart();
    QVERIFY(canvas);
    pdf::PDFAppOcrCanvasArbiter* arbiter = gui->getWorkspace()->getArbiter();
    QPointer<QObject> wordProvider = canvas->findChild<QObject*>(QStringLiteral("testProvider22"));
    QPointer<QObject> regionProvider = canvas->findChild<QObject*>(QStringLiteral("testProvider11"));
    QPointer<QObject> regionModeObject = canvas->findChild<QObject*>(QStringLiteral("testModeregion"));
    QVERIFY(wordProvider);
    QVERIFY(regionProvider);
    QVERIFY(regionModeObject);
    pdf::PDFAppOcrCanvasMode* regionMode = dynamic_cast<pdf::PDFAppOcrCanvasMode*>(regionModeObject.data());
    QVERIFY(regionMode);

    // The order of the hit test of the arbiter: a word over a region, a region where no word is
    QCOMPARE(arbiter->hitTest(0, QPointF(1, 1)).kind, Kind::Word);
    QCOMPARE(arbiter->hitTest(0, QPointF(1, 1)).id, 22);
    AppToolShellFixture::deleteNow(wordProvider.data());
    QCOMPARE(arbiter->hitTest(0, QPointF(1, 1)).kind, Kind::Region);
    QCOMPARE(arbiter->hitTest(0, QPointF(1, 1)).id, 11);

    // The pages Review and Find got the blocks of both
    Panel* panel = gui->getPanelPart();
    QVERIFY(panel);
    QVERIFY(panel->getTabPage(Panel::TabReview)->findChild<QLabel*>(QStringLiteral("testReview22")));
    QVERIFY(panel->getTabPage(Panel::TabReview)->findChild<QLabel*>(QStringLiteral("testReview11")));
    QVERIFY(panel->getTabPage(Panel::TabFind)->findChild<QLabel*>(QStringLiteral("testFind22")));

    // A mode of the canvas: its hint is the message of the status bar while it is active (activeModeChanged reaches
    // the GUI); Esc ends it and the message of the phase is back
    const QString phaseText = gui->getStatusText();
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), phaseText);
    QSignalSpy statusSpy(gui.data(), &pdf::PDFDocumentToolGUI::statusTextChanged);
    QVERIFY(arbiter->setActiveMode(regionMode));
    QVERIFY(statusSpy.count() >= 1);
    QCOMPARE(gui->getStatusText(), QStringLiteral("hint of region"));
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), QStringLiteral("hint of region"));
    QCOMPARE(gui->getEscapeHint(), QStringLiteral("hint of region"));
    QVERIFY(gui->handleEscape());
    QVERIFY(!arbiter->getActiveMode());
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), phaseText);

    // The right panel built again (a change of the language): its new pages get the blocks by attachPanel; the tool is
    // not attached a second time, the objects on the canvas stay
    QPointer<Panel> oldPanel = panel;
    AppToolOcrTestTranslator translator;
    QApplication::installTranslator(&translator);
    const bool isRebuilt = AppToolShellFixture::waitFor([&gui, &oldPanel]() { return gui && gui->getPanelPart() && gui->getPanelPart() != oldPanel.data(); });
    QApplication::removeTranslator(&translator);
    AppToolShellFixture::settle();
    QVERIFY(isRebuilt);
    QVERIFY(gui);
    QVERIFY(wordPanel >= 1);
    QCOMPARE(regionPanel, wordPanel);
    QCOMPARE(wordAttach, 1);
    QCOMPARE(regionAttach, 1);
    panel = gui->getPanelPart();
    QVERIFY(panel);
    QCOMPARE(panel->getTabPage(Panel::TabReview)->findChildren<QLabel*>(QStringLiteral("testReview22")).size(), 1);
    QCOMPARE(panel->getTabPage(Panel::TabFind)->findChildren<QLabel*>(QStringLiteral("testFind11")).size(), 1);
    QVERIFY(regionProvider);
    QVERIFY(regionModeObject);

    // The close of the tool: the objects go with the canvas, the arbiter with the workspace - in the order of the
    // posted deletions, either first
    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!regionProvider);
    QVERIFY(!regionModeObject);
}

void AppToolOcrTest::contributionsSurviveRegistration()
{
    // The contributions are registered once per process: the tool unregistered and registered while it is open is
    // registered again, not the parts - the contribution objects and the built features stay the same under the open tool
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    const quint64 generation = pdf::PDFAppOcrContributions::getGeneration();

    // A contribution and a feature of a stage, registered with the parts
    const std::shared_ptr<const pdf::PDFAppOcrMenuContribution> menu = std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 1);
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, menu);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, true);

    QVERIFY(setRegistered(fixture, false));
    QVERIFY(gui);
    QVERIFY(setRegistered(fixture, true));
    QVERIFY(gui);

    QCOMPARE(pdf::PDFAppOcrContributions::getGeneration(), generation);
    // The page settings of stage O4 (order 50), the two items of O2, the one of the test and "Add text line…" of the
    // words of the canvas (stage O3, order 210)
    const std::vector<std::shared_ptr<const pdf::PDFAppOcrMenuContribution>> menus = pdf::PDFAppOcrContributions::getMenu(pdf::PDFAppOcrMenuPoint::PageRow);
    QCOMPARE(menus.size(), size_t(5));
    QCOMPARE(menus.at(2).get(), menu.get());
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::ProjectMenu));
    QVERIFY(PDFAppOcrFeatures::isBuilt(PDFAppOcrFeature::PageList));

    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!gui);
}

void AppToolOcrTest::environmentHasTheTabColors()
{
    // The color management of the tab (without the soft proof) is the one of the environment of the revision - the
    // pages are rasterized as the tab shows them, not by the generic conversion
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    pdf::PDFCMSManager* manager = tab->getView()->getCMSManager();
    QVERIFY(manager);
    QVERIFY(!manager->getSettings().isSoftProofing);
    const pdf::PDFCMSPointer cms = manager->getCurrentCMS();
    QVERIFY(cms);
    const pdf::PDFOCRRevisionEnvironmentPointer environment = gui->getWorkspace()->getState()->getEnvironment();
    QVERIFY(environment);
    QCOMPARE(environment->getCMS(), cms.data());
}

void AppToolOcrTest::leaveHooks()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFOCRDocumentState* state = gui->getWorkspace()->getState();
    pdf::PDFAppToolDocumentPage* page = qobject_cast<pdf::PDFAppToolDocumentPage*>(tab->getPage());
    QVERIFY(page);

    // Nothing recognized: the tool leaves without a question and a change from outside is free
    QVERIFY(!gui->hasUnsavedWork());
    QVERIFY(!gui->isDocumentReloadDeferred());
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(!page->refusesOutsideChanges());
    QVERIFY(!gui->getCloseQuestion().isValid());
    QVERIFY(!gui->getSaveQuestion().isValid());

    // A recognition is prepared, runs or stops; the text layer is written: the document is held (the activities by
    // the transitions of the design: a run, then an apply)
    for (const pdf::PDFOCRActivity activity : { pdf::PDFOCRActivity::Preparing, pdf::PDFOCRActivity::Recognizing, pdf::PDFOCRActivity::Stopping, pdf::PDFOCRActivity::None, pdf::PDFOCRActivity::Applying })
    {
        QVERIFY(state->setActivity(activity));
        if (activity == pdf::PDFOCRActivity::None)
        {
            continue;
        }
        // The write is a run of the shell: without unsaved results it is no work, which a leave would ask about
        QCOMPARE(gui->hasUnsavedWork(), activity != pdf::PDFOCRActivity::Applying);
        QVERIFY(gui->isDocumentReloadDeferred());
        QVERIFY(gui->refusesOutsideChanges());
        QVERIFY(page->refusesOutsideChanges());

        // A recognition without a result asks its own question (no frame: what stops, what is lost); the write is the
        // shell's run, whose leave asks the question of a running tool
        const pdf::PDFAppToolCloseQuestion runQuestion = gui->getCloseQuestion();
        if (activity == pdf::PDFOCRActivity::Applying)
        {
            QVERIFY(!runQuestion.isValid());
        }
        else
        {
            QCOMPARE(runQuestion.title, QStringLiteral("Stop the recognition?"));
            QCOMPARE(runQuestion.text, QStringLiteral("Leaving the tool stops the recognition that is running. No page has been recognized yet, so no result is lost; the document is not changed."));
            QCOMPARE(runQuestion.keepText, QStringLiteral("Keep Recognizing"));
            QCOMPARE(runQuestion.discardText, QStringLiteral("Stop and Leave"));
            QVERIFY(runQuestion.actionText.isEmpty());
        }
    }
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(!gui->getCloseQuestion().isValid());

    // Results that are not applied: held too, and leaving asks (frame 111 convert-ocr-close-unsaved)
    QVERIFY(state->setPageResult(state->getRevision(), createResult(1)));
    QVERIFY(gui->hasUnsavedWork());
    QVERIFY(gui->isDocumentReloadDeferred());
    QVERIFY(gui->refusesOutsideChanges());
    QVERIFY(shell->refusesOutsideChanges());
    QVERIFY(page->refusesOutsideChanges());

    pdf::PDFAppToolCloseQuestion question = gui->getCloseQuestion();
    QVERIFY(question.isValid());
    QCOMPARE(question.title, QStringLiteral("The OCR results and corrections are not saved"));
    QCOMPARE(question.text, QStringLiteral("Do you want to save them into an OCR project, so the work can continue later? The project keeps the settings, results and corrections, not the PDF."));
    QCOMPARE(question.keepText, QStringLiteral("Continue Working"));
    QCOMPARE(question.discardText, QStringLiteral("Discard"));

    // "Save Project…" belongs to the project of stage O4 (built by the registration; the facts of the fixture allow
    // copying the content, so the one gate of a save is open): without the feature there is no such choice
    QCOMPARE(question.actionText, QString::fromUtf8("Save Project\xE2\x80\xA6"));
    QCOMPARE(question.actionIconName, QStringLiteral("save"));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, false);
    question = gui->getCloseQuestion();
    QVERIFY(question.actionText.isEmpty());
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, true);

    // Saving the document loses nothing of the tool: no save question
    QVERIFY(!gui->getSaveQuestion().isValid());

    // The question of the shell: Continue Working keeps the tool
    QPointer<QDialog> dialog = gui->askClose();
    QVERIFY(dialog);
    QPushButton* keep = dialog->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"));
    QPushButton* discard = dialog->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"));
    QVERIFY(keep && discard);
    QCOMPARE(keep->text(), QStringLiteral("Continue Working"));
    QCOMPARE(discard->text(), QStringLiteral("Discard"));
    QPushButton* action = dialog->findChild<QPushButton*>(QStringLiteral("toolCloseAction"));
    QVERIFY(action);
    QCOMPARE(action->text(), QString::fromUtf8("Save Project\xE2\x80\xA6"));
    keep->click();
    AppToolShellFixture::settle();
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // The results are written into the document: a change from outside breaks nothing any more
    state->markResultsApplied();
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(!gui->isDocumentReloadDeferred());
    QVERIFY(!page->refusesOutsideChanges());

    // A retired tool holds nothing
    QVERIFY(state->setPageResult(state->getRevision(), createResult(2)));
    QVERIFY(gui->refusesOutsideChanges());
    gui->getWorkspace()->shutDown();
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(!gui->hasUnsavedWork());
}

void AppToolOcrTest::confirmFollowsPhase()
{
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 4, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QPushButton* confirm = shell->getToolbar()->getConfirmButton();
    QPushButton* stop = shell->getToolbar()->getStopButton();
    QCOMPARE(confirm->text(), QStringLiteral("Recognize 4 Pages"));   // the planner (stage O2): the checked pages, analyzed or not

    // The checked pages are the pages of the plan; many changes in one turn are ONE change of the frame. The page
    // pass changes the frame too: it has ended before the changes are counted (R10b-7)
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == size_t(4) && !workspace->getPagePass()->isRunning(), timeout());
    AppToolShellFixture::settle();
    QSignalSpy changedSpy(workspace, &pdf::PDFAppOcrWorkspace::changed);
    state->setPageChecked(0, false);
    state->setPageChecked(3, false);
    QCOMPARE(changedSpy.count(), 0);
    QCoreApplication::processEvents();
    QCOMPARE(changedSpy.count(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(confirm->text(), QStringLiteral("Recognize 2 Pages"), timeout());
    QCOMPARE(workspace->createRunPlan().recognizeCount + workspace->createRunPlan().unanalyzedCount, 2);
    QCOMPARE(workspace->getConfirmFacts().pagesToRecognize, 2);

    // A recognition is stopping: the shell's Stop says so and takes no press, the confirm button is hidden as for a
    // running tool, so is Cancel (owner 2026-12-16)
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Stopping));
    QTRY_COMPARE_WITH_TIMEOUT(stop->text(), QString::fromUtf8("Stopping\xE2\x80\xA6"), timeout());
    QVERIFY(stop->isVisible());
    QVERIFY(!stop->isEnabled());
    QVERIFY(!confirm->isVisible());
    QVERIFY(!shell->getToolbar()->getCancelButton()->isVisible());
    QCOMPARE(workspace->getConfirmFacts().phase, PDFOCRPhase::Stopping);

    // A recognition runs: the shell's Stop with the count, enabled; the confirm button takes no confirmation (not a run
    // of the shell)
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QTRY_COMPARE_WITH_TIMEOUT(stop->text(), QStringLiteral("Stop (0/0)"), timeout());
    QVERIFY(stop->isEnabled());
    QVERIFY(!confirm->isVisible());
    QVERIFY(gui->isOwnRunActive());
    QVERIFY(gui->confirmWithoutRun());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // Results exist and nothing runs: "Apply to PDF"; nothing can be written yet (the writing belongs to stage O2)
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    QVERIFY(state->setPageResult(state->getRevision(), createResult(1)));
    QTRY_COMPARE_WITH_TIMEOUT(confirm->text(), QStringLiteral("Apply to PDF"), timeout());
    QCOMPARE(gui->getConfirmIconName(), QStringLiteral("check"));
    QVERIFY(!confirm->isEnabled());
    QVERIFY(!workspace->getConfirmFacts().canApply);
    QCOMPARE(workspace->createApplyPlan().kind, pdf::PDFOCRToolPlan::Kind::None);

    // The run of the shell would get its own instance of the tool with the plan of now; the parameter names its kind
    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    QVERIFY(environment.runTool);
    QCOMPARE(environment.runTool->getId(), QStringLiteral("convert.ocr"));
    QVERIFY(workspace->isApplyPrepared());
    QCOMPARE(gui->getRunParameters().value(QStringLiteral("mode")).toString(), QStringLiteral("apply"));

    // A run, which did not start, forgets its plan; without a plan the parameter names the kind of the request
    gui->onRunRefused();
    QVERIFY(!workspace->isApplyPrepared());
    state->getSessionData<pdf::PDFOCRApplyRequest>().kind = pdf::PDFOCRToolPlan::Kind::RemoveLayer;
    QCOMPARE(gui->getRunParameters().value(QStringLiteral("mode")).toString(), QStringLiteral("remove-layer"));
    state->getSessionData<pdf::PDFOCRApplyRequest>().kind = pdf::PDFOCRToolPlan::Kind::Apply;
}

void AppToolOcrTest::settingsStoredAndLoaded()
{
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();

    // Nothing stored: the start of the settings is a valid configuration with the available engine
    pdf::PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
    QVERIFY(pdf::PDFOCREngineRegistry::getInstance()->getFactory(configuration.engineId));
    QVERIFY(configuration.validate().isEmpty());
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    QVERIFY(!repository.read(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_CONFIGURATION)));

    // The user changes a value; the workspace writes the settings into the storage of the application
    QVERIFY(configuration.pageTimeoutSeconds != 77);
    configuration.pageTimeoutSeconds = 77;
    configuration.detectBlankPages = !configuration.detectBlankPages;
    workspace->getState()->getSession()->setConfiguration(configuration);
    QVERIFY(workspace->saveSettings());
    QVERIFY(repository.read(QString::fromLatin1(pdf::PDFOCRSettings::SCOPE_TOOL), QString::fromLatin1(pdf::PDFOCRSettings::NAME_CONFIGURATION)));

    // The tool opened again starts with them. The first GUI is gone (watched by a QPointer: the allocator may give
    // the second GUI the very address of the first one, so the addresses say nothing)
    QPointer<pdf::PDFAppToolGUIOcr> firstGui(gui);
    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!firstGui);
    pdf::PDFAppDocumentTab* tab = fixture.currentDocumentTab();
    QVERIFY(tab);
    PDFDocumentToolShell* secondShell = fixture.openTool(tab, QStringLiteral("convert.ocr"));
    AppToolShellFixture::settle();
    pdf::PDFAppToolGUIOcr* secondGui = secondShell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(secondShell->getGUI()) : nullptr;
    QVERIFY(secondGui);
    const pdf::PDFOCRConfiguration& loaded = secondGui->getWorkspace()->getState()->getSession()->getConfiguration();
    QCOMPARE(loaded.pageTimeoutSeconds, 77);
    QCOMPARE(loaded.detectBlankPages, configuration.detectBlankPages);

    // A workspace that is shut down writes nothing
    secondGui->getWorkspace()->shutDown();
    QVERIFY(!secondGui->getWorkspace()->saveSettings());
}

void AppToolOcrTest::newVersionIsNewRevision()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    const quint64 revision = state->getRevision();
    const pdf::PDFOCRRevisionEnvironmentPointer environment = state->getEnvironment();
    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
    QVERIFY(revision != 0);

    // The same version of the same document again is nothing
    QVERIFY(!workspace->setDocument(document, workspace->getDocumentVersion(), QString(), pdf::PDFDocumentToolRenderContext()));
    QCOMPARE(state->getRevision(), revision);
    QVERIFY(!workspace->setDocument(pdf::PDFDocumentPointer(), 5, QString(), pdf::PDFDocumentToolRenderContext()));

    // A plan of the held revision
    const pdf::PDFOCRPlanTicket ticket = state->createPlanTicket();
    QVERIFY(state->checkPlanTicket(ticket, nullptr));

    // Another version: a NEW revision with its own environment; the old environment is untouched (a job of the old
    // revision still reads it), and the plan of the old revision is refused
    state->setPageChecked(2, false);
    QVERIFY(workspace->setDocument(document, workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QVERIFY(state->getRevision() > revision);
    QVERIFY(state->getEnvironment() != environment);
    QCOMPARE(environment->getDocument(), document.data());
    QString reason;
    QVERIFY(!state->checkPlanTicket(ticket, &reason));
    QCOMPARE(reason, pdf::PDFOCRDocumentState::getStalePlanText());

    // The choice of the user (the checked pages) is kept over the revisions; only the first one checks all
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1 }));
    QCOMPARE(gui->getPageListPart()->getModel()->rowCount(), 3);

    // After the end of the tool no document is taken
    workspace->shutDown();
    QVERIFY(!workspace->setDocument(document, workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
}

void AppToolOcrTest::tabVersionReachesTheTool()
{
    // The real way of a new version: the document of the tab changes under the open tool (the change of an assistant is
    // allowed while the tool holds no work), the shell tells the GUI of the tool and the state gets a NEW revision of
    // the new document; the list shows its pages
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    pdf::PDFAppDocument* document = tab->getDocument();
    const quint64 revision = state->getRevision();
    QCOMPARE(state->getEnvironment()->getDocument(), document->getDocument().data());
    QCOMPARE(state->getPageCount(), pdf::PDFInteger(3));
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QVERIFY(!gui->refusesOutsideChanges());

    // A document of two pages replaces the one of three
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 100));
    builder.appendPage(QRectF(0, 0, 200, 100));
    const pdf::PDFDocumentPointer changed(new pdf::PDFDocument(builder.build()));
    QVERIFY(document->commit(pdf::PDFModifiedDocument(changed, nullptr, pdf::PDFModifiedDocument::Reset), QStringLiteral("Assistant"), document->getVersion(),
                             pdf::PDFAppChangeSource::Mcp));
    AppToolShellFixture::settle();
    QVERIFY(gui);

    QVERIFY(state->getRevision() > revision);
    QCOMPARE(state->getEnvironment()->getDocument(), changed.data());
    QCOMPARE(workspace->getDocumentVersion(), document->getVersion());
    QCOMPARE(state->getPageCount(), pdf::PDFInteger(2));
    QCOMPARE(gui->getPageListPart()->getModel()->rowCount(), 2);

    // The pages the user had checked are kept, the page that is gone is dropped
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1 }));
}

// -------------------------------------------------------------------------
// Lifetime
// -------------------------------------------------------------------------

void AppToolOcrTest::toolClosedWhileJobRuns()
{
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();
    pdf::PDFOCRRuntime* runtime = workspace->getRuntime();
    QVERIFY(runtime);

    // A real job of the tool is inside of a page of the engine
    setHandler(true, true);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QSignalSpy pageSpy(job, &pdf::PDFOCRRuntimeJob::pageFinished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);

    // The tool is closed: its job is released and asked to stop by the retire of the tool, which is gone before the
    // job is (lateResultAfterRetire proves that the close waits for no worker)
    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!workspace);

    // The worker notices the stop: the page of the engine ends, the job goes from the event loop
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_left.load(), 1);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QVERIFY(runtime->isModelManagementAllowed());
    QCOMPARE(pageSpy.count(), 0);
}

void AppToolOcrTest::tabClosedWhileJobRuns()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();
    QPointer<pdf::PDFOCRRuntime> runtime = workspace->getRuntime();

    // An engine that does not notice the stop: its worker stays in the page until the gate opens
    setHandler(true, false);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    // The whole tab goes with the tool in it, while the worker is still in the engine: nothing waited for it. The
    // job is released, and it counts (the models stay protected) until its worker has ended.
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    QVERIFY(fixture.retire(tab));
    AppToolShellFixture::settle();
    QVERIFY(!tabGuard);
    QVERIFY(!gui);
    QVERIFY(!workspace);
    QCOMPARE(m_left.load(), 0);
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QVERIFY(runtime);
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);
    QVERIFY(!runtime->isModelManagementAllowed());

    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_left.load(), 1);
    QVERIFY(runtime->isModelManagementAllowed());
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
    QCOMPARE(runtime->getJobCount(), 0);
}

void AppToolOcrTest::retireHookShutsTheWorkspaceDown()
{
    // The close of the tab retires the tool at once and deletes it later. It is the hook of the retire that shuts the
    // workspace down and releases its job: both are true while the GUI and the workspace still exist, before the
    // event loop has deleted anything
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();

    setHandler(true, false);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(!workspace->isShutDown());
    QVERIFY(!job->isReleased());

    QVERIFY(fixture.retire(tab));
    QVERIFY(gui);
    QVERIFY(workspace);
    QVERIFY(workspace->isShutDown());
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QCOMPARE(m_left.load(), 0);

    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!workspace);
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_left.load(), 1);
}

void AppToolOcrTest::applicationClosedWhileJobRuns()
{
    QPointer<pdf::PDFOCRRuntime> runtime;
    QPointer<pdf::PDFOCRRuntimeJob> job;
    {
        AppToolShellFixture fixture;
        pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2);
        QVERIFY(gui);
        runtime = gui->getWorkspace()->getRuntime();
        QVERIFY(runtime);

        setHandler(true, true);
        job = startJob(gui->getWorkspace());
        QVERIFY(job);
        QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
        QCOMPARE(m_left.load(), 0);

        // The application ends with the tool open and its worker inside of the engine: the window is deleted, the
        // context closes - the runtime stops the job and JOINS its worker before the storage closes
    }
    QCOMPARE(m_left.load(), 1);
    QVERIFY(!job);
    QVERIFY(!runtime);

    // The end of the application removes no tool: the registries are those of the process
    QVERIFY(areToolsRegistered(true));
}

void AppToolOcrTest::contextCloseJoinsTheRuntime()
{
    // The close of the context of the application is the one place that waits: when close() returns, every job is
    // stopped, its worker joined and the runtime gone - together with the storage, not only when the context is
    // destroyed
    const QStringList arguments = { QStringLiteral("PDF4QT"), QStringLiteral("--portable") };
    pdf::PDFAppContext context(pdf::PDFAppCommandLine::parse(arguments, QDir::currentPath()));
    pdf::PDFDatabaseOptions options;
    options.memoryName = QStringLiteral("/pdf4qt-ocr-context-%1").arg(QCoreApplication::applicationPid());
    context.open(options);
    QVERIFY(context.getDatabase());
    QPointer<pdf::PDFOCRRuntime> runtime = context.getOcrRuntime();
    QVERIFY(runtime);

    // A job of the runtime in the middle of a page of an engine that obeys the stop (the sample page of the other
    // rows, read from the folder of the test)
    const QString filePath = AppDocumentSamples::simple(m_temporaryDirectory.path(), QStringLiteral("Context.pdf"), 1);
    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    pdf::PDFDocument loaded = reader.readFromFile(filePath);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    pdf::PDFOCRRevisionSettings settings;
    settings.document = pdf::PDFDocumentPointer(new pdf::PDFDocument(std::move(loaded)));
    const pdf::PDFOCRRevisionEnvironmentPointer environment = pdf::PDFOCRRevisionEnvironment::create(settings);
    QVERIFY(environment);

    setHandler(true, true);
    QObject interested;
    QPointer<pdf::PDFOCRRuntimeJob> job = runtime->startJob(environment, createDescription({ 0 }), &interested, nullptr);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(m_left.load(), 0);

    context.close();
    QCOMPARE(m_left.load(), 1);
    QVERIFY(!job);
    QVERIFY(!runtime);
    QVERIFY(!context.getOcrRuntime());
    QVERIFY(!context.getDatabase());
}

void AppToolOcrTest::lateResultAfterRetire()
{
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();
    QPointer<pdf::PDFOCRDocumentState> state = workspace->getState();
    pdf::PDFOCRRuntime* runtime = workspace->getRuntime();

    // An engine that does not notice the stop: its page is finished long after the tool is gone
    setHandler(true, false);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QSignalSpy pageSpy(job, &pdf::PDFOCRRuntimeJob::pageFinished);
    QSignalSpy finishedSpy(job, &pdf::PDFOCRRuntimeJob::finished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!workspace);
    QVERIFY(!state);

    // The job is still there (its worker is in the engine) and counted
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QCOMPARE(m_left.load(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 1);

    // The late result arrives: nobody is told, nothing of the tool is touched, the job goes
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_left.load(), 1);
    QCOMPARE(pageSpy.count(), 0);
    QCOMPARE(finishedSpy.count(), 0);
    QCOMPARE(runtime->getActiveRecognitionCount(), 0);
}

void AppToolOcrTest::shutDownReleasesJobsAtOnce()
{
    // The retire hook of the tool (PDFAppOcrWorkspace::shutDown): the jobs of its run are released by the hook itself,
    // not only when the event loop deletes the tool - a result that arrives in between is dropped
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();

    setHandler(true, false);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QSignalSpy pageSpy(job, &pdf::PDFOCRRuntimeJob::pageFinished);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(!job->isReleased());

    QSignalSpy changedSpy(workspace, &pdf::PDFAppOcrWorkspace::changed);
    workspace->shutDown();
    QVERIFY(workspace->isShutDown());
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QCOMPARE(m_left.load(), 0);

    // Afterwards every request is refused and nothing is emitted
    QCOMPARE(workspace->startRecognition().status, pdf::PDFOCRPartStatus::Canceled);
    QCOMPARE(workspace->createApplyPlan().kind, pdf::PDFOCRToolPlan::Kind::None);
    workspace->invalidate();
    workspace->setCurrentPage(1);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));

    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    AppToolShellFixture::settle();
    QCOMPARE(pageSpy.count(), 0);
    QCOMPARE(changedSpy.count(), 0);
}

void AppToolOcrTest::newVersionAbandonsTheRun()
{
    // ONE owner of the release of a job of the run: a new version of the document gives the run up (PDFOCRRun::abandon),
    // the run releases its own job. A run, which does not run (stage O1 starts none - the full row with a report of
    // Canceled is the row of stage O2), reports nothing.
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRRun* run = workspace->getRun();
    QSignalSpy finishedSpy(run, &pdf::PDFOCRRun::finished);

    setHandler(true, true);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(!job->isReleased());

    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();
    QVERIFY(workspace->setDocument(document, workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QVERIFY(!workspace->isShutDown());
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QVERIFY(!run->isRunning());
    QCOMPARE(finishedSpy.count(), 0);

    // The released job ends from the event loop and tells nobody
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(finishedSpy.count(), 0);
}

void AppToolOcrTest::workspaceEndOrder()
{
    // THE ORDER OF THE END of the workspace (pdfappocrworkspace.h): the run, the page pass and the arbiter go BEFORE the
    // state they hold by a plain pointer - also when the workspace is deleted with no retire hook before, and with a job
    // of the run inside of a page of the engine
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = fixture.open(AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Scan.pdf"), 1));
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    const pdf::PDFDocumentPointer document = tab->getDocument()->getDocument();

    pdf::PDFAppOcrWorkspace* workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    QVERIFY(workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext()));

    QStringList order;
    QObject context;
    QObject::connect(workspace->getRun(), &QObject::destroyed, &context, [&order]() { order.append(QStringLiteral("run")); });
    QObject::connect(workspace->getPagePass(), &QObject::destroyed, &context, [&order]() { order.append(QStringLiteral("pagePass")); });
    QObject::connect(workspace->getArbiter(), &QObject::destroyed, &context, [&order]() { order.append(QStringLiteral("arbiter")); });
    QObject::connect(workspace->getState(), &QObject::destroyed, &context, [&order]() { order.append(QStringLiteral("state")); });

    setHandler(true, true);
    QPointer<pdf::PDFOCRRuntimeJob> job = startJob(workspace);
    QVERIFY(job);
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    AppToolShellFixture::deleteNow(workspace);
    QCOMPARE(order, QStringList({ QStringLiteral("run"), QStringLiteral("pagePass"), QStringLiteral("arbiter"), QStringLiteral("state") }));

    // The job of the run that went is released; its worker notices the stop and the job goes from the event loop
    QVERIFY(job);
    QVERIFY(job->isReleased());
    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), timeout());
    QCOMPARE(m_left.load(), 1);
}

// -------------------------------------------------------------------------
// Stage O2: the whole path
// -------------------------------------------------------------------------

bool AppToolOcrTest::waitForPhase(pdf::PDFAppOcrWorkspace* workspace, PDFOCRPhase phase)
{
    QPointer<pdf::PDFAppOcrWorkspace> guard(workspace);
    return AppToolShellFixture::waitFor([guard, phase]() { return guard && guard->getState()->getPhase() == phase; }, timeout());
}

bool AppToolOcrTest::clickConfirm(PDFDocumentToolShell* shell)
{
    QPointer<QPushButton> confirm = shell ? shell->getToolbar()->getConfirmButton() : nullptr;
    if (!confirm || !AppToolShellFixture::waitFor([confirm]() { return confirm && confirm->isVisible() && confirm->isEnabled(); }, timeout()))
    {
        return false;
    }
    QTest::mouseClick(confirm.data(), Qt::LeftButton);
    return true;
}

bool AppToolOcrTest::recognize(PDFDocumentToolShell* shell, pdf::PDFAppOcrWorkspace* workspace)
{
    setHandler(false, true);
    return clickConfirm(shell) && waitForPhase(workspace, PDFOCRPhase::Result) && !workspace->getRun()->isRunning();
}

pdf::PDFAppToolResultDialog* AppToolOcrTest::applyAndWait(PDFDocumentToolShell* shell)
{
    QPointer<PDFDocumentToolShell> guard(shell);
    if (!clickConfirm(shell) || !AppToolShellFixture::waitFor([guard]() { return guard && guard->getState() == PDFDocumentToolShell::State::Deciding && guard->getResultDialog(); }, timeout()))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    return guard ? guard->getResultDialog() : nullptr;
}

void AppToolOcrTest::stopIsTheShellsButton()
{
    // Owner 2026-12-16: the Stop of a recognition is the shell's own Stop button with the count, not the confirm button
    // in another role; the confirm button and Cancel are hidden as for a running tool; Stop stops the run
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    pdf::PDFAppToolToolbar* toolbar = shell->getToolbar();

    // R11b-18: two workers - the text of frame 50 is asserted with a plural count, not with "1 workers" (the English
    // numerus comes from the translation later)
    pdf::PDFOCRConfiguration configuration = workspace->getState()->getSession()->getConfiguration();
    configuration.workerCount = 2;
    workspace->getState()->getSession()->setConfiguration(configuration);

    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Recognizing);
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // "Stop (0/3)": the count of the run, the page in the engine is not finished
    QTRY_COMPARE_WITH_TIMEOUT(toolbar->getStopButton()->text(), QStringLiteral("Stop (0/3)"), timeout());
    QVERIFY(toolbar->getStopButton()->isVisible());
    QVERIFY(toolbar->getStopButton()->isEnabled());
    QCOMPARE(toolbar->getStopButton()->accessibleName(), QStringLiteral("Stop (0/3)"));
    QVERIFY(!toolbar->getConfirmButton()->isVisible());
    QVERIFY(!toolbar->getCancelButton()->isVisible());
    QCOMPARE(toolbar->getMode(), pdf::PDFAppToolToolbar::Mode::Running);

    // Frame 50: the workers the job really uses (two in the configuration of the row)
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), QStringLiteral("Recognizing 3 pages with 2 workers · closing the tab stops the recognition"), timeout());

    // Stop: the run is asked to stop (Stopping… disabled), the page in the engine notices it, the run ends Canceled
    QTest::mouseClick(toolbar->getStopButton(), Qt::LeftButton);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Stopping);
    QTRY_COMPARE_WITH_TIMEOUT(toolbar->getStopButton()->text(), QString::fromUtf8("Stopping\xE2\x80\xA6"), timeout());
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, timeout());
    QCOMPARE(finishedSpy.at(0).at(0).value<pdf::PDFOCRRunReport>().outcome.status, pdf::PDFOCRPartStatus::Canceled);

    // The toolbar of the editing again: the confirm button and Cancel back, the Stop gone
    QTRY_COMPARE_WITH_TIMEOUT(toolbar->getMode(), pdf::PDFAppToolToolbar::Mode::Editing, timeout());
    QVERIFY(toolbar->getConfirmButton()->isVisible());
    QVERIFY(toolbar->getCancelButton()->isVisible());
    QVERIFY(!toolbar->getStopButton()->isVisible());
    QVERIFY(!gui->isOwnRunActive());
    QCOMPARE(m_entered.load(), 2);

    // K7, frame 53: the status says when the run stopped ("Stopped after 16 s")
    QVERIFY2(gui->getStatusText().startsWith(QStringLiteral("Stopped after ")) && gui->getStatusText().endsWith(QStringLiteral(" s")), qPrintable(gui->getStatusText()));
}

void AppToolOcrTest::startRefusalsAndChosenPages()
{
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);

    // R10b-13, frame 5: no language checked - the status says why the run cannot start (before a
    // change of the checked pages: the page list shows its own status after an empty selection)
    const pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    pdf::PDFOCRConfiguration noLanguage = configuration;
    noLanguage.languages.clear();
    state->getSession()->setConfiguration(noLanguage);
    QCOMPARE(gui->getStatusText(), QStringLiteral("Recognition cannot be started: no language is checked"));
    state->getSession()->setConfiguration(configuration);
    useTestEngine(workspace);
    QCOMPARE(state->getPhase(), PDFOCRPhase::Setup);

    // A refused start says the reason of the plan (it was empty for "no page", "not analyzed", "nothing to recognize")
    state->setCheckedPages({ });
    const pdf::PDFOCRPartOutcome refused = workspace->startRecognition();
    QCOMPARE(refused.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(refused.reason, QStringLiteral("No page is checked."));
    // R10a-14: the pages were given, not checked - their own refusal
    QCOMPARE(workspace->startRecognition(std::set<pdf::PDFInteger>({ 7, 9 })).reason, QStringLiteral("None of these pages is in the document."));
    QCOMPARE(workspace->startRecognition(std::set<pdf::PDFInteger>()).reason, QStringLiteral("None of these pages is in the document."));
    QCOMPARE(workspace->startRecognition(std::set<pdf::PDFInteger>({ -2, 3 })).reason, QStringLiteral("None of these pages is in the document."));

    // Chosen pages: only they are recognized, the checked pages stay as the user has them
    state->setCheckedPages({ 0 });
    setHandler(false, true);
    QVERIFY(workspace->startRecognition(std::set<pdf::PDFInteger>({ 1, 2 })).isDone());
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());
    QCOMPARE(state->getResultPages(), std::set<pdf::PDFInteger>({ 1, 2 }));
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0 }));
    QCOMPARE(m_left.load(), 2);
}

void AppToolOcrTest::keptPlanOf2000Pages()
{
    // The facts of the frame during the page pass of 2 000 pages: the plan of the checked pages is kept and each
    // delivered page is planned again alone - the planner plans O(n) pages over the pass, not all pages per batch
    // (125 batches of 16 pages would be 250 000 planned pages)
    AppToolShellFixture fixture;
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 2000; ++i)
    {
        builder.appendPage(QRectF(0, 0, 200, 100));
    }
    const pdf::PDFDocumentPointer document(new pdf::PDFDocument(builder.build()));

    pdf::PDFAppOcrWorkspace* workspace = new pdf::PDFAppOcrWorkspace(fixture.context.get(), nullptr);
    QVERIFY(workspace->setDocument(document, 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QCOMPARE(workspace->getState()->getCheckedPages().size(), size_t(2000));
    useTestEngine(workspace);

    // R10a-13: one page has its own languages (a page exception "eng, deu"): the union of the plan has a language
    // only that page adds - the kept plan compares the union as a SET and counts the pages of each language, so the
    // other pages are still planned one by one
    pdf::PDFOCRPageOverride pageOverride;
    pageOverride.languages = QStringList({ QStringLiteral("eng"), QStringLiteral("deu") });
    workspace->getState()->getSession()->setPageOverride(5, pageOverride);

    // The frame reads the facts at every change, as the GUI does. Before the pass: every page counts and the run can
    // start (frame 0: the run analyzes the pages first), the plan itself cannot start yet
    int reads = 0;
    QObject context;
    QObject::connect(workspace, &pdf::PDFAppOcrWorkspace::changed, &context, [workspace, &reads]() { workspace->getConfirmFacts(); ++reads; });
    QCOMPARE(workspace->getConfirmFacts().pagesToRecognize, 2000);
    QVERIFY(workspace->getConfirmFacts().canStart);
    QVERIFY(!workspace->getRunPlan().canStart());
    QCOMPARE(workspace->getRunPlan().unanalyzedCount, 2000);
    QCOMPARE(workspace->getPlannedPageCount(), qint64(2000));

    QVERIFY(workspace->getPagePass()->start().isDone());
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2000 && !workspace->getPagePass()->isRunning(), timeout(240000));
    AppToolShellFixture::settle();

    // Many changes were read, the planned pages stay linear
    QVERIFY2(reads >= 20, qPrintable(QString::number(reads)));
    const qint64 planned = workspace->getPlannedPageCount();
    QVERIFY2(planned <= 4 * 2000, qPrintable(QString::number(planned)));

    // The kept plan is the plan of all checked pages planned anew
    const pdf::PDFOCRRunPlan kept = workspace->createRunPlan();
    workspace->invalidate();
    const pdf::PDFOCRRunPlan fresh = workspace->createRunPlan();
    QCOMPARE(kept.recognizeCount, fresh.recognizeCount);
    QCOMPARE(kept.skipCount, fresh.skipCount);
    QCOMPARE(kept.unanalyzedCount, 0);
    QCOMPARE(fresh.unanalyzedCount, 0);
    QCOMPARE(kept.refusal, fresh.refusal);
    QCOMPARE(QSet<QString>(kept.languages.cbegin(), kept.languages.cend()), QSet<QString>({ QStringLiteral("eng"), QStringLiteral("deu") }));
    QCOMPARE(QSet<QString>(kept.languages.cbegin(), kept.languages.cend()), QSet<QString>(fresh.languages.cbegin(), fresh.languages.cend()));
    QCOMPARE(kept.pages.size(), fresh.pages.size());
    for (size_t i = 0; i < kept.pages.size(); ++i)
    {
        QCOMPARE(kept.pages[i].pageIndex, fresh.pages[i].pageIndex);
        QCOMPARE(int(kept.pages[i].outcome), int(fresh.pages[i].outcome));
        QCOMPARE(int(kept.pages[i].skipReason), int(fresh.pages[i].skipReason));
    }

    AppToolShellFixture::deleteNow(workspace);
}

void AppToolOcrTest::wholePathKeep()
{
    // Open a scan -> the list fills -> settings changed -> Recognize -> Stop in the middle -> Recognize again -> done ->
    // Apply -> the result dialog -> Keep in this tab -> the results are applied and match the new revision; a change
    // from outside is allowed again; the tool stays open
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QCOMPARE(gui->getPageListPart()->getModel()->rowCount(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(state->getPageAnalyses().size(), size_t(3), timeout());
    useTestEngine(workspace);

    // A run stopped in the middle: nothing recognized yet
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QTest::mouseClick(shell->getToolbar()->getStopButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning() && state->getActivity() == pdf::PDFOCRActivity::None, timeout());

    // Recognize again (the again button of the panel when the stopped page has kept a result, the confirm button
    // otherwise - both start the run of the checked pages): done
    setHandler(false, true);
    QVERIFY(workspace->startRecognition().isDone());
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning() && state->getActivity() == pdf::PDFOCRActivity::None, timeout());
    QCOMPARE(state->getResultPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QVERIFY(gui->refusesOutsideChanges());
    QTRY_COMPARE_WITH_TIMEOUT(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Apply to PDF"), timeout());

    // K7, frame 55: the status says how long the run took ("Recognition finished in 92 s")
    QVERIFY2(gui->getStatusText().startsWith(QStringLiteral("Recognition finished in ")), qPrintable(gui->getStatusText()));

    // Apply: the shell's run of ONE plan, the phase Applying, the result dialog with the facts of the write
    const quint64 version = tab->getDocument()->getVersion();
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QVERIFY(workspace->isApplyPrepared());
    QCOMPARE(workspace->getApplyKind(), pdf::PDFOCRToolPlan::Kind::Apply);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Applying);
    QVERIFY(gui->getPanelPart()->isApplySummaryShown());
    QVERIFY(dialog->getOption(pdf::PDFAppToolResultDialog::Choice::Keep));
    QVERIFY(dialog->getOption(pdf::PDFAppToolResultDialog::Choice::Copy));
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::Keep);
    QVERIFY(dialog->getFacts());

    // Keep in this tab: the tool stays open, the written document is the applied revision
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QVERIFY(tab->getDocument()->getVersion() > version);
    QCOMPARE(workspace->getDocumentVersion(), tab->getDocument()->getVersion());
    QCOMPARE(state->getEnvironment()->getDocument(), tab->getDocument()->getDocument().data());
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::None);
    QVERIFY(!workspace->isApplyPrepared());
    QVERIFY(!gui->getPanelPart()->isApplySummaryShown());
    for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(1), pdf::PDFInteger(2) })
    {
        QCOMPARE(state->getResultMatch(pageIndex), pdf::PDFOCRDocumentState::ResultMatch::Matching);
    }
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(!shell->refusesOutsideChanges());

    // The page pass of the applied revision finds the own layer and changes nothing of the match
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());
    AppToolShellFixture::settle();
    QVERIFY(state->getPageAnalysis(0)->hasOwnOCRLayer);
    QVERIFY(!gui->refusesOutsideChanges());
}

void AppToolOcrTest::wholePathSaveCopy()
{
    // The same path with Save as a copy: the tab keeps its document, the results stay unapplied, the tool stays open
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    const quint64 version = tab->getDocument()->getVersion();
    const quint64 revision = state->getRevision();
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->selectChoice(pdf::PDFAppToolResultDialog::Choice::Copy);
    if (QCheckBox* open = dialog->getOpenCheckBox())
    {
        open->setChecked(false);
    }
    const int tabCount = fixture.window->getDocumentTabs().size();
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();

    QVERIFY(gui);
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount);
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QCOMPARE(state->getRevision(), revision);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::None);
    QCOMPARE(state->getResultPages(), std::set<pdf::PDFInteger>({ 0, 1 }));
    QVERIFY(state->hasUnappliedResults());
    QVERIFY(gui->refusesOutsideChanges());
    QCOMPARE(state->getPhase(), PDFOCRPhase::Result);
    QDir folder(fixture.folder());
    QVERIFY(folder.entryList({ QStringLiteral("*.pdf") }, QDir::Files).size() >= 2);
}

void AppToolOcrTest::removalAfterApply()
{
    // After an apply kept in the tab, the text layer from PDF4QT is removed again: the block of the Output section, the
    // question of frame 112, the shell's run of the removal and its result dialog (frame 113)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && state->getPageAnalysis(0)->hasOwnOCRLayer && !workspace->getPagePass()->isRunning(), timeout());

    // The results are gone (as in a new session over the written document): the pages keep their layer. The
    // recognition cannot start (no language is checked) - the confirm button is disabled, the removal runs anyway
    state->getSession()->clearPageResult(0);
    state->getSession()->clearPageResult(1);
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.languages.clear();
    state->getSession()->setConfiguration(configuration);
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Setup));
    QTRY_VERIFY_WITH_TIMEOUT(!shell->getToolbar()->getConfirmButton()->isEnabled(), timeout());

    // The block: enabled while a checked page has the layer and nothing runs
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->getSection(pdf::PDFAppOcrSectionSlot::Output));
    pdf::PDFAppOcrRemoveLayerBlock* block = panel->getSection(pdf::PDFAppOcrSectionSlot::Output)->findChild<pdf::PDFAppOcrRemoveLayerBlock*>();
    QVERIFY(block);
    QVERIFY(!block->isHidden());
    QTRY_VERIFY_WITH_TIMEOUT(block->getButton()->isEnabled(), timeout());
    QCOMPARE(block->getPages(), std::vector<pdf::PDFInteger>({ 0, 1 }));
    QCOMPARE(pdf::PDFAppOcrRemoveLayerBlock::getQuestionTitle({ 5 }), QStringLiteral("Remove the text layer from PDF4QT on page 6?"));
    QCOMPARE(pdf::PDFAppOcrRemoveLayerBlock::getQuestionTitle({ 2, 7, 9 }), QStringLiteral("Remove the text layer from PDF4QT on pages 3, 8 and 10?"));

    // The question: Cancel does nothing
    QPointer<QDialog> question = block->askRemoval();
    QVERIFY(question);
    QCOMPARE(pdf::PDFAppOcrRemoveLayerBlock::getQuestionTitle(block->getPages()), QStringLiteral("Remove the text layer from PDF4QT on pages 1 and 2?"));
    QVERIFY(question->isVisible());
    question->findChild<QPushButton*>(QStringLiteral("ocrRemoveLayerCancel"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!workspace->isRemovalRequested());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // Remove Layer: the shell runs the removal, its result dialog, Keep in this tab
    const quint64 version = tab->getDocument()->getVersion();
    question = block->askRemoval();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("ocrRemoveLayerConfirm"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(shell->getState() == PDFDocumentToolShell::State::Deciding && shell->getResultDialog(), timeout());
    QCOMPARE(workspace->getApplyKind(), pdf::PDFOCRToolPlan::Kind::RemoveLayer);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Applying);
    QVERIFY(!gui->getPanelPart()->isApplySummaryShown());
    shell->getResultDialog()->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();

    // A new revision of the tab; the layer is gone, the results are not in the document any more
    QVERIFY(gui);
    QVERIFY(tab->getDocument()->getVersion() > version);
    QCOMPARE(workspace->getDocumentVersion(), tab->getDocument()->getVersion());
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::None);
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());
    QVERIFY(!state->getPageAnalysis(0)->hasOwnOCRLayer);
    QVERIFY(!state->getPageAnalysis(1)->hasOwnOCRLayer);
}

void AppToolOcrTest::declaredPdfaIsCopyOnly()
{
    // Owner 2026-12-17 (frame 93): the result of an apply into a document, which declares PDF/A, can only be saved as a
    // copy - Keep and Overwrite are not offered, the amber warning says why; the tool stays with its results
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    pdf::PDFAppDocumentTab* tab = fixture.open(writeScan(fixture.folder(), QStringLiteral("Archive.pdf"), 1, QStringLiteral("PDF/A")));
    QVERIFY(tab);
    QVERIFY(AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }));
    AppToolShellFixture::settle();
    PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    QVERIFY(shell);
    AppToolShellFixture::settle();
    QPointer<pdf::PDFAppToolGUIOcr> gui = qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI());
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(!workspace->getState()->getFacts().conformanceDeclarations.isEmpty());
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QVERIFY(!dialog->getOption(pdf::PDFAppToolResultDialog::Choice::Keep));
    QVERIFY(!dialog->getOption(pdf::PDFAppToolResultDialog::Choice::Overwrite));
    QVERIFY(dialog->getOption(pdf::PDFAppToolResultDialog::Choice::Copy));
    QCOMPARE(dialog->getSelectedChoice(), pdf::PDFAppToolResultDialog::Choice::Copy);
    QVERIFY(dialog->getSignedWarning());
    const QString declared = workspace->getState()->getFacts().conformanceDeclarations.join(QStringLiteral(", "));
    QCOMPARE(dialog->getSignedWarning()->findChild<pdf::PDFLabel*>(QStringLiteral("signedWarningTitle"))->text(), QStringLiteral("The document declares %1").arg(declared));
    QCOMPARE(dialog->getSignedWarning()->findChild<pdf::PDFAppParagraph*>(QStringLiteral("signedWarningText"))->text(),
             QStringLiteral("PDF4QT cannot keep that conformance when it adds the text layer. The copy is an ordinary PDF; the original file stays unchanged."));
    QCOMPARE(dialog->getStatusText(), QStringLiteral("The document declares %1 – only an ordinary PDF copy can be saved").arg(declared));

    // Discard result: the tool stays with its results (no close question)
    const quint64 version = tab->getDocument()->getVersion();
    dialog->getDiscardButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QVERIFY(!gui->getGenericCloseQuestion());
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::None);
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Result);
}

void AppToolOcrTest::leaveDuringRecognition()
{
    // W18: leaving the tool while a recognition runs and nothing is recognized yet asks one question; Keep Recognizing
    // keeps the tool and the run, Stop and Leave closes the tool and its run stops
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();
    useTestEngine(workspace);
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(gui->hasUnsavedWork());

    QPointer<QDialog> question = gui->askClose();
    QVERIFY(question);
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"))->text(), QStringLiteral("Keep Recognizing"));
    question->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"))->click();
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Recognizing);

    QPointer<pdf::PDFOCRRun> run = workspace->getRun();
    question = gui->askClose();
    QVERIFY(question);
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"))->text(), QStringLiteral("Stop and Leave"));
    question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!workspace);
    QTRY_COMPARE_WITH_TIMEOUT(m_left.load(), 1, timeout());
}

void AppToolOcrTest::outsideChangesInEveryPhase()
{
    // Decision A of the owner: a change from outside is refused while the tool prepares or runs a recognition, stops
    // it, writes, and while it holds results that are not applied - each phase reached by the real path
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(!gui->refusesOutsideChanges());

    // Recognizing, Stopping
    setHandler(true, false);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Recognizing);
    QVERIFY(gui->refusesOutsideChanges());
    QVERIFY(shell->refusesOutsideChanges());
    workspace->stopRecognition();
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Stopping);
    QVERIFY(gui->refusesOutsideChanges());
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());

    // Preparing: the start before its preparation returned
    m_isGateOpen = false;
    setHandler(false, true);
    QVERIFY(workspace->startRecognition().isDone());
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Preparing);
    QVERIFY(gui->refusesOutsideChanges());

    // Results not applied
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());
    QVERIFY(gui->refusesOutsideChanges());

    // Applying (the shell's run, its result dialog open)
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Applying);
    QVERIFY(gui->refusesOutsideChanges());
    QVERIFY(shell->refusesOutsideChanges());

    // Applied: free
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(!gui->refusesOutsideChanges());
}

void AppToolOcrTest::unregisteredInEveryPhase()
{
    // The tool unregistered and registered again while it recognizes, while its write waits for the decision and
    // with results: the open tool lives on and its work goes on
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    QPointer<PDFDocumentToolShell> shellGuard(shell);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);

    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(setRegistered(fixture, false));
    QVERIFY(gui && shellGuard);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Recognizing);
    QVERIFY(setRegistered(fixture, true));
    m_isGateOpen = true;
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());

    QVERIFY(setRegistered(fixture, false));
    QVERIFY(gui && shellGuard);
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QVERIFY(setRegistered(fixture, true));
    QVERIFY(dialog);
    QVERIFY(setRegistered(fixture, false));
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui && shellGuard);
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(setRegistered(fixture, true));
}

void AppToolOcrTest::zoomCommandsAndStatus()
{
    // The zoom of the application goes to the canvas of the tool; the status bar shows its zoom, the hint of the open
    // View panel and the text of the page selection
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrCanvasPart* canvas = gui->getCanvasPart();
    QVERIFY(canvas);

    using CommandState = pdf::PDFAppToolCommandState;
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::zoomIn()), CommandState::Enabled);
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::fitPage()), CommandState::Enabled);
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::actualSize()), CommandState::Enabled);
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::fitWidth()), CommandState::NeverHere);     // Not listed in Keyboard shortcuts
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::undo()), CommandState::NotHandled);
    QCOMPARE(shell->getDocumentCommandState(pdf::PDFAppCommands::zoomIn()), CommandState::Enabled);

    // Actual size: 100 %; Zoom In one step; the zoom item of the status bar is the canvas's
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::actualSize()));
    QVERIFY(!canvas->isFitPage());
    QCOMPARE(canvas->getZoom(), 1.0);
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::zoomIn()));
    QCOMPARE(canvas->getZoom(), pdf::PDFAppOcrCanvasPart::ZOOM_STEP);
    AppToolShellFixture::settle();
    QCOMPARE(gui->getOwnTabZoomText(), canvas->getZoomText());
    QCOMPARE(tab->getView()->getStatusBar()->getZoomText(), canvas->getZoomText());
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::fitPage()));
    QVERIFY(canvas->isFitPage());
    QVERIFY(!gui->handleDocumentCommand(pdf::PDFAppCommands::fitWidth()));

    // R10b-12: the commands are enabled until the bound itself. Eleven Zoom In from Actual Size are 1.2^11 = 7.43 -
    // the next one reaches 800 % (the canvas clamps the step); then Zoom In is disabled. Zoom Out likewise down to 10 %.
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::actualSize()));
    for (int i = 0; i < 11; ++i)
    {
        QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::zoomIn()));
    }
    QVERIFY(qAbs(canvas->getZoom() - std::pow(1.2, 11)) < 1e-6);
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::zoomIn()), CommandState::Enabled);
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::zoomIn()));
    QCOMPARE(canvas->getZoom(), canvas->getMaximumZoom());
    QCOMPARE(canvas->getMaximumZoom(), pdf::PDFAppOcrCanvasPart::MAXIMUM_ZOOM);
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::zoomIn()), CommandState::Disabled);
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::actualSize()));
    for (int i = 0; i < 12; ++i)
    {
        QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::zoomOut()));
    }
    QVERIFY(canvas->getZoom() > canvas->getMinimumZoom());
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::zoomOut()), CommandState::Enabled);
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::zoomOut()));
    QCOMPARE(canvas->getZoom(), canvas->getMinimumZoom());
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::zoomOut()), CommandState::Disabled);
    QVERIFY(gui->handleDocumentCommand(pdf::PDFAppCommands::fitPage()));

    // The open View panel says its keys; closed, the text of the phase is back
    const QString phaseText = gui->getStatusText();
    QToolButton* viewButton = gui->getToolbarPart()->getButton(PDFAppOcrFeature::ViewMenu);
    QVERIFY(viewButton);
    QVERIFY(shell->getToolbar()->openPanel(viewButton));
    QTRY_COMPARE_WITH_TIMEOUT(tab->getView()->getStatusBar()->getMessage(), pdf::PDFAppOcrViewMenu::getStatusHint(), timeout());
    QCOMPARE(gui->getStatusText(), pdf::PDFAppOcrViewMenu::getStatusHint());
    QVERIFY(shell->getToolbar()->getOpenPanel());
    shell->getToolbar()->getOpenPanel()->close();
    QTRY_COMPARE_WITH_TIMEOUT(tab->getView()->getStatusBar()->getMessage(), phaseText, timeout());

    // A page unchecked by hand: the text of the page selection (frame 8)
    pdf::PDFAppOcrPageSelection* selection = gui->getPageListPart()->getSelection();
    gui->getPageListPart()->getModel()->setData(gui->getPageListPart()->getModel()->index(1, 0), Qt::Unchecked, Qt::CheckStateRole);
    QTRY_VERIFY_WITH_TIMEOUT(!selection->getStatusText().isEmpty(), timeout());
    QTRY_COMPARE_WITH_TIMEOUT(tab->getView()->getStatusBar()->getMessage(), selection->getStatusText(), timeout());
}

void AppToolOcrTest::resultQueuedWhileRetired()
{
    // A page result of the run arrives while the tool is retired but not deleted yet: it reaches nothing of the tool.
    // Plain processEvents (QTRY_* and qWait deliver the deferred deletions themselves)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 1, &tab);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();
    QPointer<pdf::PDFOCRDocumentState> state = workspace->getState();
    useTestEngine(workspace);
    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);
    QSignalSpy pageSpy(workspace->getRun(), &pdf::PDFOCRRun::pageFinished);

    setHandler(true, false);
    QVERIFY(workspace->startRecognition().isDone());
    QElapsedTimer timer;
    timer.start();
    while (m_entered.load() == 0 && timer.elapsed() < timeout())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QCOMPARE(m_entered.load(), 1);

    // Retired with its tab (no question: the retire itself), the run is given up at once (its report Canceled), nothing
    // is deleted yet
    pdf::PDFDeferredDeletion::retire(tab);
    QVERIFY(gui);
    QVERIFY(workspace);
    QVERIFY(workspace->isShutDown());
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).value<pdf::PDFOCRRunReport>().outcome.status, pdf::PDFOCRPartStatus::Canceled);

    // The page leaves the engine and its result is queued; the events are delivered, the deletions are not
    m_isGateOpen = true;
    timer.restart();
    while (m_left.load() == 0 && timer.elapsed() < timeout())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    QCOMPARE(m_left.load(), 1);
    for (int i = 0; i < 50; ++i)
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 2);
    }
    QVERIFY(state);
    QVERIFY(state->getResultPages().empty());
    QCOMPARE(pageSpy.count(), 0);
    QCOMPARE(finishedSpy.count(), 1);

    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!state);
}

void AppToolOcrTest::newVersionReportsTheRunCanceled()
{
    // A new version of the document under a running recognition: the run is given up and reports Canceled, once; the
    // new revision has no result of it
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);

    setHandler(true, true);
    QVERIFY(workspace->startRecognition().isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QCOMPARE(finishedSpy.count(), 0);

    const quint64 revision = workspace->getState()->getRevision();
    QVERIFY(workspace->setDocument(tab->getDocument()->getDocument(), workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QVERIFY(workspace->getState()->getRevision() > revision);
    QCOMPARE(finishedSpy.count(), 1);
    QCOMPARE(finishedSpy.at(0).at(0).value<pdf::PDFOCRRunReport>().outcome.status, pdf::PDFOCRPartStatus::Canceled);
    QVERIFY(!workspace->getRun()->isRunning());
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::None);

    QTRY_COMPARE_WITH_TIMEOUT(m_left.load(), 1, timeout());
    AppToolShellFixture::settle();
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(workspace->getState()->getResultPages().empty());
}

void AppToolOcrTest::applyOutcomeOutlivesTheWorkspace()
{
    // ONE plan per run: the instance of the tool of the run holds the plan with its outcome; the outcome outlives the
    // workspace and the tool (the run writes into it in its own thread)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 1, &tab, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppOcrWorkspace> workspace = gui->getWorkspace();

    // A plan that writes (R10b-6: with nothing recognized the plan is refused and has no outcome)
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    const std::shared_ptr<const pdf::PDFDocumentToolOcr> tool = std::dynamic_pointer_cast<const pdf::PDFDocumentToolOcr>(environment.runTool);
    QVERIFY(tool);
    QCOMPARE(tool->getPlan().kind, pdf::PDFOCRToolPlan::Kind::Apply);
    QVERIFY(tool->getPlan().outcome);
    QCOMPARE(tool->getPlan().outcome, workspace->getApplyOutcome());
    environment = pdf::PDFAppToolRunEnvironment();

    // Retired with its tab (no question: the results are unsaved, the retire itself is the end)
    pdf::PDFDeferredDeletion::retire(tab);
    AppToolShellFixture::settle();
    QVERIFY(!gui);
    QVERIFY(!workspace);

    const pdf::PDFOCRApplyOutcomePointer& outcome = tool->getPlan().outcome;
    QVERIFY(outcome);
    outcome->setWrittenFingerprints({ { 0, QByteArrayLiteral("written") } });
    std::map<pdf::PDFInteger, QByteArray> fingerprints;
    QVERIFY(outcome->getWrittenFingerprints(&fingerprints));
    QCOMPARE(fingerprints.at(0), QByteArrayLiteral("written"));
}

pdf::PDFAppToolGUIOcr* AppToolOcrTest::openOcrOn(AppToolShellFixture& fixture, const QString& filePath, pdf::PDFAppDocumentTab** tabResult, PDFDocumentToolShell** shellResult)
{
    if (!setRegistered(fixture, true))
    {
        return nullptr;
    }

    pdf::PDFAppDocumentTab* tab = fixture.open(filePath);
    if (!tab || !AppToolShellFixture::waitFor([tab]() { return tab->getDocument() && tab->getDocument()->isReady(); }))
    {
        return nullptr;
    }
    AppToolShellFixture::settle();
    PDFDocumentToolShell* shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    AppToolShellFixture::settle();
    *tabResult = tab;
    *shellResult = shell;
    return shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
}

pdf::PDFAppPasswordDialog* AppToolOcrTest::findOwnerDialog(const pdf::PDFAppDocument* document)
{
    for (QWidget* topLevel : QApplication::topLevelWidgets())
    {
        for (pdf::PDFAppPasswordDialog* dialog : topLevel->findChildren<pdf::PDFAppPasswordDialog*>())
        {
            if (dialog->isVisible() && dialog->isDocumentMode() && dialog->getDocument() == document)
            {
                return dialog;
            }
        }
    }
    return nullptr;
}

void AppToolOcrTest::restrictedDocumentAsksOwnerPassword()
{
    // R10a-1 (owner 2026-11-08): a document opened by its user password, which does not allow changes (ISO 32000-2,
    // Table 22, bit 4). "Apply to PDF" stays enabled, the run of the shell asks for the owner password; after the
    // unlock the write is planned on the new revision (the unlocked document) and writes
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString source = writeScan(fixture.folder(), QStringLiteral("Source.pdf"), 1);
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const pdf::PDFDocument document = reader.readFromFile(source);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.ownerPassword = QStringLiteral("owner");
    settings.permissions = 0xFFFFFFFCu & ~uint32_t(pdf::PDFSecurityHandler::Permission::Modify);
    pdf::PDFSecurityHandlerPointer handler = pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings);
    bool isFirst = true;
    handler->authenticate([&isFirst](bool* ok) { *ok = isFirst; isFirst = false; return QString(); }, false);
    pdf::PDFDocumentBuilder builder(&document);
    builder.setSecurityHandler(handler);
    const QString filePath = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("Restricted.pdf"));
    pdf::PDFDocument restricted = builder.build();
    QVERIFY(AppDocumentSamples::write(restricted, filePath));

    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(!state->getFacts().canModify);
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    // The missing permission is a fact, no gate: the button is enabled
    QVERIFY(pdf::PDFOCRApplyPlanner::forecast(state, pdf::PDFOCRApplyRequest()).isModifyPermissionMissing);
    QTRY_VERIFY_WITH_TIMEOUT(shell->getToolbar()->getConfirmButton()->isEnabled(), timeout());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Apply to PDF"));

    // Apply: the owner password dialog of the shell, nothing is planned or run
    const quint64 revision = state->getRevision();
    QVERIFY(clickConfirm(shell));
    QPointer<pdf::PDFAppPasswordDialog> dialog;
    QTRY_VERIFY_WITH_TIMEOUT((dialog = findOwnerDialog(tab->getDocument())) != nullptr, timeout());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!workspace->isApplyPrepared());
    QTest::keyClicks(dialog->getPasswordField(), QStringLiteral("owner"));
    QTest::mouseClick(dialog->getUnlockButton(), Qt::LeftButton);

    // The tab holds the unlocked document: a new revision, which allows the change; the results match it
    QTRY_VERIFY_WITH_TIMEOUT(state->getRevision() > revision && state->getFacts().canModify, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 1 && !workspace->getPagePass()->isRunning(), timeout());
    QCOMPARE(state->getResultMatch(0), pdf::PDFOCRDocumentState::ResultMatch::Matching);
    QVERIFY(!pdf::PDFOCRApplyPlanner::forecast(state, pdf::PDFOCRApplyRequest()).isModifyPermissionMissing);

    // The user confirms again: the plan of the new revision writes
    const quint64 version = tab->getDocument()->getVersion();
    QPointer<pdf::PDFAppToolResultDialog> resultDialog = applyAndWait(shell);
    QVERIFY(resultDialog);
    QVERIFY(workspace->isApplyPrepared());
    resultDialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(tab->getDocument()->getVersion() > version);
    QVERIFY(!state->hasUnappliedResults());
}

void AppToolOcrTest::settingsReloadWaitsForNone()
{
    // R10a-3: ONE home of the compression and of "Keep the review data" of a write - the configuration; the settings
    // read again for a new model list never replace the configuration while something runs, they are read when the
    // activity is None again
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 1, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRSession* session = workspace->getState()->getSession();
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    pdf::PDFOCRSettings settings(&repository);

    // A stored configuration with the test engine and the lossless compression, read as the untouched one
    pdf::PDFOCRConfiguration stored = session->getConfiguration();
    stored.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    stored.languages = { QStringLiteral("eng") };
    stored.workerCount = 1;
    stored.detectBlankPages = false;
    stored.compression.mode = pdf::PDFOCRCompressionMode::Lossless;
    stored.keepReviewDataInDocument = true;
    QVERIFY(settings.saveConfiguration(stored));
    workspace->loadSettings();
    QCOMPARE(session->getConfiguration().compression.mode, pdf::PDFOCRCompressionMode::Lossless);
    QVERIFY(recognize(shell, workspace));

    // The write takes them from the configuration
    pdf::PDFOCRToolPlan plan = workspace->createApplyPlan();
    QCOMPARE(plan.kind, pdf::PDFOCRToolPlan::Kind::Apply);
    QCOMPARE(std::any_cast<pdf::PDFOCRApplyWork>(&plan.work)->compression.mode, pdf::PDFOCRCompressionMode::Lossless);
    QVERIFY(std::any_cast<pdf::PDFOCRApplyWork>(&plan.work)->keepReviewData);

    // Another value is stored (another tab); the model list arrives while a recognition runs: nothing changes now
    stored.compression.mode = pdf::PDFOCRCompressionMode::Off;
    stored.keepReviewDataInDocument = false;
    QVERIFY(settings.saveConfiguration(stored));
    setHandler(true, true);
    QVERIFY(workspace->startRecognition().isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    Q_EMIT workspace->getRuntime()->modelsRefreshed();
    AppToolShellFixture::settle();
    QCOMPARE(session->getConfiguration().compression.mode, pdf::PDFOCRCompressionMode::Lossless);
    QVERIFY(session->getConfiguration().keepReviewDataInDocument);

    // The run ends: the settings are read now
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning() && workspace->getState()->getActivity() == pdf::PDFOCRActivity::None, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(session->getConfiguration().compression.mode, pdf::PDFOCRCompressionMode::Off, timeout());
    plan = workspace->createApplyPlan();
    QCOMPARE(std::any_cast<pdf::PDFOCRApplyWork>(&plan.work)->compression.mode, pdf::PDFOCRCompressionMode::Off);
    QVERIFY(!std::any_cast<pdf::PDFOCRApplyWork>(&plan.work)->keepReviewData);
}

void AppToolOcrTest::removalKeepsResultsWritable()
{
    // R10a-5: Apply (Keep in this tab) and Remove Layer (Keep in this tab) - the results of the pages are bound to the
    // content they were recognized on again: Matching, not applied, "Apply to PDF" can write them again
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && state->getPageAnalysis(0)->hasOwnOCRLayer && !workspace->getPagePass()->isRunning(), timeout());
    QVERIFY(!state->hasUnappliedResults());

    // The removal (the answer of the question of frame 112): the shell's run, Keep in this tab
    QVERIFY(workspace->requestRemoval());
    QTRY_VERIFY_WITH_TIMEOUT(shell->getState() == PDFDocumentToolShell::State::Deciding && shell->getResultDialog(), timeout());
    QCOMPARE(workspace->getApplyKind(), pdf::PDFOCRToolPlan::Kind::RemoveLayer);
    shell->getResultDialog()->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !state->getPageAnalysis(0)->hasOwnOCRLayer && !workspace->getPagePass()->isRunning(), timeout());
    AppToolShellFixture::settle();

    for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(1) })
    {
        QCOMPARE(state->getResultMatch(pageIndex), pdf::PDFOCRDocumentState::ResultMatch::Matching);
        QCOMPARE(state->getSession()->getPage(pageIndex)->state, pdf::PDFOCRPageState::Done);
    }
    QVERIFY(state->hasUnappliedResults());
    QCOMPARE(state->getPhase(), PDFOCRPhase::Result);
    QVERIFY(workspace->getConfirmFacts().canApply);
    QTRY_VERIFY_WITH_TIMEOUT(shell->getToolbar()->getConfirmButton()->isEnabled(), timeout());
}

void AppToolOcrTest::applyRefusedWhileBusy()
{
    // R10a-17: no write is prepared while a recognition is prepared, runs or stops; a run of the shell, whose start
    // the state refuses (the tool became busy), drops the prepared plan, and the run writes nothing
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 1, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Preparing));
    QCOMPARE(workspace->prepareApply().kind, pdf::PDFOCRToolPlan::Kind::None);
    QVERIFY(!workspace->isApplyPrepared());
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));

    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    const std::shared_ptr<const pdf::PDFDocumentToolOcr> tool = std::dynamic_pointer_cast<const pdf::PDFDocumentToolOcr>(environment.runTool);
    QVERIFY(tool && tool->getPlan().kind == pdf::PDFOCRToolPlan::Kind::Apply);
    QVERIFY(workspace->isApplyPrepared());

    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Preparing));
    gui->onRunStateChanged(true);
    QVERIFY(!workspace->isApplyPrepared());
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Preparing);
    QVERIFY(tool->getPlan().outcome->isAbandoned());

    pdf::PDFDocumentToolContext context;
    pdf::PDFDocumentToolInputDocument input;
    input.document = tab->getDocument()->getDocument();
    context.documents.push_back(input);
    QVariantMap parameters;
    parameters.insert(QLatin1String(pdf::PDFDocumentToolOcr::PARAMETER_MODE), pdf::PDFDocumentToolOcr::getModeOf(pdf::PDFOCRToolPlan::Kind::Apply));
    const pdf::PDFDocumentToolResult result = tool->run(context, parameters, nullptr, nullptr);
    QCOMPARE(result.status, pdf::PDFDocumentToolResultStatus::NothingToDo);
    QVERIFY(result.documents.empty());
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
}

void AppToolOcrTest::writeProgressAndRetry()
{
    // K1. Frame 86: the write counts its pages - the Stop button and the status text say the page being written.
    // Frame 94: a page that fails is named, "Uncheck Page N and Retry" leaves it out and writes the rest
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString source = writeScan(fixture.folder(), QStringLiteral("Source.pdf"), 3);
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const pdf::PDFDocument document = reader.readFromFile(source);
    pdf::PDFDocumentBuilder builder(&document);

    // Page 2: the content of the scan and a literal string, which never ends (ISO 32000-2, 7.3.4.2) - no isolation of the
    // writer balances it, the validation of the written layer fails
    const QByteArray original = document.getDecodedStream(document.getObject(document.getCatalog()->getPage(1)->getContents()).getStream());
    const QByteArray broken = original + QByteArrayLiteral("\n(never ends");
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(broken.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(broken))));
    pdf::PDFDictionaryBuilder page;
    page.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(document.getCatalog()->getPage(1)->getPageReference(), pdf::PDFObject::createDictionary(std::move(page)));
    const QString filePath = QDir(fixture.folder()).absoluteFilePath(QStringLiteral("Broken.pdf"));
    pdf::PDFDocument brokenDocument = builder.build();
    QVERIFY(AppDocumentSamples::write(brokenDocument, filePath));

    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);

    // The results of the pages (one word each, bound to the fingerprints the pass delivers): the page with the
    // lexical error is no page a recognition gets a result of, the write is what fails here
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageFingerprints().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());
    for (pdf::PDFInteger pageIndex = 0; pageIndex < 3; ++pageIndex)
    {
        pdf::PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = pdf::PDFOCRPageState::Done;
        result.pageFingerprint = state->getPageFingerprint(pageIndex);
        result.provenance.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
        result.generation = 1;
        pdf::PDFOCRBlock block;
        block.id = result.allocateId();
        pdf::PDFOCRLine line;
        line.id = result.allocateId();
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("Hello");
        word.originalText = word.text;
        word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20, 40, 60, 20));
        word.confidence = pdf::PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
        line.words.push_back(word);
        line.updateGeometryFromWords();
        block.lines.push_back(line);
        block.updateGeometryFromLines();
        result.blocks.push_back(block);
        QVERIFY(state->setPageResult(state->getRevision(), result));
    }
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QCOMPARE(state->getResultPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));

    // The count of a write: the run counts its pages into the outcome the page reads (no run of the shell here)
    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    QVERIFY(workspace->isApplyPrepared());
    gui->onRunStateChanged(true);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Applying);

    // R10c-5: the status, the card and Stop name the same page - the page being written (frame 86: 31 in all three)
    auto cardText = [&gui]() { const pdf::PDFAppOcrResultCard* card = gui->getPanelPart()->getPhaseCard(); return card ? card->getContent().text : QString(); };
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (1/3)"));
    QCOMPARE(gui->getRunningStatusText(QString()), QStringLiteral("Writing the text layer… page 1 of 3 · Stop leaves the document unchanged"));
    QTRY_COMPARE_WITH_TIMEOUT(cardText(), QStringLiteral("Writing the text layer… page 1 of 3"), timeout());
    // The count is polled (the shell's own slot of the progress may read it before the workspace hears of it):
    // never a cached value
    workspace->getApplyOutcome()->addWrittenPage();
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (2/3)"));
    workspace->getApplyOutcome()->addWrittenPage();

    // The progress of the shell's run makes the workspace tell its change (the parts, the Stop button follow it);
    // the change of the start of the write is told first
    QCoreApplication::processEvents();
    QSignalSpy changedSpy(workspace, &pdf::PDFAppOcrWorkspace::changed);
    QCoreApplication::processEvents();
    QCOMPARE(changedSpy.count(), 0);
    Q_EMIT shell->getRunner()->runProgress(66, QString());
    QCoreApplication::processEvents();
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop (3/3)"));
    QCOMPARE(gui->getRunningStatusText(QString()), QStringLiteral("Writing the text layer… page 3 of 3 · Stop leaves the document unchanged"));
    QTRY_COMPARE_WITH_TIMEOUT(cardText(), QStringLiteral("Writing the text layer… page 3 of 3"), timeout());
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    gui->onRunRefused();
    QVERIFY(!workspace->isApplyPrepared());
    environment = pdf::PDFAppToolRunEnvironment();

    // Apply to PDF: the write fails on page 2 - frame 94
    QVERIFY(clickConfirm(shell));
    QTRY_VERIFY_WITH_TIMEOUT(gui->getApplyErrorDialog() && gui->getApplyErrorDialog()->isVisible(), timeout());
    QPointer<pdf::PDFMessageBox> errorDialog = gui->getApplyErrorDialog();
    QCOMPARE(errorDialog->findChild<pdf::PDFLabel*>(QStringLiteral("ocrApplyErrorPage"))->text(), QStringLiteral("Validation of the text layer of page 2 failed."));
    QPushButton* retry = errorDialog->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorRetry"));
    QVERIFY(retry);
    QCOMPARE(retry->text(), QStringLiteral("Uncheck Page 2 and Retry"));
    QVERIFY(errorDialog->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorClose")));
    QCOMPARE(tab->getDocument()->getVersion(), workspace->getDocumentVersion());

    // Uncheck Page 2 and Retry: the page is unchecked, the write of the rest runs - its result dialog
    const quint64 version = tab->getDocument()->getVersion();
    QTest::mouseClick(retry, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!errorDialog, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(shell->getState() == PDFDocumentToolShell::State::Deciding && shell->getResultDialog(), timeout());
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 2 }));
    shell->getResultDialog()->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(tab->getDocument()->getVersion() > version);
    QVERIFY(pdf::PDFOCRTextLayerWriter::readLayerInfo(tab->getDocument()->getDocument().data(), 0).isPresent);
    QVERIFY(!pdf::PDFOCRTextLayerWriter::readLayerInfo(tab->getDocument()->getDocument().data(), 1).isPresent);
}

void AppToolOcrTest::ctrlEnterCommitsTypedValues()
{
    // R10b-4: Ctrl+Enter (the shell's confirm, the focus stays in the field) commits what is being typed before the
    // recognition starts: the typed range is the range of the run
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);

    // A page unchecked by hand: the mode Range with its field
    pdf::PDFAppOcrPageSelection* selection = gui->getPageListPart()->getSelection();
    gui->getPageListPart()->getModel()->setData(gui->getPageListPart()->getModel()->index(1, 0), Qt::Unchecked, Qt::CheckStateRole);
    AppToolShellFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 2 }));
    QLineEdit* field = selection->getRangeField();
    QVERIFY(field && field->isVisible());

    // "2" typed, not confirmed by Enter
    field->setFocus();
    field->selectAll();
    QTest::keyClicks(field, QStringLiteral("2"));
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 2 }));

    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);
    setHandler(false, true);
    shell->confirm();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 1 }));
    QTRY_COMPARE_WITH_TIMEOUT(int(finishedSpy.count()), 1, timeout());
    QCOMPARE(state->getResultPages(), std::set<pdf::PDFInteger>({ 1 }));
    QCOMPARE(m_left.load(), 1);
}

void AppToolOcrTest::leaveTabKeepRecognizing()
{
    // R10b-8: the tab closed during a recognition - the question of the tool; Keep Recognizing keeps the tab and the run,
    // which reaches Result
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getGenericCloseQuestion() && gui->getGenericCloseQuestion()->isVisible(), timeout());
    QPushButton* keep = gui->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"));
    QCOMPARE(keep->text(), QStringLiteral("Keep Recognizing"));
    QTest::mouseClick(keep, Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(tabGuard);
    QVERIFY(gui);
    QVERIFY(workspace->getRun()->isRunning());
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Recognizing);

    m_isGateOpen = true;
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());
    QVERIFY(tabGuard);
    QCOMPARE(workspace->getState()->getResultPages(), std::set<pdf::PDFInteger>({ 0, 1 }));
}

void AppToolOcrTest::leaveTabStopAndLeave()
{
    // R10b-8: the tab closed during a recognition, Stop and Leave: the tab and the tool go, the run stops
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    QPointer<pdf::PDFOCRRuntime> runtime = gui->getWorkspace()->getRuntime();
    useTestEngine(gui->getWorkspace());
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getGenericCloseQuestion() && gui->getGenericCloseQuestion()->isVisible(), timeout());
    QPushButton* discard = gui->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"));
    QCOMPARE(discard->text(), QStringLiteral("Stop and Leave"));
    QTest::mouseClick(discard, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!tabGuard && !gui, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(m_left.load(), 1, timeout());
    QVERIFY(runtime);
    QTRY_COMPARE_WITH_TIMEOUT(runtime->getJobCount(), 0, timeout());
}

void AppToolOcrTest::leaveWindowSecondCanceled()
{
    // R10b-8 (respect every choice): the window closed with two tabs, each recognizing. The first question is answered
    // Stop and Leave, the second Keep Recognizing (the close is canceled): the first choice still applies - the first
    // tool is closed and its run stopped - the window, both tabs and the second tool with its run stay
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* firstTab = nullptr;
    PDFDocumentToolShell* firstShell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> first = openOcr(fixture, 1, &firstTab, &firstShell);
    QVERIFY(first);
    useTestEngine(first->getWorkspace());
    pdf::PDFAppDocumentTab* secondTab = nullptr;
    PDFDocumentToolShell* secondShell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> second = openOcrOn(fixture, writeScan(fixture.folder(), QStringLiteral("Second.pdf"), 1), &secondTab, &secondShell);
    QVERIFY(second);
    useTestEngine(second->getWorkspace());
    QPointer<pdf::PDFAppDocumentTab> firstGuard(firstTab);
    QPointer<pdf::PDFAppDocumentTab> secondGuard(secondTab);

    setHandler(true, true);
    QVERIFY(first->getWorkspace()->startRecognition().isDone());
    QVERIFY(second->getWorkspace()->startRecognition().isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 2, timeout());

    QVERIFY(!fixture.window->close());
    QPointer<pdf::PDFAppToolGUIOcr> asked;
    QTRY_VERIFY_WITH_TIMEOUT((first && first->getGenericCloseQuestion() && first->getGenericCloseQuestion()->isVisible() && (asked = first)) ||
                             (second && second->getGenericCloseQuestion() && second->getGenericCloseQuestion()->isVisible() && (asked = second)), timeout());
    QPointer<pdf::PDFAppToolGUIOcr> other = asked == first ? second : first;
    QTest::mouseClick(asked->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard")), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(other && other->getGenericCloseQuestion() && other->getGenericCloseQuestion()->isVisible(), timeout());
    QTest::mouseClick(other->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseKeep")), Qt::LeftButton);
    AppToolShellFixture::settle();

    QVERIFY(fixture.window->isVisible());
    QVERIFY(firstGuard);
    QVERIFY(secondGuard);
    QTRY_VERIFY_WITH_TIMEOUT(!asked, timeout());
    QVERIFY(other);
    QVERIFY(other->getWorkspace()->getRun()->isRunning());
    QTRY_COMPARE_WITH_TIMEOUT(m_left.load(), 1, timeout());
    m_isGateOpen = true;
    QVERIFY(waitForPhase(other->getWorkspace(), PDFOCRPhase::Result));
}

void AppToolOcrTest::leaveWithUnappliedResults()
{
    // R10b-8, frame 111: results not applied and not in a project - the tab closed asks; Continue Working keeps it,
    // Discard closes it
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 1, &tab, &shell);
    QVERIFY(gui);
    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    useTestEngine(gui->getWorkspace());
    QVERIFY(recognize(shell, gui->getWorkspace()));
    QVERIFY(gui->getWorkspace()->getState()->hasUnappliedResults());

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getGenericCloseQuestion() && gui->getGenericCloseQuestion()->isVisible(), timeout());
    QPushButton* keep = gui->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"));
    QCOMPARE(keep->text(), QStringLiteral("Continue Working"));
    QTest::mouseClick(keep, Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(tabGuard);
    QVERIFY(gui);
    QCOMPARE(gui->getWorkspace()->getState()->getPhase(), PDFOCRPhase::Result);

    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getGenericCloseQuestion() && gui->getGenericCloseQuestion()->isVisible(), timeout());
    QPushButton* discard = gui->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"));
    QCOMPARE(discard->text(), QStringLiteral("Discard"));
    QTest::mouseClick(discard, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!tabGuard && !gui, timeout());
}

void AppToolOcrTest::stoppingNamesThePages()
{
    // K7, frame 52: while the job finishes the pages in work after a Stop, the status names them (the engine of the
    // test does not notice the stop: the page stays in work until the gate opens)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    setHandler(true, false);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QTest::mouseClick(shell->getToolbar()->getStopButton(), Qt::LeftButton);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Stopping);
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), QStringLiteral("Stopping: page 1 is being finished"), timeout());
    m_isGateOpen = true;
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());
}

QString AppToolOcrTest::writeBrokenScan(const QString& folder, int pageCount, pdf::PDFInteger brokenPage)
{
    const QString source = writeScan(folder, QStringLiteral("Source.pdf"), pageCount);
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const pdf::PDFDocument document = reader.readFromFile(source);
    pdf::PDFDocumentBuilder builder(&document);
    const pdf::PDFPage* page = document.getCatalog()->getPage(size_t(brokenPage));
    const QByteArray original = document.getDecodedStream(document.getObject(page->getContents()).getStream());
    const QByteArray broken = original + QByteArrayLiteral("\n(never ends");
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(broken.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(broken))));
    pdf::PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(page->getPageReference(), pdf::PDFObject::createDictionary(std::move(pageUpdate)));
    const QString filePath = QDir(folder).absoluteFilePath(QStringLiteral("Broken.pdf"));
    pdf::PDFDocument brokenDocument = builder.build();
    return AppDocumentSamples::write(brokenDocument, filePath) ? filePath : QString();
}

bool AppToolOcrTest::setWordResults(pdf::PDFAppOcrWorkspace* workspace, const std::vector<pdf::PDFInteger>& pages)
{
    pdf::PDFOCRDocumentState* state = workspace->getState();
    const size_t pageCount = size_t(state->getPageCount());
    const bool isPassDone = AppToolShellFixture::waitFor([workspace, state, pageCount]() { return state->getPageFingerprints().size() == pageCount && !workspace->getPagePass()->isRunning(); });
    if (!isPassDone)
    {
        return false;
    }

    for (const pdf::PDFInteger pageIndex : pages)
    {
        pdf::PDFOCRPageResult result;
        result.pageIndex = pageIndex;
        result.state = pdf::PDFOCRPageState::Done;
        result.pageFingerprint = state->getPageFingerprint(pageIndex);
        result.provenance.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
        result.generation = 1;
        pdf::PDFOCRBlock block;
        block.id = result.allocateId();
        pdf::PDFOCRLine line;
        line.id = result.allocateId();
        pdf::PDFOCRWord word;
        word.id = result.allocateId();
        word.text = QStringLiteral("Hello");
        word.originalText = word.text;
        word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20, 40, 60, 20));
        word.confidence = pdf::PDFOCRConfidence::fromRaw(95.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
        line.words.push_back(word);
        line.updateGeometryFromWords();
        block.lines.push_back(line);
        block.updateGeometryFromLines();
        result.blocks.push_back(block);
        if (!state->setPageResult(state->getRevision(), result))
        {
            return false;
        }
    }
    return waitForPhase(workspace, PDFOCRPhase::Result);
}

pdf::PDFMessageBox* AppToolOcrTest::applyAndFail(pdf::PDFAppToolGUIOcr* gui, PDFDocumentToolShell* shell)
{
    if (!clickConfirm(shell))
    {
        return nullptr;
    }
    QPointer<pdf::PDFAppToolGUIOcr> guard(gui);
    AppToolShellFixture::waitFor([guard]() { return !guard || (guard->getApplyErrorDialog() && guard->getApplyErrorDialog()->isVisible()); });
    return guard ? guard->getApplyErrorDialog() : nullptr;
}

void AppToolOcrTest::retryOfTheOnlyCheckedPage()
{
    // R10c-2: only page 2 is checked and its write fails (frame 94). "Uncheck Page 2 and Retry": no checked page is left,
    // every page with a result is taken (frame 89) - never page 2 again: pages 1 and 3 are written, frame 94 does not
    // come back for page 2
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString filePath = writeBrokenScan(fixture.folder(), 3, 1);
    QVERIFY(!filePath.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(setWordResults(workspace, { 0, 1, 2 }));
    state->setCheckedPages({ 1 });

    QPointer<pdf::PDFMessageBox> errorDialog = applyAndFail(gui, shell);
    QVERIFY(errorDialog);
    QPushButton* retry = errorDialog->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorRetry"));
    QVERIFY(retry);
    QCOMPARE(retry->text(), QStringLiteral("Uncheck Page 2 and Retry"));
    const quint64 version = tab->getDocument()->getVersion();

    QTest::mouseClick(retry, Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!errorDialog, timeout());
    QTRY_VERIFY_WITH_TIMEOUT((shell->getState() == PDFDocumentToolShell::State::Deciding && shell->getResultDialog()) || gui->getApplyErrorDialog(), timeout());
    QVERIFY(!gui->getApplyErrorDialog());
    QVERIFY(state->getCheckedPages().empty());
    shell->getResultDialog()->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(tab->getDocument()->getVersion() > version);
    const pdf::PDFDocument* written = tab->getDocument()->getDocument().data();
    QVERIFY(pdf::PDFOCRTextLayerWriter::readLayerInfo(written, 0).isPresent);
    QVERIFY(!pdf::PDFOCRTextLayerWriter::readLayerInfo(written, 1).isPresent);
    QVERIFY(pdf::PDFOCRTextLayerWriter::readLayerInfo(written, 2).isPresent);
}

void AppToolOcrTest::retryWithNothingLeft()
{
    // R10c-2: page 2 is the only page with a result and its write fails. "Uncheck Page 2 and Retry" has nothing left to
    // write: it says so, nothing is written, frame 94 does not come back
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString filePath = writeBrokenScan(fixture.folder(), 3, 1);
    QVERIFY(!filePath.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(setWordResults(workspace, { 1 }));
    state->setCheckedPages({ 1 });

    QPointer<pdf::PDFMessageBox> errorDialog = applyAndFail(gui, shell);
    QVERIFY(errorDialog);
    const quint64 version = tab->getDocument()->getVersion();
    QTest::mouseClick(errorDialog->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorRetry")), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!errorDialog, timeout());
    const QString message = pdf::PDFAppToolGUIOcr::getRetryNothingLeftText(1);
    QCOMPARE(message, QStringLiteral("Page 2 is unchecked and left out. No other page has a result that can be written, so nothing was written."));
    QTRY_COMPARE_WITH_TIMEOUT(tab->getView()->getStatusBar()->getMessage(), message, timeout());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!shell->getResultDialog());
    QVERIFY(!gui->getApplyErrorDialog());
    QVERIFY(!workspace->isApplyPrepared());
    QCOMPARE(tab->getDocument()->getVersion(), version);
    QVERIFY(state->getCheckedPages().empty());
}

void AppToolOcrTest::retryAfterANewRevision()
{
    // R10c-2: frame 94 belongs to the revision of the failure. A new revision while it is open retires it; a click
    // already on its way unchecks no page and writes nothing
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString filePath = writeBrokenScan(fixture.folder(), 3, 1);
    QVERIFY(!filePath.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QVERIFY(setWordResults(workspace, { 0, 1, 2 }));
    state->setCheckedPages({ 0, 1, 2 });

    // The click is queued, then the revision changes before the queued retry runs
    QPointer<pdf::PDFMessageBox> errorDialog = applyAndFail(gui, shell);
    QVERIFY(errorDialog);
    const quint64 version = tab->getDocument()->getVersion();
    QPushButton* retry = errorDialog->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorRetry"));
    QVERIFY(retry);
    retry->click();
    QVERIFY(workspace->setDocument(tab->getDocument()->getDocument(), workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
    AppToolShellFixture::settle();
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!workspace->isApplyPrepared());
    QCOMPARE(tab->getDocument()->getVersion(), version);

    // The dialog open over a new revision is retired; nothing is unchecked
    errorDialog = applyAndFail(gui, shell);
    QVERIFY(errorDialog);
    QVERIFY(workspace->setDocument(tab->getDocument()->getDocument(), workspace->getDocumentVersion() + 1, QString(), pdf::PDFDocumentToolRenderContext()));
    QTRY_VERIFY_WITH_TIMEOUT(!errorDialog || !errorDialog->isVisible(), timeout());
    QVERIFY(!gui->getApplyErrorDialog());
    QCOMPARE(state->getCheckedPages(), std::set<pdf::PDFInteger>({ 0, 1, 2 }));
    QCOMPARE(tab->getDocument()->getVersion(), version);
}

void AppToolOcrTest::applyErrorDialogTexts()
{
    // R10c-8, frame 94: the box has its title and the processor's detail once (its own field of the result data) -
    // never the sentence of the title and the subtitle again, which the message of the result repeats
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    const QString detail = QStringLiteral("The content of the page 2 is not valid after writing the text layer: unbalanced q/Q operators.");
    pdf::PDFDocumentToolResult failed = pdf::PDFDocumentToolResult::createFailed(QStringLiteral("The text layer was not written; the document was not changed. ") + detail);
    failed.data.insert(QLatin1String(pdf::PDFDocumentToolOcr::DATA_FAILED_PAGE), qint64(2));
    failed.data.insert(QLatin1String(pdf::PDFDocumentToolOcr::DATA_FAILED_DETAIL), detail);
    gui->onRunNotAccepted(failed);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getApplyErrorDialog() && gui->getApplyErrorDialog()->isVisible(), timeout());
    QPointer<pdf::PDFMessageBox> dialog = gui->getApplyErrorDialog();
    QCOMPARE(dialog->findChild<pdf::PDFLabel*>(QStringLiteral("ocrApplyErrorPage"))->text(), QStringLiteral("Validation of the text layer of page 2 failed."));
    pdf::PDFLabel* reason = dialog->findChild<pdf::PDFLabel*>(QStringLiteral("ocrApplyErrorReason"));
    QVERIFY(reason);
    QCOMPARE(reason->text(), detail);
    for (const QLabel* label : dialog->findChildren<QLabel*>())
    {
        QVERIFY2(!label->text().contains(QStringLiteral("The text layer was not written;")), qPrintable(label->text()));
    }

    // Without a detail (the layer could not be read back bound to its page) the box has its title only
    pdf::PDFDocumentToolResult bare = pdf::PDFDocumentToolResult::createFailed(QStringLiteral("The text layer was not written; the document was not changed. Validation of the text layer of the page 2 failed."));
    bare.data.insert(QLatin1String(pdf::PDFDocumentToolOcr::DATA_FAILED_PAGE), qint64(2));
    gui->onRunNotAccepted(bare);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getApplyErrorDialog() && gui->getApplyErrorDialog() != dialog.data() && gui->getApplyErrorDialog()->isVisible(), timeout());
    QVERIFY(!gui->getApplyErrorDialog()->findChild<pdf::PDFLabel*>(QStringLiteral("ocrApplyErrorReason")));
    for (const QLabel* label : gui->getApplyErrorDialog()->findChildren<QLabel*>())
    {
        QVERIFY2(!label->text().contains(QStringLiteral("The text layer was not written;")), qPrintable(label->text()));
    }
    QTest::mouseClick(gui->getApplyErrorDialog()->findChild<QPushButton*>(QStringLiteral("ocrApplyErrorClose")), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(!gui->getApplyErrorDialog() || !gui->getApplyErrorDialog()->isVisible(), timeout());
}

void AppToolOcrTest::statusTextsOfTheFacts()
{
    // R10c-13: the status texts for the frames 18, 43, 44, 56, 89, 114, 115 and 117, each from the
    // fact that makes it true - first the pure texts, then the facts through the tool
    using Texts = pdf::PDFAppOcrPhaseTexts;
    pdf::PDFAppOcrConfirmFacts facts;
    facts.isEngineAvailable = true;

    pdf::PDFAppOcrConfirmFacts setup = facts;
    setup.replacedLayerPages = { 5 };
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Pages that already have text: the text layer from PDF4QT on page 6 is recognized again and replaced"));
    setup.replacedLayerPages = { 5, 7, 8 };
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Pages that already have text: the text layers from PDF4QT on pages 6, 8–9 are recognized again and replaced"));
    setup.replacedLayerPages.clear();
    setup.missingModelsProfileName = QStringLiteral("Old books");
    setup.profileName = QStringLiteral("Quality");
    setup.missingLanguageNames = QStringList({ QStringLiteral("German (Fraktur)") });
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Profile Old books loaded · its models are not installed"));
    setup.missingModelsProfileName.clear();
    setup.missingLanguageNames.clear();
    setup.otherEngineProfileName = QStringLiteral("Archive");
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Profile Archive not loaded – its OCR engine is not available"));
    setup.otherEngineProfileName.clear();
    setup.isExportOnly = true;
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Certified without permitted changes – the result can only be exported"));
    setup.isExportOnly = false;

    // The current page: frame 117 (before the end of the last run) and frame 56
    setup.hasLastRun = true;
    setup.lastRunMilliseconds = 91600;
    setup.currentPage = 9;
    setup.currentPageSkew = 1.8;
    QCOMPARE(Texts::getStatusText(setup), QStringLiteral("Page 10: skew 1.8° detected by the analysis"));
    pdf::PDFAppOcrConfirmFacts result = setup;
    result.phase = PDFOCRPhase::Result;
    result.currentPage = 8;
    result.currentPageSkew = 0.0;
    result.isCurrentPageWithoutText = true;
    QCOMPARE(Texts::getStatusText(result), QStringLiteral("Page 9: no text found · picture only"));
    result.isExportOnly = true;
    QCOMPARE(Texts::getStatusText(result), QStringLiteral("Certified without permitted changes – Export in the toolbar saves the recognized text"));
    result.isExportOnly = false;
    result.isCurrentPageWithoutText = false;
    QCOMPARE(Texts::getStatusText(result), QStringLiteral("Recognition finished in 92 s"));

    pdf::PDFAppOcrConfirmFacts applying = facts;
    applying.phase = PDFOCRPhase::Applying;
    QVERIFY(Texts::getStatusText(applying).isEmpty());
    applying.isApplyOfAllResults = true;
    QCOMPARE(Texts::getStatusText(applying), QStringLiteral("No checked page has a result – all pages with a result are written"));

    // Through the tool
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    useTestEngine(workspace);
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageFingerprints().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());

    // Frames 44 and 43: the notice of the profile of the panel
    pdf::PDFAppOcrPanelSessionData& sessionData = state->getSessionData<pdf::PDFAppOcrPanelSessionData>();
    sessionData.profileNotice = pdf::PDFAppOcrPanelSessionData::ProfileNotice::OtherEngine;
    sessionData.noticeProfileName = QStringLiteral("Archive");
    workspace->invalidate();
    QCOMPARE(workspace->getConfirmFacts().otherEngineProfileName, QStringLiteral("Archive"));
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Profile Archive not loaded – its OCR engine is not available"));
    sessionData.profileNotice = pdf::PDFAppOcrPanelSessionData::ProfileNotice::MissingModels;
    sessionData.noticeProfileName = QStringLiteral("Old books");
    workspace->invalidate();
    QCOMPARE(workspace->getConfirmFacts().missingModelsProfileName, QStringLiteral("Old books"));
    QVERIFY(workspace->getConfirmFacts().otherEngineProfileName.isEmpty());
    sessionData.profileNotice = pdf::PDFAppOcrPanelSessionData::ProfileNotice::None;
    sessionData.noticeProfileName.clear();
    workspace->invalidate();

    // Frame 18: "Replace the text layer from PDF4QT" and page 1 with the own layer by its analysis
    QVERIFY(state->getPageAnalysis(0));
    pdf::PDFOCRPageAnalysis analysis = *state->getPageAnalysis(0);
    analysis.hasOwnOCRLayer = true;
    QVERIFY(state->setPageAnalysis(state->getRevision(), 0, analysis));
    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    const pdf::PDFOCRExistingTextPolicy policy = configuration.existingTextPolicy;
    configuration.existingTextPolicy = pdf::PDFOCRExistingTextPolicy::ReplaceOwnLayer;
    state->getSession()->setConfiguration(configuration);
    workspace->invalidate();
    QCOMPARE(workspace->getConfirmFacts().replacedLayerPages, std::vector<pdf::PDFInteger>({ 0 }));
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Pages that already have text: the text layer from PDF4QT on page 1 is recognized again and replaced"));
    configuration.existingTextPolicy = policy;
    state->getSession()->setConfiguration(configuration);
    workspace->invalidate();
    QVERIFY(workspace->getConfirmFacts().replacedLayerPages.empty());

    // Frames 114 and 115: a document certified without permitted changes (ISO 32000-2, 12.8.2.2, DocMDP /P 1)
    const pdf::PDFOCRDocumentFacts plainFacts = state->getFacts();
    pdf::PDFOCRDocumentFacts certified = plainFacts;
    certified.certificationPermissions = pdf::PDFOCRApplyProcessor::CertificationPermissions::NoChanges;
    state->setRevision(state->getEnvironment(), certified);
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageFingerprints().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());
    workspace->invalidate();
    QVERIFY(workspace->getConfirmFacts().isExportOnly);
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Certified without permitted changes – the result can only be exported"));
    QVERIFY(setWordResults(workspace, { 1 }));
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Certified without permitted changes – Export in the toolbar saves the recognized text"));

    // Frame 56: page 1 is not empty and its result found no text; frame 117: page 2 has a skew of its recognition
    state->setRevision(state->getEnvironment(), plainFacts);
    QVERIFY(setWordResults(workspace, { }));
    QTRY_VERIFY_WITH_TIMEOUT(state->getResultMatch(1) == pdf::PDFOCRDocumentState::ResultMatch::Matching, timeout());
    pdf::PDFOCRPageResult noText;
    noText.pageIndex = 0;
    noText.state = pdf::PDFOCRPageState::NoText;
    noText.pageFingerprint = state->getPageFingerprint(0);
    noText.provenance.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    noText.generation = 1;
    QVERIFY(state->setPageResult(state->getRevision(), noText));
    workspace->setCurrentPage(0);
    QTRY_COMPARE_WITH_TIMEOUT(state->getPhase(), PDFOCRPhase::Result, timeout());
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Page 1: no text found · picture only"));
    pdf::PDFOCRPageResult skewed = *state->getSession()->getPage(1);
    pdf::PDFOCROrientation orientation;
    orientation.deskewAngle = -1.8;
    orientation.deskewConfidence = 0.9;
    skewed.orientation = orientation;
    QVERIFY(state->setPageResult(state->getRevision(), skewed));
    workspace->setCurrentPage(1);
    QCOMPARE(workspace->getConfirmFacts().currentPage, pdf::PDFInteger(1));
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Page 2: skew 1.8° detected by the analysis"));

    // Another current page alone changes the status (the facts follow the page, nothing else changed)
    workspace->setCurrentPage(0);
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("Page 1: no text found · picture only"));
    workspace->setCurrentPage(2);
    QCOMPARE(workspace->getConfirmFacts().currentPage, pdf::PDFInteger(2));
    QVERIFY(!workspace->getConfirmFacts().isCurrentPageWithoutText);
    QCOMPARE(workspace->getConfirmFacts().currentPageSkew, 0.0);

    // Frame 89: page 3 checked without a result - the write takes every page with a result
    state->setCheckedPages({ 2 });
    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    QVERIFY(workspace->isApplyPrepared());
    gui->onRunStateChanged(true);
    QCOMPARE(state->getActivity(), pdf::PDFOCRActivity::Applying);
    QVERIFY(workspace->getConfirmFacts().isApplyOfAllResults);
    QCOMPARE(Texts::getStatusText(workspace->getConfirmFacts()), QStringLiteral("No checked page has a result – all pages with a result are written"));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    gui->onRunRefused();
    QVERIFY(!workspace->isApplyPrepared());
}

QString AppToolOcrTest::writeRestrictedScan(const QString& folder, pdf::PDFSecurityHandler::Permission denied)
{
    const QString source = writeScan(folder, QStringLiteral("Source.pdf"), 1);
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const pdf::PDFDocument document = reader.readFromFile(source);
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.ownerPassword = QStringLiteral("owner");
    settings.permissions = 0xFFFFFFFCu & ~uint32_t(denied);
    pdf::PDFSecurityHandlerPointer handler = pdf::PDFSecurityHandlerFactory::createSecurityHandler(settings);
    bool isFirst = true;
    handler->authenticate([&isFirst](bool* ok) { *ok = isFirst; isFirst = false; return QString(); }, false);
    pdf::PDFDocumentBuilder builder(&document);
    builder.setSecurityHandler(handler);
    const QString filePath = QDir(folder).absoluteFilePath(QStringLiteral("Restricted.pdf"));
    pdf::PDFDocument restricted = builder.build();
    return AppDocumentSamples::write(restricted, filePath) ? filePath : QString();
}

void AppToolOcrTest::removalOnRestrictedDocument()
{
    // R10c-12: Remove Text Layer confirmed on a document, which does not allow changes. The shell asks for the owner
    // password; the removal is not kept until the unlock (no hook of the shell tells the answer) - the request is dropped
    // and the message says to choose Remove Text Layer again, so the confirm button saying Apply to PDF after the unlock
    // is no surprise
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString filePath = writeRestrictedScan(fixture.folder());
    QVERIFY(!filePath.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(!state->getFacts().canModify);
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    QVERIFY(workspace->requestRemoval());
    QPointer<pdf::PDFAppPasswordDialog> dialog;
    QTRY_VERIFY_WITH_TIMEOUT((dialog = findOwnerDialog(tab->getDocument())) != nullptr, timeout());
    QVERIFY(!workspace->isRemovalRequested());
    QVERIFY(!workspace->isApplyPrepared());
    QCOMPARE(pdf::PDFAppToolGUIOcr::getRemovalAfterUnlockText(), QStringLiteral("The text layer was not removed. After the document is unlocked, choose Remove Text Layer again."));
    QTRY_COMPARE_WITH_TIMEOUT(tab->getView()->getStatusBar()->getMessage(), pdf::PDFAppToolGUIOcr::getRemovalAfterUnlockText(), timeout());

    // After the unlock the confirm button is the apply again; nothing was removed or written
    const quint64 version = tab->getDocument()->getVersion();
    QTest::keyClicks(dialog->getPasswordField(), QStringLiteral("owner"));
    QTest::mouseClick(dialog->getUnlockButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(state->getFacts().canModify, timeout());
    QTRY_COMPARE_WITH_TIMEOUT(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Apply to PDF"), timeout());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!workspace->isRemovalRequested());
    QVERIFY(tab->getDocument()->getVersion() >= version);
    QVERIFY(!pdf::PDFOCRTextLayerWriter::readLayerInfo(tab->getDocument()->getDocument().data(), 0).isPresent);
}

// -------------------------------------------------------------------------
// Stage O3 (WIRE): the review connected
// -------------------------------------------------------------------------

int AppToolOcrTest::countWords(const pdf::PDFOCRDocumentState* state)
{
    int words = 0;
    for (const pdf::PDFInteger pageIndex : state->getResultPages())
    {
        const pdf::PDFOCRPageResult* result = state->getSession()->getPage(pageIndex);
        words += result ? int(result->getWords().size()) : 0;
    }
    return words;
}

void AppToolOcrTest::reviewWiring()
{
    // A1, A2: the four parts of the wave are registered by the one list of the tool, the tabs Review and Find are built
    // (disabled with the reason before the first result, frame 1); "Review N Words" of the result card shows the tab
    // Review with the first word to review of the current page as the word of the cursor
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(!panel->getTabRow()->isTabEnabled(pdf::PDFAppOcrPanelPart::TabReview));
    QCOMPARE(panel->getTabRow()->getTabButton(pdf::PDFAppOcrPanelPart::TabFind)->toolTip(), QString::fromUtf8("Find \xE2\x80\x93 available after the recognition"));

    // The parts: the review and the find page are filled, the canvas has its words, the workspace its rerun
    QVERIFY(panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME)));
    QVERIFY(pdf::PDFAppOcrFindContribution::getPart(panel->getTabPage(pdf::PDFAppOcrPanelPart::TabFind)));
    QVERIFY(pdf::PDFAppOcrCanvasWords::get(workspace));
    QVERIFY(workspace->findChild<pdf::PDFAppOcrRerunPart*>(QLatin1String(pdf::PDFAppOcrRerunPart::OBJECT_NAME)));

    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    QTRY_VERIFY_WITH_TIMEOUT(panel->getTabRow()->isTabEnabled(pdf::PDFAppOcrPanelPart::TabReview), timeout());
    QVERIFY(panel->getTabRow()->isTabEnabled(pdf::PDFAppOcrPanelPart::TabFind));

    // The card: "Review 3 Words" - the word of each of the three pages (the line of the handler is one word), none has a
    // score
    pdf::PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    QCOMPARE(countWords(workspace->getState()), 3);
    QTRY_VERIFY_WITH_TIMEOUT(panel->getPhaseCard() && panel->getPhaseCard()->getReviewButton(), timeout());
    QPushButton* reviewButton = panel->getPhaseCard()->getReviewButton();
    QCOMPARE(reviewButton->text(), QStringLiteral("Review 3 Words"));
    QVERIFY(reviewButton->isVisible());

    // From the page the canvas shows (page 2): its first word to review
    workspace->setCurrentPage(1);
    QVERIFY(!cursor->hasCurrentWord());
    QTest::mouseClick(reviewButton, Qt::LeftButton);
    AppToolShellFixture::settle();
    QCOMPARE(panel->getCurrentTab(), int(pdf::PDFAppOcrPanelPart::TabReview));
    QVERIFY(cursor->hasCurrentWord());
    QCOMPARE(cursor->getCurrentWord().pageIndex, pdf::PDFInteger(1));
    const pdf::PDFOCRPageResult* result = workspace->getState()->getSession()->getPage(1);
    QCOMPARE(cursor->getCurrentWord().wordId, result->getWords().front()->id);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
}

void AppToolOcrTest::toReviewNumbersOfTheCursor()
{
    // A3: a word "to review" is not reviewed yet AND requires a review - a corrected word is decided (frame 59: "196
    // words · 11 to review · 1 corrected"). The result card, its button, the rows and the chip of the page list and
    // "What will be written" count by that rule.
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    pdf::PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    QTRY_VERIFY_WITH_TIMEOUT(panel->getPhaseCard() && panel->getPhaseCard()->getReviewButton(), timeout());

    // The word of page 1 corrected (one undo step): 2 words to review, the corrected one is not
    const pdf::PDFOCRSession* session = workspace->getState()->getSession();
    const int firstId = session->getPage(0)->getWords().front()->id;
    QVERIFY(cursor->setCurrentWord(0, firstId));
    QVERIFY(cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone());
    QCOMPARE(session->getPage(0)->findWord(firstId)->reviewState, pdf::PDFOCRReviewState::Modified);
    QTRY_COMPARE_WITH_TIMEOUT(panel->getPhaseCard()->getReviewButton()->text(), QStringLiteral("Review 2 Words"), timeout());
    pdf::PDFTileRow* reviewRow = nullptr;
    for (pdf::PDFTileRow* row : panel->getPhaseCard()->getRows())
    {
        reviewRow = row->objectName() == QStringLiteral("ocrResultReview") ? row : reviewRow;
    }
    QVERIFY(reviewRow);
    QCOMPARE(reviewRow->getTitle(), QStringLiteral("2 words to review"));

    // The row of page 1: "1 word · corrected" (no word to review left on it); the chip: pages 2 and 3
    pdf::PDFAppOcrPageListPart* pageList = gui->getPageListPart();
    using Filter = pdf::PDFAppOcrPageSelectionData::ListFilter;
    QTRY_COMPARE_WITH_TIMEOUT(pageList->getModel()->getChipPages(Filter::ToReview), std::vector<pdf::PDFInteger>({ 1, 2 }), timeout());
    const pdf::PDFAppOcrPageRow row = pageList->getModel()->data(pageList->getModel()->index(0, 0), pdf::PDFAppOcrPageListModel::RowRole).value<pdf::PDFAppOcrPageRow>();
    QCOMPARE(row.detail, QStringLiteral("1 word · corrected"));
    const pdf::PDFAppOcrPageRow otherRow = pageList->getModel()->data(pageList->getModel()->index(1, 0), pdf::PDFAppOcrPageListModel::RowRole).value<pdf::PDFAppOcrPageRow>();
    QCOMPARE(otherRow.detail, QStringLiteral("1 word · 1 to review"));

    // The word of page 2 confirmed: the chip and Check Pages > Pages with words to review leave it out too
    QVERIFY(cursor->setCurrentWord(1, session->getPage(1)->getWords().front()->id));
    QVERIFY(cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QString()).outcome.isDone());
    QTRY_COMPARE_WITH_TIMEOUT(pageList->getModel()->getChipPages(Filter::ToReview), std::vector<pdf::PDFInteger>({ 2 }), timeout());
    pageList->getSelection()->applyChoice(pdf::PDFAppOcrPageSelection::Choice::ToReview);
    AppToolShellFixture::settle();
    QCOMPARE(workspace->getState()->getCheckedPages(), std::set<pdf::PDFInteger>({ 2 }));

    // "What will be written" of the pages to write (page 3, the checked one): 1 word not reviewed yet
    QTRY_COMPARE_WITH_TIMEOUT(panel->getPhaseCard()->getReviewButton()->text(), QStringLiteral("Review 1 Word"), timeout());
    panel->setApplySummaryShown(true);
    AppToolShellFixture::settle();
    bool hasNotReviewedRow = false;
    for (pdf::PDFTileRow* summaryRow : panel->getPhaseCard()->getRows())
    {
        if (summaryRow->objectName() == QStringLiteral("ocrApplyNotReviewed"))
        {
            hasNotReviewedRow = true;
            QCOMPARE(summaryRow->getTitle(), QStringLiteral("1 word not reviewed yet"));
        }
    }
    QVERIFY(hasNotReviewedRow);
    panel->setApplySummaryShown(false);
}

void AppToolOcrTest::undoRedoOfTheSession()
{
    // A4: Undo and Redo of the application act on the history of the session (the own undo target of the tool), the
    // enabled state is the guard of PDFOCRReviewEdits; a refused press shows its reason
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFAppToolUndoTarget* target = shell->getUndoTarget();
    QVERIFY(target);
    QCOMPARE(target, gui->getUndoTarget());
    QVERIFY(!target->canUndo());
    QVERIFY(!target->canRedo());

    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFOCRSession* session = workspace->getState()->getSession();
    const int wordId = session->getPage(0)->getWords().front()->id;
    const QString original = session->getPage(0)->findWord(wordId)->text;
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, wordId));
    QSignalSpy stateSpy(target, &pdf::PDFAppToolUndoTarget::undoStateChanged);
    QVERIFY(workspace->getReviewCursor()->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone());
    QTRY_VERIFY_WITH_TIMEOUT(target->canUndo(), timeout());
    QVERIFY(!stateSpy.isEmpty());
    QCOMPARE(target->getUndoText(), session->getUndoText());

    // Undo: the recognized text again; Redo: the correction again
    target->undo();
    AppToolShellFixture::settle();
    QCOMPARE(session->getPage(0)->findWord(wordId)->text, original);
    QVERIFY(target->canRedo());
    target->redo();
    AppToolShellFixture::settle();
    QCOMPARE(session->getPage(0)->findWord(wordId)->text, QStringLiteral("corrected"));

    // The page of the step in work: disabled, and a press is refused with the reason of the guard (shown)
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 0 }));
    QVERIFY(!target->canUndo());
    const QString reason = pdf::PDFOCRReviewEdits(state).getUndoGuard().reason;
    QVERIFY(!reason.isEmpty());
    target->undo();
    QCOMPARE(static_cast<pdf::PDFAppOcrUndoTarget*>(target)->getLastRefusal(), reason);
    QCOMPARE(session->getPage(0)->findWord(wordId)->text, QStringLiteral("corrected"));
    QVERIFY(state->removePageInWork(state->getRevision(), 0));
    QVERIFY(target->canUndo());
}

void AppToolOcrTest::leaveAfterACorrection()
{
    // A5: the results written into the document (Keep in this tab) are applied; a correction after it makes them
    // unapplied again, and leaving the tab asks again (frame 111)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 1, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppToolResultDialog* dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QTest::mouseClick(dialog->getConfirmButton(), Qt::LeftButton);
    QTRY_VERIFY_WITH_TIMEOUT(shell->getState() == PDFDocumentToolShell::State::Editing && workspace->getState()->getActivity() == pdf::PDFOCRActivity::None, timeout());
    QVERIFY(!workspace->getState()->hasUnappliedResults());
    QVERIFY(!gui->refusesOutsideChanges());

    const int wordId = workspace->getState()->getSession()->getPage(0)->getWords().front()->id;
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, wordId));
    QVERIFY(workspace->getReviewCursor()->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone());
    QVERIFY(workspace->getState()->hasUnappliedResults());
    QVERIFY(gui->hasUnsavedWork());
    QCOMPARE(gui->getCloseQuestion().title, QStringLiteral("The OCR results and corrections are not saved"));

    QPointer<pdf::PDFAppDocumentTab> tabGuard(tab);
    QCOMPARE(fixture.window->requestCloseTab(tab), pdf::PDFAppLeaveResult::Pending);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getGenericCloseQuestion() && gui->getGenericCloseQuestion()->isVisible(), timeout());
    QTest::mouseClick(gui->getGenericCloseQuestion()->findChild<QPushButton*>(QStringLiteral("toolCloseKeep")), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(tabGuard);
    QVERIFY(gui);
}

void AppToolOcrTest::rerunIsTheWorkOfTheTool()
{
    // A8: a rerun of a word sets the activity Recognizing without a run of pages: the Stop of the tool without a count
    // stops it, the status is the text of the rerun, the tab Settings keeps the card of the results
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QTRY_VERIFY_WITH_TIMEOUT(panel->getPhaseCard() && panel->getPhaseCard()->getContent().id == QStringLiteral("result"), timeout());

    setHandler(true, true);
    m_entered = 0;
    const int wordId = workspace->getState()->getSession()->getPage(0)->getWords().front()->id;
    pdf::PDFAppOcrRerunPart* rerunPart = pdf::PDFAppOcrRerunPart::get(workspace);
    QVERIFY(rerunPart->startRerun(pdf::PDFOCRRerunTarget{ pdf::PDFOCRRerunTarget::Kind::Word, 0, wordId }).isDone());
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
    QVERIFY(workspace->getRerun()->isRunning());
    QVERIFY(!workspace->getRun()->isRunning());
    QVERIFY(workspace->isRerunActive());
    QVERIFY(gui->isOwnRunActive());
    QCOMPARE(gui->getStopText(), QStringLiteral("Stop"));
    QVERIFY(gui->isStopEnabled());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Page 1: recognizing the selected area again"));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getShownPhase(), PDFOCRPhase::Result);
    QCOMPARE(panel->getPhaseCard()->getContent().id, QStringLiteral("result"));
    QVERIFY(!panel->getAgainButton()->isEnabled());

    // The Stop of the tool stops the rerun (not the run): Stopping at once, the page in the engine notices it
    gui->stopOwnRun();
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Stopping);
    QCOMPARE(gui->getStopText(), QString::fromUtf8("Stopping\xE2\x80\xA6"));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRerun()->isRunning(), timeout());
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getState()->getActivity(), pdf::PDFOCRActivity::None, timeout());
    m_isGateOpen = true;
    QVERIFY(!gui->isOwnRunActive());
}

void AppToolOcrTest::correctedPagesCompared()
{
    // A8, frames 47 and 80: Recognize Again with a corrected page asks; Cancel starts nothing, Recognize and Compare runs
    // with the policy Compare and the page is compared after the run (the dialog of the rerun part)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    const int wordId = workspace->getState()->getSession()->getPage(0)->getWords().front()->id;
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, wordId));
    QVERIFY(workspace->getReviewCursor()->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone());
    AppToolShellFixture::settle();

    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QTRY_VERIFY_WITH_TIMEOUT(panel->getAgainButton()->isEnabled(), timeout());
    QTest::mouseClick(panel->getAgainButton(), Qt::LeftButton);
    pdf::PDFAppOcrCorrectionsDialog* question = qobject_cast<pdf::PDFAppOcrCorrectionsDialog*>(panel->getCorrectionsDialog());
    QVERIFY(question);
    QCOMPARE(pdf::PDFAppOcrCorrectionsDialog::getCorrectedPages(workspace->getRunPlan()), std::vector<pdf::PDFInteger>({ 0 }));
    QTest::mouseClick(question->getCancelButton(), Qt::LeftButton);
    AppToolShellFixture::settle();
    QVERIFY(!panel->getCorrectionsDialog());
    QVERIFY(!workspace->getRun()->isRunning());
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Result);

    // Recognize and Compare: the run, then the comparison of page 1 (frame 80, "Page 1 of 1")
    QTest::mouseClick(panel->getAgainButton(), Qt::LeftButton);
    question = qobject_cast<pdf::PDFAppOcrCorrectionsDialog*>(panel->getCorrectionsDialog());
    QVERIFY(question);
    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);
    QTest::mouseClick(question->getCompareButton(), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, timeout());
    pdf::PDFAppOcrRerunPart* rerunPart = pdf::PDFAppOcrRerunPart::get(workspace);
    QTRY_VERIFY_WITH_TIMEOUT(qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(rerunPart->getDialog()), timeout());
    QVERIFY(rerunPart->isComparing());
    QCOMPARE(rerunPart->getCompareTotal(), 1);

    // Keep Current: the correction stays, the comparison ends
    QSignalSpy compareSpy(rerunPart, &pdf::PDFAppOcrRerunPart::compareFinished);
    QTest::mouseClick(qobject_cast<pdf::PDFAppOcrRerunCompareDialog*>(rerunPart->getDialog())->getKeepButton(), Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(compareSpy.count(), 1, timeout());
    QCOMPARE(workspace->getState()->getSession()->getPage(0)->findWord(wordId)->text, QStringLiteral("corrected"));
}

void AppToolOcrTest::moreInPanelAndFind()
{
    // A8 "More in Panel" of the popup at a word shows the tab Review; A9 Find of the application (Ctrl+F) shows the tab
    // Find with its field focused - disabled before the first result (the tab is) - and the status says the shortcut
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::find()), pdf::PDFAppToolCommandState::Disabled);
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QTRY_COMPARE_WITH_TIMEOUT(gui->getDocumentCommandState(pdf::PDFAppCommands::find()), pdf::PDFAppToolCommandState::Enabled, timeout());

    // More in Panel
    const int wordId = workspace->getState()->getSession()->getPage(0)->getWords().front()->id;
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, wordId));
    AppToolShellFixture::settle();
    pdf::PDFAppOcrCanvasWords* words = pdf::PDFAppOcrCanvasWords::get(workspace);
    QVERIFY(words->openPopup());
    QCOMPARE(panel->getCurrentTab(), int(pdf::PDFAppOcrPanelPart::TabSettings));
    words->requestPanel();
    AppToolShellFixture::settle();
    QCOMPARE(panel->getCurrentTab(), int(pdf::PDFAppOcrPanelPart::TabReview));
    QCOMPARE(workspace->getReviewCursor()->getCurrentWord().wordId, wordId);

    // Ctrl+F
    QVERIFY(shell->handleDocumentCommand(pdf::PDFAppCommands::find()));
    AppToolShellFixture::settle();
    QCOMPARE(panel->getCurrentTab(), int(pdf::PDFAppOcrPanelPart::TabFind));
    pdf::PDFAppOcrFindPart* findPart = pdf::PDFAppOcrFindContribution::getPart(panel->getTabPage(pdf::PDFAppOcrPanelPart::TabFind));
    QVERIFY(findPart->getFindField()->hasFocus());

    // Frame 83: the status of Find after the shortcut (FIND: "Found “…” on page 1"), told on statusChanged of the part
    QSignalSpy statusSpy(gui, &pdf::PDFDocumentToolGUI::statusTextChanged);
    QTest::keyClicks(findPart->getFindField(), QStringLiteral("line"));
    statusSpy.clear();
    QVERIFY(findPart->findNext());
    AppToolShellFixture::settle();
    QVERIFY(!statusSpy.isEmpty());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Ctrl+F · ") + findPart->getStatusText());
    QVERIFY(findPart->getStatusText().startsWith(QString::fromUtf8("Found \xE2\x80\x9Cline\xE2\x80\x9D")));

    // The status names the key the user has set, at once; without a key only what was found
    statusSpy.clear();
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::find(), QStringLiteral("Ctrl+Alt+J")).isError());
    AppToolShellFixture::settle();
    QVERIFY(!statusSpy.isEmpty());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Ctrl+Alt+J · ") + findPart->getStatusText());
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::find(), QString()).isError());
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), findPart->getStatusText());
}

void AppToolOcrTest::reviewStatusTexts()
{
    // The status texts of the review (frames 59, 60, 63, 64, 65, 82)
    QCOMPARE(pdf::PDFAppToolGUIOcr::getReviewTabStatusText(), QStringLiteral("Review: Enter confirms and moves to the next word to review"));
    QCOMPARE(pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText(),
             QStringLiteral("Enter Confirm and Next · Shift+Enter Previous · Ctrl+Right Skip · Ctrl+Delete Not Text · F2 Text · Alt+M More · Esc back to the tree"));
    QCOMPARE(pdf::PDFAppToolGUIOcr::getWordSelectedStatusText(QStringLiteral("deve1oped"), QStringLiteral("61/100")),
             QString::fromUtf8("Word \xE2\x80\x9C" "deve1oped\xE2\x80\x9D selected · 61/100 · Enter confirms and moves to the next word to review"));
    QCOMPARE(pdf::PDFAppToolGUIOcr::getCorrectedStatusText(QStringLiteral("deve1oped")), QString::fromUtf8("Undo: Correct word \xE2\x80\x9C" "deve1oped\xE2\x80\x9D"));
    QCOMPARE(pdf::PDFAppToolGUIOcr::getPopupStatusText(), QStringLiteral("Enter Confirm and Next · Shift+Enter Previous · Ctrl+Right Skip · Ctrl+Delete Not Text · Esc Close"));
    QCOMPARE(pdf::PDFAppToolGUIOcr::getReviewFinishedStatusText(128), QStringLiteral("Review finished: 128 words reviewed"));

    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    pdf::PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    cursor->clearCurrentWord();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getReviewTabStatusText());

    // A word: its text and its confidence (no score: "unknown confidence")
    const std::vector<const pdf::PDFOCRWord*> pageWords = workspace->getState()->getSession()->getPage(0)->getWords();
    const QString firstText = pageWords.front()->text;
    QVERIFY(cursor->setCurrentWord(0, pageWords.front()->id));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getWordSelectedStatusText(firstText, QStringLiteral("unknown confidence")));

    // The field Text focused (frame 60)
    pdf::PDFAppOcrReviewPart* part = panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME));
    fixture.window->activateWindow();
    part->focusTextField();
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText(), timeout());
    gui->getCanvasPart()->getCanvasView()->setFocus();
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getWordSelectedStatusText(firstText, QStringLiteral("unknown confidence")), timeout());

    // The popup at the word (frame 65)
    pdf::PDFAppOcrCanvasWords* words = pdf::PDFAppOcrCanvasWords::get(workspace);
    QVERIFY(words->openPopup());
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getPopupStatusText(), timeout());
    words->closePopup();
    AppToolShellFixture::settle();

    // A corrected word, whose step Undo takes back (frame 64)
    QVERIFY(cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QStringLiteral("corrected")).outcome.isDone());
    QVERIFY(cursor->setCurrentWord(0, pageWords.front()->id));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getCorrectedStatusText(firstText));

    // The last word (page 2) confirmed: the review is complete, two words decided (frame 82)
    QVERIFY(cursor->setCurrentWord(1, workspace->getState()->getSession()->getPage(1)->getWords().front()->id));
    QVERIFY(cursor->execute(pdf::PDFOCRReviewCommand::ConfirmAndNext, QString()).outcome.isDone());
    AppToolShellFixture::settle();
    QVERIFY(cursor->isReviewComplete());
    QCOMPARE(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getReviewFinishedStatusText(2));
}

void AppToolOcrTest::pageProgressOfFrame50()
{
    // A7, frame 50: the row of a page in work says its percent ("Picture only · Recognition 12 %"); the workspace tells
    // a new poll once (the rows of the pages in work are drawn again), the status names the workers
    pdf::PDFAppOcrPageRowInput input;
    input.facts.pageIndex = 8;
    input.facts.isAnalyzed = true;
    input.facts.contentClass = pdf::PDFOCRPageContentClass::Image;
    input.activity = pdf::PDFOCRActivity::Recognizing;
    input.isInWork = true;
    input.hasResults = true;
    const QString classText = pdf::PDFAppOcrPageTexts::getClassText(input.facts);
    input.recognitionPercent = 12;
    const QString expected = classText.isEmpty() ? QStringLiteral("Recognition 12 %") : classText + QStringLiteral(" · Recognition 12 %");
    QCOMPARE(pdf::PDFAppOcrPageTexts::createRow(input).detail, expected);
    input.recognitionPercent = -1;
    QCOMPARE(pdf::PDFAppOcrPageTexts::createRow(input).detail, classText);
    input.activity = pdf::PDFOCRActivity::Stopping;
    input.recognitionPercent = 12;
    QVERIFY(!pdf::PDFAppOcrPageTexts::createRow(input).detail.contains(QStringLiteral("Recognition")));

    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QSignalSpy progressSpy(workspace, &pdf::PDFAppOcrWorkspace::runProgressChanged);
    pdf::PDFOCRRunProgress progress;
    progress.workerCount = 3;
    progress.activePages = { { 1, 61 } };
    workspace->notifyRunProgress(progress);
    QCOMPARE(progressSpy.count(), 1);
    QCOMPARE(workspace->getPageRecognitionPercent(1), 61);
    QCOMPARE(workspace->getPageRecognitionPercent(0), -1);
    workspace->notifyRunProgress(progress);
    QCOMPARE(progressSpy.count(), 1);
    progress.activePages = { { 1, 62 } };
    workspace->notifyRunProgress(progress);
    QCOMPARE(progressSpy.count(), 2);

    // The row of the page in work in the list
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(state->setPagesInWork(state->getRevision(), { 1 }));
    pdf::PDFAppOcrPageListPart* pageList = gui->getPageListPart();
    const pdf::PDFAppOcrPageRow row = pageList->getModel()->data(pageList->getModel()->index(1, 0), pdf::PDFAppOcrPageListModel::RowRole).value<pdf::PDFAppOcrPageRow>();
    QVERIFY(row.detail.endsWith(QStringLiteral("Recognition 62 %")));
    QVERIFY(state->removePageInWork(state->getRevision(), 1));
}

void AppToolOcrTest::loadedLayerCallout()
{
    // A6, frame 110: results read back from the text layer from PDF4QT - the blue callout in the review slot, with the
    // count of those pages; it goes with them
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(!gui->getLoadedLayerCallout());

    for (const pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(2) })
    {
        QVERIFY(state->setPageResult(state->getRevision(), createResult(pageIndex)));
    }
    pdf::PDFOCRPagePassData* passData = state->getRevisionData<pdf::PDFOCRPagePassData>(state->getRevision());
    QVERIFY(passData);
    passData->loadedLayers = { 0, 2 };
    workspace->invalidate();
    QTRY_VERIFY_WITH_TIMEOUT(gui->getLoadedLayerCallout(), timeout());
    pdf::PDFAppToolCallout* callout = qobject_cast<pdf::PDFAppToolCallout*>(gui->getLoadedLayerCallout());
    QVERIFY(callout);
    QCOMPARE(callout->getTitleLabel()->text(), QStringLiteral("Text layer from PDF4QT loaded"));
    QCOMPARE(callout->getTextLabel()->text(),
             QString::fromUtf8("The text layer of 2 pages was read from the document, so the text can be corrected without a new recognition. Without saved review data the confidence is unknown and every word is to review; Confirm all on page\xE2\x80\xA6 confirms a page at once."));
    QCOMPARE(callout->parentWidget()->objectName(), QLatin1String(pdf::PDFAppOcrContributions::REVIEW_SLOT_NAME));

    // The loaded results go: the callout goes
    state->getSession()->clearPageResult(0);
    state->getSession()->clearPageResult(2);
    workspace->invalidate();
    QTRY_VERIFY_WITH_TIMEOUT(!gui->getLoadedLayerCallout(), timeout());
}

void AppToolOcrTest::pageCommands()
{
    // T1: First / Previous / Next / Last page and Go to page act on the current page of the tool; a command at its end
    // is disabled; the keys are the canvas's (a key typed into a field stays the field's)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    using C = pdf::PDFAppCommands;
    using State = pdf::PDFAppToolCommandState;
    workspace->setCurrentPage(0);
    QCOMPARE(gui->getDocumentCommandState(C::firstPage()), State::Disabled);
    QCOMPARE(gui->getDocumentCommandState(C::previousPage()), State::Disabled);
    QCOMPARE(gui->getDocumentCommandState(C::nextPage()), State::Enabled);
    QCOMPARE(gui->getDocumentCommandState(C::lastPage()), State::Enabled);
    QCOMPARE(gui->getDocumentCommandState(C::goToPage()), State::Enabled);

    QVERIFY(shell->handleDocumentCommand(C::nextPage()));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
    QVERIFY(shell->handleDocumentCommand(C::lastPage()));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(2));
    QCOMPARE(gui->getDocumentCommandState(C::nextPage()), State::Disabled);
    QCOMPARE(gui->getDocumentCommandState(C::lastPage()), State::Disabled);
    QVERIFY(!shell->handleDocumentCommand(C::nextPage()));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(2));
    QVERIFY(shell->handleDocumentCommand(C::previousPage()));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
    QVERIFY(shell->handleDocumentCommand(C::firstPage()));
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getPageListPart()->getView()->currentIndex().row(), 0);

    // Go to page: the question of the number (no frame), page 3
    pdf::PDFMessageBox* question = gui->openGoToPage();
    QVERIFY(question);
    QSpinBox* field = question->findChild<QSpinBox*>(QStringLiteral("ocrGoToPageField"));
    QCOMPARE(field->maximum(), 3);
    field->setValue(3);
    QTest::mouseClick(question->findChild<QPushButton*>(QStringLiteral("ocrGoToPageConfirm")), Qt::LeftButton);
    AppToolShellFixture::settle();
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(2));
    QVERIFY(!gui->getGoToPageQuestion());

    // The keys of the canvas: Home and PgUp on the canvas view (the shortcuts of the application)
    fixture.window->activateWindow();
    QWidget* view = gui->getCanvasPart()->getCanvasView();
    view->setFocus();
    QTRY_VERIFY_WITH_TIMEOUT(view->hasFocus(), timeout());
    QTest::keyClick(view, Qt::Key_PageUp);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
    QTest::keyClick(view, Qt::Key_Home);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));

    // A key typed into a text field of the tool stays the field's: PgDown in the field Find moves no page
    pdf::PDFAppOcrFindPart* findPart = pdf::PDFAppOcrFindContribution::getPart(gui->getPanelPart()->getTabPage(pdf::PDFAppOcrPanelPart::TabFind));
    gui->getPanelPart()->getTabRow()->setTabEnabled(pdf::PDFAppOcrPanelPart::TabFind, true);
    QVERIFY(gui->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind));
    findPart->getFindField()->setFocus();
    QTRY_VERIFY_WITH_TIMEOUT(findPart->getFindField()->hasFocus(), timeout());
    QTest::keyClick(findPart->getFindField(), Qt::Key_PageDown);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));
}

void AppToolOcrTest::rightPanelStartWidth()
{
    // T3: the right panel of Recognize Text starts 416 px wide (320 × 1.3), its minimum stays 320; another tool starts
    // with 320; a window too narrow for 416 gets what the rule of the splitter allows
    using Layout = pdf::PDFAppToolModeLayout;
    pdf::PDFAppToolModeParts parts;
    QCOMPARE(Layout::getRightPanelStartWidth(parts), 320);
    parts.rightPanelStartWidth = pdf::PDFAppToolGUIOcr::RIGHT_PANEL_START_WIDTH;
    QCOMPARE(Layout::getRightPanelStartWidth(parts), 416);
    parts.rightPanelStartWidth = 100;
    QCOMPARE(Layout::getRightPanelStartWidth(parts), 320);

    // The splitter of 900 px with the left panel of 300: the left takes at most (900 - 320 - 6) / 2 = 287, the right
    // panel leaves the canvas 200 px: 900 - 287 - 6 - 6 - 200 = 401
    const Layout::SplitterSizes sizes = Layout::getSplitterSizes(900, 6, 300, 416);
    QCOMPARE(sizes.left, 287);
    QCOMPARE(sizes.right, 401);
    QCOMPARE(sizes.canvas, 200);

    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 1, &tab, &shell);
    QVERIFY(gui);
    Layout* layout = tab->findChild<Layout*>();
    QVERIFY(layout);
    QCOMPARE(layout->getRightPanelWidth(), 416);
    QTRY_COMPARE_WITH_TIMEOUT(layout->getRightPanelPart()->width(), 416, timeout());
    QCOMPARE(layout->getRightPanelPart()->minimumWidth(), 320);

    // Another tool in another tab: 320
    pdf::PDFAppDocumentTab* otherTab = fixture.open(writeScan(fixture.folder(), QStringLiteral("Other.pdf"), 1));
    QVERIFY(otherTab && AppToolShellFixture::waitFor([otherTab]() { return otherTab->getDocument() && otherTab->getDocument()->isReady(); }));
    QVERIFY(fixture.openTool(otherTab, QStringLiteral("pages.rotate")));
    AppToolShellFixture::settle();
    Layout* otherLayout = otherTab->findChild<Layout*>();
    QVERIFY(otherLayout);
    QCOMPARE(otherLayout->getRightPanelWidth(), 320);
}

void AppToolOcrTest::leftPanelNotClipped()
{
    // T4: at the default width of the left panel (300) and at its minimum (200) no control of the page selection is cut:
    // the segments share the width of the panel (eliding a text at the minimum, the rule of the Fluent component), the
    // check boxes Only fall into one column, the chips wrap to the next row. Measured with the style of the application.
    const QString oldStyle = QApplication::style()->name();
    QApplication::setStyle(new pdf::PDFWidgetStyle());

    // The style of the process is put back on every way out of the row (R11c-10: a failed assertion returns at once),
    // after the widgets of the row are gone
    const auto restoreStyle = qScopeGuard([oldStyle]() { QApplication::setStyle(oldStyle); });

    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));

    QWidget host;
    QVBoxLayout* hostLayout = new QVBoxLayout(&host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    pdf::PDFAppOcrPageListPart* part = new pdf::PDFAppOcrPageListPart(workspace, &host);
    hostLayout->addWidget(part);
    host.show();
    using Filter = pdf::PDFAppOcrPageSelectionData::ListFilter;
    for (const int width : { pdf::PDFAppToolModeLayout::DEFAULT_LEFT_WIDTH, int(pdf::PDFAppViewState::MINIMUM_SIDEBAR_WIDTH) })
    {
        host.resize(width, 900);
        AppToolShellFixture::settle();
        pdf::PDFAppOcrPageSelection* selection = part->getSelection();
        const QRect selectionRect = selection->contentsRect();

        // The panel does not demand more than the width given to it (the sidebar of the application cuts what does not
        // fit): the part keeps the width of the panel, the selection is not wider than the panel
        QVERIFY2(part->minimumSizeHint().width() <= width, qPrintable(QStringLiteral("width %1, minimum %2").arg(width).arg(part->minimumSizeHint().width())));
        QCOMPARE(host.width(), width);
        QVERIFY(selection->mapTo(&host, QPoint(selection->width(), 0)).x() <= width);

        // The segments of Pages: the control inside of the panel, every segment inside of the control
        pdf::PDFSegmentedControl* modes = selection->findChild<pdf::PDFSegmentedControl*>(QStringLiteral("ocrPagesMode"));
        QVERIFY(modes);
        QVERIFY2(selectionRect.contains(modes->geometry()), qPrintable(QStringLiteral("width %1").arg(width)));
        for (QAbstractButton* segment : modes->findChildren<QAbstractButton*>())
        {
            QVERIFY(modes->rect().contains(segment->geometry()));
        }

        // The filters Only: whole check boxes inside of the panel (two columns at the default width, one at the minimum)
        for (const char* name : { "ocrPagesEven", "ocrPagesOdd", "ocrPagesPortrait", "ocrPagesLandscape" })
        {
            QCheckBox* box = selection->findChild<QCheckBox*>(QString::fromLatin1(name));
            QVERIFY(box);
            QVERIFY2(box->width() >= box->sizeHint().width(), qPrintable(QStringLiteral("width %1, %2").arg(width).arg(QString::fromLatin1(name))));
            const QRect boxRect(box->mapTo(selection, QPoint(0, 0)), box->size());
            QVERIFY2(selectionRect.contains(boxRect), qPrintable(QStringLiteral("width %1, %2").arg(width).arg(QString::fromLatin1(name))));
        }

        // The chips shown after the result: whole (not narrower than they need) and inside of the panel
        int shownChips = 0;
        for (const Filter filter : { Filter::All, Filter::Skipped, Filter::Attention, Filter::ToReview })
        {
            QPushButton* chip = selection->getChip(filter);
            if (!chip || !chip->isVisible())
            {
                continue;
            }
            ++shownChips;
            QVERIFY(chip->width() >= chip->sizeHint().width());
            const QRect chipRect(chip->mapTo(selection, QPoint(0, 0)), chip->size());
            QVERIFY2(selectionRect.contains(chipRect), qPrintable(QStringLiteral("width %1, chip %2").arg(width).arg(chip->objectName())));
        }
        QVERIFY(shownChips >= 2);
    }

    host.hide();
}

// -------------------------------------------------------------------------
// The fixes after the reviews R11a / R11b (stage O3, FX11a)
// -------------------------------------------------------------------------

void AppToolOcrTest::focusAtTheEndOfTheWindow()
{
    // R11b-2: the field Text of the tab Review has the focus and the tab is deleted synchronously with nothing retired
    // before (the end of the window retires its tabs first, so the test deletes them itself): QApplication::focusChanged
    // comes while the panel is half destroyed - nothing of the tool reads the panel or tells the status inside it (the
    // check is queued; run under Windows ASan)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    pdf::PDFAppOcrReviewPart* part = panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME));
    QVERIFY(part);
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, workspace->getState()->getSession()->getPage(0)->getWords().front()->id));
    AppToolShellFixture::settle();
    fixture.window->activateWindow();
    QSignalSpy firstSpy(gui.data(), &pdf::PDFDocumentToolGUI::statusTextChanged);
    part->focusTextField();
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText(), timeout());

    // The focus of the field is told from the event loop (one queued check)
    QCOMPARE(firstSpy.count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(firstSpy.count(), 1, timeout());

    // A change of the focus is told from the event loop, never inside focusChanged
    QSignalSpy statusSpy(gui.data(), &pdf::PDFDocumentToolGUI::statusTextChanged);
    gui->getCanvasPart()->getCanvasView()->setFocus();
    QCOMPARE(statusSpy.count(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(gui->getStatusText() != pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText(), timeout());
    QTRY_VERIFY_WITH_TIMEOUT(statusSpy.count() > 0, timeout());
    part->focusTextField();
    QTRY_COMPARE_WITH_TIMEOUT(gui->getStatusText(), pdf::PDFAppToolGUIOcr::getReviewKeyboardStatusText(), timeout());

    // The tab deleted at once: the GUI goes with it, no status was told on the way (the focus of the field was
    // told before: the end flips it)
    AppToolShellFixture::settle();
    QVERIFY(statusSpy.count() >= 2);
    statusSpy.clear();
    pdftest::AppDeletionCheck::deleteTabsNow(fixture.window);
    QVERIFY(!gui);
    QCOMPARE(statusSpy.count(), 0);
}

void AppToolOcrTest::windowPageCommandsFollowThePage()
{
    // R11b-7: the window's commands of the pages (menu, toolbar, global search) follow the current page of the tool and
    // Find follows the tab Find - they are read again when the page changes and when the tab becomes enabled
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 5, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    using C = pdf::PDFAppCommands;
    QAction* previous = fixture.window->getCommandAction(C::previousPage());
    QAction* next = fixture.window->getCommandAction(C::nextPage());
    QAction* find = fixture.window->getCommandAction(C::find());
    QVERIFY(previous && next && find);

    workspace->setCurrentPage(0);
    AppToolShellFixture::settle();
    QVERIFY(!previous->isEnabled());
    QVERIFY(next->isEnabled());

    // The page list chooses page 5 (the last one): Previous enabled, Next disabled
    workspace->setCurrentPage(4);
    AppToolShellFixture::settle();
    QVERIFY(previous->isEnabled());
    QVERIFY(!next->isEnabled());
    workspace->setCurrentPage(2);
    AppToolShellFixture::settle();
    QVERIFY(previous->isEnabled());
    QVERIFY(next->isEnabled());

    // Find of the application: disabled before the first result, enabled with the tab Find
    QVERIFY(!find->isEnabled());
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    AppToolShellFixture::settle();
    QVERIFY(gui->getPanelPart()->getTabRow()->isTabEnabled(pdf::PDFAppOcrPanelPart::TabFind));
    QVERIFY(find->isEnabled());
}

void AppToolOcrTest::pageKeysAnywhereInTheTool()
{
    // B2 (owner 2026-12-18): the keys of the pages work anywhere in the tool - with the focus on a button of the panel,
    // a check box, a tab - and a control that uses the key keeps it (a text field, a spin box, a list, a tree)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 4, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    fixture.window->activateWindow();
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabSettings));
    AppToolShellFixture::settle();

    auto pressOn = [&](QWidget* widget, Qt::Key key) -> pdf::PDFInteger
    {
        widget->setFocus(Qt::TabFocusReason);
        if (!AppToolShellFixture::waitFor([widget]() { return widget->hasFocus(); }))
        {
            return -100;
        }
        QTest::keyClick(widget, key);
        return workspace->getCurrentPage();
    };

    // A tab of the panel
    workspace->setCurrentPage(0);
    QCOMPARE(pressOn(panel->getTabRow()->getTabButton(pdf::PDFAppOcrPanelPart::TabSettings), Qt::Key_PageDown), pdf::PDFInteger(1));
    QCOMPARE(pressOn(panel->getTabRow()->getTabButton(pdf::PDFAppOcrPanelPart::TabSettings), Qt::Key_End), pdf::PDFInteger(3));

    // A button of the panel and a check box (of the panel or of the selection of the pages)
    QAbstractButton* button = nullptr;
    QCheckBox* checkBox = nullptr;
    QList<QAbstractButton*> candidates = panel->findChildren<QAbstractButton*>();
    candidates << gui->getPageListPart()->findChildren<QAbstractButton*>();
    for (QAbstractButton* candidate : candidates)
    {
        if (!candidate->isVisible() || !candidate->isEnabled() || candidate->focusPolicy() == Qt::NoFocus)
        {
            continue;
        }
        if (QCheckBox* box = qobject_cast<QCheckBox*>(candidate); box && !checkBox)
        {
            checkBox = box;
        }
        else if (qobject_cast<QPushButton*>(candidate) && !button)
        {
            button = candidate;
        }
    }
    QVERIFY(button);
    QVERIFY(checkBox);
    QCOMPARE(pressOn(button, Qt::Key_Home), pdf::PDFInteger(0));
    QCOMPARE(pressOn(checkBox, Qt::Key_PageDown), pdf::PDFInteger(1));
    QCOMPARE(pressOn(checkBox, Qt::Key_PageUp), pdf::PDFInteger(0));

    // The canvas keeps them
    QCOMPARE(pressOn(gui->getCanvasPart()->getCanvasView(), Qt::Key_End), pdf::PDFInteger(3));

    // R11c-7: every kind of control isPageKeyControl names keeps the key. The Settings tab after a result shows none of
    // them at once (the spin boxes are in collapsed cards): they are made in the panel for the row (a child of the part,
    // as a control of a section is) - a spin box, a combo box, a slider, a text edit, a plain text edit, a list - so no
    // half of the row can disappear. Each starts on page 2; the tool would go to page 1 (Home, PageUp), 3 (PageDown) or
    // 4 (End).
    {
        QWidget* holder = new QWidget(panel);
        auto removeHolder = qScopeGuard([holder]() { delete holder; });
        QVBoxLayout* holderLayout = new QVBoxLayout(holder);
        QSpinBox* spinBox = new QSpinBox(holder);
        spinBox->setRange(0, 100);
        spinBox->setValue(50);
        QComboBox* comboBox = new QComboBox(holder);
        comboBox->addItems({ QStringLiteral("one"), QStringLiteral("two"), QStringLiteral("three") });
        QSlider* slider = new QSlider(Qt::Horizontal, holder);
        slider->setRange(0, 100);
        slider->setValue(50);
        slider->setFocusPolicy(Qt::StrongFocus);
        QTextEdit* textEdit = new QTextEdit(holder);
        textEdit->setPlainText(QStringLiteral("first line\nsecond line"));
        QPlainTextEdit* plainTextEdit = new QPlainTextEdit(holder);
        plainTextEdit->setPlainText(QStringLiteral("first line\nsecond line"));
        QListWidget* list = new QListWidget(holder);
        list->addItems({ QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("gamma") });
        list->setCurrentRow(0);
        for (QWidget* control : std::initializer_list<QWidget*>{ spinBox, comboBox, slider, textEdit, plainTextEdit, list })
        {
            holderLayout->addWidget(control);
        }
        holder->resize(300, 600);
        holder->show();
        holder->raise();

        workspace->setCurrentPage(1);
        QCOMPARE(pressOn(spinBox, Qt::Key_Home), pdf::PDFInteger(1));
        QCOMPARE(pressOn(spinBox, Qt::Key_PageUp), pdf::PDFInteger(1));
        QCOMPARE(spinBox->value(), 60);
        QCOMPARE(pressOn(comboBox, Qt::Key_End), pdf::PDFInteger(1));
        QCOMPARE(comboBox->currentIndex(), 2);
        QCOMPARE(pressOn(slider, Qt::Key_End), pdf::PDFInteger(1));
        QCOMPARE(slider->value(), 100);
        QCOMPARE(pressOn(textEdit, Qt::Key_PageDown), pdf::PDFInteger(1));
        QVERIFY(textEdit->textCursor().position() > 0);
        QCOMPARE(pressOn(plainTextEdit, Qt::Key_PageDown), pdf::PDFInteger(1));
        QVERIFY(plainTextEdit->textCursor().position() > 0);
        QCOMPARE(pressOn(list, Qt::Key_End), pdf::PDFInteger(1));
        QCOMPARE(list->currentRow(), 2);
    }

    // The page list (an item view outside of the panel): End moves its current row to the last page - the page follows
    // by the rule of the list (from the event loop)
    QListView* pageList = gui->getPageListPart()->getView();
    QVERIFY(pageList);
    workspace->setCurrentPage(1);
    AppToolShellFixture::settle();
    pressOn(pageList, Qt::Key_End);
    QCOMPARE(pageList->currentIndex().row(), 3);
    AppToolShellFixture::settle();
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(3));

    // The fields Text and Find and the tree of the tab Review: the keys are theirs
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    AppToolShellFixture::settle();
    workspace->setCurrentPage(1);
    pdf::PDFAppOcrReviewPart* part = panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME));
    QVERIFY(part);
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, workspace->getState()->getSession()->getPage(0)->getWords().front()->id));
    AppToolShellFixture::settle();
    const pdf::PDFInteger pageOfTheWord = workspace->getCurrentPage();
    pdf::PDFAppOcrReviewField* textField = part->getTextField();
    textField->setText(QStringLiteral("typed text"));
    textField->setCursorPosition(4);
    QCOMPARE(pressOn(textField, Qt::Key_Home), pageOfTheWord);
    QCOMPARE(textField->cursorPosition(), 0);
    QCOMPARE(pressOn(textField, Qt::Key_End), pageOfTheWord);
    QCOMPARE(textField->cursorPosition(), int(QStringLiteral("typed text").size()));
    QCOMPARE(pressOn(textField, Qt::Key_PageDown), pageOfTheWord);
    textField->setText(QString());

    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabFind));
    pdf::PDFAppOcrFindPart* findPart = pdf::PDFAppOcrFindContribution::getPart(panel->getTabPage(pdf::PDFAppOcrPanelPart::TabFind));
    QVERIFY(findPart);
    findPart->getFindField()->setText(QStringLiteral("find"));
    QCOMPARE(pressOn(findPart->getFindField(), Qt::Key_Home), pageOfTheWord);
    QCOMPARE(findPart->getFindField()->cursorPosition(), 0);

    // The tree moves its own current row with End (the key reached the tree, not the tool)
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    AppToolShellFixture::settle();
    pdf::PDFTreeView* tree = part->getTree();
    tree->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(tree->hasFocus(), timeout());
    const QModelIndex before = tree->currentIndex();
    QTest::keyClick(tree, Qt::Key_End);
    QVERIFY(tree->currentIndex().isValid());
    QVERIFY(tree->currentIndex() != before);

    // R11c-7: the field of the popup at the word (a child of the canvas) keeps PageDown; the popup stays open
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, workspace->getState()->getSession()->getPage(0)->getWords().front()->id));
    AppToolShellFixture::settle();
    pdf::PDFAppOcrCanvasWords* words = pdf::PDFAppOcrCanvasWords::get(workspace);
    QVERIFY(words && words->openPopup());
    AppToolShellFixture::settle();
    const pdf::PDFInteger popupPage = workspace->getCurrentPage();
    QCOMPARE(pressOn(words->getPopup()->getField(), Qt::Key_PageDown), popupPage);
    QVERIFY(words->isPopupOpen());
}

void AppToolOcrTest::statusBarTextNotSelectable()
{
    // K3: the status text of the tool names the current word ("Word “…” selected"); the status bar of the application
    // shows it in a label that lets no text be selected or copied (plain text, no text interaction) - so the text needs
    // no CopyContent rule of its own there (pdfappdocumentstatusbar.cpp, the label statusMessage)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 1, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    QVERIFY(gui->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    const pdf::PDFOCRWord* word = workspace->getState()->getSession()->getPage(0)->getWords().front();
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, word->id));
    AppToolShellFixture::settle();
    QVERIFY2(gui->getStatusText().contains(word->text), qPrintable(gui->getStatusText()));

    bool isShown = false;
    for (const QLabel* label : fixture.window->findChildren<QLabel*>(QStringLiteral("statusMessage")))
    {
        if (label->text() == gui->getStatusText())
        {
            isShown = true;
            QCOMPARE(label->textFormat(), Qt::PlainText);
            QVERIFY(!(label->textInteractionFlags() & (Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard | Qt::TextEditable)));
            QVERIFY(label->focusPolicy() == Qt::NoFocus);
        }
    }
    QVERIFY2(isShown, qPrintable(gui->getStatusText()));
    QVERIFY(gui->getStatusText().contains(word->text));
}

void AppToolOcrTest::outdatedStepUndoneByTheTool()
{
    // K4: the outdated step through the tool's Undo command: the newest step belongs to a page whose content changed - it
    // is dropped, the refusal is shown, nothing else is applied; the next Undo applies the step under it
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    pdf::PDFOCRDocumentState* state = workspace->getState();
    pdf::PDFOCRSession* session = state->getSession();
    pdf::PDFAppToolUndoTarget* target = shell->getUndoTarget();
    const int wordOfPage1 = session->getPage(1)->getWords().front()->id;
    const int wordOfPage0 = session->getPage(0)->getWords().front()->id;
    const QString originalOfPage1 = session->getPage(1)->findWord(wordOfPage1)->text;
    QVERIFY(session->setWordText(1, wordOfPage1, QStringLiteral("first")));
    QVERIFY(session->setWordText(0, wordOfPage0, QStringLiteral("second")));

    // A new revision: page 1 keeps its content, page 0 has another one (Changed)
    const QByteArray fingerprint1 = state->getPageFingerprint(1);
    QVERIFY(workspace->setDocument(tab->getDocument()->getDocument(), tab->getDocument()->getVersion() + 100, QString(), pdf::PDFDocumentToolRenderContext()));
    workspace->getPagePass()->cancel();
    QVERIFY(state->setPageFingerprint(state->getRevision(), 1, fingerprint1));
    QVERIFY(state->setPageFingerprint(state->getRevision(), 0, QByteArrayLiteral("another content")));
    QCOMPARE(state->getResultMatch(0), pdf::PDFOCRDocumentState::ResultMatch::Changed);
    QCOMPARE(state->getResultMatch(1), pdf::PDFOCRDocumentState::ResultMatch::Matching);
    AppToolShellFixture::settle();

    // The command stays enabled for the outdated step; its press drops it and shows why - page 1 is untouched
    QVERIFY(target->canUndo());
    target->undo();
    AppToolShellFixture::settle();
    QCOMPARE(static_cast<pdf::PDFAppOcrUndoTarget*>(target)->getLastRefusal(), pdf::PDFOCRReviewEdits::getOutdatedStepText());
    QCOMPARE(session->getPage(1)->findWord(wordOfPage1)->text, QStringLiteral("first"));
    QCOMPARE(session->getUndoPages(), std::vector<pdf::PDFInteger>({ 1 }));

    // The next Undo applies the step under it
    QVERIFY(target->canUndo());
    target->undo();
    AppToolShellFixture::settle();
    QCOMPARE(session->getPage(1)->findWord(wordOfPage1)->text, originalOfPage1);
}

// -------------------------------------------------------------------------
// The fixes after the review R11c (stage O3, FX11c)
// -------------------------------------------------------------------------

void AppToolOcrTest::findCommandWithTheFirstResult()
{
    // R11c-3: Find of the application follows the tab Find with no read of its own in the GUI - the first result arrives
    // and nothing else changes in the workspace: after one turn of the event loop the window's Find is enabled (the
    // panel enables the tab, the undo target makes the window read its commands again in the same queued change)
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QAction* find = fixture.window->getCommandAction(pdf::PDFAppCommands::find());
    QVERIFY(find);
    QVERIFY(AppToolShellFixture::waitFor([workspace, state]() { return state->getPageFingerprints().size() == 2 && !workspace->getPagePass()->isRunning(); }));
    AppToolShellFixture::settle();
    QVERIFY(!find->isEnabled());

    pdf::PDFOCRPageResult result = createResult(0);
    result.pageFingerprint = state->getPageFingerprint(0);
    result.provenance.engineId = QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER);
    pdf::PDFOCRBlock block;
    block.id = result.allocateId();
    pdf::PDFOCRLine line;
    line.id = result.allocateId();
    pdf::PDFOCRWord word;
    word.id = result.allocateId();
    word.text = QStringLiteral("Hello");
    word.originalText = word.text;
    word.quad = pdf::PDFOCRQuad::fromRect(QRectF(20, 40, 60, 20));
    line.words.push_back(word);
    line.updateGeometryFromWords();
    block.lines.push_back(line);
    block.updateGeometryFromLines();
    result.blocks.push_back(block);
    QVERIFY(state->setPageResult(state->getRevision(), result));

    // The change of the workspace is queued (one turn: the panel enables the tab), the read of the window too (the next
    // turn) - nothing else happens
    QVERIFY(!find->isEnabled());
    QCoreApplication::processEvents();
    QVERIFY(gui->getPanelPart()->getTabRow()->isTabEnabled(pdf::PDFAppOcrPanelPart::TabFind));
    QCoreApplication::processEvents();
    QVERIFY(find->isEnabled());
}

void AppToolOcrTest::treeCopyRefusedSaysWhy()
{
    // R11c-11 (R11b-1, decision D): a document without the permission CopyContent (ISO 32000-2, Table 22, bit 5) in the
    // tool: Ctrl+C on the tree of the tab Review copies nothing and the status bar says why
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString filePath = writeRestrictedScan(fixture.folder(), pdf::PDFSecurityHandler::Permission::CopyContent);
    QVERIFY(!filePath.isEmpty());
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcrOn(fixture, filePath, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(!state->getFacts().canCopyContent);
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    fixture.window->activateWindow();
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    QVERIFY(workspace->getReviewCursor()->setCurrentWord(0, state->getSession()->getPage(0)->getWords().front()->id));
    AppToolShellFixture::settle();
    pdf::PDFAppOcrReviewPart* part = panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME));
    QVERIFY(part);
    pdf::PDFTreeView* tree = part->getTree();
    tree->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(tree->hasFocus(), timeout());

    QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
    QTest::keyClick(tree, Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("sentinel"));
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), pdf::PDFOCRReviewEdits::getCopyNotPermittedText());
}

void AppToolOcrTest::printablePageKeyKeepsItsText()
{
    // R11c-12: the shortcut settings accept a printable key without a modifier (PDFAppShortcutsModel::getRefusalReason
    // refuses only Esc, Tab, Enter alone, a lone modifier, Alt+F4). Next page on "G": with the focus in a list of the
    // tool, the list gets the key event of the keyboard itself - with its text, so its keyboard search goes to "gamma" -
    // and the action of the page key does not act
    AppToolShellFixture fixture;
    QVERIFY(fixture.context->getDatabase());
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::nextPage(), QStringLiteral("G")).isError());
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    fixture.window->activateWindow();
    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QAction* nextAction = panel->findChild<QAction*>(QStringLiteral("ocrPageKey:") + pdf::PDFAppCommands::nextPage());
    QVERIFY(nextAction);
    QCOMPARE(nextAction->shortcut(), QKeySequence(Qt::Key_G));
    QSignalSpy triggeredSpy(nextAction, &QAction::triggered);

    // A list in the panel (a control of a section would be one)
    QListWidget* list = new QListWidget(panel);
    auto removeList = qScopeGuard([list]() { delete list; });
    list->addItems({ QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("gamma") });
    list->setCurrentRow(0);
    list->resize(200, 120);
    list->show();
    list->raise();
    workspace->setCurrentPage(0);
    list->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(list->hasFocus(), timeout());
    QTest::keyClick(list, Qt::Key_G);
    QCOMPARE(list->currentRow(), 2);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(0));
    QCOMPARE(triggeredSpy.count(), 0);

    // On the canvas the key is the page key
    QWidget* view = gui->getCanvasPart()->getCanvasView();
    view->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(view->hasFocus(), timeout());
    QTest::keyClick(view, Qt::Key_G);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));

    // A shortcut that acts while such a control has the focus (a variant of the keys the filter does not compare) hands
    // the key over with the text it types: a list of its own (no search typed before)
    QListWidget* otherList = new QListWidget(panel);
    auto removeOtherList = qScopeGuard([otherList]() { delete otherList; });
    otherList->addItems({ QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("gamma") });
    otherList->setCurrentRow(0);
    otherList->resize(200, 120);
    otherList->show();
    otherList->raise();
    otherList->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(otherList->hasFocus(), timeout());
    nextAction->trigger();
    QCOMPARE(otherList->currentRow(), 2);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));

    // Changed in the settings while the tool is open: the new key works at once, the old one no longer; a removed
    // shortcut leaves the page without a key
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::nextPage(), QStringLiteral("Ctrl+Alt+J")).isError());
    AppToolShellFixture::settle();
    view->setFocus(Qt::TabFocusReason);
    QTRY_VERIFY_WITH_TIMEOUT(view->hasFocus(), timeout());
    QTest::keyClick(view, Qt::Key_G);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
    QTest::keyClick(view, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(2));
    QVERIFY(!fixture.context->getShortcuts().setShortcut(pdf::PDFAppCommands::previousPage(), QString()).isError());
    AppToolShellFixture::settle();
    QTest::keyClick(view, Qt::Key_PageUp);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(2));
    QVERIFY(!fixture.context->getShortcuts().resetShortcut(pdf::PDFAppCommands::previousPage()).isError());
    AppToolShellFixture::settle();
    QTest::keyClick(view, Qt::Key_PageUp);
    QCOMPARE(workspace->getCurrentPage(), pdf::PDFInteger(1));
}

// -------------------------------------------------------------------------
// Stage O4 (WIRE)
// -------------------------------------------------------------------------

void AppToolOcrTest::stageO4Registration()
{
    // A1, A7, A8: the parts of the wave are registered by the one list and their buttons are built; the region rerun
    // is its own group after the items of the region; the Project menu has the removal after its own items; the footer
    // of the section Image is its last block, after "Perspective correction"
    using F = PDFAppOcrFeature;
    using Point = pdf::PDFAppOcrMenuPoint;
    AppToolShellFixture fixture;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    for (const F feature : { F::RegionsMenu, F::ProjectMenu, F::ExportMenu })
    {
        QVERIFY(PDFAppOcrFeatures::isBuilt(feature));
        QVERIFY(gui->getToolbarPart()->getButton(feature));
        QVERIFY(!gui->getToolbarPart()->getButton(feature)->isHidden());
    }
    QVERIFY(pdf::PDFAppOcrCanvasRegions::get(workspace));
    QVERIFY(!pdf::PDFAppOcrContributions::getToolbar(F::RegionsMenu).empty());
    QVERIFY(!pdf::PDFAppOcrContributions::getToolbar(F::ExportMenu).empty());
    QVERIFY(!pdf::PDFAppOcrContributions::getMenu(Point::Export).empty());

    const auto regionItems = pdf::PDFAppOcrContributions::getMenu(Point::Region);
    QVERIFY(regionItems.size() >= 2);
    QVERIFY(regionItems.front()->getOrder() < pdf::PDFAppOcrRegionRerunMenuItem::ORDER);
    QCOMPARE(regionItems.back()->getOrder(), pdf::PDFAppOcrRegionRerunMenuItem::ORDER);
    QCOMPARE(pdf::PDFAppOcrContributions::getMoreItems(pdf::PDFAppOcrMoreGroup::Line).back()->getOrder(), pdf::PDFAppOcrRegionRerunMenuItem::MORE_ORDER);
    QCOMPARE(pdf::PDFAppOcrContributions::getMenu(Point::PageRow).front()->getOrder(), 50);

    const auto projectItems = pdf::PDFAppOcrContributions::getMenu(Point::Project);
    QCOMPARE(projectItems.size(), size_t(2));
    QCOMPARE(projectItems.at(0)->getOrder(), pdf::PDFAppOcrProjectMenuItems::ORDER);
    QCOMPARE(projectItems.at(1)->getOrder(), pdf::PDFAppOcrRemoveLayerCommand::ORDER);

    // The section Image: the footer note is the last widget of its layout, a perspective block comes before it
    QWidget* image = gui->getPanelPart()->getSection(pdf::PDFAppOcrSectionSlot::Image);
    QVERIFY(image && image->layout());
    int perspectiveIndex = -1;
    int lastIndex = -1;
    for (int i = 0; i < image->layout()->count(); ++i)
    {
        if (QWidget* widget = image->layout()->itemAt(i)->widget())
        {
            lastIndex = i;
            if (qobject_cast<pdf::PDFAppOcrPerspectiveBlock*>(widget) || widget->findChild<pdf::PDFAppOcrPerspectiveBlock*>())
            {
                perspectiveIndex = i;
            }
        }
    }
    QVERIFY(perspectiveIndex >= 0);
    QVERIFY(lastIndex > perspectiveIndex);
    QWidget* footer = image->layout()->itemAt(lastIndex)->widget();
    QCOMPARE(footer->objectName(), QStringLiteral("ocrImageFooter"));
    QCOMPARE(qobject_cast<pdf::PDFLabel*>(footer)->text(), QStringLiteral("These settings change only the working image, never the PDF; annotations and form fields are not part of it."));
}

void AppToolOcrTest::leaveSavesTheProject()
{
    // A3, frame 111 through the real shell: Continue Working keeps the tool; Save Project… shows PROJECT's "saving"
    // dialog (the question the shell waits for), writes the project and closes the tool; Discard closes it without a file
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    QVERIFY(setWordResults(gui->getWorkspace(), { 0 }));
    QVERIFY(gui->getWorkspace()->getState()->hasUnsavedWork());
    QVERIFY(gui->hasUnsavedWork());

    const QString projectPath = QDir(fixture.folder()).filePath(QStringLiteral("leave.ocrproj"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([projectPath](QWidget*, const QString&, const QString&, const QString&) { return projectPath; });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });

    // Continue Working
    QPointer<QDialog> question = gui->askClose();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("toolCloseKeep"))->click();
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(!QFile::exists(projectPath));

    // Save Project…: the "saving" dialog is the question of the tool, the project is written, the tool closes
    question = gui->askClose();
    QVERIFY(question);
    QPushButton* action = question->findChild<QPushButton*>(QStringLiteral("toolCloseAction"));
    QVERIFY(action);
    action->click();
    QPointer<pdf::PDFAppOcrProjectPart> part = gui ? pdf::PDFAppOcrProjectPart::get(gui->getWorkspace()) : nullptr;
    QVERIFY(part);
    QTRY_VERIFY_WITH_TIMEOUT(!gui, timeout());
    QVERIFY(QFile::exists(projectPath));

    // Discard: a new tool on the same tab with new work closes without a file
    QFile::remove(projectPath);
    shell = fixture.openTool(tab, QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID));
    AppToolShellFixture::settle();
    gui = shell ? qobject_cast<pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
    QVERIFY(gui);
    QVERIFY(setWordResults(gui->getWorkspace(), { 1 }));
    question = gui->askClose();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("toolCloseDiscard"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(!gui, timeout());
    QVERIFY(!QFile::exists(projectPath));
}

void AppToolOcrTest::leaveSaveRefusedOrFailed()
{
    // A3: a failed write and a canceled file dialog keep the tool with its work; a project written while the work was
    // changed keeps the tool too (the change is not in the file); without CopyContent the question has no "Save
    // Project…" and says why
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(setWordResults(workspace, { 0 }));
    QPointer<pdf::PDFAppOcrProjectPart> part = pdf::PDFAppOcrProjectPart::get(workspace);
    QVERIFY(part);

    QString answer = QDir(fixture.folder()).filePath(QStringLiteral("missing/failed.ocrproj"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([&answer](QWidget*, const QString&, const QString&, const QString&) { return answer; });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });

    // A failed write: the failure is shown, the tool stays with its work
    QPointer<QDialog> question = gui->askClose();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("toolCloseAction"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(part->getDialog() && part->getDialog()->objectName() == QStringLiteral("ocrProjectFailure"), timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(workspace->getState()->hasUnsavedWork());
    part->getDialog()->reject();
    AppToolShellFixture::settle();

    // The file dialog canceled: the tool stays
    answer.clear();
    question = gui->askClose();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("toolCloseAction"))->click();
    QTRY_VERIFY_WITH_TIMEOUT(!part->isBusy(), timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    QVERIFY(workspace->getState()->hasUnsavedWork());

    // Saved, but the work changed while the file was written (the state keeps it unsaved): the tool stays
    Q_EMIT part->leaveSaveFinished(pdf::PDFAppOcrProjectPart::LeaveSaveResult::Saved);
    AppToolShellFixture::settle();
    QVERIFY(gui);
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // Without the permission CopyContent: no "Save Project…", the text says why
    pdf::PDFAppDocumentTab* restrictedTab = nullptr;
    PDFDocumentToolShell* restrictedShell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> restricted = openOcrOn(fixture, writeRestrictedScan(fixture.folder(), pdf::PDFSecurityHandler::Permission::CopyContent), &restrictedTab, &restrictedShell);
    QVERIFY(restricted);
    QVERIFY(setWordResults(restricted->getWorkspace(), { 0 }));
    const pdf::PDFAppToolCloseQuestion refused = restricted->getCloseQuestion();
    QVERIFY(refused.isValid());
    QVERIFY(refused.actionText.isEmpty());
    QCOMPARE(refused.text, pdf::PDFAppToolGUIOcr::getLeaveSaveRefusedText(pdf::PDFOCRReviewEdits::getCopyNotPermittedText()));

    // Frame 103: the result of such a document says in the status why its text cannot be copied
    AppToolShellFixture::settle();
    QTRY_COMPARE_WITH_TIMEOUT(restricted->getStatusText(), QStringLiteral("The permissions of the document do not allow copying its content"), timeout());
}

void AppToolOcrTest::writtenWorkIsSafe()
{
    // A4: a write of the whole text is safe work - kept in the tab (the applied revision) or saved as a copy (the
    // coordinator's decision) nothing is asked on a leave; a write discarded leaves the work unsaved
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0, 1 }));
    QVERIFY(state->hasUnsavedWork());

    // Discarded: nothing written, the work stays unsaved
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->reject();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(state->hasUnsavedWork());
    QVERIFY(gui->hasUnsavedWork());

    // Saved as a copy: the written pages are safe, the results stay unapplied in the tab
    dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->selectChoice(pdf::PDFAppToolResultDialog::Choice::Copy);
    if (QCheckBox* open = dialog->getOpenCheckBox())
    {
        open->setChecked(false);
    }
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(!state->hasUnsavedWork());
    QVERIFY(!gui->hasUnsavedWork());
    QVERIFY(!gui->getCloseQuestion().isValid());
    QVERIFY(gui->refusesOutsideChanges());

    // A change of a record: unsaved again; Keep in this tab writes it whole - nothing is asked
    QVERIFY(setWordResults(workspace, { 1 }));
    QVERIFY(state->hasUnsavedWork());
    dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(!state->hasUnsavedWork());
    QVERIFY(!gui->hasUnsavedWork());
    QVERIFY(!gui->refusesOutsideChanges());
}

void AppToolOcrTest::reviewedWordsOnlyStayUnsaved()
{
    // A4: an apply of the reviewed words only writes a part of the text - the pages are applied but the work is not
    // safe, so the question of frame 111 still comes
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0 }));
    const int wordId = state->getSession()->getPage(0)->getWords().front()->id;
    QVERIFY(state->getSession()->setWordReviewState(0, wordId, pdf::PDFOCRReviewState::Confirmed));
    state->getSessionData<pdf::PDFOCRApplyRequest>().onlyReviewedWords = true;
    workspace->invalidate();
    AppToolShellFixture::settle();

    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(!state->hasUnappliedResults());
    QVERIFY(state->hasUnsavedWork());
    QVERIFY(gui->hasUnsavedWork());
    QCOMPARE(gui->getCloseQuestion().title, QStringLiteral("The OCR results and corrections are not saved"));
}

void AppToolOcrTest::compressionCalloutAndStatus()
{
    // A5, frames 35 / 39: a lossy compression waiting for its confirmation is the callout of the slot with "Preview…"
    // (the preview of the Output block), the status of frame 35 and a disabled Apply; confirmed, the status of 39
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0 }));

    pdf::PDFOCRConfiguration configuration = state->getSession()->getConfiguration();
    configuration.compression.mode = pdf::PDFOCRCompressionMode::BitonalTextScans;
    QVERIFY(pdf::PDFAppOcrSettingsBinder::setConfiguration(workspace, configuration, nullptr));
    AppToolShellFixture::settle();

    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QTRY_VERIFY_WITH_TIMEOUT(panel->getPhaseCard() && panel->getPhaseCard()->getContent().id == QStringLiteral("compressionNotConfirmed"), timeout());
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QCOMPARE(card->getCallout()->getTitleLabel()->text(), QStringLiteral("Lossy compression is not confirmed"));
    QVERIFY(card->getActionButton());
    QCOMPARE(card->getActionButton()->text(), QString::fromUtf8("Preview\xE2\x80\xA6"));
    QVERIFY(card->getActionButton()->isEnabled());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Apply to PDF: the lossy compression must be checked and confirmed in the preview first"));
    QVERIFY(!gui->isConfirmEnabled());

    // "Preview…" opens the preview of the block from the event loop
    pdf::PDFAppOcrOutputBlock* block = panel->getSection(pdf::PDFAppOcrSectionSlot::Output)->findChild<pdf::PDFAppOcrOutputBlock*>();
    QVERIFY(block);
    QVERIFY(!block->getPreviewDialog());
    card->getActionButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(block->getPreviewDialog(), timeout());
    block->getPreviewDialog()->reject();
    AppToolShellFixture::settle();

    // Confirmed for the page to write: Apply enabled, the status of frame 39, the callout gone
    int pageCount = 0;
    QVERIFY(pdf::PDFOCRApplyPlanner::confirmCompression(state, state->getSessionData<pdf::PDFOCRApplyRequest>(), configuration.compression, &pageCount).isDone());
    QCOMPARE(pageCount, 1);
    workspace->invalidate();
    AppToolShellFixture::settle();
    QTRY_VERIFY_WITH_TIMEOUT(gui->isConfirmEnabled(), timeout());
    QCOMPARE(gui->getStatusText(), QStringLiteral("Lossy compression confirmed in the preview for 1 page"));
    QVERIFY(!panel->getPhaseCard() || panel->getPhaseCard()->getContent().id != QStringLiteral("compressionNotConfirmed"));
}

void AppToolOcrTest::windowGoesWithAModeOfTheCanvas_data()
{
    QTest::addColumn<QString>("name");
    for (const char* name : { "region-draw", "region-select", "word-box", "text-line", "perspective" })
    {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
}

void AppToolOcrTest::windowGoesWithAModeOfTheCanvas()
{
    // A tab deleted with a mode of the canvas active and nothing retired before (the end of the window retires its tabs
    // first, so the test deletes them itself): the modes die inside of the destructor of the canvas, so the arbiter
    // forgets them without its signal - a slot of it would read a half destroyed canvas
    QFETCH(QString, name);
    int changeCount = 0;
    bool wasModeActive = false;
    QPointer<pdf::PDFAppOcrCanvasPart> canvas;
    {
        AppToolShellFixture fixture;
        QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2);
        QVERIFY(gui);
        pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
        QTRY_VERIFY_WITH_TIMEOUT(workspace->getState()->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());
        canvas = gui->getCanvasPart();
        QVERIFY(canvas);

        pdf::PDFAppOcrCanvasRegions* regions = pdf::PDFAppOcrCanvasRegions::get(workspace);
        pdf::PDFAppOcrCanvasWords* words = pdf::PDFAppOcrCanvasWords::get(workspace);
        const pdf::PDFAppOcrPerspectiveTool* perspective = pdf::PDFAppOcrPerspectiveTool::get(workspace);
        QVERIFY(regions && words && perspective && perspective->getCorners());
        const std::map<QString, pdf::PDFAppOcrCanvasMode*> modes =
        {
            { QStringLiteral("region-draw"), regions->getDrawMode() },
            { QStringLiteral("region-select"), regions->getSelectMode() },
            { QStringLiteral("word-box"), words->getEditBoxMode() },
            { QStringLiteral("text-line"), words->getTextLineMode() },
            { QStringLiteral("perspective"), perspective->getCorners()->getMode() }
        };
        pdf::PDFAppOcrCanvasMode* mode = modes.at(name);
        QVERIFY(mode);

        pdf::PDFAppOcrCanvasArbiter* arbiter = workspace->getArbiter();
        connect(arbiter, &pdf::PDFAppOcrCanvasArbiter::activeModeChanged, this, [&changeCount]() { ++changeCount; });
        QVERIFY(arbiter->setActiveMode(mode));
        QCOMPARE(changeCount, 1);
        wasModeActive = arbiter->getActiveMode() == mode;
        changeCount = 0;
        pdftest::AppDeletionCheck::deleteTabsNow(fixture.window);
    }
    QVERIFY(wasModeActive);
    QVERIFY(!canvas);
    QCOMPARE(changeCount, 0);
}

void AppToolOcrTest::regionConflictCard()
{
    // A5, frame 45: overlapping regions of different settings stop the run - the callout of the first page with them,
    // the pill of its row, the status; "Show on the page" shows the page with the first region selected
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());
    useTestEngine(workspace);

    // Two regions of different own layouts (the models of the test engine are there: no notice of missing models)
    pdf::PDFOCRRegionEdits edits(state);
    pdf::PDFOCRRegion first;
    first.name = QStringLiteral("Text block");
    first.rect = QRectF(20, 20, 200, 200);
    first.configuration.segmentation = int(pdf::PDFOCRLayout::SingleBlock);
    pdf::PDFOCRRegion second;
    second.name = QStringLiteral("Paragraph");
    second.rect = QRectF(100, 100, 200, 200);
    second.configuration.segmentation = int(pdf::PDFOCRLayout::SingleLine);
    int firstId = 0;
    int secondId = 0;
    QVERIFY(edits.addRegion(1, first, &firstId).isDone());
    QVERIFY(edits.addRegion(1, second, &secondId).isDone());
    AppToolShellFixture::settle();

    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QTRY_VERIFY_WITH_TIMEOUT(panel->getPhaseCard() && panel->getPhaseCard()->getContent().id == QStringLiteral("regionConflict"), timeout());
    pdf::PDFAppOcrResultCard* card = panel->getPhaseCard();
    QCOMPARE(card->getContent().title, QStringLiteral("Page 2: overlapping regions"));
    QCOMPARE(card->getContent().text, QStringLiteral("Regions \u201CText block\u201D and \u201CParagraph\u201D overlap and have different settings. Move or resize one of them, or give both the same settings."));
    QCOMPARE(gui->getStatusText(), QStringLiteral("Page 2: the regions \u201CText block\u201D and \u201CParagraph\u201D overlap"));
    QVERIFY(!gui->isConfirmEnabled());
    const pdf::PDFAppOcrPageRow row = pdf::PDFAppOcrPageDelegate::getRow(gui->getPageListPart()->getModel()->index(1, 0));
    QVERIFY(row.hasState);
    QCOMPARE(row.stateText, QStringLiteral("Overlapping regions"));
    QCOMPARE(row.detail, QStringLiteral("2 regions \u00B7 rest of the page left out"));

    // "Show on the page": the page and its first region
    workspace->setCurrentPage(0);
    AppToolShellFixture::settle();
    QVERIFY(qobject_cast<pdf::PDFTextLink*>(card->getActionButton()));
    card->getActionButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(workspace->getCurrentPage(), pdf::PDFInteger(1), timeout());
    const pdf::PDFAppOcrRegionSelection selection = pdf::PDFAppOcrCanvasRegions::get(workspace)->getSelectedRegion();
    QVERIFY(selection.isValid());
    QCOMPARE(selection.pageIndex, pdf::PDFInteger(1));
    QCOMPARE(selection.regionId, firstId);
}

void AppToolOcrTest::noEngineOpensAProject()
{
    // A5, frame 116: "Open Project…" of the notice of an installation without an engine is PROJECT's open entry (the
    // file dialog of a project is asked)
    pdf::PDFOCREngineRegistry* registry = pdf::PDFOCREngineRegistry::getInstance();
    const QString tesseractId = QStringLiteral("tesseract");
    const std::shared_ptr<pdf::PDFOCREngineFactory> tesseract = registry->getFactory(tesseractId);
    auto restore = qScopeGuard([registry, tesseract, tesseractId]()
    {
        registry->unregisterFactory(tesseractId);
        if (tesseract)
        {
            registry->registerFactory(tesseract);
        }
    });
    int requests = 0;
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&requests](QWidget*, const QString&, const QString&, const QString&) { ++requests; return QString(); });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });

    AppToolShellFixture fixture;
    registry->unregisterFactory(tesseractId);
    registry->unregisterFactory(QLatin1String(pdftest::TestOcrEngineFactory::IDENTIFIER));
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2);
    QVERIFY(gui);
    QPushButton* openProject = gui->getPanelPart()->getOpenProjectButton();
    QVERIFY(openProject);
    QVERIFY(openProject->isVisible());
    QVERIFY(openProject->isEnabled());
    openProject->click();
    QTRY_COMPARE_WITH_TIMEOUT(requests, 1, timeout());
}

void AppToolOcrTest::pageRowsOfStageO4()
{
    // A6: the details and the tags of a shown row - the regions first (frames 23, 62), the own settings and the
    // perspective as tags (frames 11, 31), a result for review and export only (frame 108); frame 19 from the plan
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0, 2 }));

    pdf::PDFOCRRegionEdits edits(state);
    for (const QRectF& rect : { QRectF(10, 10, 100, 50), QRectF(10, 200, 100, 50) })
    {
        pdf::PDFOCRRegion region;
        region.rect = rect;
        QVERIFY(edits.addRegion(0, region, nullptr).isDone());
    }
    pdf::PDFOCRRegion excluded;
    excluded.type = pdf::PDFOCRRegionType::Exclude;
    excluded.rect = QRectF(200, 10, 100, 50);
    QVERIFY(edits.addRegion(0, excluded, nullptr).isDone());

    pdf::PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("deu"), QStringLiteral("eng") });
    settings.rotation = 90;
    QVERIFY(edits.setPageSettings(1, settings).isDone());
    const QRectF crop = state->getEnvironment()->getDocument()->getCatalog()->getPage(1)->getCropBox();
    QVERIFY(edits.setPerspective(1, pdf::PDFOCRQuad::fromRect(crop.adjusted(5, 5, -5, -5))).isDone());
    state->getSession()->setPageReviewOnly(2, true);
    workspace->invalidate();
    AppToolShellFixture::settle();

    pdf::PDFAppOcrPageListModel* model = gui->getPageListPart()->getModel();
    QTRY_VERIFY_WITH_TIMEOUT(pdf::PDFAppOcrPageDelegate::getRow(model->index(0, 0)).detail.startsWith(QStringLiteral("2 regions \u00B7 1 excluded \u00B7 rest of the page left out \u00B7 ")), timeout());
    QVERIFY(pdf::PDFAppOcrPageDelegate::getRow(model->index(0, 0)).tags.isEmpty());

    const pdf::PDFAppOcrPageRow exception = pdf::PDFAppOcrPageDelegate::getRow(model->index(1, 0));
    const QString tag = pdf::PDFAppOcrPageSettingsTexts::getTagText(pdf::PDFAppOcrPageSettingsTexts::getLanguageNames(workspace, *settings.languages), settings);
    QVERIFY(tag.endsWith(QString::fromUtf8(" \xC2\xB7 90\xC2\xB0")));
    QCOMPARE(exception.tags, QStringList({ tag, QStringLiteral("Perspective corrected") }));
    QVERIFY(exception.accessibleText.endsWith(QStringLiteral("Perspective corrected")));

    QVERIFY(pdf::PDFAppOcrPageDelegate::getRow(model->index(2, 0)).detail.endsWith(QStringLiteral(" \u00B7 review/export only")));

    // Frame 19: a page whose region lies over its existing text (the plan of the policy of the drawn regions)
    pdf::PDFAppOcrPageRowInput input;
    input.facts.pageIndex = 3;
    pdf::PDFOCRRunPagePlan forecast;
    forecast.pageIndex = 3;
    forecast.outcome = pdf::PDFOCRRunPagePlan::Outcome::Recognize;
    forecast.isRegionOverText = true;
    input.forecast = forecast;
    input.recognizedRegions = 1;
    QCOMPARE(pdf::PDFAppOcrPageTexts::createRow(input).detail.right(34), QStringLiteral("Region over the text \u00B7 export only"));
    QCOMPARE(pdf::PDFAppOcrPageTexts::getRegionOverTextNote(3), QStringLiteral("Page 4: its region covers the existing text, so it is recognized for export only."));
    QCOMPARE(pdf::PDFAppOcrPageTexts::getRegionsText(0, 2), QStringLiteral("2 excluded"));
}

void AppToolOcrTest::projectMenuAndRemoval()
{
    // A7, frames 104 / 112: the Project menu has Open, Save, a divider and "Remove the text layer from PDF4QT…" -
    // disabled with its reason while no checked page has the layer, enabled after a write; it asks frame 112
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QVERIFY(setWordResults(workspace, { 0, 1 }));

    QPointer<QMenu> menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::Project, pdf::PDFAppOcrMenuTarget(), QPoint(10, 10), gui->getCanvasPart());
    QVERIFY(menu);
    const QList<QAction*> actions = menu->actions();
    QCOMPARE(actions.size(), 4);
    QCOMPARE(actions.at(0)->objectName(), QStringLiteral("ocrProjectOpenAction"));
    QCOMPARE(actions.at(1)->objectName(), QStringLiteral("ocrProjectSaveAction"));
    QVERIFY(actions.at(2)->isSeparator());
    QCOMPARE(actions.at(3)->text(), QString::fromUtf8("Remove the text layer from PDF4QT\xE2\x80\xA6"));
    QVERIFY(!actions.at(3)->isEnabled());
    QCOMPARE(actions.at(3)->toolTip(), pdf::PDFOCRApplyPlanner::getNoLayerToRemoveText());
    workspace->closeMenu();
    AppToolShellFixture::settle();

    // While the tool works (a recognition, a write) nothing may be removed - the refusal says why
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QCOMPARE(pdf::PDFAppOcrRemoveLayerCommand::getRefusal(workspace), QStringLiteral("Not available while the tool is working"));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    AppToolShellFixture::settle();

    // After a write kept in the tab the checked pages have the layer: the item is enabled and asks frame 112
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getPagePass()->isRunning(), timeout());
    AppToolShellFixture::settle();
    menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::Project, pdf::PDFAppOcrMenuTarget(), QPoint(10, 10), gui->getCanvasPart());
    QVERIFY(menu);
    QAction* removal = menu->actions().at(3);
    QVERIFY(removal->isEnabled());
    QCOMPARE(removal->toolTip(), QStringLiteral("On the checked pages; the text of other tools stays"));
    removal->trigger();
    pdf::PDFAppOcrRemoveLayerCommand* command = pdf::PDFAppOcrRemoveLayerCommand::get(workspace);
    QTRY_VERIFY_WITH_TIMEOUT(command->getQuestion(), timeout());
    QCOMPARE(command->getQuestion()->objectName(), QStringLiteral("ocrRemoveLayerQuestion"));
    command->getQuestion()->findChild<QPushButton*>(QStringLiteral("ocrRemoveLayerCancel"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!workspace->isRemovalRequested());
}

void AppToolOcrTest::regionsInTheReview()
{
    // B1, frame 62 in the tool: the status of the tab Review names a region of the shown page without text
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0 }));

    // The word of the page needs a review (a low score): the review is not complete, no word is current
    pdf::PDFOCRPageResult result = *state->getSession()->getPage(0);
    result.getWords().front()->confidence = pdf::PDFOCRConfidence::fromRaw(20.0, 0.0, 100.0, pdf::PDFOCRConfidenceLevel::Word);
    pdf::PDFOCRRegion stamp;
    stamp.id = 50;
    stamp.name = QStringLiteral("Stamp");
    stamp.rect = QRectF(300, 300, 100, 100);
    result.regions = { stamp };
    QVERIFY(state->setPageResult(state->getRevision(), result));
    workspace->setCurrentPage(0);
    AppToolShellFixture::settle();
    QVERIFY(gui->getPanelPart()->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    workspace->getReviewCursor()->clearCurrentWord();
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), QStringLiteral("Page 1: the region \u201CStamp\u201D has no recognized text"));
}

void AppToolOcrTest::regionRerunItems()
{
    // B2: "Recognize the region again" at the menu of a region (frame 25: "Available after the recognition" before a
    // result) and in "More" for a line of a region; a triggered item starts the rerun of the region
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());

    // Before a result: the item of the region is disabled with the reason of frame 25
    pdf::PDFOCRRegion region;
    region.name = QStringLiteral("Text block");
    region.rect = QRectF(10, 30, 200, 60);
    int regionId = 0;
    QVERIFY(pdf::PDFOCRRegionEdits(state).addRegion(1, region, &regionId).isDone());
    pdf::PDFAppOcrMenuTarget target;
    target.pageIndex = 1;
    target.regionId = regionId;
    QPointer<QMenu> menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::Region, target, QPoint(10, 10), gui->getCanvasPart());
    QVERIFY(menu);
    QAction* item = menu->findChild<QAction*>(QStringLiteral("ocrRegionRerunAction"));
    QVERIFY(item);
    QVERIFY(!item->isEnabled());
    QCOMPARE(item->toolTip(), QStringLiteral("Available after the recognition"));
    workspace->closeMenu();
    AppToolShellFixture::settle();

    // With a result: the line of the block of the region offers it in "More", enabled; triggered, the rerun of the region runs
    useTestEngine(workspace);
    setHandler(false, true);
    QVERIFY(setWordResults(workspace, { 1 }));
    pdf::PDFOCRPageResult result = *state->getSession()->getPage(1);
    result.blocks.front().regionId = regionId;
    QVERIFY(state->setPageResult(state->getRevision(), result));
    AppToolShellFixture::settle();
    const pdf::PDFOCRPageResult* page = state->getSession()->getPage(1);
    pdf::PDFAppOcrMenuTarget lineTarget;
    lineTarget.pageIndex = 1;
    lineTarget.lineId = page->blocks.front().lines.front().id;
    QCOMPARE(pdf::PDFAppOcrRegionRerunMenuItem::getTargetRegion(workspace, lineTarget, true), regionId);
    pdf::PDFAppOcrMenuTarget otherTarget = lineTarget;
    otherTarget.lineId = 0;
    QCOMPARE(pdf::PDFAppOcrRegionRerunMenuItem::getTargetRegion(workspace, otherTarget, true), 0);
    QVERIFY(pdf::PDFAppOcrRegionRerunMenuItem::getRefusal(workspace, 1, regionId).isEmpty());

    menu = workspace->openMenu(pdf::PDFAppOcrMenuPoint::Region, target, QPoint(10, 10), gui->getCanvasPart());
    QVERIFY(menu);
    item = menu->findChild<QAction*>(QStringLiteral("ocrRegionRerunAction"));
    QVERIFY(item && item->isEnabled());
    item->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(workspace->getRerun()->isRunning() || workspace->getRerun()->hasCandidate(), timeout());
    QCOMPARE(workspace->getRerun()->getTarget().kind, pdf::PDFOCRRerunTarget::Kind::Region);
    QCOMPARE(workspace->getRerun()->getTarget().id, regionId);
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRerun()->isRunning(), timeout());
}

void AppToolOcrTest::stageO4StatusTexts()
{
    // Frames 24, 104: a selected region says in the status what the mouse does with it; a saved project says what was
    // saved - while the phase it was said in lasts (a result of a run says its own text then)
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());

    pdf::PDFOCRRegion region;
    region.name = QStringLiteral("Stamp");
    region.rect = QRectF(20, 20, 100, 60);
    int regionId = 0;
    QVERIFY(pdf::PDFOCRRegionEdits(state).addRegion(0, region, &regionId).isDone());
    pdf::PDFOCRRegion other;
    other.name = QStringLiteral("Signature");
    other.rect = QRectF(20, 200, 100, 60);
    int otherId = 0;
    QVERIFY(pdf::PDFOCRRegionEdits(state).addRegion(0, other, &otherId).isDone());
    AppToolShellFixture::settle();
    pdf::PDFAppOcrCanvasRegions* regions = pdf::PDFAppOcrCanvasRegions::get(workspace);
    QVERIFY(regions);
    QVERIFY(regions->selectRegion(0, regionId));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), QStringLiteral("Region \u201CStamp\u201D selected \u00B7 drag to move, drag a corner to resize \u00B7 Delete removes it"));
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), gui->getStatusText());

    // Another region selected within the same mode: the status bar follows (selectedRegionChanged)
    QVERIFY(regions->selectRegion(0, otherId));
    AppToolShellFixture::settle();
    QCOMPARE(gui->getStatusText(), QStringLiteral("Region \u201CSignature\u201D selected \u00B7 drag to move, drag a corner to resize \u00B7 Delete removes it"));
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), gui->getStatusText());
    regions->clearSelection();
    AppToolShellFixture::settle();
    QVERIFY(!gui->getStatusText().startsWith(QStringLiteral("Region \u201C")));

    // A saved project (frame 104): its status in the phase of the save
    const QString projectPath = QDir(fixture.folder()).filePath(QStringLiteral("status.ocrproj"));
    pdf::PDFAppPanelFileDialogs::setSaveHandler([projectPath](QWidget*, const QString&, const QString&, const QString&) { return projectPath; });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setSaveHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
    pdf::PDFAppOcrProjectPart* part = pdf::PDFAppOcrProjectPart::get(workspace);
    QVERIFY(part);
    QVERIFY(part->askSave().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(!part->isBusy(), timeout());
    AppToolShellFixture::settle();
    QVERIFY(QFile::exists(projectPath));
    QVERIFY2(gui->getStatusText().startsWith(QStringLiteral("Project saved: status.ocrproj \u00B7 ")), qPrintable(gui->getStatusText()));
    QCOMPARE(gui->getStatusText(), part->getStatusText());

    // Another phase (a result): the text of the save is over
    QVERIFY(setWordResults(workspace, { 0 }));
    AppToolShellFixture::settle();
    QVERIFY(state->getPhase() != pdf::PDFOCRPhase::Setup);
    QVERIFY(gui->getStatusText() != part->getStatusText());
}

void AppToolOcrTest::stageO4PhaseTexts()
{
    // The status texts of stage O4 by the facts: frame 45 (a conflict stops the run - before the export-only notice of
    // 114), frame 19 (the policy of the drawn regions, after the replaced layers of 18); frames 35 / 103 / 39 of a result
    pdf::PDFAppOcrConfirmFacts facts;
    facts.phase = PDFOCRPhase::Setup;
    facts.isEngineAvailable = true;
    facts.isDrawnRegionsPolicy = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Pages that already have text: only the drawn regions are recognized; a region over the existing text is not written"));
    facts.replacedLayerPages = { 2 };
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Pages that already have text: the text layer from PDF4QT on page 3 is recognized again and replaced"));
    facts.isExportOnly = true;
    facts.regionConflictPage = 1;
    facts.regionConflictFirst = QStringLiteral("Text block");
    facts.regionConflictSecond = QStringLiteral("Paragraph");
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Page 2: the regions \u201CText block\u201D and \u201CParagraph\u201D overlap"));

    pdf::PDFAppOcrConfirmFacts result;
    result.phase = PDFOCRPhase::Result;
    result.isEngineAvailable = true;
    result.confirmedCompressionPages = 3;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(result), QStringLiteral("Lossy compression confirmed in the preview for 3 pages"));
    result.isCopyRefused = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(result), QStringLiteral("The permissions of the document do not allow copying its content"));
    result.isCompressionNotConfirmed = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(result), QStringLiteral("Apply to PDF: the lossy compression must be checked and confirmed in the preview first"));
}

void AppToolOcrTest::currentPageWithOwnSettingsStatus()
{
    // R12b-17, frame 11: the current page with its own settings says them in the status ("Page 10: own settings German
    // + English, rotation 90°"), in Setup and in Result, below the sources that win; a page without them does not
    AppToolShellFixture fixture;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    AppToolShellFixture::settle();

    pdf::PDFOCRPageSettings settings;
    settings.languages = QStringList({ QStringLiteral("deu"), QStringLiteral("eng") });
    settings.rotation = 90;
    QVERIFY(pdf::PDFOCRRegionEdits(state).setPageSettings(1, settings).isDone());
    const QStringList names = pdf::PDFAppOcrPageSettingsTexts::getLanguageNames(workspace, *settings.languages);
    QCOMPARE(names.size(), 2);

    for (const bool hasResults : { false, true })
    {
        if (hasResults)
        {
            QVERIFY(setWordResults(workspace, { 0, 2 }));
            AppToolShellFixture::settle();
            QCOMPARE(state->getPhase(), pdf::PDFOCRPhase::Result);
        }
        else
        {
            QCOMPARE(state->getPhase(), pdf::PDFOCRPhase::Setup);
        }

        workspace->setCurrentPage(1);
        AppToolShellFixture::settle();
        QCOMPARE(gui->getStatusText(), QStringLiteral("Page 2: own settings %1 + %2, rotation 90\u00B0").arg(names.at(0), names.at(1)));

        workspace->setCurrentPage(0);
        AppToolShellFixture::settle();
        QVERIFY(!gui->getStatusText().startsWith(QStringLiteral("Page 1: own settings")));
        QVERIFY(!gui->getStatusText().contains(QStringLiteral("own settings")));
    }
}

void AppToolOcrTest::projectAndExportMessagesReachTheHost()
{
    // R12c-7, R12c-10, R12c-12 through the real tool (its host shows a transient message in the status bar of the tab,
    // as the rows of the shell observe it): a new revision closes frame 106 and ends a running open of a project - the
    // host says so; the file chosen in a file dialog a new revision left waiting is not used - the host says so;
    // "Open File" of frame 102 that no program opens says why and where the file is
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0, 1 }));
    QVERIFY(state->hasUnsavedWork());
    pdf::PDFAppDocumentStatusBar* statusBar = tab->getView()->getStatusBar();
    QVERIFY(statusBar);
    pdf::PDFAppOcrProjectPart* part = pdf::PDFAppOcrProjectPart::get(workspace);
    QVERIFY(part);
    const auto newRevision = [state]()
    {
        pdf::PDFOCRRevisionSettings settings;
        settings.document = state->getEnvironment()->getDocument() ? pdf::PDFDocumentPointer(new pdf::PDFDocument(*state->getEnvironment()->getDocument())) : pdf::PDFDocumentPointer();
        state->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), state->getFacts());
    };

    // Frame 106 (unsaved work) closed by a new revision
    QVERIFY(part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(part->getDialog() && part->getDialog()->isVisible(), timeout());
    statusBar->showMessage(QString(), 0);
    newRevision();
    QCOMPARE(statusBar->getMessage(), pdf::PDFAppOcrProjectPart::getClosedByRevisionText());
    QVERIFY(!part->isBusy());
    AppToolShellFixture::settle();

    // The file dialog of the open left waiting by a new revision: the file chosen in it is not used
    QVERIFY(state->endWorkSave(state->beginWorkSave(), true));
    QVERIFY(!state->hasUnsavedWork());
    const QString projectPath = QDir(fixture.folder()).filePath(QStringLiteral("messages.ocrproj"));
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&newRevision, &statusBar, projectPath](QWidget*, const QString&, const QString&, const QString&)
    {
        statusBar->showMessage(QString(), 0);
        newRevision();
        return projectPath;
    });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
    QVERIFY(part->askOpen().isDone());
    QTRY_COMPARE_WITH_TIMEOUT(statusBar->getMessage(), pdf::PDFAppOcrProjectPart::getFileNotUsedText(), timeout());
    QVERIFY(!part->getJob()->isRunning());
    AppToolShellFixture::settle();

    // "Open File" that no program opens: the reason with the folder of the file (no button of the closed dialog)
    // A running open (the threads of the pool held, so the file is not read yet) ended by a new revision
    {
        pdf::PDFAppPanelFileDialogs::setOpenHandler([projectPath](QWidget*, const QString&, const QString&, const QString&) { return projectPath; });
        std::atomic<bool> release = false;
        std::atomic<int> blocked = 0;
        const int threads = QThreadPool::globalInstance()->maxThreadCount();
        for (int i = 0; i < threads; ++i)
        {
            pdf::PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [&release, &blocked]() { ++blocked; while (!release) { QThread::msleep(1); } });
        }
        auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
        QVERIFY(QTest::qWaitFor([&blocked, threads]() { return blocked == threads; }, timeout()));
        QVERIFY(part->askOpen().isDone());
        QTRY_VERIFY_WITH_TIMEOUT(part->getJob()->isRunning(), timeout());
        statusBar->showMessage(QString(), 0);
        newRevision();
        QCOMPARE(statusBar->getMessage(), pdf::PDFAppOcrProjectPart::getClosedByRevisionText());
        QVERIFY(!part->getJob()->isRunning());
        QVERIFY(!part->isBusy());
    }
    AppToolShellFixture::settle();

    pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler());
    QVERIFY(setWordResults(workspace, { 0 }));
    pdf::PDFAppOcrExportCommands::setExternalOpener([](const QUrl&) { return false; });
    auto resetOpener = qScopeGuard([]() { pdf::PDFAppOcrExportCommands::setExternalOpener(nullptr); });
    pdf::PDFAppOcrExportCommands* commands = pdf::PDFAppOcrExportCommands::get(workspace);
    QVERIFY(commands);
    pdf::PDFAppOcrExportDialog* dialog = commands->openDialog(pdf::PDFOCRExportOptions::Format::Text, tab->window());
    QVERIFY(dialog);
    dialog->getExportButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(commands->getDoneDialog() && commands->getDoneDialog()->isVisible(), timeout());
    const QString exported = commands->getDoneDialog()->getReport().files.value(0);
    QVERIFY(QFileInfo::exists(exported));
    statusBar->showMessage(QString(), 0);
    commands->getDoneDialog()->getOpenFileButton()->click();
    QTRY_COMPARE_WITH_TIMEOUT(statusBar->getMessage(), pdf::PDFAppOcrExportCommands::getNoProgramText(QStringLiteral("txt"), QFileInfo(exported).absolutePath()), timeout());
}

/// The text of a label the status bar shows, caught while it is set (QLabel::setText tells its new name to the
/// accessibility synchronously): the row sees the part at the moment its foreign code runs
class ProjectRefusalObserver
{
public:
    static void handle(QAccessibleEvent* event)
    {
        const QLabel* label = event && event->type() == QAccessible::NameChanged ? qobject_cast<const QLabel*>(event->object()) : nullptr;
        if (label && s_part && label->text() == pdf::PDFAppOcrProjectPart::getClosedByRevisionText())
        {
            ++s_messages;
            s_wasBusy = s_part->isBusy();
            s_wasDialogOpen = s_part->getDialog() != nullptr;

            // The foreign code of the host ends the part (a slot of the status bar that closes the tool)
            pdf::PDFDeferredDeletion::retire(s_part.data());
        }
        if (s_previous)
        {
            s_previous(event);
        }
    }

    static inline QPointer<pdf::PDFAppOcrProjectPart> s_part;
    static inline QAccessible::UpdateHandler s_previous = nullptr;
    static inline int s_messages = 0;
    static inline bool s_wasBusy = true;
    static inline bool s_wasDialogOpen = true;
};

void AppToolOcrTest::projectFileOpensItsDocument()
{
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString documentPath = writeScan(fixture.folder(), QStringLiteral("Scan.pdf"), 2);
    pdf::PDFDocumentReader reader(nullptr, nullptr, true, false);
    const pdf::PDFDocument document = reader.readFromFile(documentPath);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    const auto writeProject = [&fixture, &document](const QString& name, const std::vector<pdf::PDFInteger>& pages)
    {
        pdf::PDFOCRProject project;
        project.document.fileName = QStringLiteral("Scan.pdf");
        project.configuration.languages = { QStringLiteral("eng") };
        for (const pdf::PDFInteger pageIndex : pages)
        {
            project.pages[pageIndex] = createResult(pageIndex);
            project.pages[pageIndex].pageFingerprint = pdf::PDFOCRPagePreparer::computePageFingerprint(&document, pageIndex);
            project.pages[pageIndex].provenance.parameters = project.configuration.toParameterMap();     // As the recognition writes them
            project.selectedPages.push_back(pageIndex);
        }
        const QString fileName = QDir(fixture.folder()).filePath(name);
        QDir().mkpath(QFileInfo(fileName).absolutePath());
        return pdf::PDFOCRProjectSerializer::save(project, fileName, nullptr) ? fileName : QString();
    };
    const auto getResultPages = [&fixture]()
    {
        pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab());
        PDFDocumentToolShell* shell = tab ? AppToolShellFixture::getShell(tab) : nullptr;
        const pdf::PDFAppToolGUIOcr* gui = shell ? qobject_cast<const pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
        return gui && gui->getWorkspace() ? gui->getWorkspace()->getState()->getResultPages() : std::set<pdf::PDFInteger>();
    };
    int questions = 0;
    QString title;
    QString answer;
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&questions, &title, &answer](QWidget*, const QString& dialogTitle, const QString&, const QString&)
    {
        ++questions;
        title = dialogTitle;
        return answer;
    });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });

    // The PDF is beside the project: it opens with the tool and the project, nothing is asked
    const qsizetype tabCount = fixture.window->getDocumentTabs().size();
    const QString project = writeProject(QStringLiteral("Work.ocrproj"), { 0, 1 });
    QVERIFY(!project.isEmpty());
    fixture.window->openDocuments(QStringList({ project }), 0);
    QTRY_COMPARE_WITH_TIMEOUT(getResultPages(), std::set<pdf::PDFInteger>({ 0, 1 }), timeout());
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount + 1);
    QCOMPARE(QFileInfo(fixture.window->getDocumentTabs().back()->getDocument()->getFilePath()), QFileInfo(documentPath));
    QCOMPARE(questions, 0);

    // Another project of the document, whose tool is open: the same tab loads it
    const QString second = writeProject(QStringLiteral("Second.ocrproj"), { 1 });
    fixture.window->openDocuments(QStringList({ second }), 0);
    QTRY_COMPARE_WITH_TIMEOUT(getResultPages(), std::set<pdf::PDFInteger>({ 1 }), timeout());
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount + 1);
    QCOMPARE(questions, 0);

    // The PDF is elsewhere: it is asked for; the canceled question opens nothing, the answer opens the project
    const QString moved = writeProject(QStringLiteral("moved/Moved.ocrproj"), { 0 });
    fixture.window->openDocuments(QStringList({ moved }), 0);
    QTRY_COMPARE_WITH_TIMEOUT(questions, 1, timeout());
    AppToolShellFixture::settle();
    QCOMPARE(title, QStringLiteral("Choose the PDF of the Project Moved.ocrproj (Scan.pdf)"));
    QCOMPARE(getResultPages(), std::set<pdf::PDFInteger>({ 1 }));
    answer = documentPath;
    fixture.window->openDocuments(QStringList({ moved }), 0);
    QTRY_COMPARE_WITH_TIMEOUT(getResultPages(), std::set<pdf::PDFInteger>({ 0 }), timeout());
    QCOMPARE(questions, 2);
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount + 1);
    QVERIFY(!fixture.window->getOpenFailedDialog());

    // A file, which is no project, is said with its reason
    const QString damaged = QDir(fixture.folder()).filePath(QStringLiteral("Damaged.ocrproj"));
    QFile file(damaged);
    QVERIFY(file.open(QFile::WriteOnly) && file.write("{}") == 2);
    file.close();
    fixture.window->openDocuments(QStringList({ damaged }), 0);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.window->getOpenFailedDialog(), timeout());
    const std::vector<pdf::PDFAppOpenFailure> failures = fixture.window->getOpenFailedDialog()->getFailures();
    QCOMPARE(failures.size(), size_t(1));
    QCOMPARE(QFileInfo(failures.front().name), QFileInfo(damaged));
    QCOMPARE(failures.front().reason, QStringLiteral("The file is not an OCR project."));
    QCOMPARE(questions, 2);
    fixture.window->getOpenFailedDialog()->getCloseButton()->click();

    // The openers are gone
    QTRY_VERIFY_WITH_TIMEOUT(fixture.window->findChildren<pdf::PDFAppOcrProjectOpener*>().isEmpty(), timeout());
}

void AppToolOcrTest::projectFileTwice_data()
{
    QTest::addColumn<QStringList>("files");
    QTest::newRow("project twice") << QStringList({ QStringLiteral("Work.ocrproj"), QStringLiteral("Work.ocrproj") });
    QTest::newRow("document and project") << QStringList({ QStringLiteral("Scan.pdf"), QStringLiteral("Work.ocrproj") });
}

void AppToolOcrTest::projectFileTwice()
{
    // More files of one opening, which lead to the same document: the second request comes while the document is being
    // read. One tab with the tool and the results, whichever request comes first
    QFETCH(QStringList, files);
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString documentPath = writeScan(fixture.folder(), QStringLiteral("Scan.pdf"), 1);
    pdf::PDFDocumentReader reader(nullptr, nullptr, true, false);
    const pdf::PDFDocument document = reader.readFromFile(documentPath);
    pdf::PDFOCRProject project;
    project.document.fileName = QStringLiteral("Scan.pdf");
    project.configuration.languages = { QStringLiteral("eng") };
    project.pages[0] = createResult(0);
    project.pages[0].pageFingerprint = pdf::PDFOCRPagePreparer::computePageFingerprint(&document, 0);
    project.pages[0].provenance.parameters = project.configuration.toParameterMap();
    project.selectedPages = { 0 };
    QVERIFY(pdf::PDFOCRProjectSerializer::save(project, QDir(fixture.folder()).filePath(QStringLiteral("Work.ocrproj")), nullptr));

    QStringList paths;
    for (const QString& file : files)
    {
        paths << QDir(fixture.folder()).filePath(file);
    }
    const qsizetype tabCount = fixture.window->getDocumentTabs().size();
    fixture.window->openDocuments(paths, 0);
    const auto getResultPages = [&fixture]()
    {
        pdf::PDFAppDocumentTab* tab = qobject_cast<pdf::PDFAppDocumentTab*>(fixture.window->getCurrentTab());
        PDFDocumentToolShell* shell = tab ? AppToolShellFixture::getShell(tab) : nullptr;
        const pdf::PDFAppToolGUIOcr* gui = shell ? qobject_cast<const pdf::PDFAppToolGUIOcr*>(shell->getGUI()) : nullptr;
        return gui && gui->getWorkspace() ? gui->getWorkspace()->getState()->getResultPages() : std::set<pdf::PDFInteger>();
    };
    QVERIFY(AppToolShellFixture::waitFor([&getResultPages]() { return getResultPages() == std::set<pdf::PDFInteger>({ 0 }); }));
    QCOMPARE(fixture.window->getDocumentTabs().size(), tabCount + 1);
    QVERIFY(!fixture.window->getOpenFailedDialog());
}

void AppToolOcrTest::projectFileNamesAProject()
{
    // A project, whose document is the project itself (or another project), is not opened again and again: the PDF is
    // asked for, and a chosen file, which is no PDF, is refused with its reason
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    pdf::PDFOCRProject project;
    project.document.fileName = QStringLiteral("Loop.ocrproj");
    project.pages[0] = createResult(0);
    project.selectedPages = { 0 };
    const QString fileName = QDir(fixture.folder()).filePath(QStringLiteral("Loop.ocrproj"));
    QVERIFY(pdf::PDFOCRProjectSerializer::save(project, fileName, nullptr));

    int questions = 0;
    QString answer;
    pdf::PDFAppPanelFileDialogs::setOpenHandler([&questions, &answer](QWidget*, const QString&, const QString&, const QString&)
    {
        ++questions;
        return answer;
    });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppPanelFileDialogs::setOpenHandler(pdf::PDFAppPanelFileDialogs::FileHandler()); });
    fixture.window->openDocuments(QStringList({ fileName }), 0);
    QTRY_COMPARE_WITH_TIMEOUT(questions, 1, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(fixture.window->findChildren<pdf::PDFAppOcrProjectOpener*>().isEmpty(), timeout());
    QVERIFY(!fixture.window->getOpenFailedDialog());

    answer = fileName;
    fixture.window->openDocuments(QStringList({ fileName }), 0);
    QTRY_VERIFY_WITH_TIMEOUT(fixture.window->getOpenFailedDialog(), timeout());
    QCOMPARE(questions, 2);
    QCOMPARE(fixture.window->getOpenFailedDialog()->getFailures().front().reason, QStringLiteral("The chosen file Loop.ocrproj is not a PDF document"));
    fixture.window->getOpenFailedDialog()->getCloseButton()->click();
}

void AppToolOcrTest::projectFileDroppedOnWindow()
{
    // A project dropped onto the window opens its PDF as a double click on it does; the inputs of a tool do not take it
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString documentPath = writeScan(fixture.folder(), QStringLiteral("Dropped.pdf"), 1);
    pdf::PDFOCRProject project;
    project.document.fileName = QStringLiteral("Dropped.pdf");
    project.pages[0] = createResult(0);
    project.selectedPages = { 0 };
    const QString fileName = QDir(fixture.folder()).filePath(QStringLiteral("Dropped.ocrproj"));
    QVERIFY(pdf::PDFOCRProjectSerializer::save(project, fileName, nullptr));

    QMimeData mimeData;
    mimeData.setUrls({ QUrl::fromLocalFile(fileName) });
    QCOMPARE(pdf::PDFAppFileDrop::getFiles(&mimeData, pdf::PDFAppFileDrop::MAXIMUM_FILES, true).refused.size(), size_t(1));
    const qsizetype tabCount = fixture.window->getDocumentTabs().size();
    const QPoint position(fixture.window->width() / 2, fixture.window->height() / 2);
    QDragEnterEvent enter(position, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.window.data(), &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(position), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(fixture.window.data(), &drop);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.window->getDocumentTabs().size(), tabCount + 1, timeout());
    QCOMPARE(QFileInfo(fixture.window->getDocumentTabs().back()->getDocument()->getFilePath()), QFileInfo(documentPath));
}

void AppToolOcrTest::projectFileOfOpenDialog()
{
    // The dialog Open (Ctrl+O): it offers the projects, a chosen one opens its PDF with the tool and its results
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    pdf::PDFAppFileDialogRequest::Settings settings = pdf::PDFAppFileDialogs::getOpenDocumentFileNamesSettings(fixture.folder());
    QVERIFY2(settings.filter.section(QStringLiteral(";;"), 0, 0).contains(QStringLiteral("*.ocrproj")), qPrintable(settings.filter));

    const QString documentPath = writeScan(fixture.folder(), QStringLiteral("Chosen.pdf"), 1);
    pdf::PDFOCRProject project;
    project.document.fileName = QStringLiteral("Chosen.pdf");
    project.pages[0] = createResult(0);
    project.selectedPages = { 0 };
    const QString fileName = QDir(fixture.folder()).filePath(QStringLiteral("Chosen.ocrproj"));
    QVERIFY(pdf::PDFOCRProjectSerializer::save(project, fileName, nullptr));

    const qsizetype tabCount = fixture.window->getDocumentTabs().size();
    int dialogCount = 0;
    pdf::PDFAppFileDialogs::setOpenFilesHandler([&dialogCount, fileName](QWidget*, const QString&) { ++dialogCount; return QStringList({ fileName }); });
    auto resetHandler = qScopeGuard([]() { pdf::PDFAppFileDialogs::setOpenFilesHandler(pdf::PDFAppFileDialogs::OpenFilesHandler()); });
    QTest::keyClick(fixture.window.data(), Qt::Key_O, Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.window->getDocumentTabs().size(), tabCount + 1, timeout());
    QCOMPARE(dialogCount, 1);
    pdf::PDFAppDocumentTab* tab = fixture.window->getDocumentTabs().back();
    QCOMPARE(QFileInfo(tab->getDocument()->getFilePath()), QFileInfo(documentPath));
    QTRY_VERIFY_WITH_TIMEOUT(AppToolShellFixture::getShell(tab), timeout());
    QVERIFY(qobject_cast<const pdf::PDFAppToolGUIOcr*>(AppToolShellFixture::getShell(tab)->getGUI()));
}

void AppToolOcrTest::projectFileOfRefusedLeave()
{
    // The document is open and a question of its tab (the leave of another tool) is not answered: the project waits for
    // the answer; a refused leave drops it, so a later start of Recognize Text does not load it
    AppToolShellFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    const QString documentPath = writeScan(fixture.folder(), QStringLiteral("Open.pdf"), 1);
    fixture.window->openDocuments(QStringList({ documentPath }), 0);
    pdf::PDFAppDocumentTab* tab = fixture.window->getDocumentTabs().back();
    QTRY_VERIFY_WITH_TIMEOUT(tab->getDocument()->getDocument(), timeout());
    AppToolShellFixture::settle();
    QVERIFY(tab->getLeaveFlow()->start(pdf::PDFAppLeaveFlow::Goal::Navigate));

    pdf::PDFAppOpenRequest request;
    request.filePath = documentPath;
    request.toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    request.ocrProjectFile = QDir(fixture.folder()).filePath(QStringLiteral("Open.ocrproj"));
    fixture.window->openDocuments(std::vector<pdf::PDFAppOpenRequest>({ request }));
    QCOMPARE(pdf::PDFAppOcrProjectPart::takeRequestedFile(tab->getDocument()), request.ocrProjectFile);
    fixture.window->openDocuments(std::vector<pdf::PDFAppOpenRequest>({ request }));
    tab->getLeaveFlow()->finish(false);
    QVERIFY(pdf::PDFAppOcrProjectPart::takeRequestedFile(tab->getDocument()).isEmpty());
}

void AppToolOcrTest::projectRefusalIsTheLastCall()
{
    // F-3 of the review of O4: a new revision closes frame 106 of the project part; the refusal it shows (foreign code of
    // the host, which may retire the part) is its LAST call - the flow of the part has ended before it, so nothing of a
    // retired part runs after it
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QVERIFY(setWordResults(workspace, { 0, 1 }));
    QVERIFY(state->hasUnsavedWork());
    QPointer<pdf::PDFAppOcrProjectPart> part = pdf::PDFAppOcrProjectPart::get(workspace);
    QVERIFY(part);

    QVERIFY(part->askOpen().isDone());
    QTRY_VERIFY_WITH_TIMEOUT(part->getDialog() && part->getDialog()->isVisible(), timeout());
    QVERIFY(part->isBusy());
    tab->getView()->getStatusBar()->showMessage(QString(), 0);

    // R13c-12: the observer is an update handler of QAccessible, which Qt calls only while accessibility is active - the
    // row sets the state it depends on (also when it runs alone) and restores it
    const bool wasAccessibilityActive = QAccessible::isActive();
    QAccessible::setActive(true);
    ProjectRefusalObserver::s_part = part;
    ProjectRefusalObserver::s_messages = 0;
    ProjectRefusalObserver::s_previous = QAccessible::installUpdateHandler(&ProjectRefusalObserver::handle);
    auto restore = qScopeGuard([wasAccessibilityActive]()
    {
        QAccessible::installUpdateHandler(ProjectRefusalObserver::s_previous);
        ProjectRefusalObserver::s_previous = nullptr;
        ProjectRefusalObserver::s_part = nullptr;
        QAccessible::setActive(wasAccessibilityActive);
    });

    pdf::PDFOCRRevisionSettings settings;
    settings.document = pdf::PDFDocumentPointer(new pdf::PDFDocument(*state->getEnvironment()->getDocument()));
    state->setRevision(pdf::PDFOCRRevisionEnvironment::create(settings), state->getFacts());

    // The message came once, when the question was closed and the flow had ended; the part was retired inside it and
    // nothing of it ran afterwards (it stays retired and idle)
    QCOMPARE(ProjectRefusalObserver::s_messages, 1);
    QVERIFY(!ProjectRefusalObserver::s_wasBusy);
    QVERIFY(!ProjectRefusalObserver::s_wasDialogOpen);
    QVERIFY(part && pdf::PDFDeferredDeletion::isRetired(part.data()));
    QVERIFY(!part->isBusy());
    QVERIFY(!part->getJob()->isRunning());
    QCOMPARE(tab->getView()->getStatusBar()->getMessage(), pdf::PDFAppOcrProjectPart::getClosedByRevisionText());
    AppToolShellFixture::settle();
}

void AppToolOcrTest::recognizeRefusedWhileModelsChange()
{
    // R13a-5 through the REAL tool: while an import of a language model runs (held, as the core row
    // recognitionRefusedUnderARemoval holds a removal, by the lock of the data directory, which the import waits for), the
    // press of "Recognize" starts nothing and shows the runtime's sentence Busy; after the end of the import the same
    // press starts the recognition. The model folders of the runtime of this fixture are folders of the row.
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, &tab, &shell);
    QVERIFY(gui && tab && shell);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    QPointer<pdf::PDFOCRRuntime> runtime = workspace->getRuntime();
    QVERIFY(runtime);
    QTemporaryDir folders;
    QVERIFY(folders.isValid());
    const QString userDirectory = folders.filePath(QStringLiteral("user"));
    QVERIFY(QDir().mkpath(userDirectory) && QDir().mkpath(folders.filePath(QStringLiteral("built-in"))));
    QCOMPARE(runtime->setModelDirectories(userDirectory, folders.filePath(QStringLiteral("built-in"))), pdf::PDFOCRRuntimeRefusal::None);
    QTRY_VERIFY_WITH_TIMEOUT(runtime->isModelListReady() && !runtime->isModelRefreshRunning(), timeout());
    const QString modelFile = folders.filePath(QStringLiteral("xyz.traineddata"));
    QFile file(modelFile);
    QVERIFY(file.open(QIODevice::WriteOnly) && file.write(QByteArray(1000, 'm')) == 1000);
    file.close();
    useTestEngine(workspace);
    QTRY_VERIFY_WITH_TIMEOUT(gui->isConfirmEnabled(), timeout());
    const QString busyText = pdf::PDFOCRRuntime::getRefusalText(pdf::PDFOCRRuntimeRefusal::Busy);

    {
        QLockFile lock(userDirectory + QStringLiteral("/ocr.lock"));
        QVERIFY(lock.lock());
        QCOMPARE(runtime->importModel(modelFile, QStringLiteral("tesseract"), pdf::PDFOCRModelProfile::Fast), pdf::PDFOCRRuntimeRefusal::None);
        QCOMPARE(runtime->getRecognitionStartRefusal(), pdf::PDFOCRRuntimeRefusal::Busy);

        shell->confirm();
        QCOMPARE(tab->getView()->getStatusBar()->getMessage(), busyText);

        // The sentence stays readable after the event loop ran (REZ: it was replaced by the text of the phase at the next
        // turn) - plain processEvents first, then the settle of the fixture
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        QCOMPARE(tab->getView()->getStatusBar()->getMessage(), busyText);
        AppToolShellFixture::settle();
        QCOMPARE(tab->getView()->getStatusBar()->getMessage(), busyText);
        QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Setup);
        QCOMPARE(runtime->getActiveRecognitionCount(), 0);
        QCOMPARE(m_entered.load(), 0);
        QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);
    }

    // The lock is free: the import ends, the press starts the recognition
    QTRY_VERIFY_WITH_TIMEOUT(!runtime->isModelWorkRunning(), timeout());
    QCOMPARE(runtime->getRecognitionStartRefusal(), pdf::PDFOCRRuntimeRefusal::None);
    shell->confirm();
    QTRY_VERIFY_WITH_TIMEOUT(m_entered.load() > 0, timeout());
    QTRY_VERIFY_WITH_TIMEOUT(runtime->getActiveRecognitionCount() == 0, timeout());
    QVERIFY(fixture.retire(shell));
    AppToolShellFixture::settle();
}

// -------------------------------------------------------------------------
// The dialog Keyboard shortcuts (tool-convert-ocr.md, Keyboard)
// -------------------------------------------------------------------------

void AppToolOcrTest::listedKeysOfThePage()
{
    // The keys of the page and of the list of the pages: their state with its reason, each sent to the real tool; the
    // keys of the application on the page (P, the pages) too
    using K = pdftest::ToolKeysTester;
    const QString toolGroup = QStringLiteral("In the tool");
    const QString pageGroup = QStringLiteral("On the page");
    const QString reviewGroup = QStringLiteral("In the tab Review");
    const QString listGroup = QStringLiteral("In the list of the pages");
    const QString languageGroup = QStringLiteral("In the list of the languages");
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 3, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 3 && !workspace->getPagePass()->isRunning(), timeout());
    useTestEngine(workspace);
    AppToolShellFixture::settle();
    const auto rows = [shell](const QString& group) { return K::getRows(shell->getKeyGroups(), group); };

    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()), QStringList({ toolGroup, pageGroup, reviewGroup, listGroup, languageGroup }));
    QCOMPARE(rows(toolGroup), QStringList({ "Recognize 3 Pages | Ctrl+Enter", "Close the tool | Esc" }));
    QCOMPARE(rows(pageGroup), QStringList({ "Zoom in | +", "Zoom out | -", "Fit the page | 0", "Open the field of the word | Enter or F2 | Choose a word first",
                                            "Next region | R | No region on the page", "Previous region | Shift+R | No region on the page",
                                            "Remove the selected region | Del | Select a region first" }));
    for (const QString& row : rows(reviewGroup))
    {
        QVERIFY2(row.endsWith(QStringLiteral(" | Recognize the pages first")), qPrintable(row));
    }
    QCOMPARE(rows(listGroup), QStringList({ "Check or uncheck the selected pages | Space", "Select all the pages | Ctrl+A" }));
    QCOMPARE(rows(languageGroup), QStringList({ "Move the checked language up or down | Alt+Up or Alt+Down" }));

    // The reasons of the commands, which the tool answers
    using C = pdf::PDFAppCommands;
    QCOMPARE(gui->getDocumentCommandReason(C::previousPage()), QStringLiteral("This is the first page"));
    QCOMPARE(gui->getDocumentCommandReason(C::nextPage()), QStringLiteral("This is the last page"));
    QCOMPARE(gui->getDocumentCommandReason(C::find()), QStringLiteral("Recognize the pages first"));

    pdf::PDFOCRRegionEdits edits(state);
    int firstId = 0;
    int secondId = 0;
    pdf::PDFOCRRegion region;
    region.name = QStringLiteral("First");
    region.rect = QRectF(20, 20, 100, 60);
    QVERIFY(edits.addRegion(0, region, &firstId).isDone());
    region.name = QStringLiteral("Second");
    region.rect = QRectF(20, 200, 100, 60);
    QVERIFY(edits.addRegion(0, region, &secondId).isDone());

    // A third one: of two regions the next one is the previous one too
    region.name = QStringLiteral("Third");
    region.rect = QRectF(20, 300, 100, 60);
    QVERIFY(edits.addRegion(0, region, nullptr).isDone());
    AppToolShellFixture::settle();
    pdf::PDFAppOcrCanvasRegions* regions = pdf::PDFAppOcrCanvasRegions::get(workspace);
    QVERIFY(regions);
    QVERIFY(regions->selectRegion(0, firstId));
    AppToolShellFixture::settle();
    QCOMPARE(rows(pageGroup).mid(4), QStringList({ "Next region | R", "Previous region | Shift+R", "Remove the selected region | Del" }));
    QCOMPARE(rows(toolGroup).back(), QStringLiteral("One step back | Esc"));

    pdf::PDFAppOcrCanvasPart* canvas = gui->getCanvasPart();
    QWidget* view = canvas->getCanvasView();
    const auto press = [view](const QKeySequence& sequence)
    {
        QVERIFY(K::focus(view));
        K::press(view, sequence);
        AppToolShellFixture::settle();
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
    checks[QStringLiteral("Open the field of the word")] = [](const QKeySequence&) { };     // listedKeysOfTheReview, with words
    checks[QStringLiteral("Next region")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(regions->selectRegion(0, firstId));
        press(sequence);
        QCOMPARE(regions->getSelectedRegion().regionId, secondId);
    };
    checks[QStringLiteral("Previous region")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(regions->selectRegion(0, secondId));
        press(sequence);
        QCOMPARE(regions->getSelectedRegion().regionId, firstId);
    };
    checks[QStringLiteral("Remove the selected region")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(regions->selectRegion(0, firstId));
        press(sequence);
        QVERIFY(!regions->selectRegion(0, firstId));
        QVERIFY(regions->selectRegion(0, secondId));
    };
    pdf::PDFListView* pageList = gui->getPageListPart()->getView();
    const auto countChecked = [&]()
    {
        int count = 0;
        for (int row = 0; row < pageList->model()->rowCount(); ++row)
        {
            count += pageList->model()->index(row, 0).data(Qt::CheckStateRole).toInt() == int(Qt::Checked) ? 1 : 0;
        }
        return count;
    };
    checks[QStringLiteral("Check or uncheck the selected pages")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(K::focus(pageList));
        pageList->selectionModel()->setCurrentIndex(pageList->model()->index(1, 0), QItemSelectionModel::ClearAndSelect);
        const int count = countChecked();
        K::press(pageList, sequence);
        QTRY_COMPARE_WITH_TIMEOUT(countChecked(), count - 1, timeout());
        K::press(pageList, sequence);
        QTRY_COMPARE_WITH_TIMEOUT(countChecked(), count, timeout());
    };
    checks[QStringLiteral("Select all the pages")] = [&](const QKeySequence& sequence)
    {
        QVERIFY(K::focus(pageList));
        K::press(pageList, sequence);
        QCOMPARE(pageList->selectionModel()->selectedRows().size(), qsizetype(3));
    };
    const QString error = K::run(K::withoutShellKeys(shell->getKeyGroups()), checks, QStringList(), QStringList({ reviewGroup, languageGroup }));
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Fit page of the application: its key is installed on the hidden canvas of the document, so the tool has its own
    QCOMPARE(gui->getDocumentCommandState(C::fitPage()), pdf::PDFAppToolCommandState::Enabled);
    press(QKeySequence(Qt::Key_Plus));
    QVERIFY(!canvas->isFitPage());
    press(QKeySequence(Qt::Key_P));
    QVERIFY(canvas->isFitPage());

    // No page is checked
    QVERIFY(K::focus(pageList));
    pageList->selectAll();
    K::press(pageList, QKeySequence(Qt::Key_Space));
    QTRY_COMPARE_WITH_TIMEOUT(countChecked(), 0, timeout());
    AppToolShellFixture::settle();
    QCOMPARE(rows(toolGroup).front(), QStringLiteral("Recognize 0 Pages | Ctrl+Enter | No page to recognize"));
}

void AppToolOcrTest::listedKeysOfTheModes()
{
    // A mode of the page has its keys first; a key of the page, which the mode takes, is not listed twice (the keys of
    // the modes are sent in UnitTestsAppToolOcrRegions, UnitTestsAppToolOcrWords and UnitTestsAppToolOcrPageSettings)
    using K = pdftest::ToolKeysTester;
    const QString toolGroup = QStringLiteral("In the tool");
    const QString pageGroup = QStringLiteral("On the page");
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    AppToolShellFixture::settle();
    const auto rows = [shell](const QString& group) { return K::getRows(shell->getKeyGroups(), group); };
    const auto place = [shell](size_t index) { return shell->getKeyGroups()[index].place; };
    QWidget* view = gui->getCanvasPart()->getCanvasView();
    QVERIFY(K::focus(view));

    // Drawing of a region
    pdf::PDFAppOcrCanvasRegions* regions = pdf::PDFAppOcrCanvasRegions::get(workspace);
    QVERIFY(regions->startDrawing(pdf::PDFOCRRegionType::Recognize).isDone());
    AppToolShellFixture::settle();
    const QString drawGroup = QStringLiteral("Drawing a region");
    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()).mid(0, 3), QStringList({ toolGroup, drawGroup, pageGroup }));
    QCOMPARE(place(1), pdf::PDFAppToolKeyGroup::Place::Canvas);
    QStringList drawKeys = { "Move the corner by 1 pixel | Arrows", "Move the corner by 10 pixels | Shift+Arrows", "Move the corner by 100 pixels | Ctrl+Arrows",
                             "Set the corner | Enter or Space", "Return to the previous corner | Backspace" };
    QCOMPARE(rows(drawGroup).mid(0, 4), drawKeys.mid(0, 4));
    QCOMPARE(rows(drawGroup).back(), drawKeys.back() + QStringLiteral(" | Press an arrow key first"));
    QCOMPARE(rows(pageGroup), QStringList({ "Zoom in | +", "Zoom out | -", "Fit the page | 0", "Open the field of the word | F2 | Choose a word first",
                                            "Next region | R | Finish the current step first", "Previous region | Shift+R | Finish the current step first",
                                            "Remove the selected region | Del | Select a region first" }));
    QCOMPARE(rows(toolGroup).back(), QStringLiteral("One step back | Esc"));
    QTest::keyClick(view, Qt::Key_Right);
    AppToolShellFixture::settle();
    QCOMPARE(rows(drawGroup), drawKeys);
    QVERIFY(workspace->getArbiter()->setActiveMode(nullptr));

    // The box of a word
    pdf::PDFAppOcrCanvasWords* words = pdf::PDFAppOcrCanvasWords::get(workspace);
    QVERIFY(words);
    const int wordId = state->getSession()->getPage(0)->getWords().front()->id;
    QVERIFY(words->startEditBox(0, wordId).isDone());
    AppToolShellFixture::settle();
    const QString boxGroup = QStringLiteral("Changing the box of a word");
    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()).mid(0, 3), QStringList({ toolGroup, boxGroup, pageGroup }));
    QCOMPARE(rows(boxGroup), QStringList({ "Move the box by 1 pixel | Arrows", "Move the box by 10 pixels | Shift+Arrows", "Change the size by 1 pixel | Ctrl+Arrows",
                                           "Change the size by 10 pixels | Ctrl+Shift+Arrows", "Finish | Enter" }));
    QVERIFY(workspace->getArbiter()->setActiveMode(nullptr));

    // The corners of a photographed page
    pdf::PDFAppOcrPerspectiveCorners* corners = pdf::PDFAppOcrPerspectiveCorners::get(workspace);
    QVERIFY(corners);
    QVERIFY(corners->startCorners(0).isDone());
    AppToolShellFixture::settle();
    const QString cornerGroup = QStringLiteral("Setting the corners");
    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()).mid(0, 3), QStringList({ toolGroup, cornerGroup, pageGroup }));
    QCOMPARE(rows(cornerGroup), QStringList({ "Move the corner by 1 pixel | Arrows", "Move the corner by 10 pixels | Shift+Arrows", "Next corner | Tab", "Previous corner | Shift+Tab",
                                              "Confirm the corners | Enter" }));
}

void AppToolOcrTest::listedKeysOfTheReview()
{
    // The keys of the tab Review and of the field of a word: gray with the step the user misses, then each does what its
    // title says (every key of the tab is sent in UnitTestsAppToolOcrReview keysOfTheReview too)
    using K = pdftest::ToolKeysTester;
    const QString pageGroup = QStringLiteral("On the page");
    const QString reviewGroup = QStringLiteral("In the tab Review");
    const QStringList reviewKeys = { "Confirm and Next | Enter", "Previous | Shift+Enter", "Skip | Ctrl+Right", "Not Text | Ctrl+Del", "Go to the field Text | F2", "Open the menu More | Alt+M" };
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    pdf::PDFAppToolGUIOcr* gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    pdf::PDFAppOcrWorkspace* workspace = gui->getWorkspace();
    pdf::PDFOCRDocumentState* state = workspace->getState();
    QTRY_VERIFY_WITH_TIMEOUT(state->getPageAnalyses().size() == 2 && !workspace->getPagePass()->isRunning(), timeout());
    useTestEngine(workspace);
    QVERIFY(recognize(shell, workspace));
    AppToolShellFixture::settle();
    const auto rows = [shell](const QString& group) { return K::getRows(shell->getKeyGroups(), group); };
    const auto withReason = [&reviewKeys](const QString& reason)
    {
        QStringList result;
        for (const QString& key : reviewKeys)
        {
            result << key + QStringLiteral(" | ") + reason;
        }
        return result;
    };

    pdf::PDFAppOcrPanelPart* panel = gui->getPanelPart();
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabSettings));
    QCOMPARE(rows(reviewGroup), withReason(QStringLiteral("Open the tab Review first")));
    QVERIFY(panel->setCurrentTab(pdf::PDFAppOcrPanelPart::TabReview));
    pdf::PDFOCRReviewCursor* cursor = workspace->getReviewCursor();
    const std::array<int, 2> wordIds = { state->getSession()->getPage(0)->getWords().front()->id, state->getSession()->getPage(1)->getWords().front()->id };
    QVERIFY(cursor->setCurrentWord(0, wordIds[0]));
    AppToolShellFixture::settle();
    QCOMPARE(rows(reviewGroup), reviewKeys);
    QCOMPARE(rows(pageGroup)[3], QStringLiteral("Open the field of the word | Enter or F2"));

    // The field of the word on the page
    QWidget* view = gui->getCanvasPart()->getCanvasView();
    pdf::PDFAppOcrCanvasWords* canvasWords = pdf::PDFAppOcrCanvasWords::get(workspace);
    for (const Qt::Key key : { Qt::Key_Return, Qt::Key_Enter, Qt::Key_F2 })
    {
        QVERIFY(K::focus(view));
        QTest::keyClick(view, key);
        QTRY_VERIFY_WITH_TIMEOUT(canvasWords->isPopupOpen(), timeout());
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!canvasWords->isPopupOpen(), timeout());
        AppToolShellFixture::settle();
    }

    pdf::PDFAppOcrReviewPart* part = panel->getTabPage(pdf::PDFAppOcrPanelPart::TabReview)->findChild<pdf::PDFAppOcrReviewPart*>(QLatin1String(pdf::PDFAppOcrReviewPart::PART_NAME));
    QVERIFY(part);
    pdf::PDFTreeView* tree = part->getTree();

    // A word on each of the two pages, both not reviewed yet
    const auto prepare = [&](int pageIndex)
    {
        while (state->getSession()->canUndo())
        {
            state->getSession()->undo();
        }
        QVERIFY(cursor->setCurrentWord(pageIndex, wordIds[size_t(pageIndex)]));
        AppToolShellFixture::settle();
        QVERIFY(K::focus(tree));
    };
    const auto getState = [&](int pageIndex) { return state->getSession()->getPage(pageIndex)->findWord(wordIds[size_t(pageIndex)])->reviewState; };
    std::map<QString, K::Check> checks;
    checks[QStringLiteral("Confirm and Next")] = [&](const QKeySequence& sequence)
    {
        prepare(0);
        K::press(tree, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(getState(0), pdf::PDFOCRReviewState::Confirmed);
        QCOMPARE(cursor->getCurrentWord().pageIndex, pdf::PDFInteger(1));
    };
    checks[QStringLiteral("Previous")] = [&](const QKeySequence& sequence)
    {
        prepare(1);
        K::press(tree, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(cursor->getCurrentWord().pageIndex, pdf::PDFInteger(0));
    };
    checks[QStringLiteral("Skip")] = [&](const QKeySequence& sequence)
    {
        prepare(0);
        K::press(tree, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(getState(0), pdf::PDFOCRReviewState::Unreviewed);
        QCOMPARE(cursor->getCurrentWord().pageIndex, pdf::PDFInteger(1));
    };
    checks[QStringLiteral("Not Text")] = [&](const QKeySequence& sequence)
    {
        prepare(0);
        K::press(tree, sequence);
        AppToolShellFixture::settle();
        QCOMPARE(getState(0), pdf::PDFOCRReviewState::Discarded);
    };
    checks[QStringLiteral("Go to the field Text")] = [&](const QKeySequence& sequence)
    {
        prepare(0);
        K::press(tree, sequence);
        QVERIFY(part->getTextField()->hasFocus());
    };
    checks[QStringLiteral("Open the menu More")] = [&](const QKeySequence& sequence)
    {
        prepare(0);
        K::press(tree, sequence);
        QVERIFY(workspace->getMenu());
        workspace->closeMenu();
        AppToolShellFixture::settle();
    };
    const QString error = K::run(K::withoutShellKeys(shell->getKeyGroups()), checks, QStringList(),
                                 QStringList({ pageGroup, QStringLiteral("In the list of the pages"), QStringLiteral("In the list of the languages") }));
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

QTEST_MAIN(AppToolOcrTest)

#include "tst_apptoolocrtest.moc"
