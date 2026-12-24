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

// Batch Recognize Text (convert.ocr-batch) in the application, joint stage O5 + O6 + O8 (GUI_overhaul/ocr_tool/
// o5_o6_o8_plan.md), the skeleton of K12: the tool is registered with the others (stage O7), its tab of its own opens
// once per window and closes, the hooks of the shell follow the job of the tab (a scripted job stands in for the core,
// as the tests of the package BATCHTAB do), an assistant is never offered the tool. The expected texts are the texts of
// the frame convert-ocr-batch-empty (navrh.md 2.11). The package BATCHTAB adds its rows here. No row reads a model or
// a file outside of its temporary folder (PDF4QT_OCR_USER_DIRECTORY and PDF4QT_OCR_DATA_DIRECTORY point into it) and no
// row starts a recognition.

#include "apptoolowntabfixture.h"
#include "toolkeystester.h"
#include "ocrbatchscriptedjob.h"

#include "pdfappcontext.h"
#include "pdfappdocumentdialogs.h"
#include "pdfapphelpcatalog.h"
#include "pdfappmainwindow.h"
#include "pdfapppage.h"
#include "pdfappmcpcatalogtools.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfappocrbatchfiles.h"
#include "pdfappocrbatchpanels.h"
#include "pdfappocrbatchtoolbar.h"
#include "pdfappocrlanguagemanager.h"
#include "pdfappleaveflow.h"
#include "pdfappocrprofilemenu.h"
#include "pdfappplaintext.h"
#include "pdfapptab.h"
#include "pdfapptoolgui_ocr.h"
#include "pdfapptoolgui_ocrbatch.h"
#include "pdfapptoolpanelparts.h"
#include "pdfapptoolpanelpopup.h"
#include "pdfapptooltab.h"
#include "pdfapptooltoolbar.h"
#include "pdfappworkspace.h"
#include "pdfcomponentbuttons.h"
#include "pdfcomponentpanels.h"
#include "pdfcomponentrows.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolshell.h"
#include "pdffluentwidgets.h"
#include "pdfocrrepository.h"
#include "pdfsettingdefinitions.h"

#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttoolcatalog.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfdocumentwriter.h"
#include "pdfexecutionpolicy.h"
#include "pdfocrbatchjob.h"
#include "pdfsecurityhandler.h"
#include "pdfocrengine.h"
#include "pdfocrmodelmanager.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"

#include <QtTest>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QFile>
#include <QThread>
#include <QThreadPool>
#include <QHeaderView>
#include <QMimeData>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QToolButton>
#include <QUrl>

#include <atomic>
#include <memory>

using pdftest::AppToolOwnTabFixture;
using pdftest::AppToolShellFixture;

/// A job of the batch the row scripts: the count of its files, whether it runs, the stops it was asked for
class ScriptedBatchJob : public pdf::PDFOCRBatchJob
{
    Q_OBJECT

public:
    explicit ScriptedBatchJob(pdf::PDFOCRRuntime* runtime, QObject* parent) : pdf::PDFOCRBatchJob(runtime, parent) { }

    virtual int getFileCount() const override { return fileCount; }
    virtual bool isRunning() const override { return isJobRunning; }
    virtual void stop() override { ++stops; }
    virtual void abandon() override { ++abandons; }

    int fileCount = 0;
    bool isJobRunning = false;
    int stops = 0;
    int abandons = 0;
};

/// The PDF files of the rows with the real job (pages of a small scanned image)
using RealBatchFiles = pdftest::OcrBatchTestFiles;

/// The test engine with models of the model manager (as Tesseract): a plan of a batch checks its missing models
class ManagedTestEngineFactory : public pdf::PDFOCRTestEngineFactory
{
public:
    static constexpr const char* MANAGED_IDENTIFIER = "test-managed";

    virtual QString getIdentifier() const override { return QLatin1String(MANAGED_IDENTIFIER); }
    virtual bool usesManagedModels() const override { return true; }
};

class AppToolOcrBatchTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void confirmReasons();
    void cleanupTestCase();
    void cleanup();

    void registeredWithoutDeveloperMode();
    void helpTopicOfTheTab();
    void tabOpensAndCloses();
    void hooksFollowTheJob();
    void notOfferedToAssistant();

    // Package BATCHTAB (frames convert-ocr-batch*, navrh.md 2.11 and chapter 3)
    void emptyTabShowsTheDropZone();
    void addedFilesFillTheTable();
    void oneRowPerChange();
    void settingsAreStoredAndLoaded();
    void suffixIsRefusedWithItsReason();
    void blockedBySettings();
    void planIsQueuedAndOldAnswersDropped();
    void startWaitsForItsPlan();
    void overwriteQuestion_data();
    void overwriteQuestion();
    void runShowsItsProgress();
    void finishedShowsTheResult();
    void closeDuringTheRun();
    void activatedRowOpensItsOutput();
    void dropAddsFilesAndFolders();
    void sourceMenuOfTheProfiles();
    void recognitionListsOfTheFrame();
    void closedInEveryState_data();
    void closedInEveryState();

    // WIRE: the REAL PDFOCRBatchJob under the real tab (the test engine, files of the temporary folder)
    void realJobListAndPlan();
    void realJobBlocksAnOutputOverAnInput();
    void realJobOverwriteQuestion();
    void realJobRunsToTheEnd();
    void realJobStop();
    void realJobStopAndClose();
    void realJobPasswordAndNoCopy();
    void manageOpensTheLanguageManager();

    // The fix wave after the reviews R13a / R13b (FX13b)
    void tooltipsArePlainText();
    void modelListIsReadByTheTab();
    void languagesTextFollowsTheModelList();
    void startEndsWhenTheListChanges();
    void confirmWaitsForTheFolder();
    void keptOutputsAreOpened();
    void resultBadgeFollowsTheSummary();
    void showInFolderTellsWhyNot();
    void namesAreIsolatedInSentences();
    void modelsListReadsBuiltIn();
    void refusedStartShowsItsSentence();
    void unknownSourceLanguageIsShown();
    void secondCloseIsRefusedWithAMessage();

    // FX13d
    void elidedNameKeepsSurrogatePairs();

    // LNX (the Linux runs of stage O7)
    void modelListAsksThePlanOnceMore();

private:
    /// A tab of the batch with the REAL job of the application (no factory) over the runtime of the fixture; the last
    /// settings of Recognize Text name the test engine (registered by the row)
    struct RealTab
    {
        QPointer<pdf::PDFAppToolTab> tab;
        QPointer<pdf::PDFAppToolGUIOcrBatch> gui;
        QPointer<pdf::PDFOCRBatchJob> job;
    };
    bool openReal(AppToolOwnTabFixture& fixture, RealTab* batch);

    /// A folder of the temporary folder of the test (made new)
    QString createFolder(const QString& name) const;

    /// Starts the batch of the tab ("Start Batch") and waits until it has ended. \returns it ended with a summary
    static bool runToTheEnd(RealTab& batch);

    /// The test engine of the real rows (blocks while \p m_allowed pages are in work)
    std::shared_ptr<pdf::PDFOCRTestEngineFactory> m_engine;
    std::atomic<int> m_entered = 0;
    std::atomic<int> m_allowed = 1000000;

    /// A tab of the batch with the scripted job of the package
    struct ScriptedTab
    {
        QPointer<pdf::PDFAppToolTab> tab;
        QPointer<pdf::PDFAppToolGUIOcrBatch> gui;
        QPointer<pdftest::OcrBatchScriptedJob> job;
    };

    static QString toolId() { return QString::fromLatin1(pdf::PDFDocumentToolOcrBatch::TOOL_ID); }
    /// Registers or unregisters the tools of the recognition under the open window of the fixture
    static bool setRegistered(AppToolShellFixture& fixture, bool isRegistered);
    static pdf::PDFAppToolGUIOcrBatch* gui(const pdf::PDFAppToolTab* tab);

    /// Opens the tab with the scripted job. The first tab of a session makes the runtime read its model list off the
    /// thread, and its end asks the plan again (R13b-3): with \p isModelListAwaited the row starts after that end, so
    /// the plans it counts are those of its own changes. \returns the tab is open with its zones
    bool openScripted(AppToolOwnTabFixture& fixture, ScriptedTab* batch, bool isModelListAwaited = true);

    /// \p count files "<name>_<n>.pdf" under the temporary folder (names only; nothing is written)
    QStringList fileNames(int count) const;

    /// Processes the queued calls of the event loop without the deferred deletions (QTest waits deliver them)
    static void processQueued();

    /// The settings stored in the database of the fixture
    static QJsonObject storedSettings(AppToolShellFixture& fixture);

    /// The visible top-level dialog of the type and object name (nullptr = none)
    template<typename T>
    static T* findDialog(const QString& objectName)
    {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            T* dialog = qobject_cast<T*>(widget);
            if (dialog && dialog->isVisible() && dialog->objectName() == objectName)
            {
                return dialog;
            }
        }
        return nullptr;
    }

    QTemporaryDir m_temporaryDirectory;
    QPointer<pdftest::OcrBatchScriptedJob> m_lastJob;
    std::vector<std::pair<pdf::PDFAppToolGUIOcrBatch::ResultTarget, QString>> m_opened;
};

void AppToolOcrBatchTest::initTestCase()
{
    // The model folders of the application are folders of the test (empty: no model is read)
    QVERIFY(m_temporaryDirectory.isValid());
    qputenv("PDF4QT_OCR_USER_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-user")).toUtf8());
    qputenv("PDF4QT_OCR_DATA_DIRECTORY", m_temporaryDirectory.filePath(QStringLiteral("models-built-in")).toUtf8());
}

void AppToolOcrBatchTest::cleanupTestCase()
{
    if (m_engine)
    {
        pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
        m_engine.reset();
    }
    qunsetenv("PDF4QT_OCR_USER_DIRECTORY");
    qunsetenv("PDF4QT_OCR_DATA_DIRECTORY");
}

void AppToolOcrBatchTest::cleanup()
{
    pdf::PDFAppToolGUIOcrBatch::setJobFactory(pdf::PDFAppToolGUIOcrBatch::JobFactory());
    pdf::PDFAppToolGUIOcrBatch::setResultOpener(pdf::PDFAppToolGUIOcrBatch::ResultOpener());
    m_opened.clear();
}

bool AppToolOcrBatchTest::setRegistered(AppToolShellFixture& fixture, bool isRegistered)
{
    Q_UNUSED(fixture);
    pdf::PDFAppToolGUIOcr::registerOcrTools(isRegistered);
    AppToolShellFixture::settle();
    return pdf::PDFAppToolGUIOcrBatch::isBatchToolRegistered() == isRegistered;
}

pdf::PDFAppToolGUIOcrBatch* AppToolOcrBatchTest::gui(const pdf::PDFAppToolTab* tab)
{
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(tab);
    return shell ? qobject_cast<pdf::PDFAppToolGUIOcrBatch*>(shell->getGUI()) : nullptr;
}

