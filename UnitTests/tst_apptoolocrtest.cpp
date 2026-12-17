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

// Recognize Text (convert.ocr) in the application, stage O1 (GUI_overhaul/ocr_tool/plan.md): the skeleton of the page.
// The expected texts are the texts of the frames convert-ocr* (GUI_overhaul/ocr_tool/navrh.md: the table of the confirm
// button 3.2, the status texts 3.1, the frames 1 convert-ocr-tabs-tooltip, 111 convert-ocr-close-unsaved, 116
// convert-ocr-no-engine); the expected stages of the features are the stages of the plan. The rows of a real job use the
// test engine of the core (PDFOCRTestEngineFactory); no row reads a model or a file outside of its temporary folder
// (PDF4QT_OCR_USER_DIRECTORY and PDF4QT_OCR_DATA_DIRECTORY point into it).

#include "apptoolshellfixture.h"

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
#include "pdfappocrpagelist.h"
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
#include "pdfdocumenttoolguiregistry.h"
#include "pdfmessagebox.h"
#include "pdfocrrepository.h"
#include "pdfsettingdefinitions.h"

#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumenttool_ocr.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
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

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QPainter>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>
#include <QToolButton>
#include <QTranslator>
#include <QtTest>

#include <atomic>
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
    void registrationFollowsDeveloperMode();
    void pageFrame();
    void pageWithoutEngine();
    void pageListFollowsView();
    void pageListKeepsLastPage();
    void pageRowMenu();
    void toolContributionsAttachPerTool();
    void contributionsSurviveDeveloperSwitch();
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
    void developerSwitchInEveryPhase();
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

private:
    /// A scan of one page written into the folder, encrypted with the owner password "owner" and opened by its empty user
    /// password, which does not allow changes (ISO 32000-2, Table 22, bit 4)
    static QString writeRestrictedScan(const QString& folder);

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

    /// Switches the developer mode and waits until the registration of the tool follows
    static bool setDeveloperMode(AppToolShellFixture& fixture, bool isOn);

    /// The developer mode on and the tool open on a document of \p pageCount pages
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

    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_testEngine;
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

    m_testEngine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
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
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

void AppToolOcrTest::cleanup()
{
    m_isGateOpen = true;
    pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    PDFAppOcrFeatures::reset();
    pdf::PDFAppOcrContributions::clear();
}

bool AppToolOcrTest::setDeveloperMode(AppToolShellFixture& fixture, bool isOn)
{
    if (fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError())
    {
        return false;
    }
    const bool isFollowed = AppToolShellFixture::waitFor([isOn]() { return pdf::PDFAppToolGUIOcr::isOcrToolRegistered() == isOn; });
    AppToolShellFixture::settle();
    return isFollowed;
}

pdf::PDFAppToolGUIOcr* AppToolOcrTest::openOcr(AppToolShellFixture& fixture, int pageCount, pdf::PDFAppDocumentTab** tabResult, PDFDocumentToolShell** shellResult)
{
    if (!pdf::PDFAppToolGUIOcr::isOcrToolRegistered() && !setDeveloperMode(fixture, true))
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
    description.configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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

    // navrh.md 3.2 and the toolbar table 1.2 (rows 11, 12): the text with its counts, the icon, Primary / the Secondary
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
    // navrh.md 3.1 (setup, preparing) and frame 116 (no engine); the default text names Review only
    // while its tab is built (R10b-13)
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
    lastRun.wasLastRunStopped = true;
    lastRun.lastRunMilliseconds = 16000;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(lastRun), QStringLiteral("Stopped after 16 s"));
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

    // Frames 50 and 52 with the numbers the facts have (the pages of the job, not the workers nor the pages being
    // finished)
    facts.phase = PDFOCRPhase::Recognizing;
    facts.totalPages = 45;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Recognizing 45 pages · closing the tab stops the recognition"));
    facts.phase = PDFOCRPhase::Stopping;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("Stopping: the pages in work are being finished"));

    // A result has no text of its own (navrh.md 3.1); the write is the shell's run with its own status
    for (const PDFOCRPhase phase : { PDFOCRPhase::Result, PDFOCRPhase::Applying })
    {
        facts.phase = phase;
        QVERIFY(pdf::PDFAppOcrPhaseTexts::getStatusText(facts).isEmpty());
    }
}

