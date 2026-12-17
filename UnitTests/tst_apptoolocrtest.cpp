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
#include "pdfappocrpanel.h"
#include "pdfappocrphase.h"
#include "pdfappocrtoolbar.h"
#include "pdfappocrworkspace.h"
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

#include "pdffluentwidgets.h"
#include "pdfsidetabrow.h"

#include <QAction>
#include <QElapsedTimer>
#include <QLabel>
#include <QLayout>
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

private:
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

    pdf::PDFAppDocumentTab* tab = fixture.open(AppDocumentSamples::simple(fixture.folder(), QStringLiteral("Scan.pdf"), pageCount));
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

    // navrh.md 3.2 and the toolbar table 1.2 (rows 11, 12): the text with its counts, the icon, Primary / the Secondary
    // variant while it reads Stop, Cancel hidden while a recognition or an apply runs
    QTest::newRow("setup") << int(PDFOCRPhase::Setup) << true << true << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << true << true << int(Action::StartRecognition);
    QTest::newRow("setup, the plan cannot start") << int(PDFOCRPhase::Setup) << true << false << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition);
    QTest::newRow("setup, nothing to recognize") << int(PDFOCRPhase::Setup) << true << true << 0 << false << 0 << 0
                           << QStringLiteral("Recognize 0 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition);
    QTest::newRow("setup, no engine") << int(PDFOCRPhase::Setup) << false << true << 45 << false << 0 << 0
                           << QStringLiteral("Recognize 45 Pages") << QStringLiteral("play") << true << false << true << int(Action::StartRecognition);
    QTest::newRow("preparing") << int(PDFOCRPhase::Preparing) << true << false << 0 << false << 0 << 45
                           << QStringLiteral("Stop (0/45)") << QStringLiteral("stop") << false << true << false << int(Action::Stop);
    QTest::newRow("recognizing") << int(PDFOCRPhase::Recognizing) << true << false << 0 << false << 5 << 45
                           << QStringLiteral("Stop (5/45)") << QStringLiteral("stop") << false << true << false << int(Action::Stop);
    QTest::newRow("stopping") << int(PDFOCRPhase::Stopping) << true << false << 0 << false << 5 << 45
                           << QString::fromUtf8("Stopping\xE2\x80\xA6") << QStringLiteral("stop") << false << false << false << int(Action::None);
    QTest::newRow("result") << int(PDFOCRPhase::Result) << true << false << 0 << true << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << true << true << int(Action::Apply);
    QTest::newRow("result, nothing to write") << int(PDFOCRPhase::Result) << true << false << 0 << false << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << false << true << int(Action::Apply);
    QTest::newRow("result, no engine") << int(PDFOCRPhase::Result) << false << false << 0 << true << 0 << 0
                           << QStringLiteral("Apply to PDF") << QStringLiteral("check") << true << true << true << int(Action::Apply);
    QTest::newRow("applying") << int(PDFOCRPhase::Applying) << true << false << 0 << false << 31 << 43
                           << QStringLiteral("Stop (31/43)") << QStringLiteral("stop") << false << true << false << int(Action::Stop);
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
}