void AppToolOcrBatchTest::registeredWithoutDeveloperMode()
{
    // Released in stage O7 (owner 2026-12-22): registered by the context as every other tool, the developer mode has no
    // part in it. Removed first, so only the context of the fixture can register it
    pdf::PDFAppToolGUIOcr::registerOcrTools(false);
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    AppToolOwnTabFixture fixture;
    QVERIFY(pdf::PDFDocumentToolCatalog::findTool(toolId()));
    QVERIFY(!fixture.context->getSettings().getBool(pdf::PDFSettingKeys::advancedDeveloperMode()));
    QVERIFY(pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(pdf::PDFAppToolGUIOcrBatch::isBatchToolRegistered());
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    QVERIFY(tab);
    QPointer<pdf::PDFAppToolGUIOcrBatch> batch = gui(tab.data());
    QVERIFY(batch);

    // The switch on and off again changes neither the registration nor the open tab
    for (const bool isOn : { true, false })
    {
        QVERIFY(!fixture.context->getSettings().setValue(pdf::PDFSettingKeys::advancedDeveloperMode(), isOn).isError());
        AppToolShellFixture::settle();
        QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
        QVERIFY(pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
        QVERIFY(tab && batch);
    }

    // Removed by a test while the tab is open: the registration goes, the open tab lives on
    QVERIFY(setRegistered(fixture, false));
    QVERIFY(!pdf::PDFAppToolGUIOcr::isOcrToolRegistered());
    QVERIFY(!pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QVERIFY(!pdf::PDFDocumentToolGUIRegistry::getFactory(toolId()));
    QVERIFY(tab && batch);
    QCOMPARE(batch->getConfirmText(), QStringLiteral("Start Batch"));

    // It closes as every tab; a new start finds no tool
    QVERIFY(fixture.window->closeTab(tab.data()));
    AppToolShellFixture::settle();
    QVERIFY(!tab && !batch);
    QVERIFY(!fixture.createToolTab(toolId()));
}

void AppToolOcrBatchTest::helpTopicOfTheTab()
{
    // The hook of the application (stage O7, R8b-12): a tab of its own names its topic by the manual of the pages of the
    // tools - without a topic of the tool the page Tools, with it the topic
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> without = std::make_shared<const pdf::PDFAppHelpCatalog>(pdf::PDFAppHelpCatalog::load(directory.path()));
    QFile file(directory.filePath(QStringLiteral("tool-convert-ocr-batch.md")));
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("---\ntitle: Topic\ncategory: tools\norder: 1\nsummary: Summary.\n---\n### Heading\n\nText.\n");
    file.close();
    const std::shared_ptr<const pdf::PDFAppHelpCatalog> with = std::make_shared<const pdf::PDFAppHelpCatalog>(pdf::PDFAppHelpCatalog::load(directory.path()));
    QCOMPARE(with->getTopics().size(), size_t(1));
    auto restoreCatalog = qScopeGuard([]() { pdf::PDFAppHelpCatalog::setToolPageCatalog(nullptr); });

    AppToolOwnTabFixture fixture;
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    QVERIFY(tab && tab->getPage());
    pdf::PDFAppHelpCatalog::setToolPageCatalog(without);
    QCOMPARE(tab->getPage()->getHelpTopic(), QStringLiteral("tools"));
    pdf::PDFAppHelpCatalog::setToolPageCatalog(with);
    QCOMPARE(tab->getPage()->getHelpTopic(), QStringLiteral("tool-convert-ocr-batch"));
}

void AppToolOcrBatchTest::tabOpensAndCloses()
{
    AppToolOwnTabFixture fixture;
    QVERIFY(setRegistered(fixture, true));

    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    QVERIFY(tab);
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(tab.data());
    QVERIFY(shell);
    QPointer<pdf::PDFAppToolGUIOcrBatch> batch = gui(tab.data());
    QVERIFY(batch);

    // The three zones and the place of the toolbar actions: the widgets of the GUI in the places of the shell
    QVERIFY(batch->getToolbarZone() && batch->getFilesZone() && batch->getCanvasZone() && batch->getPanelZone());
    QCOMPARE(batch->getToolbarZone()->objectName(), QStringLiteral("ocrBatchToolbar"));
    QCOMPARE(batch->getFilesZone()->objectName(), QStringLiteral("ocrBatchFiles"));
    QCOMPARE(batch->getCanvasZone()->objectName(), QStringLiteral("ocrBatchCanvas"));
    QCOMPARE(batch->getPanelZone()->objectName(), QStringLiteral("ocrBatchPanel"));
    QCOMPARE(shell->getCanvasPage(), batch->getCanvasZone());
    QCOMPARE(shell->getToolActions(), batch->getToolbarZone());
    QVERIFY(shell->getLeftPanel() && shell->getLeftPanel()->isAncestorOf(batch->getFilesZone()));
    QVERIFY(shell->getRightPanel() && shell->getRightPanel()->isAncestorOf(batch->getPanelZone()));

    // ONE job per tab, a child of the GUI, over the runtime of the application; nothing runs
    QPointer<pdf::PDFOCRBatchJob> job = batch->getJob();
    QVERIFY(job);
    QCOMPARE(job->parent(), batch.data());
    QCOMPARE(job->getRuntime(), fixture.context->getOcrRuntime());
    QVERIFY(!batch->isOwnRunActive());
    QCOMPARE(fixture.context->getOcrRuntime()->getActiveRecognitionCount(), 0);

    // Frame convert-ocr-batch-empty: the tab "Batch Recognize Text", confirm "Start Batch" Disabled, status "Add the
    // files to recognize"; the list of files has no history (no Undo)
    QCOMPARE(batch->getOwnTabTitle(), QStringLiteral("Batch Recognize Text"));
    QCOMPARE(batch->getOwnTabIconName(), QStringLiteral("ocr"));
    QCOMPARE(batch->getConfirmText(), QStringLiteral("Start Batch"));
    QVERIFY(!batch->isConfirmEnabled());
    QCOMPARE(batch->getStatusText(), QStringLiteral("Add the files to recognize"));
    QVERIFY(!batch->isUndoShown());
    QVERIFY(shell->getToolbar() && shell->getToolbar()->getConfirmButton());
    QCOMPARE(shell->getToolbar()->getConfirmButton()->text(), QStringLiteral("Start Batch"));
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());

    // One batch per window: a second start activates the open tab
    QVERIFY(batch->isSingleOwnTab());
    QCOMPARE(fixture.createToolTab(toolId()), tab.data());
    QCOMPARE(fixture.window->getToolTabs().size(), qsizetype(1));

    // Closing: the tab, its GUI and the job go, nothing is left in the runtime
    QVERIFY(fixture.window->closeTab(tab.data()));
    AppToolShellFixture::settle();
    QVERIFY(!tab && !batch && !job);
    QVERIFY(fixture.window->getToolTabs().isEmpty());
    QCOMPARE(fixture.context->getOcrRuntime()->getActiveRecognitionCount(), 0);
}

void AppToolOcrBatchTest::hooksFollowTheJob()
{
    AppToolOwnTabFixture fixture;
    QVERIFY(setRegistered(fixture, true));

    // The job of the tab comes from the factory of the test; whatever parent the factory gives it, it is a child of
    // the GUI
    QPointer<ScriptedBatchJob> scripted;
    QObject foreignParent;
    pdf::PDFAppToolGUIOcrBatch::setJobFactory([&scripted, &foreignParent](pdf::PDFOCRRuntime* runtime, QObject*) -> pdf::PDFOCRBatchJob*
    {
        scripted = new ScriptedBatchJob(runtime, &foreignParent);
        return scripted.data();
    });
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    QVERIFY(tab);
    QPointer<pdf::PDFAppToolGUIOcrBatch> batch = gui(tab.data());
    QVERIFY(batch && scripted);
    QCOMPARE(batch->getJob(), scripted.data());
    QCOMPARE(scripted->parent(), batch.data());
    QCOMPARE(scripted->getRuntime(), fixture.context->getOcrRuntime());

    // "Start Batch" is enabled with a file in the list and never while the batch runs
    QVERIFY(!batch->isConfirmEnabled());
    scripted->fileCount = 2;
    QVERIFY(batch->isConfirmEnabled());
    QVERIFY(!batch->isOwnRunActive());
    scripted->isJobRunning = true;
    QVERIFY(!batch->isConfirmEnabled());
    QVERIFY(batch->isOwnRunActive());

    // The Stop of the shell is the stop of the job
    QCOMPARE(scripted->stops, 0);
    batch->stopOwnRun();
    QCOMPARE(scripted->stops, 1);

    // The batch is no run of the shell: the confirm button never starts the catalog tool
    QVERIFY(batch->confirmWithoutRun());

    // Closing the tab gives the job up (abandon returns at once and tells nothing) before the deferred deletion takes it;
    // a stop would let the run of the file end in the retired tab (O7, row 9)
    scripted->isJobRunning = false;
    QCOMPARE(scripted->abandons, 0);
    QVERIFY(fixture.window->closeTab(tab.data()));
    QVERIFY(scripted);
    QCOMPARE(scripted->abandons, 1);
    QCOMPARE(scripted->stops, 1);
    AppToolShellFixture::settle();
    QVERIFY(!tab && !batch && !scripted);
}

void AppToolOcrBatchTest::notOfferedToAssistant()
{
    // Decision 7 of the OCR plan: an assistant runs no batch. The ONE list of the tools no assistant sees names it,
    // also while the tool is implemented for the user.
    QVERIFY(pdf::PDFAppMcpCatalogTools::isExcluded(toolId()));
    QVERIFY(pdf::PDFAppMcpCatalogTools::getExcludedToolIds().contains(toolId()));

    AppToolOwnTabFixture fixture;
    QVERIFY(setRegistered(fixture, true));
    QVERIFY(pdf::PDFDocumentToolRegistry::isImplemented(toolId()));
    QStringList offered;
    for (const pdf::PDFDocumentToolCatalogEntry* entry : pdf::PDFAppMcpCatalogTools::getImplementedTools(pdf::PDFDocumentToolCategory::Convert))
    {
        offered << entry->getId();
    }
    QVERIFY(!offered.contains(toolId()));
    QVERIFY(offered.contains(QStringLiteral("convert.pdf-to-images")));
}

// ------------------------------------------------------------------------- package BATCHTAB

/// Helpers of the rows of the package BATCHTAB
class AppToolOcrBatchTestHelper
{
public:
    AppToolOcrBatchTestHelper() = delete;

    /// A label of the dialog shows the text (the title and the text of a message box have no names)
    static bool hasLabel(const QWidget* dialog, const QString& text)
    {
        for (const pdf::PDFLabel* label : dialog->findChildren<pdf::PDFLabel*>())
        {
            if (label->text() == text)
            {
                return true;
            }
        }
        return false;
    }

    /// The key-value rows of a list as "key=value"
    static QStringList rows(const pdf::PDFKeyValueList* list)
    {
        QStringList texts;
        for (int i = 0; list && i < list->getRowCount(); ++i)
        {
            texts << list->getKey(i) + QLatin1Char('=') + list->getValue(i);
        }
        return texts;
    }

    /// The texts of a row of the table
    static QStringList rowTexts(const QAbstractItemModel* model, int row)
    {
        QStringList texts;
        for (int column = 0; model && column < model->columnCount(); ++column)
        {
            texts << model->data(model->index(row, column)).toString();
        }
        return texts;
    }

    /// The progress of frame convert-ocr-batch-running: file 3 of 6, page 3 of 5, 2 workers, 1 min 20 s
    static pdf::PDFOCRBatchProgress runningProgress()
    {
        pdf::PDFOCRBatchProgress progress;
        progress.isRunning = true;
        progress.fileCount = 6;
        progress.finishedFiles = 2;
        progress.currentFile = 2;
        progress.file.phase = pdf::PDFOCRHeadlessProgress::Phase::Recognizing;
        progress.file.run.totalPages = 5;
        progress.file.run.finishedPages = 2;
        progress.file.run.workerCount = 2;
        progress.file.run.activePages = { { 2, 5 } };
        progress.elapsedMilliseconds = 80000;
        return progress;
    }

    /// A name as a sentence of the tab holds it: isolated by U+2068 ... U+2069 (R13b-11)
    static QString isolated(const QString& name)
    {
        return QChar(0x2068) + name + QChar(0x2069);
    }

    /// The text as the tooltip of Qt shows it: a text Qt::mightBeRichText takes is rendered as HTML, else shown as it is
    static QString renderToolTip(const QString& text)
    {
        if (!Qt::mightBeRichText(text))
        {
            return text;
        }
        QTextDocument document;
        document.setHtml(text);
        return document.toPlainText();
    }

    /// The files of the frames (126)
    static QStringList frameNames()
    {
        return { QStringLiteral("Contract_2024_01.pdf"), QStringLiteral("Contract_2024_02.pdf"), QStringLiteral("Invoice_scan_0412.pdf"),
                 QStringLiteral("Minutes_March.pdf"), QStringLiteral("Minutes_April.pdf"), QStringLiteral("Old_plan.pdf") };
    }
};

bool AppToolOcrBatchTest::openScripted(AppToolOwnTabFixture& fixture, ScriptedTab* batch, bool isModelListAwaited)
{
    if (!setRegistered(fixture, true))
    {
        return false;
    }

    pdf::PDFAppToolGUIOcrBatch::setJobFactory([this](pdf::PDFOCRRuntime* runtime, QObject* parent) -> pdf::PDFOCRBatchJob*
    {
        m_lastJob = new pdftest::OcrBatchScriptedJob(runtime, parent);
        return m_lastJob.data();
    });
    pdf::PDFAppToolGUIOcrBatch::setResultOpener([this](pdf::PDFAppToolGUIOcrBatch::ResultTarget target, const QString& path)
    {
        m_opened.emplace_back(target, path);
        return true;
    });

    batch->tab = fixture.createToolTab(toolId());
    batch->gui = batch->tab ? gui(batch->tab.data()) : nullptr;
    batch->job = m_lastJob;
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    if (isModelListAwaited && (!runtime || !AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); })))
    {
        return false;
    }
    AppToolShellFixture::settle();
    return batch->tab && batch->gui && batch->job && batch->gui->getJob() == batch->job.data() && batch->gui->getToolbarPart() && batch->gui->getOutputPanel() &&
           batch->gui->getFilesView() && batch->gui->getRecognitionPanel();
}

QStringList AppToolOcrBatchTest::fileNames(int count) const
{
    QStringList names;
    for (int i = 0; i < count; ++i)
    {
        names << m_temporaryDirectory.filePath(QStringLiteral("Scan_%1.pdf").arg(i + 1));
    }
    return names;
}

void AppToolOcrBatchTest::processQueued()
{
    // The queued calls of the tab (the plan, the relay of the table), never the deferred deletions
    for (int i = 0; i < 4; ++i)
    {
        QCoreApplication::processEvents();
    }
}

QJsonObject AppToolOcrBatchTest::storedSettings(AppToolShellFixture& fixture)
{
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    const pdf::PDFOCRSettings settings(&repository);
    return settings.readObject(pdf::PDFOCRSettings::SCOPE_BATCH, QLatin1String(pdf::PDFOCRBatchSettings::STORAGE_NAME));
}

void AppToolOcrBatchTest::emptyTabShowsTheDropZone()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));

    // Frame convert-ocr-batch-empty: the dashed drop zone instead of the table, its title and two buttons
    pdf::PDFAppOcrBatchFilesView* view = batch.gui->getFilesView();
    QVERIFY(view->getDropZone()->isVisibleTo(view));
    QVERIFY(!view->getTableArea()->isVisibleTo(view));
    pdf::PDFLabel* title = view->findChild<pdf::PDFLabel*>(QStringLiteral("ocrBatchEmptyTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("Add PDF files or a folder, or drop them here"));
    QCOMPARE(view->getAddFilesButton()->text(), QStringLiteral("Add Files…"));
    QCOMPARE(view->getAddFolderButton()->text(), QStringLiteral("Add Folder…"));
    QVERIFY(view->getAddFilesButton()->isEnabled() && view->getAddFolderButton()->isEnabled());

    // The toolbar: remove and clear disabled with the reason, Open result until a batch has finished
    pdf::PDFAppOcrBatchToolbar* toolbar = batch.gui->getToolbarPart();
    QVERIFY(toolbar->getAddFilesButton()->isEnabled());
    QVERIFY(!toolbar->getRemoveButton()->isEnabled());
    QCOMPARE(toolbar->getRemoveButton()->toolTip(), QStringLiteral("The list of the files is empty"));
    QCOMPARE(toolbar->getRemoveButton()->accessibleDescription(), QStringLiteral("The list of the files is empty"));
    QVERIFY(!toolbar->getClearButton()->isEnabled());
    QCOMPARE(toolbar->getClearButton()->toolTip(), QStringLiteral("The list of the files is empty"));
    QVERIFY(!toolbar->getOpenResultButton()->isEnabled());
    QCOMPARE(toolbar->getOpenResultButton()->toolTip(), QStringLiteral("Available when a batch has finished"));
    QCOMPARE(toolbar->getSourceButton()->text(), QStringLiteral("Last settings"));

    // Confirm Disabled, the status of the frame, "Files" "0"; no plan of an empty list
    QVERIFY(!batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("Add the files to recognize"));
    QCOMPARE(AppToolOcrBatchTestHelper::rows(batch.gui->getRecognitionPanel()->getBatchFacts()),
             QStringList({ QStringLiteral("Files=0"), QStringLiteral("Outputs=PDF"), QStringLiteral("Folder=Next to originals") }));
    processQueued();
    QCOMPARE(batch.job->planRequests, 0);

    // A file: the table instead of the drop zone, remove waits for a selection
    batch.job->addFiles(fileNames(1));
    QVERIFY(!view->getDropZone()->isVisibleTo(view));
    QVERIFY(view->getTableArea()->isVisibleTo(view));
    QCOMPARE(view->getTable()->accessibleName(), QStringLiteral("Files of the batch"));
    QCOMPARE(toolbar->getRemoveButton()->toolTip(), QStringLiteral("Select a file in the table to remove it"));
    QVERIFY(toolbar->getClearButton()->isEnabled());
    view->setCurrentRow(0);
    processQueued();
    QVERIFY(toolbar->getRemoveButton()->isEnabled());
    toolbar->getRemoveButton()->click();
    QCOMPARE(batch.job->removeCalls, 1);
    QCOMPARE(batch.job->getFileCount(), 0);
    QVERIFY(view->getDropZone()->isVisibleTo(view));
}

void AppToolOcrBatchTest::addedFilesFillTheTable()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));

    // The exports of frame 126: Text and ALTO
    pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
    output->getExportBox(pdf::PDFOCRExportOptions::Format::Text)->click();
    output->getExportBox(pdf::PDFOCRExportOptions::Format::Alto)->click();

    // Six PDF files, a duplicate and a file of another kind: the status bar tells what was added
    QStringList names;
    for (const QString& name : AppToolOcrBatchTestHelper::frameNames())
    {
        names << m_temporaryDirectory.filePath(name);
    }
    batch.gui->addFiles(names + QStringList({ names.front(), m_temporaryDirectory.filePath(QStringLiteral("notes.txt")) }));
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("6 files added · 1 already in the list · 1 not PDF"));

    // The table of frame 126: the columns, "Waiting" and "–" for none, the whole path as the tooltip of the name
    const QAbstractItemModel* model = batch.gui->getFileModel();
    QCOMPARE(model->rowCount(), 6);
    QStringList headers;
    for (int column = 0; column < model->columnCount(); ++column)
    {
        headers << model->headerData(column, Qt::Horizontal).toString();
    }
    QCOMPARE(headers, QStringList({ QStringLiteral("File"), QStringLiteral("Status"), QStringLiteral("Pages"), QStringLiteral("Recognized"), QStringLiteral("Failed"),
                                    QStringLiteral("Words"), QStringLiteral("To review"), QStringLiteral("Time [s]"), QStringLiteral("Message") }));
    QCOMPARE(AppToolOcrBatchTestHelper::rowTexts(model, 5), QStringList({ QStringLiteral("Old_plan.pdf"), QStringLiteral("Waiting"), QStringLiteral("–"), QStringLiteral("–"),
                                                                          QStringLiteral("–"), QStringLiteral("–"), QStringLiteral("–"), QStringLiteral("–"), QString() }));
    QCOMPARE(model->data(model->index(5, pdf::PDFAppOcrBatchFileModel::FileColumn), Qt::ToolTipRole).toString(), QDir::cleanPath(names.back()));
    QVERIFY(Qt::Alignment(model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::PagesColumn), Qt::TextAlignmentRole).toInt()) & Qt::AlignTrailing);
    QVERIFY(Qt::Alignment(model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::FileColumn), Qt::TextAlignmentRole).toInt()) & Qt::AlignLeading);

    // The page counts come as rows change; the sum is the job's (frame 126: 109 pages)
    const int pageCounts[] = { 12, 8, 5, 44, 40 };
    batch.job->knownPages = 109;
    for (int i = 0; i < 5; ++i)
    {
        pdf::PDFOCRBatchFileRecord record = batch.job->files[size_t(i)];
        record.pageCount = pageCounts[i];
        batch.job->setRecord(i, record);
    }
    QCOMPARE(model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::PagesColumn)).toString(), QStringLiteral("12"));
    QCOMPARE(model->data(model->index(3, pdf::PDFAppOcrBatchFileModel::PagesColumn)).toString(), QStringLiteral("44"));
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("6 files · 109 pages · outputs: PDF with text layer, TXT, ALTO"));
    QCOMPARE(AppToolOcrBatchTestHelper::rows(batch.gui->getRecognitionPanel()->getBatchFacts()),
             QStringList({ QStringLiteral("Files=6 · 109 pages"), QStringLiteral("Outputs=PDF · TXT · ALTO"), QStringLiteral("Folder=Next to originals") }));

    // A name or a message is plain text: shown as it is
    pdf::PDFOCRBatchFileRecord record = batch.job->files[0];
    record.message = QStringLiteral("<b>not bold</b>");
    batch.job->setRecord(0, record);
    QCOMPARE(model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::MessageColumn)).toString(), QStringLiteral("<b>not bold</b>"));
}