void AppToolOcrTest::featureStagesAndHiddenRule()
{
    using F = PDFAppOcrFeature;

    // The stages of the plan (GUI_overhaul/ocr_tool/plan.md): O1 the frame, O2 scan -> PDF, O3 the review, O4 regions,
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
    arbiter.removeMode(&drawRegion);
    QVERIFY(!arbiter.getActiveMode());
    QVERIFY(log.isEmpty());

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
    registry->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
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
    registry->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));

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

void AppToolOcrTest::registrationFollowsDeveloperMode()
{
    const QString toolId = QString::fromLatin1(pdf::PDFDocumentToolOcr::TOOL_ID);
    AppToolShellFixture fixture;

    // Without the developer mode there is no tool and no page
    QVERIFY(!fixture.context->getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
    QVERIFY(!pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId));
    QVERIFY(!pdf::PDFDocumentToolGUIRegistry::getFactory(toolId));

    pdf::PDFAppDocumentTab* tab = nullptr;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 3, &tab, &shell);
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId));
    QVERIFY(gui);
    QVERIFY(gui->getWorkspace());
    QCOMPARE(shell->getState(), PDFDocumentToolShell::State::Editing);

    // The setting is switched off while the tool is open: the registration goes, the open tool lives on and works
    QPointer<PDFDocumentToolShell> shellGuard(shell);
    QVERIFY(setDeveloperMode(fixture, false));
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

    // Right panel: the pinned tabs Settings · Review · Find. Review and Find are hidden while their stage (O3) is not
    // built, and a row of one tab is no row (owner 2026-12-16: a control whose stage is not built is hidden)
    Panel* panel = gui->getPanelPart();
    QVERIFY(panel);
    pdf::PDFSideTabRow* tabs = panel->getTabRow();
    QVERIFY(tabs->isHidden());
    QVERIFY(tabs->getTabButton(Panel::TabReview)->isHidden());
    QVERIFY(tabs->getTabButton(Panel::TabFind)->isHidden());
    QVERIFY(!tabs->getTabButton(Panel::TabSettings)->isHidden());
    QVERIFY(!tabs->isTabEnabled(Panel::TabReview));
    QCOMPARE(panel->getCurrentTab(), int(Panel::TabSettings));

    // Built (stage O3), the two of the review are shown disabled with the tooltip of frame 1 before the first result
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, true);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, true);
    workspace->invalidate();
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
    QVERIFY(panel->getTabPage(Panel::TabReview));
    QVERIFY(panel->getTabPage(Panel::TabReview)->layout()->isEmpty());
    QVERIFY(panel->getTabPage(Panel::TabFind)->layout()->isEmpty());

    // A result enables them; without it they are disabled again
    QVERIFY(workspace->getState()->setPageResult(workspace->getState()->getRevision(), createResult(0)));
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isTabEnabled(Panel::TabReview), timeout());
    QVERIFY(tabs->isTabEnabled(Panel::TabFind));
    QVERIFY(tabs->getTabButton(Panel::TabReview)->toolTip().isEmpty());
    workspace->getState()->getSession()->clearPageResult(0);
    QTRY_VERIFY_WITH_TIMEOUT(!tabs->isTabEnabled(Panel::TabReview), timeout());
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ReviewTab, false);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::FindTab, false);
    workspace->invalidate();
    QTRY_VERIFY_WITH_TIMEOUT(tabs->isHidden(), timeout());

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

    // The status bar (R10b-13: the tab Review is not built in stage O2, the text does not name it)
    QCOMPARE(gui->getStatusText(), QStringLiteral("The document is not modified. Apply to PDF writes the invisible text layer."));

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
    registry->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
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
    QCOMPARE(gui->getStatusText(), QStringLiteral("The document is not modified. Apply to PDF writes the invisible text layer."));
}