void AppToolOcrTest::statusTexts()
{
    // navrh.md 3.1 (setup, preparing) and frame 116 (no engine)
    pdf::PDFAppOcrConfirmFacts facts;
    facts.isEngineAvailable = true;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer."));

    facts.isEngineAvailable = false;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getNoEngineTitle(), QStringLiteral("No OCR engine in this installation"));
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getNoEngineText(),
             QStringLiteral("This installation of PDF4QT has no OCR engine, so a new recognition cannot be started. You can still open a saved OCR project to review, export and apply it, and manage the language models."));

    facts.isEngineAvailable = true;
    facts.phase = PDFOCRPhase::Preparing;
    QCOMPARE(pdf::PDFAppOcrPhaseTexts::getStatusText(facts), QString::fromUtf8("Preparing the recognition: language models, checking the pages\xE2\x80\xA6"));

    // The texts of the other phases carry the numbers of the part that runs: none here
    for (const PDFOCRPhase phase : { PDFOCRPhase::Recognizing, PDFOCRPhase::Stopping, PDFOCRPhase::Result, PDFOCRPhase::Applying })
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
        { F::ReviewTab, 3 }, { F::FindTab, 3 },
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
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));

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
    QVERIFY(pageList->getSelectionSlot()->isHidden());
    QVERIFY(pageList->getFooterSlot()->isHidden());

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

    // An engine is there: no notice; nothing in the card slot, no second level yet
    QVERIFY(!panel->getNoEngineNotice()->isVisible());
    QVERIFY(!panel->getCard());
    QVERIFY(panel->getSectionControl()->isHidden());

    // The toolbar: no action of the tool is built; the confirm button reads the pages of the document, and it cannot
    // start anything - the recognition belongs to stage O2 (startRecognition says so)
    QVERIFY(!gui->getToolbarPart());
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));
    QCOMPARE(gui->getConfirmIconName(), QStringLiteral("play"));
    QVERIFY(!gui->isConfirmEnabled());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Recognize 3 Pages"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    const pdf::PDFOCRPartOutcome outcome = workspace->startRecognition();
    QCOMPARE(outcome.status, pdf::PDFOCRPartStatus::Refused);
    QCOMPARE(outcome.reason, QStringLiteral("This function is not available yet (stage O2)."));
    QCOMPARE(workspace->getState()->getPhase(), PDFOCRPhase::Setup);

    // The status bar
    QCOMPARE(gui->getStatusText(), QStringLiteral("The document is not modified. Results appear in Review; Apply to PDF writes the invisible text layer."));

    // The canvas of the tool comes with stage O2: the view of the tab shows the page, with its own status items
    QVERIFY(!gui->getCanvasPart());
    QVERIFY(!gui->hasOwnStatusItems());
    QVERIFY(gui->getOwnTabPageText().isEmpty());
    QVERIFY(tab->getView()->isVisible());

    // No pixel of the leak color anywhere in the window
    QCOMPARE(AppToolShellFixture::countLeakPixels(AppToolShellFixture::render(fixture.window.data(), 1.0)), 0);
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
    QCOMPARE(gui->getConfirmText(), QStringLiteral("Recognize 3 Pages"));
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

    // After O1 no stage has an item for a page: no menu at all
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QVERIFY(!workspace->getMenu());

    // A stage registers its items: the menu of the row carries its page
    pdf::PDFAppOcrContributions::addMenu(pdf::PDFAppOcrMenuPoint::PageRow, std::make_shared<AppToolOcrTestMenu>(100, QStringLiteral("pages"), 2));
    Q_EMIT view->customContextMenuRequested(rowPoint);
    QPointer<QMenu> menu = workspace->getMenu();
    QVERIFY(menu);
    QVERIFY(menu->isVisible());
    QCOMPARE(menu->actions().size(), 2);
    QCOMPARE(menu->actions().constFirst()->text(), QStringLiteral("pages-0-page1"));
    QCOMPARE(pdf::PDFDeferredDeletion::getOwner(menu.data()), static_cast<QObject*>(workspace));

    // One menu at a time: the next one closes the first
    Q_EMIT view->customContextMenuRequested(view->visualRect(gui->getPageListPart()->getModel()->index(2, 0)).center());
    QPointer<QMenu> second = workspace->getMenu();
    QVERIFY(second);
    QVERIFY(second != menu);
    QCOMPARE(second->actions().constFirst()->text(), QStringLiteral("pages-0-page2"));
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
    QCOMPARE(menus.size(), size_t(1));
    QCOMPARE(menus.front().get(), menu.get());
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
    }
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    QVERIFY(!gui->refusesOutsideChanges());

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
    QCOMPARE(confirm->text(), QStringLiteral("Recognize 4 Pages"));

    // The checked pages are the pages of the button; many changes in one turn are ONE change of the frame
    QSignalSpy changedSpy(workspace, &pdf::PDFAppOcrWorkspace::changed);
    state->setPageChecked(0, false);
    state->setPageChecked(3, false);
    QCOMPARE(changedSpy.count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(confirm->text(), QStringLiteral("Recognize 2 Pages"), timeout());
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(workspace->getConfirmFacts().pagesToRecognize, 2);
    QVERIFY(!workspace->getConfirmFacts().canStart);

    // A recognition is stopping: the button says so and takes no press (a recognition stops after it ran)
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Stopping));
    QTRY_COMPARE_WITH_TIMEOUT(confirm->text(), QString::fromUtf8("Stopping\xE2\x80\xA6"), timeout());
    QVERIFY(!confirm->isEnabled());
    QCOMPARE(workspace->getConfirmFacts().phase, PDFOCRPhase::Stopping);

    // A recognition runs: the button stops it (not a run of the shell); the next run starts after the stopped one ended
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::None));
    QVERIFY(state->setActivity(pdf::PDFOCRActivity::Recognizing));
    QTRY_VERIFY_WITH_TIMEOUT(confirm->text().startsWith(QStringLiteral("Stop (")), timeout());
    QVERIFY(confirm->isEnabled());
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

    // The run of the shell would get its own instance of the tool with the plan of now
    pdf::PDFAppToolRunEnvironment environment;
    gui->prepareEnvironment(&environment);
    QVERIFY(environment.runTool);
    QCOMPARE(environment.runTool->getId(), QStringLiteral("convert.ocr"));
    QCOMPARE(gui->getRunParameters().value(QStringLiteral("mode")).toString(), QStringLiteral("apply"));

    // The parameter names the kind of the plan the run gets (the kind of the request of the apply)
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

QTEST_MAIN(AppToolOcrTest)

#include "tst_apptoolocrtest.moc"