void AppToolOcrBatchTest::oneRowPerChange()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));

    // A batch of 10 000 files: one change of the list, one reset of the table
    const pdf::PDFAppOcrBatchFileModel* model = batch.gui->getFileModel();
    QSignalSpy resetSpy(model, &QAbstractItemModel::modelReset);
    QSignalSpy dataSpy(model, &QAbstractItemModel::dataChanged);
    batch.gui->addFiles(fileNames(pdf::PDFOCRBatchJob::MAXIMUM_FILES));
    QCOMPARE(resetSpy.count(), 1);
    QCOMPARE(model->rowCount(), pdf::PDFOCRBatchJob::MAXIMUM_FILES);

    // A record that changes repaints its one row; nothing reads the other records for it
    batch.job->getFileCalls = 0;
    pdf::PDFOCRBatchFileRecord record = batch.job->files.back();
    record.status = pdf::PDFOCRBatchFileStatus::Recognizing;
    record.pageCount = 5;
    record.pagesToRecognize = 5;
    record.recognizedPages = 2;
    record.words = 612;
    record.reviewWords = 4;
    batch.job->setRecord(pdf::PDFOCRBatchJob::MAXIMUM_FILES - 1, record);
    QCOMPARE(dataSpy.count(), 1);
    QCOMPARE(dataSpy.front().at(0).value<QModelIndex>().row(), pdf::PDFOCRBatchJob::MAXIMUM_FILES - 1);
    QCOMPARE(dataSpy.front().at(1).value<QModelIndex>().row(), pdf::PDFOCRBatchJob::MAXIMUM_FILES - 1);
    QCOMPARE(resetSpy.count(), 1);
    QVERIFY2(batch.job->getFileCalls <= 2, qPrintable(QString::number(batch.job->getFileCalls)));

    // Frame convert-ocr-batch-running: "Recognizing (3/5)" with 2 pages recognized, 0 failed
    QCOMPARE(AppToolOcrBatchTestHelper::rowTexts(model, pdf::PDFOCRBatchJob::MAXIMUM_FILES - 1).mid(1, 7),
             QStringList({ QStringLiteral("Recognizing (3/5)"), QStringLiteral("5"), QStringLiteral("2"), QStringLiteral("0"), QStringLiteral("612"), QStringLiteral("4"), QStringLiteral("–") }));
}

void AppToolOcrBatchTest::settingsAreStoredAndLoaded()
{
    AppToolOwnTabFixture fixture;
    const QString folder = m_temporaryDirectory.filePath(QStringLiteral("OCR output"));
    pdf::PDFOCRBatchSettings changed;
    {
        ScriptedTab batch;
        QVERIFY(openScripted(fixture, &batch));

        // The defaults of the load rule, then every control of the panels once
        QCOMPARE(batch.gui->getSettings(), pdf::PDFOCRBatchSettings());
        pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
        QVERIFY(!output->getFolderField()->isEnabled());
        QCOMPARE(output->getFolderField()->toolTip(), QStringLiteral("Choose Into the folder first"));
        QVERIFY(!output->getBrowseButton()->isEnabled());
        output->getChosenFolderButton()->click();
        QVERIFY(output->getFolderField()->isEnabled() && output->getBrowseButton()->isEnabled());
        output->getFolderField()->setText(folder);
        Q_EMIT output->getFolderField()->editingFinished();
        output->getSuffixField()->selectAll();
        QTest::keyClicks(output->getSuffixField(), QStringLiteral("_text"));
        output->getDocumentBox()->click();
        output->getExportBox(pdf::PDFOCRExportOptions::Format::Text)->click();
        output->getExportBox(pdf::PDFOCRExportOptions::Format::Tsv)->click();
        output->getSkipExistingBox()->click();
        pdf::PDFAppOcrBatchRecognitionPanel* recognition = batch.gui->getRecognitionPanel();
        Q_EMIT recognition->getModelsBox()->activated(recognition->getModelsBox()->findValue(int(pdf::PDFOCRModelProfile::Standard)));
        Q_EMIT recognition->getExistingTextBox()->activated(recognition->getExistingTextBox()->findValue(int(pdf::PDFOCRExistingTextPolicy::ReviewOnly)));
        Q_EMIT recognition->getMixedPagesBox()->activated(recognition->getMixedPagesBox()->findValue(int(pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText)));
        recognition->getPageErrorsBox()->click();
        recognition->getReducedResolutionBox()->click();

        changed = batch.gui->getSettings();
        QCOMPARE(changed.folder, pdf::PDFOCRBatchSettings::Folder::Chosen);
        QCOMPARE(changed.outputDirectory, folder);
        QCOMPARE(changed.suffix, QStringLiteral("_text"));
        QVERIFY(!changed.writeDocument && changed.exportText && !changed.exportHocr && !changed.exportAlto && changed.exportTsv && !changed.skipExisting);
        QCOMPARE(changed.modelProfile, std::optional<pdf::PDFOCRModelProfile>(pdf::PDFOCRModelProfile::Standard));
        QCOMPARE(changed.existingText, std::optional<pdf::PDFOCRExistingTextPolicy>(pdf::PDFOCRExistingTextPolicy::ReviewOnly));
        QCOMPARE(changed.mixedPages, pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText);
        QVERIFY(changed.allowPageErrors && changed.allowReducedResolution);

        // ONE JSON object in the scope of the batch (the keys of the contract)
        const QJsonObject stored = storedSettings(fixture);
        QCOMPARE(stored.value(QStringLiteral("folder")).toString(), QStringLiteral("folder"));
        QCOMPARE(stored.value(QStringLiteral("outputDirectory")).toString(), folder);
        QCOMPARE(stored.value(QStringLiteral("suffix")).toString(), QStringLiteral("_text"));
        QCOMPARE(stored.value(QStringLiteral("writeDocument")).toBool(), false);
        QCOMPARE(stored.value(QStringLiteral("exportTsv")).toBool(), true);
        QCOMPARE(stored.value(QStringLiteral("skipExisting")).toBool(), false);
        QCOMPARE(pdf::PDFOCRBatchSettings::fromJson(stored), changed);

        QVERIFY(fixture.window->closeTab(batch.tab.data()));
        AppToolShellFixture::settle();
        QVERIFY(!batch.tab);
    }

    // A new tab reads them; the panels show them
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    QCOMPARE(batch.gui->getSettings(), changed);
    pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
    QVERIFY(output->getChosenFolderButton()->isChecked() && !output->getNextToOriginalButton()->isChecked());
    QCOMPARE(output->getFolderField()->text(), folder);
    QCOMPARE(output->getSuffixField()->text(), QStringLiteral("_text"));
    QVERIFY(!output->getDocumentBox()->isChecked());
    QVERIFY(output->getExportBox(pdf::PDFOCRExportOptions::Format::Text)->isChecked());
    QVERIFY(!output->getSkipExistingBox()->isChecked());
    QCOMPARE(batch.gui->getRecognitionPanel()->getModelsBox()->getValue(-1), int(pdf::PDFOCRModelProfile::Standard));
    QCOMPARE(batch.gui->getRecognitionPanel()->getMixedPagesBox()->getValue(-1), int(pdf::PDFOCRRunPolicy::MixedPages::MaskExistingText));
    QCOMPARE(AppToolOcrBatchTestHelper::rows(batch.gui->getRecognitionPanel()->getBatchFacts()).mid(1),
             QStringList({ QStringLiteral("Outputs=TXT · TSV"), QStringLiteral("Folder=Chosen folder") }));
}

void AppToolOcrBatchTest::suffixIsRefusedWithItsReason()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(1));
    pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
    QVERIFY(!output->getSuffixError()->isVisibleTo(output));

    // A separator of a path: the reason beside the field, the start blocked with the sentence of the block
    output->getSuffixField()->selectAll();
    QTest::keyClicks(output->getSuffixField(), QStringLiteral("a/b"));
    const QString invalid = QStringLiteral("A suffix has at most 64 characters, no \\ / : * ? \" < > | and no control character, and does not end with a dot or a space.");
    QVERIFY(output->getSuffixError()->isVisibleTo(output));
    QCOMPARE(output->getSuffixError()->text(), invalid);
    QCOMPARE(output->getSuffixField()->accessibleDescription(), invalid);
    QVERIFY(!batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("The batch cannot be started: The suffix cannot be used in a file name, or it is empty while the PDF is written next to the original."));
    QVERIFY(batch.gui->getRecognitionPanel()->getBlockedCallout()->isVisibleTo(batch.gui->getRecognitionPanel()));

    // Empty next to the original: the copy would be the original
    output->getSuffixField()->selectAll();
    QTest::keyClick(output->getSuffixField(), Qt::Key_Delete);
    QCOMPARE(batch.gui->getSettings().suffix, QString());
    QCOMPARE(output->getSuffixError()->text(), QStringLiteral("Without a suffix the copy next to the original would have the name of the original."));
    QVERIFY(!batch.gui->isConfirmEnabled());

    // Empty into a folder is a valid name
    output->getChosenFolderButton()->click();
    output->getFolderField()->setText(m_temporaryDirectory.filePath(QStringLiteral("out")));
    Q_EMIT output->getFolderField()->editingFinished();
    QVERIFY(!output->getSuffixError()->isVisibleTo(output));
    QVERIFY(batch.gui->isConfirmEnabled());
}

void AppToolOcrBatchTest::blockedBySettings()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);
    QVERIFY(batch.gui->isConfirmEnabled());

    // Frame convert-ocr-batch-blocked: nothing to write
    pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
    output->getDocumentBox()->click();
    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();
    pdf::PDFAppToolCallout* callout = panel->getBlockedCallout();
    QVERIFY(callout->isVisibleTo(panel));
    QCOMPARE(callout->getTitleLabel()->text(), QStringLiteral("The batch cannot be started"));
    QCOMPARE(callout->getTextLabel()->text(), QStringLiteral("Check Write the PDF with the text layer or at least one export."));
    QCOMPARE(AppToolOcrBatchTestHelper::rows(panel->getBatchFacts()).at(1), QStringLiteral("Outputs=None"));
    QVERIFY(!batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("The batch cannot be started: nothing to write"));
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(batch.tab.data());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    QVERIFY(!output->getImagesBox()->isEnabled());
    QCOMPARE(output->getImagesBox()->toolTip(), QStringLiteral("Only for the PDF with the text layer"));

    // Settings blocked alone ask no plan
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);

    // An export is an output again
    output->getExportBox(pdf::PDFOCRExportOptions::Format::Hocr)->click();
    QVERIFY(!callout->isVisibleTo(panel));
    QVERIFY(batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("2 files · outputs: hOCR"));
}

void AppToolOcrBatchTest::planIsQueuedAndOldAnswersDropped()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));

    // Changes of the list and of the settings ask ONE plan, from the event loop
    batch.gui->addFiles(fileNames(2));
    batch.gui->getOutputPanel()->getSkipExistingBox()->click();
    QCOMPARE(batch.job->planRequests, 0);
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);
    QCOMPARE(batch.job->lastSettings, batch.gui->getSettings());

    // The answer made of another list is dropped
    pdf::PDFOCRBatchPlan old = batch.job->createPlan();
    old.listGeneration = batch.job->generation - 1;
    old.outcome = pdf::PDFOCRPartOutcome::refused(pdf::PDFOCRBatchJob::getBlockText(pdf::PDFOCRBatchBlock::OutputsCollide));
    old.block = pdf::PDFOCRBatchBlock::OutputsCollide;
    batch.job->deliverPlan(old);
    QCOMPARE(batch.gui->getBlock(), pdf::PDFOCRBatchBlock::None);
    QVERIFY(batch.gui->isConfirmEnabled());

    // The current one blocks with its files
    pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
    plan.outcome = pdf::PDFOCRPartOutcome::refused(pdf::PDFOCRBatchJob::getBlockText(pdf::PDFOCRBatchBlock::OutputsCollide));
    plan.block = pdf::PDFOCRBatchBlock::OutputsCollide;
    plan.blockFiles = QStringList({ m_temporaryDirectory.filePath(QStringLiteral("x/a_ocr.pdf")), m_temporaryDirectory.filePath(QStringLiteral("y/b_ocr.pdf")) });
    batch.job->deliverPlan(plan);
    QCOMPARE(batch.gui->getBlock(), pdf::PDFOCRBatchBlock::OutputsCollide);
    QVERIFY(!batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("The batch cannot be started: Two files of the batch would write the same output."));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getBlockedText(plan.block, batch.gui->getBlockNames()),
             QStringLiteral("Two files of the batch would write the same output.\n%1 and %2").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("a_ocr.pdf")),
                                                                                                 AppToolOcrBatchTestHelper::isolated(QStringLiteral("b_ocr.pdf"))));
    QVERIFY(batch.gui->getRecognitionPanel()->getBlockedCallout()->isVisibleTo(batch.gui->getRecognitionPanel()));

    // Another list: the block is of the old list, a new plan is asked
    batch.gui->addFiles(fileNames(3));
    QCOMPARE(batch.gui->getBlock(), pdf::PDFOCRBatchBlock::None);
    QVERIFY(batch.gui->isConfirmEnabled());
    processQueued();
    QCOMPARE(batch.job->planRequests, 2);
}