void AppToolOcrTest::pageListFollowsView()
{
    AppToolShellFixture fixture;
    pdf::PDFAppDocumentTab* tab = nullptr;
    // The view of the tab shows the page only without the canvas of the tool (built in O2): the fallback of the GUI
    QVERIFY(setDeveloperMode(fixture, true));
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
    QVERIFY(setDeveloperMode(fixture, true));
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

    // From O2 the page list has its own items (the group of the checks first: the page is checked)
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QVERIFY(workspace->getMenu());
    QCOMPARE(workspace->getMenu()->actions().constFirst()->text(), QStringLiteral("Uncheck this page"));

    // A stage registers its items: the menu of the row carries its page
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 2));
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QPointer<QMenu> menu = workspace->getMenu();
    QVERIFY(menu);
    QVERIFY(menu->isVisible());
    QCOMPARE(menu->actions().at(4)->text(), QStringLiteral("pages-1-page1"));
    QCOMPARE(menu->actions().at(3)->text(), QStringLiteral("pages-0-page1"));
    QCOMPARE(pdf::PDFDeferredDeletion::getOwner(menu.data()), static_cast<QObject*>(workspace));

    // One menu at a time: the next one closes the first
    Q_EMIT view->customContextMenuRequested(view->visualRect(gui->getPageListPart()->getModel()->index(2, 0)).center());
    QPointer<QMenu> second = workspace->getMenu();
    QVERIFY(second);
    QVERIFY(second != menu);
    QCOMPARE(second->actions().at(3)->text(), QStringLiteral("pages-0-page2"));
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
    QVERIFY(setDeveloperMode(fixture, true));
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