void AppToolOcrBatchTest::startWaitsForItsPlan()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);

    // A refused plan starts nothing and says why
    batch.job->planOutcome = pdf::PDFOCRPartOutcome::refused(QStringLiteral("No plan now"));
    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(!batch.gui->isStartAwaited());
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("No plan now"));
    batch.job->planOutcome = pdf::PDFOCRPartOutcome::done();

    // "Start Batch" asks a new plan; a second press while it is awaited does nothing
    const int requests = batch.job->planRequests;
    QVERIFY(batch.gui->confirmWithoutRun());
    QCOMPARE(batch.job->planRequests, requests + 1);
    QVERIFY(batch.gui->isStartAwaited());
    QVERIFY(!batch.gui->isConfirmEnabled());
    QVERIFY(batch.gui->confirmWithoutRun());
    QCOMPARE(batch.job->planRequests, requests + 1);
    QCOMPARE(batch.job->starts, 0);

    // Outputs exist, "Skip files…" on: no question, the batch starts with Keep
    pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
    plan.filesWithExistingOutputs = 1;
    plan.existingOutputNames = QStringList({ m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf")) });
    batch.job->deliverPlan(plan);
    QVERIFY(!batch.gui->getOverwriteQuestion());
    QCOMPARE(batch.job->starts, 1);
    QCOMPARE(batch.job->startedExisting, pdf::PDFOCRBatchExisting::Keep);
    QCOMPARE(batch.job->startedPlan.listGeneration, batch.job->generation);
    QVERIFY(!batch.gui->isStartAwaited());
    QVERIFY(batch.gui->isOwnRunActive());
    QVERIFY(!batch.gui->isConfirmEnabled());
}

void AppToolOcrBatchTest::overwriteQuestion_data()
{
    QTest::addColumn<QString>("button");
    QTest::addColumn<int>("starts");
    QTest::addColumn<int>("existing");

    // Frame convert-ocr-batch-overwrite: Cancel / Skip Them = Keep / Overwrite
    QTest::newRow("cancel") << QStringLiteral("ocrBatchOverwriteCancel") << 0 << -1;
    QTest::newRow("skip") << QStringLiteral("ocrBatchOverwriteSkip") << 1 << int(pdf::PDFOCRBatchExisting::Keep);
    QTest::newRow("overwrite") << QStringLiteral("ocrBatchOverwrite") << 1 << int(pdf::PDFOCRBatchExisting::Overwrite);
}

void AppToolOcrBatchTest::overwriteQuestion()
{
    QFETCH(QString, button);
    QFETCH(int, starts);
    QFETCH(int, existing);

    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(6));
    batch.gui->getOutputPanel()->getSkipExistingBox()->click();
    processQueued();

    QVERIFY(batch.gui->confirmWithoutRun());
    pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
    plan.filesWithExistingOutputs = 2;
    plan.existingOutputNames = QStringList({ m_temporaryDirectory.filePath(QStringLiteral("Contract_2024_01_ocr.pdf")), m_temporaryDirectory.filePath(QStringLiteral("Old_plan_ocr.pdf")) });
    plan.files[0].existingOutputs = QStringList({ plan.existingOutputNames.front() });
    plan.files[5].existingOutputs = QStringList({ plan.existingOutputNames.back() });
    batch.job->deliverPlan(plan);
    QCOMPARE(batch.job->starts, 0);

    QPointer<QDialog> question = batch.gui->getOverwriteQuestion();
    QVERIFY(question && question->isVisible());
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("The outputs of 2 files already exist")));
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("%1 and %2 would be overwritten. Do you want to overwrite them?")
                                                              .arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Contract_2024_01_ocr.pdf")),
                                                                   AppToolOcrBatchTestHelper::isolated(QStringLiteral("Old_plan_ocr.pdf")))));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("ocrBatchOverwriteCancel"))->text(), QStringLiteral("Cancel"));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("ocrBatchOverwriteSkip"))->text(), QStringLiteral("Skip Them"));
    QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("ocrBatchOverwrite"))->text(), QStringLiteral("Overwrite"));
    QVERIFY(!batch.gui->isConfirmEnabled());

    // The answer is honored as it was given
    question->findChild<QPushButton*>(button)->click();
    QVERIFY(!batch.gui->getOverwriteQuestion());
    QCOMPARE(batch.job->starts, starts);
    if (starts > 0)
    {
        QCOMPARE(int(batch.job->startedExisting), existing);
        QVERIFY(batch.gui->isOwnRunActive());
    }
    else
    {
        QVERIFY(!batch.gui->isOwnRunActive());
        QVERIFY(batch.gui->isConfirmEnabled());
    }
}

void AppToolOcrBatchTest::runShowsItsProgress()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    QStringList names;
    for (const QString& name : AppToolOcrBatchTestHelper::frameNames())
    {
        names << m_temporaryDirectory.filePath(name);
    }
    batch.gui->addFiles(names);
    processQueued();
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    QVERIFY(batch.gui->isOwnRunActive());

    // Frame convert-ocr-batch-running from the polled progress
    batch.job->progress = AppToolOcrBatchTestHelper::runningProgress();
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getLastProgress().currentFile == 2; }));
    QCOMPARE(batch.gui->getStopText(), QStringLiteral("Stop (2/6)"));
    QVERIFY(batch.gui->isStopEnabled());
    const QString invoice = AppToolOcrBatchTestHelper::isolated(QStringLiteral("Invoice_scan_0412.pdf"));
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("File 3 of 6: %1 · page 3 of 5").arg(invoice));
    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();
    pdf::PDFAppToolProgressCard* card = panel->getProgressCard();
    QVERIFY(card->isVisibleTo(panel));
    QCOMPARE(card->getTitleLabel()->text(), QStringLiteral("File 3 of 6: %1").arg(invoice));
    QCOMPARE(card->getStepLabel()->text(), QStringLiteral("Page 3 of 5 · recognition 41 % · 2 workers · 1 min 20 s elapsed"));
    QCOMPARE(card->accessibleName(), QStringLiteral("File 3 of 6: %1").arg(invoice));

    // The count of Stop is the finished files of the files, not the file in work (a skipped file is finished too)
    batch.job->progress.finishedFiles = 3;
    batch.job->progress.currentFile = 4;
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getLastProgress().currentFile == 4; }));
    QCOMPARE(batch.gui->getStopText(), QStringLiteral("Stop (3/6)"));

    // Every action of the toolbar and the settings are locked, with the reason
    pdf::PDFAppOcrBatchToolbar* toolbar = batch.gui->getToolbarPart();
    for (QToolButton* button : { toolbar->getAddFilesButton(), toolbar->getAddFolderButton(), toolbar->getRemoveButton(), toolbar->getClearButton(),
                                 toolbar->getSourceButton(), toolbar->getOpenResultButton() })
    {
        QVERIFY2(!button->isEnabled(), qPrintable(button->objectName()));
        QCOMPARE(button->toolTip(), QStringLiteral("The batch is running."));
    }
    QVERIFY(!batch.gui->getOutputPanel()->getDocumentBox()->isEnabled());
    QVERIFY(!panel->getModelsBox()->isEnabled());

    // Stop: the job is asked, the button says the stop
    batch.gui->stopOwnRun();
    QCOMPARE(batch.job->stops, 1);
    QCOMPARE(batch.gui->getStopText(), QStringLiteral("Stopping…"));
    QVERIFY(!batch.gui->isStopEnabled());
}

void AppToolOcrBatchTest::finishedShowsTheResult()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->getOutputPanel()->getExportBox(pdf::PDFOCRExportOptions::Format::Text)->click();
    QStringList names;
    for (const QString& name : AppToolOcrBatchTestHelper::frameNames())
    {
        names << m_temporaryDirectory.filePath(name);
    }
    batch.gui->addFiles(names);
    processQueued();
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    QVERIFY(batch.gui->isOwnRunActive());

    // Frame convert-ocr-batch-done
    pdf::PDFOCRBatchFileRecord skipped = batch.job->files[5];
    skipped.status = pdf::PDFOCRBatchFileStatus::Skipped;
    skipped.message = pdf::PDFOCRBatchJob::getOutputsExistText();
    batch.job->setRecord(5, skipped);
    const QString firstOutput = m_temporaryDirectory.filePath(QStringLiteral("Contract_2024_01_ocr.pdf"));
    pdf::PDFOCRBatchSummary summary;
    summary.outcome = pdf::PDFOCRPartOutcome::done();
    summary.succeededFiles = 5;
    summary.skippedFiles = 1;
    summary.pages = 109;
    summary.words = 28412;
    summary.reviewWords = 231;
    summary.elapsedMilliseconds = 252000;
    summary.firstWrittenFile = firstOutput;
    batch.job->finish(summary);

    QPointer<pdf::PDFAppOcrBatchResultDialog> dialog = batch.gui->getResultDialog();
    QVERIFY(dialog && dialog->isVisible());
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(dialog, QStringLiteral("Batch finished: 5 files succeeded, 1 skipped")));
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(dialog, QStringLiteral("The copies with the text layer and the exports were written next to the originals. "
                                                                       "%1 was skipped because its outputs already exist.").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Old_plan.pdf")))));
    QCOMPARE(AppToolOcrBatchTestHelper::rows(dialog->getFacts()),
             QStringList({ QStringLiteral("Files=5 of 6 · 109 pages"), QStringLiteral("Words=28,412 · 231 to review"), QStringLiteral("Time=4 min 12 s") }));
    QCOMPARE(dialog->getOpenButton()->text(), QStringLiteral("Open %1").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Contract_2024_01_ocr.pdf"))));
    QCOMPARE(dialog->getBadge(), pdf::PDFThemeIcons::Badge::Success);
    QCOMPARE(dialog->getShowFolderButton()->text(), QStringLiteral("Show in Folder"));
    QCOMPARE(dialog->getCloseButton()->text(), QStringLiteral("Close"));

    // The callout, the status; the confirm button stays disabled, Open result is enabled
    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();
    QVERIFY(panel->getFinishedCallout()->isVisibleTo(panel));
    QCOMPARE(panel->getFinishedCallout()->getTitleLabel()->text(), QStringLiteral("Finished"));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getFinishedText(batch.gui->getSummary()), QStringLiteral("5 succeeded, 1 skipped, 0 failed · 109 pages · 28,412 words · 4 min 12 s"));
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("Finished: 5 succeeded, 1 skipped, 0 failed"));
    QVERIFY(!batch.gui->isConfirmEnabled());
    QVERIFY(batch.gui->getToolbarPart()->getOpenResultButton()->isEnabled());

    // Open <first output>: the PDF in a tab (the opener of the test)
    dialog->getOpenButton()->click();
    QVERIFY(!batch.gui->getResultDialog());
    QCOMPARE(m_opened.size(), size_t(1));
    QCOMPARE(m_opened.front().first, pdf::PDFAppToolGUIOcrBatch::ResultTarget::Document);
    QCOMPARE(m_opened.front().second, firstOutput);

    // Open result shows the summary of the batch again, whatever row is selected (the help page says it, R14b-4): the last
    // row is the skipped file, which has no result of its own; Show in Folder opens the folder of the output
    batch.gui->getFilesView()->setCurrentRow(5);
    QCOMPARE(batch.gui->getFilesView()->getCurrentRow(), 5);
    batch.gui->getToolbarPart()->getOpenResultButton()->click();
    dialog = batch.gui->getResultDialog();
    QVERIFY(dialog && dialog->isVisible());
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(dialog, QStringLiteral("Batch finished: 5 files succeeded, 1 skipped")));
    QCOMPARE(m_opened.size(), size_t(1));
    dialog->getShowFolderButton()->click();
    QCOMPARE(m_opened.size(), size_t(2));
    QCOMPARE(m_opened.back().first, pdf::PDFAppToolGUIOcrBatch::ResultTarget::Folder);

    // A change of the settings: the result is old, the confirm button works again
    batch.gui->getOutputPanel()->getSkipExistingBox()->click();
    QVERIFY(!batch.gui->isResultCurrent());
    QVERIFY(!panel->getFinishedCallout()->isVisibleTo(panel));
    QVERIFY(batch.gui->isConfirmEnabled());
}

void AppToolOcrBatchTest::closeDuringTheRun()
{
    AppToolOwnTabFixture fixture;
    {
        ScriptedTab batch;
        QVERIFY(openScripted(fixture, &batch));
        batch.gui->addFiles(fileNames(3));
        processQueued();
        QVERIFY(batch.gui->confirmWithoutRun());
        batch.job->deliverPlan(batch.job->createPlan());
        QVERIFY(batch.gui->isOwnRunActive());

        // Frame convert-ocr-batch-close; Continue keeps the tab and the batch
        fixture.window->closeTab(batch.tab.data());
        QPointer<QDialog> question = batch.gui->getRunningCloseQuestion();
        QVERIFY(question && question->isVisible());
        QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("The batch is running")));
        QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("Do you want to stop it and close the tab? Finished files keep their outputs.")));
        QCOMPARE(question->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->text(), QStringLiteral("Stop and Close"));
        question->findChild<QPushButton*>(QStringLiteral("ocrBatchContinue"))->click();
        AppToolShellFixture::settle();
        QVERIFY(batch.tab && batch.gui);
        QCOMPARE(batch.job->stops, 0);
        QVERIFY(batch.gui->isOwnRunActive());

        // Stop and Close: the job stops; the tab closes when it has stopped
        fixture.window->closeTab(batch.tab.data());
        question = batch.gui->getRunningCloseQuestion();
        QVERIFY(question);
        question->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();
        QCOMPARE(batch.job->stops, 1);
        QCOMPARE(batch.job->abandons, 0);
        processQueued();
        QVERIFY(batch.tab && !pdf::PDFDeferredDeletion::isRetired(batch.tab.data()));
        QVERIFY(fixture.window->getToolTabs().contains(batch.tab.data()));
        batch.job->finishCanceled();
        AppToolShellFixture::settle();
        QVERIFY(!batch.tab && !batch.gui && !batch.job);
    }

    // The batch finishes while the question is open: no result dialog; Stop and Close closes at once
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    fixture.window->closeTab(batch.tab.data());
    QPointer<QDialog> question = batch.gui->getRunningCloseQuestion();
    QVERIFY(question);
    pdf::PDFOCRBatchSummary summary;
    summary.outcome = pdf::PDFOCRPartOutcome::done();
    summary.succeededFiles = 2;
    batch.job->finish(summary);
    QVERIFY(!batch.gui->getResultDialog());
    question->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();
    AppToolShellFixture::settle();
    QVERIFY(!batch.tab && !batch.gui);
}

void AppToolOcrBatchTest::activatedRowOpensItsOutput()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(3));

    const QString pdfOutput = m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf"));
    const QString textOutput = m_temporaryDirectory.filePath(QStringLiteral("Scan_2_ocr.txt"));
    pdf::PDFOCRBatchFileRecord first = batch.job->files[0];
    first.status = pdf::PDFOCRBatchFileStatus::Done;
    first.writtenFiles = QStringList({ pdfOutput, m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.txt")) });
    batch.job->setRecord(0, first);
    pdf::PDFOCRBatchFileRecord second = batch.job->files[1];
    second.status = pdf::PDFOCRBatchFileStatus::Done;
    second.writtenFiles = QStringList({ textOutput });
    batch.job->setRecord(1, second);

    // An activated row (a double click, Enter) reacts from the event loop: the PDF in a tab, an export by its folder
    pdf::PDFTreeView* table = batch.gui->getFilesView()->getTable();
    Q_EMIT table->activated(table->model()->index(0, 0));
    QVERIFY(m_opened.empty());
    processQueued();
    QCOMPARE(m_opened.size(), size_t(1));
    QCOMPARE(m_opened.back().first, pdf::PDFAppToolGUIOcrBatch::ResultTarget::Document);
    QCOMPARE(m_opened.back().second, pdfOutput);
    Q_EMIT table->activated(table->model()->index(1, 3));
    processQueued();
    QCOMPARE(m_opened.size(), size_t(2));
    QCOMPARE(m_opened.back().first, pdf::PDFAppToolGUIOcrBatch::ResultTarget::Folder);
    QCOMPARE(m_opened.back().second, textOutput);

    // A file without an output opens nothing and says so
    Q_EMIT table->activated(table->model()->index(2, 0));
    processQueued();
    QCOMPARE(m_opened.size(), size_t(2));
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("%1 has no output yet").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Scan_3.pdf"))));
}

void AppToolOcrBatchTest::dropAddsFilesAndFolders()
{
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));

    QTemporaryDir directory(m_temporaryDirectory.filePath(QStringLiteral("drop-XXXXXX")));
    QVERIFY(directory.isValid());
    const QString pdfFile = directory.filePath(QStringLiteral("a.pdf"));
    const QString textFile = directory.filePath(QStringLiteral("b.txt"));
    for (const QString& path : { pdfFile, textFile })
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    const QString firstFolder = directory.filePath(QStringLiteral("first"));
    const QString secondFolder = directory.filePath(QStringLiteral("second"));
    QVERIFY(QDir().mkpath(firstFolder) && QDir().mkpath(secondFolder));

    // The items of a drop: the folders by the file system, the rest as names
    QMimeData mimeData;
    mimeData.setUrls({ QUrl::fromLocalFile(pdfFile), QUrl::fromLocalFile(textFile), QUrl::fromLocalFile(firstFolder), QUrl::fromLocalFile(secondFolder) });
    QStringList files;
    QStringList folders;
    pdf::PDFAppOcrBatchFilesView::getDroppedItems(&mimeData, &files, &folders);
    QCOMPARE(files, QStringList({ QDir::cleanPath(pdfFile), QDir::cleanPath(textFile) }));
    QCOMPARE(folders, QStringList({ QDir::cleanPath(firstFolder), QDir::cleanPath(secondFolder) }));

    // The drop onto the canvas: the files added, the first folder scanned, the second one waits for it
    pdf::PDFAppOcrBatchFilesView* view = batch.gui->getFilesView();
    QVERIFY(view->acceptDrops() && view->isEnabled());
    QVERIFY(batch.gui->getAddRefusal().isEmpty());
    QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &drop);
    QVERIFY2(drop.isAccepted(), qPrintable(QString::number(batch.job->addCalls)));
    QCOMPARE(batch.job->getFileCount(), 1);
    QCOMPARE(batch.job->folderRequests, QStringList({ QDir::cleanPath(firstFolder) }));
    QCOMPARE(batch.job->folderDepths, std::vector<int>({ pdf::PDFOCRBatchJob::DEFAULT_FOLDER_DEPTH }));

    // What the scan found is told in the status bar; then the next folder
    pdf::PDFOCRBatchFolderScan scan;
    scan.outcome = pdf::PDFOCRPartOutcome::done();
    scan.files = QStringList({ firstFolder + QStringLiteral("/c.pdf") });
    scan.skippedLinks = 2;
    scan.isTruncated = true;
    batch.job->scanFolder(scan);
    QCOMPARE(batch.job->getFileCount(), 2);
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("1 file added · 2 links not followed · the folder was read only in part"));
    QCOMPARE(batch.job->folderRequests, QStringList({ QDir::cleanPath(firstFolder), QDir::cleanPath(secondFolder) }));

    pdf::PDFOCRBatchFolderScan failed;
    failed.outcome = pdf::PDFOCRPartOutcome::failed(QStringLiteral("access denied"));
    batch.job->scanFolder(failed);
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("The folder cannot be read: access denied"));
    QCOMPARE(batch.job->folderRequests.size(), qsizetype(2));
}

void AppToolOcrBatchTest::sourceMenuOfTheProfiles()
{
    // A saved profile of Recognize Text of the test engine (no managed models)
    const std::shared_ptr<pdf::PDFOCRTestEngineFactory> engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);
    auto restore = qScopeGuard([]() { pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER)); });

    AppToolOwnTabFixture fixture;
    {
        pdf::PDFOcrRepository repository(fixture.context->getDatabase());
        pdf::PDFOCRSettings settings(&repository);
        pdf::PDFOCRProfile profile;
        profile.name = QStringLiteral("Invoices");
        profile.configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
        profile.configuration.languages = QStringList({ QStringLiteral("eng") });
        profile.configuration.dpi = 400.0;
        QVERIFY(settings.saveProfile(profile));
    }

    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFAppOcrBatchToolbar* toolbar = batch.gui->getToolbarPart();
    QCOMPARE(toolbar->getSourceButton()->text(), QStringLiteral("Last settings"));

    // Frame convert-ocr-batch-menus-settings: the last settings checked, the saved profiles under their caption
    toolbar->openSourcePanel();
    pdf::PDFAppToolPanelPopup* panel = toolbar->getSourcePanel();
    QVERIFY(panel);
    const std::vector<QPointer<pdf::PDFTileRow>>& rows = panel->getRows();
    QCOMPARE(rows.size(), size_t(2));
    QCOMPARE(rows[0]->getTitle(), QStringLiteral("Last settings of Recognize Text"));
    QCOMPARE(rows[0]->getDescription(), QStringLiteral("Resolution, layout, preprocessing, restrictions, user words"));
    QVERIFY(rows[0]->isChecked());
    QCOMPARE(rows[1]->getTitle(), QStringLiteral("Invoices"));
    QVERIFY2(rows[1]->getDescription().endsWith(QStringLiteral(" · Fast models · 400 DPI")), qPrintable(rows[1]->getDescription()));
    QVERIFY(!rows[1]->isChecked());

    // The row closes the panel; the choice comes from the event loop
    rows[1]->click();
    QVERIFY(!toolbar->getSourcePanel());
    QCOMPARE(batch.gui->getSettings().profileName, QString());
    processQueued();
    QCOMPARE(batch.gui->getSettings().profileName, QStringLiteral("Invoices"));
    QVERIFY(batch.gui->isProfileSource());
    QCOMPARE(toolbar->getSourceButton()->text(), QStringLiteral("Profile: Invoices"));
    QCOMPARE(storedSettings(fixture).value(QStringLiteral("profile")).toString(), QStringLiteral("Invoices"));
    const QStringList facts = AppToolOcrBatchTestHelper::rows(batch.gui->getRecognitionPanel()->getSettingsFacts());
    QCOMPARE(facts.at(0), QStringLiteral("Source=Profile Invoices"));
    QCOMPARE(facts.at(1), QStringLiteral("Engine=Test engine 1.0"));
    QCOMPARE(facts.at(2), QStringLiteral("Resolution=400 DPI"));

    // The plan gets the profile as its source
    batch.gui->addFiles(fileNames(1));
    processQueued();
    QCOMPARE(batch.job->lastSource.dpi, 400.0);
    QCOMPARE(batch.job->lastSource.engineId, QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));

    // Back to the last settings
    toolbar->openSourcePanel();
    QVERIFY(toolbar->getSourcePanel()->getRows()[1]->isChecked());
    toolbar->getSourcePanel()->getRows()[0]->click();
    processQueued();
    QCOMPARE(batch.gui->getSettings().profileName, QString());
    QCOMPARE(toolbar->getSourceButton()->text(), QStringLiteral("Last settings"));
}

void AppToolOcrBatchTest::recognitionListsOfTheFrame()
{
    // Frame convert-ocr-batch-menus-lists: the items and their second lines
    auto texts = [](const std::vector<pdf::PDFAppOcrChoice>& choices)
    {
        QStringList result;
        for (const pdf::PDFAppOcrChoice& choice : choices)
        {
            result << choice.title + QStringLiteral(" | ") + choice.description + QStringLiteral(" | ") + choice.iconName;
        }
        return result;
    };
    QCOMPARE(texts(pdf::PDFAppOcrBatchRecognitionPanel::getModelChoices()),
             QStringList({ QStringLiteral("Fast | Built-in models · fastest | zap"), QStringLiteral("Standard | Larger models · download needed | models-standard"),
                           QStringLiteral("Quality | Largest models · download needed | award") }));
    QCOMPARE(texts(pdf::PDFAppOcrBatchRecognitionPanel::getExistingTextChoices()),
             QStringList({ QStringLiteral("Skip them | Pages with digital text, also with a text layer from PDF4QT, are left out | skip"),
                           QStringLiteral("Replace the text layer from PDF4QT | Text layers written by PDF4QT earlier are recognized again | replace"),
                           QStringLiteral("Recognize for export only | Only the exports are written, not the PDF | review") }));
    QCOMPARE(texts(pdf::PDFAppOcrBatchRecognitionPanel::getMixedPagesChoices()),
             QStringList({ QStringLiteral("Skip them | Left out, also pages whose content is ambiguous | skip"),
                           QStringLiteral("Recognize the images with the text masked | The existing text is kept and masked | text-hidden"),
                           QStringLiteral("Recognize for export only | Only the exports are written, not the PDF | review") }));
    QCOMPARE(texts(pdf::PDFAppOcrBatchOutputPanel::getImagesChoices()),
             QStringList({ QStringLiteral("Do not change the images | The scanned images stay as they are | ban"),
                           QStringLiteral("Lossless | JBIG2 generic region, CCITT G4 or Flate – only if smaller | compress-auto") }));

    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();

    // The application has the one opener of the language manager from the start of its runtime (stage O5, WIRE), also
    // in a window that never had Recognize Text: Manage… is enabled
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QCOMPARE(runtime->findChildren<pdf::PDFAppOcrLanguageManagerOpener*>().size(), qsizetype(1));
    QVERIFY(runtime->hasLanguageManager());
    QVERIFY(panel->getManageLink()->isEnabled());
    pdf::PDFAppOcrLanguageManagerOpener* applicationOpener = runtime->findChild<pdf::PDFAppOcrLanguageManagerOpener*>();

    // Manage… without a language manager: disabled with the reason
    runtime->setLanguageManagerOpener(nullptr);
    auto restoreOpener = qScopeGuard([runtime, applicationOpener]() { runtime->setLanguageManagerOpener(applicationOpener); });
    batch.gui->addFiles(fileNames(1));
    QVERIFY(!panel->getManageLink()->isEnabled());
    QCOMPARE(panel->getManageLink()->toolTip(), QStringLiteral("The language manager is not available"));

    // With one: the request names a widget of the window of the batch tab (the opener finds the window by it)
    class TestOpener : public pdf::PDFOCRLanguageManagerOpener
    {
    public:
        virtual bool openLanguageManager(const pdf::PDFOCRLanguageManagerRequest& request) override
        {
            requests.push_back(request);
            return true;
        }
        std::vector<pdf::PDFOCRLanguageManagerRequest> requests;
    };
    TestOpener opener;
    runtime->setLanguageManagerOpener(&opener);
    batch.gui->addFiles(fileNames(2));
    QVERIFY(panel->getManageLink()->isEnabled());
    panel->getManageLink()->click();
    QCOMPARE(opener.requests.size(), size_t(1));
    const QWidget* requester = qobject_cast<const QWidget*>(opener.requests.front().requester.data());
    QVERIFY(requester);
    QCOMPARE(requester->window(), batch.tab->window());

    // The languages: the panel checks the languages of the source; an uncheck and a check are stored in their order
    const QStringList sourceLanguages = batch.gui->getSourceConfiguration().languages;
    QVERIFY(!sourceLanguages.isEmpty());
    panel->openLanguagesPanel();
    pdf::PDFAppOcrBatchLanguagesPanel* languages = panel->getLanguagesPanel();
    QVERIFY(languages);
    QCOMPARE(languages->getChecked(), sourceLanguages);
    QCheckBox* box = nullptr;
    for (QCheckBox* candidate : languages->getBoxes())
    {
        if (candidate->property(pdf::PDFAppOcrBatchLanguagesPanel::LANGUAGE_PROPERTY).toString() == sourceLanguages.front())
        {
            box = candidate;
        }
    }
    QVERIFY(box && box->isChecked());
    box->click();
    QVERIFY(batch.gui->getSettings().languages.has_value());
    QCOMPARE(*batch.gui->getSettings().languages, sourceLanguages.mid(1));
    box->click();
    QCOMPARE(batch.gui->getSettings().languages->back(), sourceLanguages.front());
}

void AppToolOcrBatchTest::closedInEveryState_data()
{
    QTest::addColumn<QString>("state");

    QTest::newRow("folder") << QStringLiteral("folder");
    QTest::newRow("plan") << QStringLiteral("plan");
    QTest::newRow("overwrite") << QStringLiteral("overwrite");
    QTest::newRow("close") << QStringLiteral("close");
    QTest::newRow("finishedDuringClose") << QStringLiteral("finishedDuringClose");
    QTest::newRow("result") << QStringLiteral("result");
    QTest::newRow("sourcePanel") << QStringLiteral("sourcePanel");
}

void AppToolOcrBatchTest::closedInEveryState()
{
    QFETCH(QString, state);

    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(3));
    processQueued();

    QPointer<QWidget> popup;
    if (state == QLatin1String("folder"))
    {
        batch.gui->addFolder(m_temporaryDirectory.path());
        QCOMPARE(batch.job->folderRequests.size(), qsizetype(1));
    }
    else if (state == QLatin1String("plan"))
    {
        QVERIFY(batch.gui->confirmWithoutRun());
        QVERIFY(batch.gui->isStartAwaited());
    }
    else if (state == QLatin1String("overwrite"))
    {
        batch.gui->getOutputPanel()->getSkipExistingBox()->click();
        QVERIFY(batch.gui->confirmWithoutRun());
        pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
        plan.filesWithExistingOutputs = 1;
        plan.existingOutputNames = QStringList({ m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf")) });
        batch.job->deliverPlan(plan);
        popup = batch.gui->getOverwriteQuestion();
    }
    else if (state == QLatin1String("result"))
    {
        QVERIFY(batch.gui->confirmWithoutRun());
        batch.job->deliverPlan(batch.job->createPlan());
        pdf::PDFOCRBatchSummary summary;
        summary.outcome = pdf::PDFOCRPartOutcome::done();
        summary.succeededFiles = 3;
        summary.firstWrittenFile = m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf"));
        batch.job->finish(summary);
        popup = batch.gui->getResultDialog();
    }
    else if (state == QLatin1String("sourcePanel"))
    {
        batch.gui->getToolbarPart()->openSourcePanel();
        popup = batch.gui->getToolbarPart()->getSourcePanel();
    }
    else
    {
        // The batch runs: the question of the close
        QVERIFY(batch.gui->confirmWithoutRun());
        batch.job->deliverPlan(batch.job->createPlan());
        QVERIFY(batch.gui->isOwnRunActive());
        batch.job->isStopFinishingAtOnce = state == QLatin1String("finishedDuringClose");
        fixture.window->closeTab(batch.tab.data());
        popup = batch.gui->getRunningCloseQuestion();
        QVERIFY(popup);
        if (batch.job->isStopFinishingAtOnce)
        {
            // Stop and Close: the job emits finished inside of stop, during the close
            popup->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();
        }
    }
    if (state != QLatin1String("folder") && state != QLatin1String("plan"))
    {
        QVERIFY(popup);
    }

    // The close of the tab (Stop and Close of a running batch): the tab, the GUI, the job, the dialogs go; no
    // answer of a dialog nor a late signal starts or opens anything
    if (batch.tab && batch.gui && batch.gui->getRunningCloseQuestion())
    {
        batch.gui->getRunningCloseQuestion()->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();
        if (batch.job)
        {
            batch.job->finishCanceled();
        }
    }
    else if (batch.tab && state != QLatin1String("finishedDuringClose"))
    {
        QVERIFY(fixture.window->closeTab(batch.tab.data()));
    }
    AppToolShellFixture::settle();
    QVERIFY(!batch.tab && !batch.gui && !batch.job);
    QVERIFY(!popup);
    QVERIFY(m_opened.empty());
    QVERIFY(fixture.window->getToolTabs().isEmpty());
}

// -------------------------------------------------------------------------
// WIRE: the real job
// -------------------------------------------------------------------------

bool AppToolOcrBatchTest::openReal(AppToolOwnTabFixture& fixture, RealTab* batch)
{
    // The test engine: two words per page ("recognized line"); a page waits while m_allowed pages are in work already
    m_entered = 0;
    m_allowed = 1000000;
    if (!m_engine)
    {
        m_engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_engine);
    }
    m_engine->setRecognitionDelay(0);
    // The gate of the engine scales as every time limit (R13b-12); read here, in the thread of the test
    const qint64 gateLimit = qint64(30000) * AppToolShellFixture::getTimeoutFactor();
    m_engine->setHandler([this, gateLimit](const pdf::PDFOCRRecognitionInput& input, const pdf::PDFOperationControl* control)
    {
        const int number = m_entered.fetch_add(1);
        QElapsedTimer timer;
        timer.start();
        while (number >= m_allowed.load() && !pdf::PDFOperationControl::isOperationCanceled(control) && timer.elapsed() < gateLimit)
        {
            QThread::msleep(2);
        }

        pdf::PDFOCRRecognitionOutput output;
        output.imageSize = input.image.size();
        if (pdf::PDFOperationControl::isOperationCanceled(control))
        {
            output.canceled = true;
            return output;
        }
        output.confidenceLevel = pdf::PDFOCRConfidenceLevel::Word;
        pdf::PDFOCRRawBlock block;
        block.rect = QRectF(10, 10, 150, 20);
        pdf::PDFOCRRawLine line;
        line.rect = QRectF(10, 10, 150, 20);
        line.rawConfidence = 95.0;
        pdf::PDFOCRRawWord first;
        first.text = QStringLiteral("recognized");
        first.rect = QRectF(10, 10, 80, 20);
        first.rawConfidence = 95.0;
        pdf::PDFOCRRawWord second;
        second.text = QStringLiteral("line");
        second.rect = QRectF(100, 10, 60, 20);
        second.rawConfidence = 95.0;
        line.words = { first, second };
        line.text = QStringLiteral("recognized line");
        block.lines.push_back(line);
        output.blocks.push_back(block);
        return output;
    });

    if (!setRegistered(fixture, true))
    {
        return false;
    }

    // The last settings of Recognize Text: the test engine, English, one worker, the smallest resolution
    pdf::PDFOcrRepository repository(fixture.context->getDatabase());
    pdf::PDFOCRSettings settings(&repository);
    pdf::PDFOCRConfiguration configuration;
    configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
    configuration.languages = { QStringLiteral("eng") };
    configuration.workerCount = 1;
    configuration.detectBlankPages = false;
    configuration.dpi = pdf::PDFOCRConfiguration::MinimumDpi;
    if (!settings.saveConfiguration(configuration))
    {
        return false;
    }

    pdf::PDFAppToolGUIOcrBatch::setJobFactory(pdf::PDFAppToolGUIOcrBatch::JobFactory());
    pdf::PDFAppToolGUIOcrBatch::setResultOpener([this](pdf::PDFAppToolGUIOcrBatch::ResultTarget target, const QString& path)
    {
        m_opened.emplace_back(target, path);
        return true;
    });
    batch->tab = fixture.createToolTab(toolId());
    batch->gui = batch->tab ? gui(batch->tab.data()) : nullptr;
    batch->job = batch->gui ? batch->gui->getJob() : nullptr;
    AppToolShellFixture::settle();

    // The default factory made the class of the core over the runtime of the application
    return batch->job && batch->job->metaObject() == &pdf::PDFOCRBatchJob::staticMetaObject && batch->job->getRuntime() == fixture.context->getOcrRuntime() &&
           batch->gui->getSourceConfiguration().engineId == QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
}