void AppToolOcrTest::contributionsSurviveDeveloperSwitch()
{
    // The contributions are registered once per process: the developer switch off and on with the tool open registers
    // the tool, not the parts - the contribution objects and the built features stay the same under the open tool
    AppToolShellFixture fixture;
    PDFDocumentToolShell* shell = nullptr;
    QPointer<pdf::PDFAppToolGUIOcr> gui = openOcr(fixture, 2, nullptr, &shell);
    QVERIFY(gui);
    const quint64 generation = pdf::PDFAppOcrContributions::getGeneration();

    // A contribution and a feature of a stage, registered with the parts
    const std::shared_ptr<const pdf::PDFAppOcrMenuContribution> menu = std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 1);
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, menu);
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, true);

    QVERIFY(setDeveloperMode(fixture, false));
    QVERIFY(gui);
    QVERIFY(setDeveloperMode(fixture, true));
    QVERIFY(gui);

    QCOMPARE(pdf::PDFAppOcrContributions::getGeneration(), generation);
    const std::vector<std::shared_ptr<const pdf::PDFAppOcrMenuContribution>> menus = pdf::PDFAppOcrContributions::getMenu(pdf::PDFAppOcrMenuPoint::PageRow);
    QCOMPARE(menus.size(), size_t(3));
    QCOMPARE(menus.at(1).get(), menu.get());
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
        QVERIFY(gui->hasUnsavedWork());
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

    // "Save Project…" belongs to the project of stage O4: hidden until it is built
    QVERIFY(question.actionText.isEmpty());
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, true);
    question = gui->getCloseQuestion();
    QCOMPARE(question.actionText, QString::fromUtf8("Save Project\xE2\x80\xA6"));
    QCOMPARE(question.actionIconName, QStringLiteral("save"));
    PDFAppOcrFeatures::setBuilt(PDFAppOcrFeature::ProjectMenu, false);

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
    QVERIFY(!dialog->findChild<QPushButton*>(QStringLiteral("toolCloseAction")));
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
    QVERIFY(!pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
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
    // state they hold by a plain pointer - also at the synchronous end of the application, where no retire hook runs
    // first, and with a job of the run inside of a page of the engine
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

    QSignalSpy finishedSpy(workspace->getRun(), &pdf::PDFOCRRun::finished);
    setHandler(true, true);
    QVERIFY(clickConfirm(shell));
    QTRY_COMPARE_WITH_TIMEOUT(m_entered.load(), 1, timeout());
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
    QCOMPARE(gui->getStatusText(), QStringLiteral("Recognizing 3 pages · closing the tab stops the recognition"));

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
    QCOMPARE(m_entered.load(), 1);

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
    QVERIFY(setDeveloperMode(fixture, true));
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

void AppToolOcrTest::developerSwitchInEveryPhase()
{
    // The developer setting switched off and on while the tool recognizes, while its write waits for the decision and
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
    QVERIFY(setDeveloperMode(fixture, false));
    QVERIFY(gui && shellGuard);
    QCOMPARE(workspace->getState()->getActivity(), pdf::PDFOCRActivity::Recognizing);
    QVERIFY(setDeveloperMode(fixture, true));
    m_isGateOpen = true;
    QVERIFY(waitForPhase(workspace, PDFOCRPhase::Result));
    QTRY_VERIFY_WITH_TIMEOUT(!workspace->getRun()->isRunning(), timeout());

    QVERIFY(setDeveloperMode(fixture, false));
    QVERIFY(gui && shellGuard);
    QPointer<pdf::PDFAppToolResultDialog> dialog = applyAndWait(shell);
    QVERIFY(dialog);
    QVERIFY(setDeveloperMode(fixture, true));
    QVERIFY(dialog);
    QVERIFY(setDeveloperMode(fixture, false));
    dialog->confirm();
    QTRY_COMPARE_WITH_TIMEOUT(shell->getState(), PDFDocumentToolShell::State::Editing, timeout());
    AppToolShellFixture::settle();
    QVERIFY(gui && shellGuard);
    QVERIFY(!gui->refusesOutsideChanges());
    QVERIFY(setDeveloperMode(fixture, true));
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
    QCOMPARE(gui->getDocumentCommandState(pdf::PDFAppCommands::fitWidth()), CommandState::Disabled);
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
    if (!pdf::PDFAppToolGUIOcr::isOcrToolRegistered() && !setDeveloperMode(fixture, true))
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
    QVERIFY(setDeveloperMode(fixture, true));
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
    stored.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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
    QVERIFY(setDeveloperMode(fixture, true));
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
        result.provenance.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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
        result.provenance.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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
    QVERIFY(setDeveloperMode(fixture, true));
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
    QVERIFY(setDeveloperMode(fixture, true));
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
    QVERIFY(setDeveloperMode(fixture, true));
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
    // R10c-13: the status texts of navrh.md 3.1 for the frames 18, 43, 44, 56, 89, 114, 115 and 117, each from the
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
    noText.provenance.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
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

QString AppToolOcrTest::writeRestrictedScan(const QString& folder)
{
    const QString source = writeScan(folder, QStringLiteral("Source.pdf"), 1);
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, false, false);
    const pdf::PDFDocument document = reader.readFromFile(source);
    pdf::PDFSecurityHandlerFactory::SecuritySettings settings;
    settings.algorithm = pdf::PDFSecurityHandlerFactory::AES_256;
    settings.ownerPassword = QStringLiteral("owner");
    settings.permissions = 0xFFFFFFFCu & ~uint32_t(pdf::PDFSecurityHandler::Permission::Modify);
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
    QVERIFY(setDeveloperMode(fixture, true));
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

QTEST_MAIN(AppToolOcrTest)

#include "tst_apptoolocrtest.moc"