QString AppToolOcrBatchTest::createFolder(const QString& name) const
{
    const QString folder = QDir::cleanPath(m_temporaryDirectory.filePath(name));
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    return folder;
}

bool AppToolOcrBatchTest::runToTheEnd(RealTab& batch)
{
    // "Start Batch": the plan of now first, then the run; the end is the summary of the tab
    if (!AppToolShellFixture::waitFor([&batch]() { return batch.gui && batch.gui->isConfirmEnabled(); }) || !batch.gui->confirmWithoutRun())
    {
        return false;
    }
    return AppToolShellFixture::waitFor([&batch]() { return batch.gui && batch.gui->hasSummary() && !batch.gui->isRunning(); });
}

void AppToolOcrBatchTest::realJobListAndPlan()
{
    // B1: files and a folder reach the real job (folderScanned brings the files, the tab adds them - a file already in
    // the list is not added twice); the plan of the real job is accepted by the tab (its list generation and settings
    // are those of its request): the confirm button is enabled
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-list"));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/A.pdf")));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(2), folder + QStringLiteral("/B.pdf")));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/C.pdf")));
    QFile note(folder + QStringLiteral("/note.txt"));
    QVERIFY(note.open(QIODevice::WriteOnly) && note.write("no PDF") > 0);
    note.close();

    batch.gui->addFiles({ folder + QStringLiteral("/A.pdf") });
    QCOMPARE(batch.job->getFileCount(), 1);
    batch.gui->addFolder(folder);
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.job->getFileCount() == 3; }, 30000));
    QCOMPARE(batch.job->getFile(0).fileName, folder + QStringLiteral("/A.pdf"));
    QCOMPARE(batch.job->getFile(1).fileName, folder + QStringLiteral("/B.pdf"));
    QCOMPARE(batch.job->getFile(2).fileName, folder + QStringLiteral("/C.pdf"));
    QCOMPARE(batch.gui->getFileModel()->rowCount(), 3);

    // The page counts come by the pass of the job; the plan of now is accepted
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.job->getKnownPageCount() == qint64(4); }, 30000));
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));
    QCOMPARE(batch.gui->getBlock(), pdf::PDFOCRBatchBlock::None);

    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
    QVERIFY(!batch.tab && !batch.job);
}

void AppToolOcrBatchTest::realJobBlocksAnOutputOverAnInput()
{
    // B1 (SECURITY_TODO 96): "Into the folder" of the inputs with an empty suffix - every output would be its input; the
    // plan of the real job blocks the start and the tab says it
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-block"));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/A.pdf")));
    batch.gui->addFiles({ folder + QStringLiteral("/A.pdf") });
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));

    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.folder = pdf::PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = folder;
    settings.suffix.clear();
    batch.gui->setSettings(settings);
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getBlock() == pdf::PDFOCRBatchBlock::OutputIsInput; }, 30000));
    QVERIFY(!batch.gui->isConfirmEnabled());
    QVERIFY(!batch.gui->getBlockNames().isEmpty());
    QVERIFY(batch.gui->getBlockNames().front().contains(QStringLiteral("A.pdf")));

    // Nothing starts; the input is untouched
    QVERIFY(batch.gui->confirmWithoutRun());
    AppToolShellFixture::settle();
    QVERIFY(!batch.gui->isRunning() && !batch.gui->hasSummary());
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::realJobOverwriteQuestion()
{
    // B1: frame convert-ocr-batch-overwrite with the plan of the real job - its names are the plain names of the outputs
    // (at most MAXIMUM_LISTED_FILES), "N more" counts the outputs beyond them; Overwrite replaces the outputs
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-overwrite"));
    QStringList inputs;
    QStringList names;
    for (int i = 0; i < 12; ++i)
    {
        const QString name = QStringLiteral("Scan_%1").arg(i, 2, 10, QLatin1Char('0'));
        inputs << folder + QLatin1Char('/') + name + QStringLiteral(".pdf");
        QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(1), inputs.back()));
        QFile existing(folder + QLatin1Char('/') + name + QStringLiteral("_ocr.pdf"));
        QVERIFY(existing.open(QIODevice::WriteOnly) && existing.write("old output") > 0);
        names << name + QStringLiteral("_ocr.pdf");
    }
    batch.gui->addFiles(inputs);
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.skipExisting = false;
    batch.gui->setSettings(settings);
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));

    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getOverwriteQuestion() && batch.gui->getOverwriteQuestion()->isVisible(); }, 30000));
    QPointer<QDialog> question = batch.gui->getOverwriteQuestion();
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("The outputs of 12 files already exist")));
    QStringList isolatedNames;
    for (const QString& name : names.mid(0, pdf::PDFOCRBatchJob::MAXIMUM_LISTED_FILES))
    {
        isolatedNames << AppToolOcrBatchTestHelper::isolated(name);
    }
    const QString listed = isolatedNames.join(QStringLiteral(", "));
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(question, QStringLiteral("%1 and 2 more would be overwritten. Do you want to overwrite them?").arg(listed)));

    question->findChild<QPushButton*>(QStringLiteral("ocrBatchOverwrite"))->click();
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui && batch.gui->hasSummary() && !batch.gui->isRunning(); }, 60000));
    QCOMPARE(batch.gui->getSummary().succeededFiles, 12);
    QFile replaced(folder + QLatin1Char('/') + names.back());
    QVERIFY(replaced.open(QIODevice::ReadOnly));
    QVERIFY(replaced.readAll().startsWith("%PDF-"));

    if (batch.gui->getResultDialog())
    {
        batch.gui->getResultDialog()->reject();
    }
    AppToolShellFixture::settle();
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::realJobRunsToTheEnd()
{
    // B1: a run to the end with the real job: "Recognizing (n/N)" counts the page in work (frame 131), the rows Done
    // with their counts, writtenFiles with the PDF first, firstWrittenFile, the summary and the result dialog of frame
    // 133, the status of the finished batch
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-run"));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(2), folder + QStringLiteral("/Contract.pdf")));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(3), folder + QStringLiteral("/Minutes.pdf")));
    batch.gui->addFiles({ folder + QStringLiteral("/Contract.pdf"), folder + QStringLiteral("/Minutes.pdf") });
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.exportText = true;
    batch.gui->setSettings(settings);
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));

    // The first page of the first file is held in work: the row says page 1 of 2
    m_allowed = 0;
    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(AppToolShellFixture::waitFor([this, &batch]() { return batch.gui->isRunning() && m_entered.load() >= 1; }, 30000));
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.job->getFile(0).status == pdf::PDFOCRBatchFileStatus::Recognizing; }, 30000));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getStatusText(batch.job->getFile(0)), QStringLiteral("Recognizing (1/2)"));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getStatusText(batch.job->getFile(1)), QStringLiteral("Waiting"));
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getStopText() == QStringLiteral("Stop (0/2)"); }, 30000));
    m_allowed = 1000000;
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->hasSummary() && !batch.gui->isRunning(); }, 60000));

    const pdf::PDFOCRBatchSummary& summary = batch.gui->getSummary();
    QVERIFY(summary.outcome.isDone());
    QCOMPARE(summary.succeededFiles, 2);
    QCOMPARE(summary.skippedFiles, 0);
    QCOMPARE(summary.failedFiles, 0);
    QCOMPARE(summary.pages, qint64(5));
    QCOMPARE(summary.words, qint64(10));
    QCOMPARE(summary.firstWrittenFile, folder + QStringLiteral("/Contract_ocr.pdf"));
    const pdf::PDFOCRBatchFileRecord record = batch.job->getFile(1);
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getStatusText(record), QStringLiteral("Done"));
    QCOMPARE(record.recognizedPages, 3);
    QCOMPARE(record.words, qint64(6));
    QCOMPARE(record.writtenFiles, QStringList({ folder + QStringLiteral("/Minutes_ocr.pdf"), folder + QStringLiteral("/Minutes_ocr.txt") }));
    QVERIFY(QFileInfo::exists(folder + QStringLiteral("/Contract_ocr.txt")));

    // Frame 133: the result dialog, the status "Finished: 2 succeeded, 0 skipped, 0 failed"
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->getResultDialog() && batch.gui->getResultDialog()->isVisible(); }, 30000));
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(batch.gui->getResultDialog(), QStringLiteral("Batch finished: 2 files succeeded")));
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("Finished: 2 succeeded, 0 skipped, 0 failed"));
    QVERIFY(batch.gui->getOpenResultRefusal().isEmpty());
    batch.gui->getResultDialog()->reject();
    AppToolShellFixture::settle();
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
    QVERIFY(AppToolShellFixture::waitFor([&fixture]() { return fixture.context->getOcrRuntime()->getActiveRecognitionCount() == 0; }, 30000));
}

void AppToolOcrBatchTest::realJobStop()
{
    // B1: Stop of the real job - the file in work becomes Stopped and writes nothing, the files not started stay
    // Waiting; the summary is Canceled; no result dialog for a stopped batch
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-stop"));
    for (const QString& name : { QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C") })
    {
        QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(2), folder + QLatin1Char('/') + name + QStringLiteral(".pdf")));
    }
    batch.gui->addFiles({ folder + QStringLiteral("/A.pdf"), folder + QStringLiteral("/B.pdf"), folder + QStringLiteral("/C.pdf") });
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));

    m_allowed = 0;
    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(AppToolShellFixture::waitFor([this, &batch]() { return batch.gui->isRunning() && m_entered.load() >= 1; }, 30000));
    batch.gui->stopOwnRun();
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->hasSummary() && !batch.gui->isRunning(); }, 60000));

    QCOMPARE(batch.gui->getSummary().outcome.status, pdf::PDFOCRPartStatus::Canceled);
    QCOMPARE(batch.gui->getSummary().succeededFiles, 0);
    QCOMPARE(batch.job->getFile(0).status, pdf::PDFOCRBatchFileStatus::Stopped);
    QCOMPARE(batch.job->getFile(1).status, pdf::PDFOCRBatchFileStatus::Waiting);
    QCOMPARE(batch.job->getFile(2).status, pdf::PDFOCRBatchFileStatus::Waiting);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/A_ocr.pdf")));
    AppToolShellFixture::settle();
    QVERIFY(!batch.gui->getResultDialog());
    QVERIFY(batch.gui->getStatusText().startsWith(QStringLiteral("Stopped: ")));
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::realJobStopAndClose()
{
    // B1: "Stop and Close" (frame 132) with the real job - the tab stays until the job has stopped (finished came), then
    // it closes; nothing of the file in work is written
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-close"));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(2), folder + QStringLiteral("/A.pdf")));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(2), folder + QStringLiteral("/B.pdf")));
    batch.gui->addFiles({ folder + QStringLiteral("/A.pdf"), folder + QStringLiteral("/B.pdf") });
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch.gui->isConfirmEnabled(); }, 30000));

    m_allowed = 0;
    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(AppToolShellFixture::waitFor([this, &batch]() { return batch.gui->isRunning() && m_entered.load() >= 1; }, 30000));
    QPointer<pdf::PDFOCRBatchJob> job = batch.job;
    fixture.window->closeTab(batch.tab.data());
    QPointer<QDialog> question = batch.gui->getRunningCloseQuestion();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();

    // The tab waits for the end of the job; the end closes it
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return !batch.tab; }, 60000));
    AppToolShellFixture::settle();
    QVERIFY(!batch.gui && !job);
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/A_ocr.pdf")));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/B_ocr.pdf")));
    QVERIFY(AppToolShellFixture::waitFor([&fixture]() { return fixture.context->getOcrRuntime()->getActiveRecognitionCount() == 0; }, 30000));
}

void AppToolOcrBatchTest::realJobPasswordAndNoCopy()
{
    // B1 (decisions 2 and 3 of the coordinator): a file that needs a password is Skipped with its sentence, nothing is
    // asked; a file without CopyContent gets the PDF with the text layer and no export (ISO 32000-2, Table 22, bit 5)
    AppToolOwnTabFixture fixture;
    RealTab batch;
    QVERIFY(openReal(fixture, &batch));
    const QString folder = createFolder(QStringLiteral("real-gates"));
    const uint32_t all = 0xFFFFFFFCu;
    QVERIFY(RealBatchFiles::writeEncrypted(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/secret.pdf"), QStringLiteral("user"), all));
    QVERIFY(RealBatchFiles::writeEncrypted(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/nocopy.pdf"), QString(), all & ~uint32_t(pdf::PDFSecurityHandler::Permission::CopyContent)));
    batch.gui->addFiles({ folder + QStringLiteral("/secret.pdf"), folder + QStringLiteral("/nocopy.pdf") });
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.exportText = true;
    batch.gui->setSettings(settings);
    QVERIFY(runToTheEnd(batch));

    const pdf::PDFOCRBatchFileRecord secret = batch.job->getFile(0);
    QCOMPARE(secret.status, pdf::PDFOCRBatchFileStatus::Skipped);
    QCOMPARE(secret.message, pdf::PDFOCRBatchJob::getPasswordNeededText());
    QVERIFY(secret.writtenFiles.isEmpty());
    const pdf::PDFOCRBatchFileRecord nocopy = batch.job->getFile(1);
    QCOMPARE(nocopy.status, pdf::PDFOCRBatchFileStatus::Done);
    QVERIFY(nocopy.message.contains(pdf::PDFOCRHeadlessRun::getGateText(pdf::PDFOCRHeadlessGate::CopyNotPermitted)));
    QCOMPARE(nocopy.writtenFiles, QStringList({ folder + QStringLiteral("/nocopy_ocr.pdf") }));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/nocopy_ocr.txt")));
    QCOMPARE(batch.gui->getSummary().succeededFiles, 1);
    QCOMPARE(batch.gui->getSummary().skippedFiles, 1);

    if (batch.gui->getResultDialog())
    {
        batch.gui->getResultDialog()->reject();
    }
    AppToolShellFixture::settle();
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::manageOpensTheLanguageManager()
{
    // A1, A2: "Manage…" of the batch tab opens the REAL language manager in a window that never had Recognize Text (the
    // opener is installed where the runtime is made); a second press raises the same dialog
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QCOMPARE(runtime->findChildren<pdf::PDFAppOcrLanguageManagerOpener*>().size(), qsizetype(1));
    pdf::PDFAppOcrLanguageManagerOpener* opener = runtime->findChild<pdf::PDFAppOcrLanguageManagerOpener*>();
    QVERIFY(!opener->getDialog(fixture.window));

    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();
    QVERIFY(panel->getManageLink()->isEnabled());
    panel->getManageLink()->click();
    QPointer<pdf::PDFAppOcrLanguageManagerDialog> dialog = opener->getDialog(fixture.window);
    QVERIFY(dialog);
    QVERIFY(AppToolShellFixture::waitFor([&dialog]() { return dialog && dialog->isVisible(); }, 5000));
    QCOMPARE(dialog->parentWidget(), static_cast<QWidget*>(fixture.window));
    QVERIFY(dialog->property(pdf::PDFAppMainWindow::NON_BLOCKING_PROPERTY).toBool());
    QVERIFY(batch.gui->requestLanguageManager());
    QCOMPARE(opener->getDialog(fixture.window), dialog.data());
    QCOMPARE(fixture.window->findChildren<pdf::PDFAppOcrLanguageManagerDialog*>().size(), qsizetype(1));

    // The tab closes: the dialog goes with the tab that asked for it, the opener of the runtime stays
    QVERIFY(fixture.window->closeTab(batch.tab.data()));
    AppToolShellFixture::settle();
    QVERIFY(!dialog);
    QCOMPARE(pdf::PDFAppOcrLanguageManagerOpener::get(runtime), opener);
}

// -------------------------------------------------------------------------
// The fix wave after the reviews R13a / R13b (FX13b)
// -------------------------------------------------------------------------

void AppToolOcrBatchTest::tooltipsArePlainText()
{
    // R13b-1, R13b-2: the tooltips of the table (the whole path, the whole message) and of the languages box give their
    // texts back character for character when rendered as Qt renders a tooltip - a file name with "&lt;" or a tag is no
    // HTML ("Invoice &lt;draft&gt; &amp; copy.pdf" is a valid Windows name)
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    const QString name = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("Invoice &lt;draft&gt; &amp; copy.pdf")));
    batch.gui->addFiles({ name });
    QCOMPARE(batch.job->getFileCount(), 1);
    pdf::PDFOCRBatchFileRecord record = batch.job->files[0];
    record.message = QStringLiteral("<b>x</b> <img src=\"file:///x.png\"> &amp;");
    batch.job->setRecord(0, record);

    const QAbstractItemModel* model = batch.gui->getFileModel();
    const QString fileTip = model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::FileColumn), Qt::ToolTipRole).toString();
    QCOMPARE(AppToolOcrBatchTestHelper::renderToolTip(fileTip), name);
    const QString messageTip = model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::MessageColumn), Qt::ToolTipRole).toString();
    QCOMPARE(AppToolOcrBatchTestHelper::renderToolTip(messageTip), record.message);
    QCOMPARE(model->data(model->index(0, pdf::PDFAppOcrBatchFileModel::FileColumn)).toString(), QStringLiteral("Invoice &lt;draft&gt; &amp; copy.pdf"));

    // A plain name stays as it is
    QCOMPARE(pdf::PDFAppPlainText::toToolTip(QStringLiteral("Scan_1.pdf")), QStringLiteral("Scan_1.pdf"));

    // The languages box: a language the list does not name is shown by its code (a code of the stored settings)
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    const QString code = QStringLiteral("<b>x</b>&amp;");
    settings.languages = QStringList({ code });
    batch.gui->setSettings(settings);
    pdf::PDFAppOcrProfileBox* box = batch.gui->getRecognitionPanel()->getLanguagesBox();
    QCOMPARE(box->currentText(), code);
    QCOMPARE(AppToolOcrBatchTestHelper::renderToolTip(box->toolTip()), code);
}

void AppToolOcrBatchTest::modelListIsReadByTheTab()
{
    // R13b-3: a session that opens Batch Recognize Text first (no Recognize Text, no language manager) - the tab asks the
    // runtime for its model list, so the plan sees a missing model (MissingModels, frame 129) instead of failing every
    // file later. The engine of the row has models of the manager; the model folders are folders of the test (empty).
    const std::shared_ptr<ManagedTestEngineFactory> engine = std::make_shared<ManagedTestEngineFactory>();
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);
    auto restore = qScopeGuard([]() { pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER)); });

    AppToolOwnTabFixture fixture;
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QVERIFY(runtime);
    QVERIFY(setRegistered(fixture, true));
    AppToolShellFixture::settle();
    QVERIFY2(!runtime->isModelListReady(), "nothing has read the model list before the tab");
    {
        pdf::PDFOcrRepository repository(fixture.context->getDatabase());
        pdf::PDFOCRSettings settings(&repository);
        pdf::PDFOCRConfiguration configuration;
        configuration.engineId = QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        configuration.profile = pdf::PDFOCRModelProfile::Fast;
        configuration.workerCount = 1;
        configuration.detectBlankPages = false;
        configuration.dpi = pdf::PDFOCRConfiguration::MinimumDpi;
        QVERIFY(settings.saveConfiguration(configuration));
    }
    pdf::PDFAppToolGUIOcrBatch::setJobFactory(pdf::PDFAppToolGUIOcrBatch::JobFactory());
    QPointer<pdf::PDFAppToolTab> tab = fixture.createToolTab(toolId());
    QVERIFY(tab);
    QPointer<pdf::PDFAppToolGUIOcrBatch> batch = gui(tab.data());
    QVERIFY(batch);
    QCOMPARE(batch->getSourceConfiguration().engineId, QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER));
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }));

    const QString folder = createFolder(QStringLiteral("model-list"));
    QVERIFY(RealBatchFiles::write(*RealBatchFiles::createDocument(1), folder + QStringLiteral("/A.pdf")));
    batch->addFiles({ folder + QStringLiteral("/A.pdf") });
    QVERIFY(AppToolShellFixture::waitFor([&batch]() { return batch->getBlock() == pdf::PDFOCRBatchBlock::MissingModels; }, 30000));
    QCOMPARE(batch->getBlockNames(), QStringList({ QStringLiteral("%1/%2/eng").arg(QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER),
                                                                                   pdf::PDFOCRConfiguration::getProfileIdentifier(pdf::PDFOCRModelProfile::Fast)) }));
    QVERIFY(!batch->isConfirmEnabled());

    QVERIFY(fixture.window->closeTab(tab.data()));
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::modelListAsksThePlanOnceMore()
{
    // Files added before the runtime has read its model list (every thread of the pool is held, so the read cannot end):
    // one plan is asked at once - the block of the outputs is not kept waiting for a slow model folder - and exactly one
    // more when the list has come (R13b-3: only then the plan can see a missing model)
    AppToolOwnTabFixture fixture;
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QVERIFY(runtime);
    std::atomic<bool> release = false;
    std::atomic<int> held = 0;
    const int threads = QThreadPool::globalInstance()->maxThreadCount();
    auto releasePool = qScopeGuard([&release]() { release = true; QThreadPool::globalInstance()->waitForDone(); });
    for (int i = 0; i < threads; ++i)
    {
        pdf::PDFExecutionPolicy::startTask(QThreadPool::globalInstance(), [&release, &held]() { ++held; while (!release) { QThread::msleep(1); } });
    }
    QVERIFY(AppToolShellFixture::waitFor([&held, threads]() { return held == threads; }));

    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch, false));
    QVERIFY(!runtime->isModelListReady() && runtime->isModelRefreshRunning());
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);

    QSignalSpy refreshed(runtime, &pdf::PDFOCRRuntime::modelsRefreshed);
    release = true;
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }));
    processQueued();
    QCOMPARE(refreshed.count(), 1);
    QCOMPARE(batch.job->planRequests, 2);
    processQueued();
    QCOMPARE(batch.job->planRequests, 2);
}

void AppToolOcrBatchTest::languagesTextFollowsTheModelList()
{
    // R13b-3 (c): the text of the languages box is made again when the model list of the runtime changes
    // (modelsRefreshed) - the names come from the list, also when the list came after the box was made
    const std::shared_ptr<ManagedTestEngineFactory> engine = std::make_shared<ManagedTestEngineFactory>();
    pdf::PDFOCREngineRegistry::getInstance()->registerFactory(engine);
    auto restore = qScopeGuard([]() { pdf::PDFOCREngineRegistry::getInstance()->unregisterFactory(QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER)); });

    AppToolOwnTabFixture fixture;
    {
        pdf::PDFOcrRepository repository(fixture.context->getDatabase());
        pdf::PDFOCRSettings storedSettings(&repository);
        pdf::PDFOCRConfiguration configuration;
        configuration.engineId = QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        configuration.profile = pdf::PDFOCRModelProfile::Fast;
        QVERIFY(storedSettings.saveConfiguration(configuration));
    }
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    QCOMPARE(batch.gui->getSourceConfiguration().engineId, QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER));
    pdf::PDFOCRRuntime* runtime = fixture.context->getOcrRuntime();
    QVERIFY(AppToolShellFixture::waitFor([runtime]() { return runtime->isModelListReady() && !runtime->isModelRefreshRunning(); }));
    AppToolShellFixture::settle();

    // The languages of the batch: a code of the managed engine that no list names yet
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.languages = QStringList({ QStringLiteral("xaa") });
    batch.gui->setSettings(settings);
    pdf::PDFAppOcrProfileBox* box = batch.gui->getRecognitionPanel()->getLanguagesBox();
    QCOMPARE(box->currentText(), QStringLiteral("xaa"));

    // The catalog of the manager names it now; the box follows the list at its modelsRefreshed
    pdf::PDFOCRCatalogEntry entry;
    entry.id = QStringLiteral("%1/fast/xaa").arg(QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER));
    entry.engineId = QLatin1String(ManagedTestEngineFactory::MANAGED_IDENTIFIER);
    entry.language = QStringLiteral("xaa");
    entry.name = QStringLiteral("Test Language");
    entry.profile = pdf::PDFOCRModelProfile::Fast;
    entry.family = QStringLiteral("language");
    entry.version = QStringLiteral("1");
    entry.url = QStringLiteral("https://models.test/fast/xaa.traineddata");
    entry.fileName = QStringLiteral("xaa.traineddata");
    entry.size = 100;
    entry.sha256 = QString(64, QLatin1Char('0'));
    entry.license = QStringLiteral("Apache-2.0");
    pdf::PDFOCRCatalog catalog;
    catalog.version = 1;
    catalog.engineId = entry.engineId;
    catalog.entries = { entry };
    pdf::PDFOCRModelManager* manager = const_cast<pdf::PDFOCRModelManager*>(runtime->getModelManager());
    manager->setCatalog(catalog);
    QCOMPARE(box->currentText(), QStringLiteral("xaa"));
    Q_EMIT runtime->modelsRefreshed();
    processQueued();
    QCOMPARE(box->currentText(), entry.name);
    QCOMPARE(box->toolTip(), entry.name);
}

void AppToolOcrBatchTest::startEndsWhenTheListChanges()
{
    // R13b-4: a start belongs to the list and the settings of its press - emptied before its plan came, the start is
    // ended (a message says so, the confirm button works again), and a later plan of another list starts nothing
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();

    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(batch.gui->isStartAwaited());
    batch.gui->clearFiles();
    QVERIFY(!batch.gui->isStartAwaited());
    QCOMPARE(batch.gui->getLastMessage(), QString::fromUtf8("The list of the files or the settings changed \xE2\x80\x93 press Start Batch again"));
    processQueued();
    batch.gui->addFiles(fileNames(3));
    processQueued();
    batch.job->deliverPlan(batch.job->createPlan());
    QCOMPARE(batch.job->starts, 0);
    QVERIFY(!batch.gui->isStartAwaited());
    QVERIFY(batch.gui->isConfirmEnabled());

    // The settings: Start, nothing to write (no plan), the PDF again - the plan of now starts nothing
    QVERIFY(batch.gui->confirmWithoutRun());
    QVERIFY(batch.gui->isStartAwaited());
    pdf::PDFAppOcrBatchOutputPanel* output = batch.gui->getOutputPanel();
    output->getDocumentBox()->click();
    QVERIFY(!batch.gui->isStartAwaited());
    output->getDocumentBox()->click();
    processQueued();
    batch.job->deliverPlan(batch.job->createPlan());
    QCOMPARE(batch.job->starts, 0);
    QVERIFY(batch.gui->isConfirmEnabled());

    // A press whose plan comes for its list and settings starts as before
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    QCOMPARE(batch.job->starts, 1);
}

void AppToolOcrBatchTest::confirmWaitsForTheFolder()
{
    // R13b-6: while a folder is read the confirm button is disabled, the status says why (the shell gives the button no
    // tooltip); the files of the scan come into the list before any start
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QVERIFY(batch.gui->isConfirmEnabled());

    batch.gui->addFolder(m_temporaryDirectory.path());
    QVERIFY(batch.gui->isFolderScanned());
    QVERIFY(!batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QString::fromUtf8("Reading the folder \xE2\x80\x93 Start Batch waits for its files"));
    QCOMPARE(pdf::PDFAppToolGUIOcrBatch::getFolderScanStatusText(), batch.gui->getStatusText());
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(batch.tab.data());
    QVERIFY(!shell->getToolbar()->getConfirmButton()->isEnabled());
    const int requests = batch.job->planRequests;
    QVERIFY(batch.gui->confirmWithoutRun());
    QCOMPARE(batch.job->planRequests, requests);
    QVERIFY(!batch.gui->isStartAwaited());

    pdf::PDFOCRBatchFolderScan scan;
    scan.outcome = pdf::PDFOCRPartOutcome::done();
    scan.files = QStringList({ m_temporaryDirectory.filePath(QStringLiteral("folder/c.pdf")) });
    batch.job->scanFolder(scan);
    QVERIFY(!batch.gui->isFolderScanned());
    QCOMPARE(batch.job->getFileCount(), 3);
    QVERIFY(batch.gui->isConfirmEnabled());
    QCOMPARE(batch.gui->getStatusText(), QStringLiteral("3 files · outputs: PDF with text layer"));
}

void AppToolOcrBatchTest::keptOutputsAreOpened()
{
    // R13b-7: a file whose outputs were kept (Skipped "Outputs exist", or the answer Skip Them) says so and opens the
    // kept PDF - the plan of the list knows which outputs existed; a file that has not run says it has no output yet
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    const QString kept = m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf"));
    pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
    plan.files[0].documentFileName = kept;
    plan.files[0].existingOutputs = QStringList({ kept });
    plan.files[0].areAllOutputsExisting = true;
    plan.files[1].documentFileName = m_temporaryDirectory.filePath(QStringLiteral("Scan_2_ocr.pdf"));
    plan.filesWithExistingOutputs = 1;
    batch.job->deliverPlan(plan);

    pdf::PDFOCRBatchFileRecord record = batch.job->files[0];
    record.status = pdf::PDFOCRBatchFileStatus::Skipped;
    record.message = pdf::PDFOCRBatchJob::getOutputsExistText();
    batch.job->setRecord(0, record);

    batch.gui->openFileResult(0);
    QCOMPARE(m_opened.size(), size_t(1));
    QCOMPARE(m_opened.back().first, pdf::PDFAppToolGUIOcrBatch::ResultTarget::Document);
    QCOMPARE(m_opened.back().second, kept);
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("The outputs of %1 were kept").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Scan_1.pdf"))));

    // The second file has not run: nothing is opened
    batch.gui->openFileResult(1);
    QCOMPARE(m_opened.size(), size_t(1));
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("%1 has no output yet").arg(AppToolOcrBatchTestHelper::isolated(QStringLiteral("Scan_2.pdf"))));
}

void AppToolOcrBatchTest::resultBadgeFollowsTheSummary()
{
    // R13b-7: the badge of the result dialog by the summary - no green success for a batch with failures
    auto summary = [](int succeeded, int skipped, int failed, int stopped, bool isCanceled)
    {
        pdf::PDFOCRBatchSummary result;
        result.outcome = isCanceled ? pdf::PDFOCRPartOutcome{ pdf::PDFOCRPartStatus::Canceled, QString() } : pdf::PDFOCRPartOutcome::done();
        result.succeededFiles = succeeded;
        result.skippedFiles = skipped;
        result.failedFiles = failed;
        result.stoppedFiles = stopped;
        return result;
    };
    using Badge = pdf::PDFThemeIcons::Badge;
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getResultBadge(summary(5, 1, 0, 0, false)), Badge::Success);
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getResultBadge(summary(0, 0, 6, 0, false)), Badge::Critical);
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getResultBadge(summary(3, 0, 1, 0, false)), Badge::Warning);
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getResultBadge(summary(2, 0, 0, 4, true)), Badge::Warning);
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getResultBadge(summary(0, 3, 0, 0, false)), Badge::Information);

    // The dialog of an all-failed batch
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(6));
    processQueued();
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    batch.job->finish(summary(0, 0, 6, 0, false));
    QPointer<pdf::PDFAppOcrBatchResultDialog> dialog = batch.gui->getResultDialog();
    QVERIFY(dialog);
    QCOMPARE(dialog->getBadge(), Badge::Critical);
    QVERIFY(AppToolOcrBatchTestHelper::hasLabel(dialog, QStringLiteral("Batch finished: 0 files succeeded, 6 failed")));
    dialog->reject();
    AppToolShellFixture::settle();
}

void AppToolOcrBatchTest::showInFolderTellsWhyNot()
{
    // R13b-7: "Show in Folder" never does nothing silently - a folder that is gone and a folder of another computer are
    // said in the status bar and nothing is given to the navigator; an existing folder goes to the navigator of the tab
    // (which opens nothing in a test). The opener of the application is used (no opener of the test).
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFAppToolGUIOcrBatch::setResultOpener(pdf::PDFAppToolGUIOcrBatch::ResultOpener());
    QSignalSpy requested(batch.tab.data(), &pdf::PDFAppTab::externalUrlRequested);
    batch.gui->addFiles(fileNames(1));
    processQueued();

    auto showFolder = [&batch](const QString& firstWrittenFile)
    {
        if (!batch.gui->confirmWithoutRun())
        {
            return false;
        }
        batch.job->deliverPlan(batch.job->createPlan());
        pdf::PDFOCRBatchSummary summary;
        summary.outcome = pdf::PDFOCRPartOutcome::done();
        summary.succeededFiles = 1;
        summary.firstWrittenFile = firstWrittenFile;
        batch.job->finish(summary);
        pdf::PDFAppOcrBatchResultDialog* dialog = batch.gui->getResultDialog();
        if (!dialog || !dialog->getShowFolderButton())
        {
            return false;
        }
        dialog->getShowFolderButton()->click();
        AppToolShellFixture::settle();
        batch.gui->getOutputPanel()->getSkipExistingBox()->click();
        processQueued();
        return true;
    };

    const QString gone = QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("gone-folder")));
    QVERIFY(showFolder(gone + QStringLiteral("/Scan_1_ocr.pdf")));
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("The folder %1 does not exist any more").arg(AppToolOcrBatchTestHelper::isolated(QDir::toNativeSeparators(gone))));
    QCOMPARE(requested.count(), 0);

    // A path of another computer is never touched (the path alone decides; the host does not exist): the form such a path
    // has on the system of the row - on Linux "//host/share" is the local folder "/host/share", and a share of another
    // computer is a mount, here the one of GVFS, which PDFAppNetworkPaths knows by its name
#ifdef Q_OS_WIN
    const QString networkFile = QStringLiteral("//example.invalid/share/Scan_1_ocr.pdf");
#else
    const QString networkFile = QStringLiteral("/run/user/1000/gvfs/smb-share:server=example.invalid,share=share/Scan_1_ocr.pdf");
#endif
    QVERIFY(showFolder(networkFile));
    QVERIFY(batch.gui->getLastMessage().startsWith(QStringLiteral("The folder ")));
    QVERIFY(batch.gui->getLastMessage().endsWith(QStringLiteral(" is not a folder of this computer, so it is not opened")));
    QCOMPARE(requested.count(), 0);

    QVERIFY(showFolder(QDir::cleanPath(m_temporaryDirectory.filePath(QStringLiteral("Scan_1_ocr.pdf")))));
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.front().front().toUrl(), QUrl::fromLocalFile(QDir::cleanPath(m_temporaryDirectory.path())));
}

void AppToolOcrBatchTest::namesAreIsolatedInSentences()
{
    // R13b-11: a name with a bidirectional control (U+202E, allowed in a Windows file name) is isolated in a sentence, so
    // the rest of the sentence keeps its order
    const QString reversed = QStringLiteral("A") + QChar(0x202E) + QStringLiteral("fdp.cod_ocr.pdf");
    const QString path = QStringLiteral("C:/scans/") + reversed;
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getFileName(path), QChar(0x2068) + reversed + QChar(0x2069));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getOverwriteText({ path, QStringLiteral("C:/scans/B_ocr.pdf") }, 0),
             QStringLiteral("%1 and %2 would be overwritten. Do you want to overwrite them?")
                 .arg(QChar(0x2068) + reversed + QChar(0x2069), QChar(0x2068) + QStringLiteral("B_ocr.pdf") + QChar(0x2069)));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::getOpenText(path), QStringLiteral("Open ") + QChar(0x2068) + reversed + QChar(0x2069));

    // The folder and the reason of a skipped file in the text of the result
    pdf::PDFOCRBatchSummary summary;
    summary.outcome = pdf::PDFOCRPartOutcome::done();
    summary.succeededFiles = 1;
    summary.skippedFiles = 1;
    pdf::PDFOCRBatchSettings settings;
    settings.folder = pdf::PDFOCRBatchSettings::Folder::Chosen;
    settings.outputDirectory = QStringLiteral("C:/out") + QChar(0x202E);
    const QString text = pdf::PDFAppOcrBatchTexts::getResultText(summary, settings, path, QStringLiteral("Reason ") + QChar(0x202E) + QStringLiteral("x"));
    QVERIFY2(text.contains(QChar(0x2068) + settings.getOutputDirectory() + QChar(0x2069)), qPrintable(text));
    QVERIFY2(text.contains(QChar(0x2068) + QStringLiteral("Reason ") + QChar(0x202E) + QStringLiteral("x") + QChar(0x2069)), qPrintable(text));
}

void AppToolOcrBatchTest::modelsListReadsBuiltIn()
{
    // R13b-15: frames 126 / 131 draw the closed list Models as "Fast (built-in)"; its open list keeps the items of frame
    // 128 ("Fast" with "Built-in models · fastest")
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFAppOcrBatchModelsBox* box = batch.gui->getRecognitionPanel()->getModelsBox();
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.modelProfile = pdf::PDFOCRModelProfile::Fast;
    batch.gui->setSettings(settings);
    QCOMPARE(box->getValue(-1), int(pdf::PDFOCRModelProfile::Fast));
    QCOMPARE(box->getShownText(), QStringLiteral("Fast (built-in)"));
    QCOMPARE(box->itemText(box->findValue(int(pdf::PDFOCRModelProfile::Fast))), QStringLiteral("Fast"));
    settings.modelProfile = pdf::PDFOCRModelProfile::Best;
    batch.gui->setSettings(settings);
    QCOMPARE(box->getShownText(), QStringLiteral("Quality"));
}

void AppToolOcrBatchTest::refusedStartShowsItsSentence()
{
    // R13a-5 (the side of the tab): a start the job refuses (the runtime is Busy while a model is removed or imported)
    // shows the sentence of the refusal; nothing runs and the confirm button works again
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    const QString busy = pdf::PDFOCRRuntime::getRefusalText(pdf::PDFOCRRuntimeRefusal::Busy);
    batch.job->startOutcome = pdf::PDFOCRPartOutcome::refused(busy);
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    QCOMPARE(batch.job->starts, 1);
    QCOMPARE(batch.gui->getLastMessage(), busy);
    QVERIFY(!batch.gui->isOwnRunActive());
    QVERIFY(batch.gui->isConfirmEnabled());
}

void AppToolOcrBatchTest::unknownSourceLanguageIsShown()
{
    // BATCHTAB's mutation 5408 in the tree with OCR: a checked language no list names (the source engine has no models of
    // the manager, so the list is empty - with Tesseract the list names every checked code itself) is a box of the
    // languages panel, checked, shown by its code - a checked language can always be unchecked
    if (!m_engine)
    {
        // The test engine of the program (cleanupTestCase unregisters it)
        m_engine = std::make_shared<pdf::PDFOCRTestEngineFactory>();
        pdf::PDFOCREngineRegistry::getInstance()->registerFactory(m_engine);
    }
    AppToolOwnTabFixture fixture;
    {
        pdf::PDFOcrRepository repository(fixture.context->getDatabase());
        pdf::PDFOCRSettings storedSettings(&repository);
        pdf::PDFOCRConfiguration configuration;
        configuration.engineId = QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER);
        configuration.languages = { QStringLiteral("eng") };
        QVERIFY(storedSettings.saveConfiguration(configuration));
    }
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    QCOMPARE(batch.gui->getSourceConfiguration().engineId, QLatin1String(pdf::PDFOCRTestEngineFactory::IDENTIFIER));
    pdf::PDFOCRBatchSettings settings = batch.gui->getSettings();
    settings.languages = QStringList({ QStringLiteral("xyz") });
    batch.gui->setSettings(settings);
    pdf::PDFAppOcrBatchRecognitionPanel* panel = batch.gui->getRecognitionPanel();
    panel->openLanguagesPanel();
    pdf::PDFAppOcrBatchLanguagesPanel* languages = panel->getLanguagesPanel();
    QVERIFY(languages);
    QCheckBox* box = languages->findChild<QCheckBox*>(QStringLiteral("ocrBatchLanguage-xyz"));
    QVERIFY(box);
    QVERIFY(box->isChecked());
    QCOMPARE(box->text(), QStringLiteral("xyz"));
    box->click();
    QCOMPARE(batch.gui->getSettings().languages, std::optional<QStringList>(QStringList()));
}

void AppToolOcrBatchTest::secondCloseIsRefusedWithAMessage()
{
    // R13b admissions: while "Stop and Close" waits for the end of the job, a second close of the tab is refused and the
    // status bar says why
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    batch.gui->addFiles(fileNames(2));
    processQueued();
    QVERIFY(batch.gui->confirmWithoutRun());
    batch.job->deliverPlan(batch.job->createPlan());
    QVERIFY(batch.gui->isOwnRunActive());
    fixture.window->closeTab(batch.tab.data());
    QPointer<QDialog> question = batch.gui->getRunningCloseQuestion();
    QVERIFY(question);
    question->findChild<QPushButton*>(QStringLiteral("ocrBatchStopAndClose"))->click();
    processQueued();
    QVERIFY(batch.tab && batch.gui);

    pdf::PDFAppLeaveFlow flow(nullptr);
    QCOMPARE(batch.gui->requestOwnTabClose(&flow), pdf::PDFAppLeaveResult::Refused);
    QCOMPARE(batch.gui->getLastMessage(), QStringLiteral("The batch is being stopped; the tab closes when it has stopped"));
    batch.job->finishCanceled();
    AppToolShellFixture::settle();
    QVERIFY(!batch.tab);
}

void AppToolOcrBatchTest::elidedNameKeepsSurrogatePairs()
{
    // FX13d: a name of characters outside of the BMP (U+1F600, two UTF-16 units each) is elided in the middle without a
    // cut inside of a surrogate pair - the start or the end is one unit shorter then. 30 faces and ".pdf" (64 units):
    // to 8 units the start would end inside of the 2nd face (3 units), to 10 the end would start inside of the last one
    // (5 units).
    const QString face = QString::fromUcs4(U"\U0001F600");
    QCOMPARE(face.size(), 2);
    const QString name = face.repeated(30) + QStringLiteral(".pdf");
    QCOMPARE(pdf::PDFAppOcrBatchTexts::elideName(name, 8), face + QStringLiteral("…") + QStringLiteral(".pdf"));
    QCOMPARE(pdf::PDFAppOcrBatchTexts::elideName(name, 10), face.repeated(2) + QStringLiteral("…") + QStringLiteral(".pdf"));

    // A cut between two whole characters is kept: 9 units = 4 + "…" + 4
    QCOMPARE(pdf::PDFAppOcrBatchTexts::elideName(face.repeated(30), 9), face.repeated(2) + QStringLiteral("…") + face.repeated(2));

    // Every elided name of every length is valid UTF-16 (no lone surrogate)
    for (int length = 5; length <= 64; ++length)
    {
        const QString elided = pdf::PDFAppOcrBatchTexts::elideName(name, length);
        QVERIFY2(elided.size() <= length, qPrintable(QString::number(length)));
        QVERIFY2(elided.isValidUtf16(), qPrintable(QString::number(length)));
    }
}

void AppToolOcrBatchTest::confirmReasons()
{
    // The dialog Keyboard shortcuts: the batch has only Ctrl+Enter and Esc; the row says the step the user misses
    using K = pdftest::ToolKeysTester;
    AppToolOwnTabFixture fixture;
    ScriptedTab batch;
    QVERIFY(openScripted(fixture, &batch));
    pdf::PDFDocumentToolShell* shell = AppToolOwnTabFixture::getShell(batch.tab);
    const auto row = [shell]() { return K::getRows(shell->getKeyGroups(), QStringLiteral("In the tool")).front(); };
    QCOMPARE(K::getGroupTitles(shell->getKeyGroups()), QStringList({ "In the tool" }));
    QCOMPARE(row(), QStringLiteral("Start Batch | Ctrl+Enter | Add a file first"));

    batch.gui->addFiles(fileNames(2));
    processQueued();
    QCOMPARE(batch.job->planRequests, 1);
    QVERIFY(batch.gui->isConfirmEnabled());
    QCOMPARE(row(), QStringLiteral("Start Batch | Ctrl+Enter"));

    const std::vector<std::pair<pdf::PDFOCRBatchBlock, QString>> blocks = { { pdf::PDFOCRBatchBlock::NoOutput, QStringLiteral("Choose what to write first") },
                                                                            { pdf::PDFOCRBatchBlock::InvalidFolder, QStringLiteral("Choose the folder first") },
                                                                            { pdf::PDFOCRBatchBlock::MissingModels, QStringLiteral("Install the language models first") },
                                                                            { pdf::PDFOCRBatchBlock::OutputsCollide, QStringLiteral("Not ready yet") } };
    int fileCount = 2;
    for (const auto& [block, reason] : blocks)
    {
        // Another list asks for a plan of its own
        batch.gui->addFiles(fileNames(++fileCount));
        processQueued();
        pdf::PDFOCRBatchPlan plan = batch.job->createPlan();
        plan.outcome = pdf::PDFOCRPartOutcome::refused(pdf::PDFOCRBatchJob::getBlockText(block));
        plan.block = block;
        batch.job->deliverPlan(plan);
        QCOMPARE(batch.gui->getBlock(), block);
        QCOMPARE(row(), QStringLiteral("Start Batch | Ctrl+Enter | ") + reason);
    }
}

QTEST_MAIN(AppToolOcrBatchTest)

#include "tst_apptoolocrbatchtest.moc"
