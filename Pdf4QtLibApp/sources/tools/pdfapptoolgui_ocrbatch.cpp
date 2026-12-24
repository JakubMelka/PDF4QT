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

#include "pdfapptoolgui_ocrbatch.h"
#include "pdfappcommandavailability.h"
#include "pdfappcontext.h"
#include "pdfappdocumentdialogs.h"
#include "pdfappfiledrop.h"
#include "pdfappleaveflow.h"
#include "pdfapplocale.h"
#include "pdfappmainwindow.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrbatchdialogs.h"
#include "pdfappocrbatchfiles.h"
#include "pdfappocrbatchpanels.h"
#include "pdfappocrbatchtoolbar.h"
#include "pdfappplaintext.h"
#include "pdfapptab.h"
#include "pdfapptoolhost.h"
#include "pdfapptoolpathrules.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocumenttool_ocrbatch.h"
#include "pdfdocumenttoolguiregistry.h"
#include "pdfdocumenttoolregistry.h"
#include "pdfocrbatchjob.h"
#include "pdfocrrepository.h"
#include "pdfocrruntime.h"
#include "pdfocrsettings.h"
#include "pdfthemeiconengine.h"

#include <QDir>
#include <QFileInfo>
#include <QPushButton>
#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <algorithm>
#include <limits>

namespace pdf
{

/// The registration of the tool, the factory of its job and the opener of the outputs of the tests
class PDFAppToolGUIOcrBatchHelper
{
public:
    PDFAppToolGUIOcrBatchHelper() = delete;

    static bool s_isRegistered;
    static PDFAppToolGUIOcrBatch::JobFactory s_jobFactory;
    static PDFAppToolGUIOcrBatch::ResultOpener s_resultOpener;

    /// The width of the questions of the frames convert-ocr-batch-overwrite (520) and -close (480)
    static constexpr int OVERWRITE_WIDTH = 520;
    static constexpr int CLOSE_WIDTH = 480;

    static bool isPdf(const QString& path)
    {
        return QFileInfo(path).suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0;
    }
};

bool PDFAppToolGUIOcrBatchHelper::s_isRegistered = false;
PDFAppToolGUIOcrBatch::JobFactory PDFAppToolGUIOcrBatchHelper::s_jobFactory;
PDFAppToolGUIOcrBatch::ResultOpener PDFAppToolGUIOcrBatchHelper::s_resultOpener;

PDFAppToolGUIOcrBatch::PDFAppToolGUIOcrBatch(QObject* parent) :
    BaseClass(parent)
{

}

PDFAppToolGUIOcrBatch::~PDFAppToolGUIOcrBatch()
{

}

void PDFAppToolGUIOcrBatch::registerBatchTools(bool isRegistered)
{
    if (PDFAppToolGUIOcrBatchHelper::s_isRegistered == isRegistered)
    {
        return;
    }

    const QString toolId = QString::fromLatin1(PDFDocumentToolOcrBatch::TOOL_ID);
    PDFAppToolGUIOcrBatchHelper::s_isRegistered = isRegistered;
    if (isRegistered)
    {
        // The core tool first, then the GUI: the tab of a tool exists only for a tool with an
        // implementation and a factory (PDFAppToolTab)
        if (!PDFDocumentToolRegistry::isImplemented(toolId))
        {
            PDFDocumentToolRegistry::registerTool(std::make_shared<PDFDocumentToolOcrBatch>());
        }
        if (!PDFDocumentToolGUIRegistry::getFactory(toolId))
        {
            PDFDocumentToolGUIRegistry::registerFactory(toolId, std::make_shared<PDFDocumentToolGUIFactoryOf<PDFAppToolGUIOcrBatch>>());
        }
    }
    else
    {
        // An open tab keeps its GUI and its shell until it is closed; only a new start finds no tab
        PDFDocumentToolGUIRegistry::unregisterFactory(toolId);
        PDFDocumentToolRegistry::unregisterTool(toolId);
    }
}

bool PDFAppToolGUIOcrBatch::isBatchToolRegistered()
{
    return PDFAppToolGUIOcrBatchHelper::s_isRegistered;
}

void PDFAppToolGUIOcrBatch::setJobFactory(JobFactory factory)
{
    PDFAppToolGUIOcrBatchHelper::s_jobFactory = std::move(factory);
}

void PDFAppToolGUIOcrBatch::setResultOpener(ResultOpener opener)
{
    PDFAppToolGUIOcrBatchHelper::s_resultOpener = std::move(opener);
}

QString PDFAppToolGUIOcrBatch::getEmptyStatusText()
{
    return PDFAppOcrBatchTexts::getEmptyStatus();
}

QString PDFAppToolGUIOcrBatch::getFolderScanStatusText()
{
    return tr("Reading the folder – Start Batch waits for its files");
}

// ------------------------------------------------------------------------- the job and the settings

bool PDFAppToolGUIOcrBatch::ensureJob()
{
    if (m_job)
    {
        return true;
    }

    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFOCRRuntime* runtime = context ? context->getOcrRuntime() : nullptr;
    if (!runtime)
    {
        return false;
    }

    // A child: it lives as long as the GUI. A job of a test factory is made a child too, whatever
    // parent the factory gave it.
    PDFOCRBatchJob* job = PDFAppToolGUIOcrBatchHelper::s_jobFactory ? PDFAppToolGUIOcrBatchHelper::s_jobFactory(runtime, this) : new PDFOCRBatchJob(runtime, this);
    if (!job)
    {
        return false;
    }

    if (job->parent() != this)
    {
        job->setParent(this);
    }

    m_job = job;

    // The table follows the job by itself (a child of this GUI, connected before the slots below: the rows are
    // new when the zones read them)
    m_model = new PDFAppOcrBatchFileModel(job, this);

    // The progress is polled while the job runs (no signal per page, PDFOCRBatchJob::getProgress)
    QTimer* timer = new QTimer(this);
    timer->setInterval(POLL_INTERVAL);
    connect(timer, &QTimer::timeout, this, &PDFAppToolGUIOcrBatch::onPollTimeout);
    m_pollTimer = timer;

    // The job is a child: plain connections
    connect(job, &PDFOCRBatchJob::filesChanged, this, &PDFAppToolGUIOcrBatch::onFilesChanged);
    connect(job, &PDFOCRBatchJob::fileChanged, this, &PDFAppToolGUIOcrBatch::onFileChanged);
    connect(job, &PDFOCRBatchJob::folderScanned, this, &PDFAppToolGUIOcrBatch::onFolderScanned);
    connect(job, &PDFOCRBatchJob::planReady, this, &PDFAppToolGUIOcrBatch::onPlanReady);
    connect(job, &PDFOCRBatchJob::finished, this, &PDFAppToolGUIOcrBatch::onFinished);

    // A model installed or removed changes the block of the plan (MissingModels); the runtime is outside
    PDFDeferredDeletion::connect(runtime, &PDFOCRRuntime::modelsRefreshed, this, &PDFAppToolGUIOcrBatch::onModelsRefreshed);

    loadSettings();

    // R13b-3: the runtime reads its model list only when asked (as the workspace of Recognize Text does): without it the
    // plan cannot see a missing model and the languages have no names. The scan runs off the thread, its end is
    // modelsRefreshed (connected above). The last call.
    if (!runtime->isModelListReady() && !runtime->isModelRefreshRunning())
    {
        runtime->refreshModels();
    }
    return true;
}

void PDFAppToolGUIOcrBatch::loadSettings()
{
    if (m_isSettingsLoaded)
    {
        return;
    }
    m_isSettingsLoaded = true;

    // One JSON object of the scope of the batch; its load rule is the core's (a stored value is untrusted)
    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFDatabase* database = context ? context->getDatabase() : nullptr;
    if (database)
    {
        PDFOcrRepository repository(database);
        const PDFOCRSettings settings(&repository);
        m_settings = PDFOCRBatchSettings::fromJson(settings.readObject(PDFOCRSettings::SCOPE_BATCH, QLatin1String(PDFOCRBatchSettings::STORAGE_NAME)));
    }
    loadSource();
}

void PDFAppToolGUIOcrBatch::storeSettings()
{
    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFDatabase* database = context ? context->getDatabase() : nullptr;
    if (database)
    {
        PDFOcrRepository repository(database);
        PDFOCRSettings settings(&repository);
        settings.writeObject(PDFOCRSettings::SCOPE_BATCH, QLatin1String(PDFOCRBatchSettings::STORAGE_NAME), m_settings.toJson());
    }
}

void PDFAppToolGUIOcrBatch::loadSource()
{
    // The last settings of Recognize Text or the profile of the settings, by the load rules of the core (read only)
    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFDatabase* database = context ? context->getDatabase() : nullptr;
    const PDFOCRRuntime* runtime = context ? context->getOcrRuntime() : nullptr;
    PDFOcrRepository repository(database);
    const PDFOCRSettings settings(database ? &repository : nullptr);
    const PDFOCRSettingsContext settingsContext = PDFOCRSettingsContext::create(PDFAppLocale::getUiLanguage(), runtime ? runtime->getModelManager() : nullptr);

    m_isProfileSource = false;
    if (!m_settings.profileName.isEmpty())
    {
        // A profile whose models are missing is used as it is (the plan blocks it: MissingModels, never another
        // model); a profile that is gone, damaged or of another engine is not used - the last settings are
        const PDFOCRLoadedProfile profile = settings.loadProfile(m_settings.profileName, settingsContext);
        if (profile.status == PDFOCRLoadedProfile::Status::Loaded || profile.status == PDFOCRLoadedProfile::Status::MissingModels)
        {
            m_source = profile.profile.configuration;
            m_isProfileSource = true;
            return;
        }
    }
    m_source = settings.loadConfiguration(settingsContext).configuration;
}

QStringList PDFAppToolGUIOcrBatch::getProfileNames() const
{
    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFDatabase* database = context ? context->getDatabase() : nullptr;
    if (!database)
    {
        return QStringList();
    }
    PDFOcrRepository repository(database);
    const PDFOCRSettings settings(&repository);
    return settings.getProfileNames();
}

PDFOCRLoadedProfile PDFAppToolGUIOcrBatch::loadProfile(const QString& name) const
{
    PDFAppContext* context = getShell() ? getContext() : nullptr;
    PDFDatabase* database = context ? context->getDatabase() : nullptr;
    const PDFOCRRuntime* runtime = context ? context->getOcrRuntime() : nullptr;
    if (!database)
    {
        return PDFOCRLoadedProfile();
    }
    PDFOcrRepository repository(database);
    const PDFOCRSettings settings(&repository);
    return settings.loadProfile(name, PDFOCRSettingsContext::create(PDFAppLocale::getUiLanguage(), runtime ? runtime->getModelManager() : nullptr));
}

void PDFAppToolGUIOcrBatch::setSettings(const PDFOCRBatchSettings& settings)
{
    // The settings are locked while the batch runs (the panels are disabled with the reason)
    if (!m_job || m_job->isRunning() || settings == m_settings)
    {
        return;
    }

    const bool isSourceChanged = settings.profileName != m_settings.profileName;
    m_settings = settings;
    storeSettings();
    if (isSourceChanged)
    {
        loadSource();
    }
    endChangedStartRequest();
    invalidate();
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::endChangedStartRequest()
{
    // R13b-4: a start belongs to the list and the settings of its press; any change before its plan has come ends it -
    // the batch never starts over files or settings the user did not confirm
    if (m_isStartRequested && (!m_job || m_job->getListGeneration() != m_startGeneration || m_settings != m_startSettings))
    {
        m_isStartRequested = false;
        showMessage(tr("The list of the files or the settings changed – press Start Batch again"));
    }
}

// ------------------------------------------------------------------------- the plan

void PDFAppToolGUIOcrBatch::invalidate()
{
    // The plan and the result belong to the list and the settings they were made of
    m_hasPlan = false;
    m_isResultCurrent = false;
    queuePlan();
}

void PDFAppToolGUIOcrBatch::queuePlan()
{
    // One request from the event loop for any number of changes
    if (m_isPlanQueued)
    {
        return;
    }
    m_isPlanQueued = true;
    QMetaObject::invokeMethod(this, &PDFAppToolGUIOcrBatch::onPlanQueued, Qt::QueuedConnection);
}

void PDFAppToolGUIOcrBatch::onPlanQueued()
{
    m_isPlanQueued = false;
    if (PDFDeferredDeletion::isRetired(this) || m_hasPlan)
    {
        return;
    }

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    requestPlanNow();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        notifyStateChanged();
    }
}

bool PDFAppToolGUIOcrBatch::requestPlanNow()
{
    // No plan for an empty list (NoFiles is the empty state), for settings that are blocked alone and while a batch
    // runs (the job refuses it)
    if (!m_job || m_job->isRunning() || m_job->getFileCount() <= 0 || m_settings.getBlock() != PDFOCRBatchBlock::None)
    {
        m_isPlanPending = false;
        return false;
    }

    // The source is read again: another tab may have changed the last settings or the profile
    loadSource();
    m_requestedSettings = m_settings;
    m_requestedGeneration = m_job->getListGeneration();
    m_isPlanPending = true;

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRPartOutcome outcome = m_job->requestPlan(m_settings, m_source);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return false;
    }
    if (!outcome.isDone())
    {
        m_isPlanPending = false;
        m_planRefusal = outcome.reason;
        return false;
    }
    m_planRefusal.clear();
    return true;
}

bool PDFAppToolGUIOcrBatch::isPlanCurrent(const PDFOCRBatchPlan& plan) const
{
    return m_job && plan.listGeneration == m_job->getListGeneration() && plan.settings == m_settings;
}

void PDFAppToolGUIOcrBatch::onPlanReady(const PDFOCRBatchPlan& plan)
{
    // The answer of an older request (other settings, another list) is dropped
    if (!m_isPlanPending || !isPlanCurrent(plan))
    {
        return;
    }

    m_isPlanPending = false;
    m_plan = plan;
    m_hasPlan = true;
    if (m_isStartRequested && plan.listGeneration == m_startGeneration && plan.settings == m_startSettings)
    {
        m_isStartRequested = false;
        continueStart(plan);
        return;
    }
    notifyStateChanged();
}

PDFOCRBatchBlock PDFAppToolGUIOcrBatch::getBlock() const
{
    const PDFOCRBatchBlock settingsBlock = m_settings.getBlock();
    if (settingsBlock != PDFOCRBatchBlock::None)
    {
        return settingsBlock;
    }
    if (m_hasPlan && m_job && !m_job->isRunning() && m_job->getFileCount() > 0)
    {
        return m_plan.block;
    }
    return PDFOCRBatchBlock::None;
}

QStringList PDFAppToolGUIOcrBatch::getBlockNames() const
{
    if (m_settings.getBlock() != PDFOCRBatchBlock::None || !m_hasPlan)
    {
        return QStringList();
    }

    switch (m_plan.block)
    {
        case PDFOCRBatchBlock::OutputIsInput:
        case PDFOCRBatchBlock::OutputsCollide:
            return m_plan.blockFiles;

        case PDFOCRBatchBlock::MissingModels:
            return m_plan.missingModels;

        default:
            break;
    }
    return QStringList();
}

// ------------------------------------------------------------------------- the signals of the job

void PDFAppToolGUIOcrBatch::onFilesChanged()
{
    endChangedStartRequest();
    invalidate();
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::onFileChanged(int index)
{
    // The table repaints its row by itself; the page count of the facts is kept by the job (no walk)
    Q_UNUSED(index);
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::onFolderScanned(const PDFOCRBatchFolderScan& scan)
{
    m_isFolderScanned = false;

    // The files of the folder are added (the job leaves out duplicates and keeps its bound)
    PDFOCRBatchAddResult result;
    if (scan.outcome.isDone() && !scan.files.isEmpty() && m_job && !m_job->isRunning())
    {
        QPointer<PDFAppToolGUIOcrBatch> guard(this);
        result = m_job->addFiles(scan.files);
        if (!guard || PDFDeferredDeletion::isRetired(this))
        {
            return;
        }
    }
    if (scan.outcome.status != PDFOCRPartStatus::Canceled)
    {
        m_lastMessage = PDFAppOcrBatchTexts::getFolderText(scan, result);
        showMessage(m_lastMessage);
    }

    // The next folder of a drop
    if (!m_pendingFolders.isEmpty())
    {
        addFolder(m_pendingFolders.takeFirst());
        return;
    }
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::onModelsRefreshed()
{
    // The models of the plan may be installed now (or gone): the plan is asked again, the result stays current; the
    // names of the languages are made again from the list of now (R13b-3)
    m_hasPlan = false;
    ++m_modelListGeneration;
    queuePlan();
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::onPollTimeout()
{
    if (!m_job)
    {
        if (m_pollTimer)
        {
            m_pollTimer->stop();
        }
        return;
    }

    m_progress = m_job->getProgress();
    if (!m_job->isRunning() && m_pollTimer)
    {
        m_pollTimer->stop();
    }
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::onFinished(const PDFOCRBatchSummary& summary)
{
    if (m_pollTimer)
    {
        m_pollTimer->stop();
    }

    m_progress = m_job ? m_job->getProgress() : PDFOCRBatchProgress();
    m_summary = summary;
    m_hasSummary = true;
    m_isResultCurrent = true;
    m_summaryFileCount = m_job ? m_job->getFileCount() : 0;

    // The one skipped file the dialog names: one walk over the list at the end of a batch, only when exactly one
    // file was skipped (bounded by PDFOCRBatchJob::MAXIMUM_FILES)
    m_skippedPath.clear();
    m_skippedMessage.clear();
    if (summary.skippedFiles == 1 && m_job)
    {
        const int count = qMin(m_job->getFileCount(), PDFOCRBatchJob::MAXIMUM_FILES);
        for (int i = 0; i < count; ++i)
        {
            const PDFOCRBatchFileRecord record = m_job->getFile(i);
            if (record.status == PDFOCRBatchFileStatus::Skipped)
            {
                m_skippedPath = record.fileName;
                m_skippedMessage = record.message;
                break;
            }
        }
    }

    // The settings may have been asked to change while the batch ran: the next plan is of now
    m_hasPlan = false;
    queuePlan();

    if (m_isCloseAfterStop)
    {
        // "Stop and Close": the tab closes, no dialog (the waiter of the flow is the last call)
        finishCloseStep(true);
        return;
    }

    // Frame convert-ocr-batch-done: the result dialog of a finished batch, not while the question of a close is open
    if (summary.outcome.status != PDFOCRPartStatus::Canceled && !m_closeQuestion)
    {
        showResultDialog();
    }
    notifyStateChanged();
}

// ------------------------------------------------------------------------- the commands

QString PDFAppToolGUIOcrBatch::getAddRefusal() const
{
    if (!m_job)
    {
        return PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::EngineUnavailable);
    }
    return m_job->isRunning() ? PDFOCRBatchJob::getBlockText(PDFOCRBatchBlock::Running) : QString();
}

QString PDFAppToolGUIOcrBatch::getRemoveRefusal() const
{
    const QString refusal = getClearRefusal();
    if (!refusal.isEmpty())
    {
        return refusal;
    }
    return getSelectedFile() < 0 ? tr("Select a file in the table to remove it") : QString();
}

QString PDFAppToolGUIOcrBatch::getClearRefusal() const
{
    const QString refusal = getAddRefusal();
    if (!refusal.isEmpty())
    {
        return refusal;
    }
    return m_job->getFileCount() <= 0 ? tr("The list of the files is empty") : QString();
}

QString PDFAppToolGUIOcrBatch::getSourceRefusal() const
{
    return getAddRefusal();
}

QString PDFAppToolGUIOcrBatch::getOpenResultRefusal() const
{
    const QString refusal = getAddRefusal();
    if (!refusal.isEmpty())
    {
        return refusal;
    }
    return m_hasSummary ? QString() : tr("Available when a batch has finished");
}

int PDFAppToolGUIOcrBatch::getSelectedFile() const
{
    const int row = m_filesView ? m_filesView->getCurrentRow() : -1;
    return m_job && row >= 0 && row < m_job->getFileCount() ? row : -1;
}

bool PDFAppToolGUIOcrBatch::isRunning() const
{
    return m_job && m_job->isRunning();
}

void PDFAppToolGUIOcrBatch::requestAddFiles()
{
    QWidget* parent = getDialogParent();
    if (!getAddRefusal().isEmpty() || m_fileRequest || !parent)
    {
        return;
    }

    // The system dialog without a nested event loop; the answer comes to onFilesChosen
    m_fileRequest = PDFAppFileDialogs::requestOpenFileNames(parent, QString(), this, &PDFAppToolGUIOcrBatch::onFilesChosen);
}

void PDFAppToolGUIOcrBatch::requestAddFolder()
{
    QWidget* parent = getDialogParent();
    if (!getAddRefusal().isEmpty() || m_fileRequest || !parent)
    {
        return;
    }
    m_fileRequest = PDFAppFileDialogs::requestExistingDirectory(parent, QString(), tr("Add Folder"), this, &PDFAppToolGUIOcrBatch::onFolderChosen);
}

void PDFAppToolGUIOcrBatch::requestOutputFolder()
{
    QWidget* parent = getDialogParent();
    if (!getAddRefusal().isEmpty() || m_fileRequest || !parent || m_settings.folder != PDFOCRBatchSettings::Folder::Chosen)
    {
        return;
    }
    m_fileRequest = PDFAppFileDialogs::requestExistingDirectory(parent, m_settings.getOutputDirectory(), tr("Folder of the outputs"), this, &PDFAppToolGUIOcrBatch::onOutputFolderChosen);
}

void PDFAppToolGUIOcrBatch::onFilesChosen(const QStringList& files)
{
    m_fileRequest = nullptr;
    if (!files.isEmpty())
    {
        addFiles(files);
    }
}

void PDFAppToolGUIOcrBatch::onFolderChosen(const QString& folder)
{
    m_fileRequest = nullptr;
    if (!folder.isEmpty())
    {
        addFolder(folder);
    }
}

void PDFAppToolGUIOcrBatch::onOutputFolderChosen(const QString& folder)
{
    m_fileRequest = nullptr;
    if (!folder.isEmpty())
    {
        PDFOCRBatchSettings settings = m_settings;
        settings.outputDirectory = folder;
        setSettings(settings);
    }
}

void PDFAppToolGUIOcrBatch::addFiles(const QStringList& files)
{
    const QString refusal = getAddRefusal();
    if (!refusal.isEmpty())
    {
        showMessage(refusal);
        return;
    }

    // The job opens no file here (names only); filesChanged has told the table and the plan already
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRBatchAddResult result = m_job->addFiles(files);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    showMessage(PDFAppOcrBatchTexts::getAddedText(result));
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::addFolder(const QString& folder)
{
    const QString refusal = getAddRefusal();
    if (!refusal.isEmpty())
    {
        showMessage(refusal);
        return;
    }

    // One folder at a time (a new request cancels the scan of the job): the next one waits for folderScanned
    if (m_isFolderScanned)
    {
        if (m_pendingFolders.size() < MAXIMUM_DROPPED_FOLDERS)
        {
            m_pendingFolders << folder;
        }
        return;
    }

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRPartOutcome outcome = m_job->requestFolder(folder, PDFOCRBatchJob::DEFAULT_FOLDER_DEPTH);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (outcome.isDone())
    {
        m_isFolderScanned = true;
    }
    else
    {
        m_pendingFolders.clear();
        showMessage(outcome.reason);
    }
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::addDropped(const QStringList& files, const QStringList& folders)
{
    if (!files.isEmpty())
    {
        addFiles(files);
    }

    // The folders one after another (their count is bounded: the rest is said)
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const int count = int(qMin<qsizetype>(folders.size(), MAXIMUM_DROPPED_FOLDERS));
    for (int i = 0; i < count && guard && !PDFDeferredDeletion::isRetired(this); ++i)
    {
        addFolder(folders.at(i));
    }
    if (guard && folders.size() > MAXIMUM_DROPPED_FOLDERS)
    {
        showMessage(tr("Only the first %1 dropped folders are added").arg(PDFAppLocale::formatNumber(MAXIMUM_DROPPED_FOLDERS)));
    }
}

void PDFAppToolGUIOcrBatch::removeFile(int index)
{
    if (!getClearRefusal().isEmpty() || index < 0 || index >= m_job->getFileCount())
    {
        return;
    }

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRPartOutcome outcome = m_job->removeFile(index);
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (!outcome.isDone())
    {
        showMessage(outcome.reason);
        return;
    }

    // The rows are new: the next file is the current one and the focus stays in the list (the last call)
    if (m_filesView)
    {
        m_filesView->focusRow(index);
    }
}

void PDFAppToolGUIOcrBatch::clearFiles()
{
    if (!getClearRefusal().isEmpty())
    {
        return;
    }

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRPartOutcome outcome = m_job->clearFiles();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (!outcome.isDone())
    {
        showMessage(outcome.reason);
        return;
    }

    // The table is hidden: the focus goes to the drop zone (the last call)
    if (m_filesView)
    {
        m_filesView->focusRow(0);
    }
}

void PDFAppToolGUIOcrBatch::chooseSource(const QString& profileName)
{
    PDFOCRBatchSettings settings = m_settings;
    settings.profileName = profileName;
    setSettings(settings);
}

bool PDFAppToolGUIOcrBatch::requestLanguageManager()
{
    PDFOCRRuntime* runtime = m_job ? m_job->getRuntime() : nullptr;
    if (!runtime)
    {
        return false;
    }

    PDFOCRLanguageManagerRequest request;
    request.engineId = m_source.engineId;
    request.profile = m_settings.modelProfile.value_or(m_source.profile);
    if (m_hasPlan && m_plan.block == PDFOCRBatchBlock::MissingModels)
    {
        request.modelIds = m_plan.missingModels;
    }
    // A widget of the window of the tab: the opener finds the window by it (the GUI itself is no widget, so the opener
    // would take the active window - another window when several are open)
    request.requester = getDialogParent();

    // The opener of the application shows its dialog (open, no event loop); foreign code
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const bool isOpen = runtime->openLanguageManager(request);
    if (!isOpen && guard && !PDFDeferredDeletion::isRetired(this))
    {
        showMessage(tr("The language manager is not available"));
    }
    return isOpen;
}

void PDFAppToolGUIOcrBatch::openResult()
{
    if (getOpenResultRefusal().isEmpty())
    {
        showResultDialog();
    }
}

void PDFAppToolGUIOcrBatch::openFileResult(int index)
{
    if (!m_job || index < 0 || index >= m_job->getFileCount())
    {
        return;
    }

    // The PDF of the file in a new tab, an export by its folder: the PDF written by the run first, then a PDF the run
    // kept (R13b-7: "Skip files…" or the answer Skip Them - the plan of the list of now knows which outputs existed),
    // then any written output, then any kept one
    const PDFOCRBatchFileRecord record = m_job->getFile(index);
    const bool isEnded = record.status == PDFOCRBatchFileStatus::Done || record.status == PDFOCRBatchFileStatus::Skipped;
    const PDFOCRBatchPlanFile* planFile = isEnded ? findPlanFile(index) : nullptr;
    QString output;
    bool isKept = false;
    for (const QString& written : record.writtenFiles)
    {
        if (PDFAppToolGUIOcrBatchHelper::isPdf(written))
        {
            output = written;
            break;
        }
    }
    if (output.isEmpty() && planFile && !planFile->documentFileName.isEmpty() && planFile->existingOutputs.contains(planFile->documentFileName))
    {
        output = planFile->documentFileName;
        isKept = true;
    }
    if (output.isEmpty() && !record.writtenFiles.isEmpty())
    {
        output = record.writtenFiles.front();
    }
    if (output.isEmpty() && planFile && !planFile->existingOutputs.isEmpty())
    {
        output = planFile->existingOutputs.front();
        isKept = true;
    }

    const QString name = PDFAppOcrBatchTexts::getFileName(record.fileName);
    if (output.isEmpty())
    {
        showMessage(tr("%1 has no output yet").arg(name));
        return;
    }
    if (isKept)
    {
        showMessage(tr("The outputs of %1 were kept").arg(name));
    }

    // The last call (it may open a tab)
    openOutput(PDFAppToolGUIOcrBatchHelper::isPdf(output) ? ResultTarget::Document : ResultTarget::Folder, output);
}

const PDFOCRBatchPlanFile* PDFAppToolGUIOcrBatch::findPlanFile(int index) const
{
    // The plan of the list of now (the last plan is kept after a run: its outputs that existed are the kept ones); at
    // the place of the index or by one walk over the files of the plan (bounded by PDFOCRBatchJob::MAXIMUM_FILES)
    if (!m_job || index < 0 || m_plan.listGeneration != m_job->getListGeneration())
    {
        return nullptr;
    }
    if (size_t(index) < m_plan.files.size() && m_plan.files[size_t(index)].fileIndex == index)
    {
        return &m_plan.files[size_t(index)];
    }
    for (const PDFOCRBatchPlanFile& file : m_plan.files)
    {
        if (file.fileIndex == index)
        {
            return &file;
        }
    }
    return nullptr;
}

void PDFAppToolGUIOcrBatch::notifySelectionChanged()
{
    notifyStateChanged();
}

bool PDFAppToolGUIOcrBatch::openOutput(ResultTarget target, const QString& path)
{
    if (path.isEmpty())
    {
        return false;
    }
    if (PDFAppToolGUIOcrBatchHelper::s_resultOpener)
    {
        return PDFAppToolGUIOcrBatchHelper::s_resultOpener(target, path);
    }

    const QFileInfo fileInfo(path);
    if (!fileInfo.isAbsolute())
    {
        return false;
    }

    switch (target)
    {
        case ResultTarget::Document:
        {
            if (!fileInfo.isFile())
            {
                showMessage(tr("%1 does not exist any more").arg(PDFAppOcrBatchTexts::getFileName(path)));
                return false;
            }

            // The entry of the window that opens a file in a new tab (the last call)
            QWidget* source = getDialogParent();
            return source && PDFAppDocumentActions::openFiles(source, QStringList() << fileInfo.absoluteFilePath());
        }

        case ResultTarget::Folder:
        {
            // A folder of another computer is never touched (the path alone decides); a folder that is gone is said
            // (R13b-7: "Show in Folder" never does nothing silently); the navigator of the tab checks the address
            const QString folder = fileInfo.absolutePath();
            PDFAppToolHost* host = getHost();
            PDFAppTab* tab = host ? host->getTab() : nullptr;
            if (PDFAppToolPathRules::isDeviceOrNetworkPath(folder))
            {
                showMessage(tr("The folder %1 is not a folder of this computer, so it is not opened").arg(PDFAppPlainText::isolate(QDir::toNativeSeparators(folder))));
                return false;
            }
            if (!QFileInfo(folder).isDir())
            {
                showMessage(tr("The folder %1 does not exist any more").arg(PDFAppPlainText::isolate(QDir::toNativeSeparators(folder))));
                return false;
            }
            if (!tab)
            {
                showMessage(tr("The folder cannot be opened"));
                return false;
            }
            Q_EMIT tab->externalUrlRequested(QUrl::fromLocalFile(folder));
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------------- the start

bool PDFAppToolGUIOcrBatch::confirmWithoutRun()
{
    // The batch is never a run of the shell (the core tool of the catalog does nothing): the plan of the job is
    // asked here and the batch starts when it comes. A second press while it is awaited does nothing.
    if (!m_job || m_job->isRunning() || m_isStartRequested || m_overwriteQuestion || !isConfirmEnabled())
    {
        return true;
    }

    // The start belongs to the list and the settings of this press (R13b-4)
    m_isStartRequested = true;
    m_startGeneration = m_job->getListGeneration();
    m_startSettings = m_settings;
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const bool isRequested = requestPlanNow();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return true;
    }
    if (!isRequested && m_isStartRequested)
    {
        // The job refused the plan (its reason is the message); nothing starts
        m_isStartRequested = false;
        showMessage(m_planRefusal.isEmpty() ? PDFAppOcrBatchTexts::getBlockedTitle() : m_planRefusal);
    }
    notifyStateChanged();
    return true;
}

void PDFAppToolGUIOcrBatch::continueStart(const PDFOCRBatchPlan& plan)
{
    if (!plan.outcome.isDone() || plan.block != PDFOCRBatchBlock::None)
    {
        // The callout says the block; a refusal without one says its reason
        showMessage(plan.block != PDFOCRBatchBlock::None ? PDFAppOcrBatchTexts::getBlockedStatus(plan.block) : plan.outcome.reason);
        notifyStateChanged();
        return;
    }

    // Frame convert-ocr-batch-overwrite: only when outputs exist and "Skip files whose outputs already exist" is off
    if (plan.filesWithExistingOutputs > 0 && !plan.settings.skipExisting)
    {
        askOverwrite(plan);
        notifyStateChanged();
        return;
    }
    startBatch(plan, PDFOCRBatchExisting::Keep);
}

void PDFAppToolGUIOcrBatch::askOverwrite(const PDFOCRBatchPlan& plan)
{
    QWidget* parent = getDialogParent();
    if (m_overwriteQuestion || !parent)
    {
        return;
    }

    // The names of the outputs (at most MAXIMUM_LISTED_FILES of the plan) and how many more exist: one walk over the
    // files of the plan, once per question
    qint64 outputCount = 0;
    for (const PDFOCRBatchPlanFile& file : plan.files)
    {
        outputCount += file.existingOutputs.size();
    }
    const int moreCount = int(std::clamp<qint64>(outputCount - plan.existingOutputNames.size(), 0, std::numeric_limits<int>::max()));

    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, PDFAppOcrBatchTexts::getOverwriteTitle(plan.filesWithExistingOutputs),
                                                                        PDFAppOcrBatchTexts::getOverwriteText(plan.existingOutputNames, moreCount),
                                                                        PDFAppToolGUIOcrBatchHelper::OVERWRITE_WIDTH, parent);
    dialog->setObjectName(QStringLiteral("ocrBatchOverwriteQuestion"));
    PDFAppMainWindow::prepareDialog(dialog, parent);

    // Cancel at the leading edge; Skip Them (Secondary) = Keep, Overwrite (Primary) = the existing outputs are
    // discarded (the choice Discard of the choice dialogs)
    dialog->addChoice(tr("Cancel"), PDFAppDocumentChoice::Cancel, false, true, QStringLiteral("ocrBatchOverwriteCancel"));
    QPushButton* skipButton = dialog->addChoice(tr("Skip Them"), PDFAppDocumentChoice::Keep, false, false, QStringLiteral("ocrBatchOverwriteSkip"));
    skipButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("skip")));
    QPushButton* overwriteButton = dialog->addChoice(tr("Overwrite"), PDFAppDocumentChoice::Discard, true, false, QStringLiteral("ocrBatchOverwrite"));
    overwriteButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("overwrite")));

    // A dialog of the window owned by this GUI: the end of the tab closes it unanswered
    PDFDeferredDeletion::setOwner(dialog, this);
    m_overwriteQuestion = dialog;
    m_questionPlan = plan;
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppToolGUIOcrBatch::onOverwriteAnswered);
}

void PDFAppToolGUIOcrBatch::onOverwriteAnswered(PDFAppDocumentChoice choice)
{
    const PDFOCRBatchPlan plan = m_questionPlan;
    m_questionPlan = PDFOCRBatchPlan();
    m_overwriteQuestion = nullptr;

    PDFOCRBatchExisting existing = PDFOCRBatchExisting::Keep;
    switch (choice)
    {
        case PDFAppDocumentChoice::Keep:
            existing = PDFOCRBatchExisting::Keep;
            break;

        case PDFAppDocumentChoice::Discard:
            existing = PDFOCRBatchExisting::Overwrite;
            break;

        default:
            // Cancel: nothing starts
            notifyStateChanged();
            return;
    }

    if (!isPlanCurrent(plan) || isRunning())
    {
        // The list or the settings changed under the question: a new plan and, for its outputs, the question again
        QPointer<PDFAppToolGUIOcrBatch> guard(this);
        m_isStartRequested = true;
        m_startGeneration = m_job ? m_job->getListGeneration() : 0;
        m_startSettings = m_settings;
        const bool isRequested = requestPlanNow();
        if (guard && !PDFDeferredDeletion::isRetired(this))
        {
            m_isStartRequested = m_isStartRequested && isRequested;
            notifyStateChanged();
        }
        return;
    }
    startBatch(plan, existing);
}

void PDFAppToolGUIOcrBatch::startBatch(const PDFOCRBatchPlan& plan, PDFOCRBatchExisting existing)
{
    if (!m_job)
    {
        return;
    }

    // The result of the previous batch goes before the start (a job may end an empty batch at once)
    m_hasSummary = false;
    m_isResultCurrent = false;
    m_summary = PDFOCRBatchSummary();
    m_skippedPath.clear();
    m_skippedMessage.clear();

    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    const PDFOCRPartOutcome outcome = m_job->start(plan, existing);
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_job)
    {
        return;
    }
    if (!outcome.isDone())
    {
        showMessage(outcome.reason);
        notifyStateChanged();
        return;
    }

    // The polling runs only while the job runs
    m_progress = m_job->getProgress();
    if (m_job->isRunning() && m_pollTimer)
    {
        m_pollTimer->start();
    }
    notifyStateChanged();
}

// ------------------------------------------------------------------------- the result dialog

void PDFAppToolGUIOcrBatch::showResultDialog()
{
    QWidget* parent = getDialogParent();
    if (m_resultDialog || !m_hasSummary || !parent)
    {
        return;
    }

    // Frame convert-ocr-batch-done: Open only for a PDF (opened in a tab), Show in Folder for any output
    const QString output = m_summary.firstWrittenFile;
    const bool isPdf = !output.isEmpty() && PDFAppToolGUIOcrBatchHelper::isPdf(output);
    PDFAppOcrBatchResultDialog* dialog = new PDFAppOcrBatchResultDialog(PDFAppOcrBatchTexts::getResultTitle(m_summary),
                                                                        PDFAppOcrBatchTexts::getResultText(m_summary, m_settings, m_skippedPath, m_skippedMessage),
                                                                        PDFAppOcrBatchTexts::getResultFacts(m_summary, m_summaryFileCount),
                                                                        isPdf ? PDFAppOcrBatchTexts::getOpenText(output) : QString(), !output.isEmpty(), parent);
    dialog->setBadge(PDFAppOcrBatchTexts::getResultBadge(m_summary));
    PDFAppMainWindow::prepareDialog(dialog, parent);
    PDFDeferredDeletion::setOwner(dialog, this);
    m_resultDialog = dialog;
    if (PDFAppDialogAnswer* answer = PDFAppDialogAnswer::show(dialog, this, &PDFAppToolGUIOcrBatch::onResultAnswered))
    {
        answer->setDeleteDialog(true);
    }
}

void PDFAppToolGUIOcrBatch::onResultAnswered(int code)
{
    m_resultDialog = nullptr;
    const QString output = m_summary.firstWrittenFile;
    switch (code)
    {
        case PDFAppOcrBatchResultDialog::CODE_OPEN:
            openOutput(ResultTarget::Document, output);
            return;

        case PDFAppOcrBatchResultDialog::CODE_SHOW_FOLDER:
            openOutput(ResultTarget::Folder, output);
            return;

        default:
            break;
    }
}

// ------------------------------------------------------------------------- closing the tab

bool PDFAppToolGUIOcrBatch::hasOwnTabCloseQuestion() const
{
    return true;
}

PDFAppLeaveResult PDFAppToolGUIOcrBatch::requestOwnTabClose(PDFAppLeaveFlow* flow)
{
    // Nothing runs: the list and the settings are no work to lose (the settings are stored)
    if (!m_job || !m_job->isRunning())
    {
        return PDFAppLeaveResult::Done;
    }
    QWidget* parent = getDialogParent();
    if (m_isCloseAfterStop && m_closeFlow)
    {
        // "Stop and Close" waits for the end of the job: a second close is refused and says why (R13b admissions)
        showMessage(tr("The batch is being stopped; the tab closes when it has stopped"));
        return PDFAppLeaveResult::Refused;
    }
    if (m_closeQuestion || m_closeFlow || !flow || !flow->isRunning() || !parent)
    {
        return PDFAppLeaveResult::Refused;
    }

    // Frame convert-ocr-batch-close: "Stop and Close" (Secondary, stop), "Continue" (Primary)
    PDFAppDocumentChoiceDialog* dialog = new PDFAppDocumentChoiceDialog(PDFThemeIcons::Badge::Warning, PDFAppOcrBatchTexts::getCloseTitle(),
                                                                        PDFAppOcrBatchTexts::getCloseText(), PDFAppToolGUIOcrBatchHelper::CLOSE_WIDTH, parent);
    dialog->setObjectName(QStringLiteral("ocrBatchCloseQuestion"));
    PDFAppMainWindow::prepareDialog(dialog, parent);
    QPushButton* stopButton = dialog->addChoice(tr("Stop and Close"), PDFAppDocumentChoice::Stop, false, false, QStringLiteral("ocrBatchStopAndClose"));
    stopButton->setIcon(PDFThemeIcons::getIcon(QStringLiteral("stop")));
    dialog->addChoice(tr("Continue"), PDFAppDocumentChoice::Keep, true, false, QStringLiteral("ocrBatchContinue"));

    // The question belongs to this GUI and to the flow (an assistant refuses a close while it is open); the answer
    // comes later to onCloseAnswered, the step is reported by finishCloseStep
    PDFDeferredDeletion::setOwner(dialog, this);
    m_closeQuestion = dialog;
    m_closeFlow = flow;
    flow->setQuestion(dialog);
    PDFAppDocumentChoiceDialog::ask(dialog, this, &PDFAppToolGUIOcrBatch::onCloseAnswered);
    return PDFAppLeaveResult::Pending;
}

void PDFAppToolGUIOcrBatch::onCloseAnswered(PDFAppDocumentChoice choice)
{
    m_closeQuestion = nullptr;
    if (choice != PDFAppDocumentChoice::Stop)
    {
        // Continue (also Esc and a question gone unanswered): the tab and the batch stay
        finishCloseStep(false);
        return;
    }

    // Stop and Close: the job stops; the tab closes when it has stopped (at once when the batch ended meanwhile)
    if (!m_job || !m_job->isRunning())
    {
        finishCloseStep(true);
        return;
    }

    m_isCloseAfterStop = true;
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    m_job->stop();
    if (!guard || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }
    if (!m_job || !m_job->isRunning())
    {
        // finished came inside of stop (it reported the step) or the job ended without it
        finishCloseStep(true);
        return;
    }
    m_progress = m_job->getProgress();
    notifyStateChanged();
}

void PDFAppToolGUIOcrBatch::finishCloseStep(bool isAccepted)
{
    QPointer<PDFAppLeaveFlow> flow = m_closeFlow;
    m_closeFlow = nullptr;
    m_isCloseAfterStop = false;

    // The waiter of the flow is the last call (it may close the tab)
    if (flow)
    {
        flow->finishStep(this, isAccepted ? PDFAppLeaveResult::Done : PDFAppLeaveResult::Refused);
    }
}

QDialog* PDFAppToolGUIOcrBatch::getOverwriteQuestion() const
{
    return m_overwriteQuestion.data();
}

QDialog* PDFAppToolGUIOcrBatch::getRunningCloseQuestion() const
{
    return m_closeQuestion.data();
}

PDFAppOcrBatchResultDialog* PDFAppToolGUIOcrBatch::getResultDialog() const
{
    return m_resultDialog.data();
}

PDFAppOcrBatchFileModel* PDFAppToolGUIOcrBatch::getFileModel() const
{
    return m_model.data();
}

PDFAppOcrBatchToolbar* PDFAppToolGUIOcrBatch::getToolbarPart() const
{
    return m_toolbarPart.data();
}

PDFAppOcrBatchOutputPanel* PDFAppToolGUIOcrBatch::getOutputPanel() const
{
    return m_outputPanel.data();
}

PDFAppOcrBatchFilesView* PDFAppToolGUIOcrBatch::getFilesView() const
{
    return m_filesView.data();
}

PDFAppOcrBatchRecognitionPanel* PDFAppToolGUIOcrBatch::getRecognitionPanel() const
{
    return m_recognitionPanel.data();
}

// ------------------------------------------------------------------------- the zones

QWidget* PDFAppToolGUIOcrBatch::createToolActions(QWidget* parent)
{
    ensureJob();
    PDFAppOcrBatchToolbar* toolbar = new PDFAppOcrBatchToolbar(this, parent);
    toolbar->setObjectName(QLatin1String(ZONE_TOOLBAR));
    m_toolbarPart = toolbar;
    m_toolbarZone = toolbar;
    return toolbar;
}

QWidget* PDFAppToolGUIOcrBatch::createLeftPanel(QWidget* parent)
{
    // The panel Output in the zone of the skeleton's name
    ensureJob();
    PDFAppOcrBatchOutputPanel* panel = new PDFAppOcrBatchOutputPanel(this, parent);
    panel->setObjectName(QLatin1String(ZONE_FILES));
    m_outputPanel = panel;
    m_filesZone = panel;
    return panel;
}

QWidget* PDFAppToolGUIOcrBatch::createRightPanel(QWidget* parent)
{
    ensureJob();
    PDFAppOcrBatchRecognitionPanel* panel = new PDFAppOcrBatchRecognitionPanel(this, parent);
    panel->setObjectName(QLatin1String(ZONE_PANEL));
    m_recognitionPanel = panel;
    m_panelZone = panel;
    return panel;
}

QWidget* PDFAppToolGUIOcrBatch::createCanvasPage(QWidget* parent)
{
    ensureJob();
    PDFAppOcrBatchFilesView* view = new PDFAppOcrBatchFilesView(this, parent);
    view->setObjectName(QLatin1String(ZONE_CANVAS));
    m_filesView = view;
    m_canvasZone = view;
    return view;
}

QWidget* PDFAppToolGUIOcrBatch::getDialogParent() const
{
    // The canvas area of the tab (the scrim of the dialogs of a tool), else the window of a zone
    PDFAppToolHost* host = getShell() ? getHost() : nullptr;
    if (QWidget* area = host ? host->getCanvasArea() : nullptr)
    {
        return area;
    }
    for (QWidget* zone : { m_canvasZone.data(), m_toolbarZone.data(), m_panelZone.data(), m_filesZone.data() })
    {
        if (zone)
        {
            return zone->window();
        }
    }
    return nullptr;
}

// ------------------------------------------------------------------------- the shell

QString PDFAppToolGUIOcrBatch::getConfirmText() const
{
    // Frames convert-ocr-batch*
    return tr("Start Batch");
}

QString PDFAppToolGUIOcrBatch::getConfirmIconName() const
{
    return QStringLiteral("play");
}

bool PDFAppToolGUIOcrBatch::isConfirmEnabled() const
{
    // Frames 125 - 133: disabled without a file, blocked, after a finished batch until a change, while the batch runs
    // and while its plan is awaited or its question is open; while a folder is read (R13b-6: its files would come after
    // the start; the status text says it)
    return m_job && m_job->getFileCount() > 0 && !m_job->isRunning() && !m_isStartRequested && !m_overwriteQuestion && !m_isFolderScanned &&
           getBlock() == PDFOCRBatchBlock::None && !isResultCurrent();
}

QString PDFAppToolGUIOcrBatch::getConfirmRefusalReason() const
{
    // The status bar says the same in a sentence (getStatusText)
    if (!m_job)
    {
        return BaseClass::getConfirmRefusalReason();
    }
    if (m_job->isRunning() || m_isStartRequested)
    {
        return PDFAppCommandReasons::operationRunning();
    }
    if (m_isFolderScanned)
    {
        return tr("The folder is being read");
    }
    if (m_job->getFileCount() <= 0)
    {
        return tr("Add a file first");
    }
    if (isResultCurrent())
    {
        return tr("The batch is finished");
    }
    switch (getBlock())
    {
        case PDFOCRBatchBlock::NoOutput:
            return tr("Choose what to write first");
        case PDFOCRBatchBlock::InvalidSuffix:
            return tr("Correct the suffix first");
        case PDFOCRBatchBlock::InvalidFolder:
            return tr("Choose the folder first");
        case PDFOCRBatchBlock::NoLanguage:
            return tr("Check a language first");
        case PDFOCRBatchBlock::EngineUnavailable:
            return tr("The OCR engine is not available");
        case PDFOCRBatchBlock::MissingModels:
            return tr("Install the language models first");
        default:
            break;
    }
    return BaseClass::getConfirmRefusalReason();
}

QString PDFAppToolGUIOcrBatch::getStatusText() const
{
    // Navrh.md 3.1, the rows "batch …"
    if (!m_job)
    {
        return getEmptyStatusText();
    }
    if (m_job->isRunning())
    {
        const int current = m_progress.currentFile;
        const QString name = current >= 0 && current < m_job->getFileCount() ? PDFAppOcrBatchTexts::getFileName(m_job->getFile(current).fileName) : QString();
        return PDFAppOcrBatchTexts::getRunningStatus(m_progress, name);
    }
    if (m_isFolderScanned)
    {
        // The reason of the disabled confirm button (the shell gives it no tooltip, owner 2026-12-19)
        return getFolderScanStatusText();
    }
    if (isResultCurrent())
    {
        return PDFAppOcrBatchTexts::getFinishedStatus(m_summary);
    }

    const int count = m_job->getFileCount();
    if (count <= 0)
    {
        return getEmptyStatusText();
    }
    const PDFOCRBatchBlock block = getBlock();
    if (block != PDFOCRBatchBlock::None)
    {
        return PDFAppOcrBatchTexts::getBlockedStatus(block);
    }
    return PDFAppOcrBatchTexts::getReadyStatus(count, m_job->getKnownPageCount(), m_settings);
}

QString PDFAppToolGUIOcrBatch::getOwnTabTitle() const
{
    return tr("Batch Recognize Text");
}

QString PDFAppToolGUIOcrBatch::getOwnTabIconName() const
{
    return QStringLiteral("ocr");
}

bool PDFAppToolGUIOcrBatch::isSingleOwnTab() const
{
    // One batch per window (see the class)
    return true;
}

bool PDFAppToolGUIOcrBatch::isUndoShown() const
{
    return false;
}

bool PDFAppToolGUIOcrBatch::isOwnRunActive() const
{
    return m_job && m_job->isRunning();
}

void PDFAppToolGUIOcrBatch::stopOwnRun()
{
    if (!m_job)
    {
        return;
    }

    // It returns at once; the end comes by finished
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    m_job->stop();
    if (!guard || PDFDeferredDeletion::isRetired(this) || !m_job)
    {
        return;
    }
    m_progress = m_job->getProgress();
    notifyStateChanged();
}

QString PDFAppToolGUIOcrBatch::getStopText() const
{
    return PDFAppOcrBatchTexts::getStopText(m_progress);
}

bool PDFAppToolGUIOcrBatch::isStopEnabled() const
{
    return !m_progress.isStopping;
}

void PDFAppToolGUIOcrBatch::retranslate()
{
    BaseClass::retranslate();
    if (m_model)
    {
        m_model->retranslate();
    }
}

void PDFAppToolGUIOcrBatch::showMessage(const QString& text)
{
    if (text.isEmpty())
    {
        return;
    }
    m_lastMessage = text;
    if (PDFAppToolHost* host = getShell() ? getHost() : nullptr)
    {
        host->showTransientMessage(text);
    }
}

void PDFAppToolGUIOcrBatch::updateAnnouncedWork()
{
    PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(m_canvasZone.data());
    if (!announcer || !announcer->isWorkWanted())
    {
        return;
    }

    PDFAppOcrAnnouncer::Work work;
    work.isRunning = m_job && m_job->isRunning();
    work.isStopping = m_progress.isStopping;
    work.done = PDFAppOcrBatchTexts::getProgressPercentage(m_progress);
    work.total = 100;
    work.name = tr("Batch");
    work.startText = m_progress.fileCount == 1 ? tr("The batch has started: %Ln file.", nullptr, m_progress.fileCount) : tr("The batch has started: %Ln files.", nullptr, m_progress.fileCount);
    work.stopText = m_progress.isStopping ? PDFAppOcrBatchTexts::getRunningStatus(m_progress, QString()) : QString();
    work.endText = m_hasSummary ? PDFAppOcrBatchTexts::getFinishedStatus(m_summary) : QString();
    announcer->updateWork(work);
}

void PDFAppToolGUIOcrBatch::notifyStateChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    updateAnnouncedWork();

    // The shell reads the confirm button and the status; the zones read the state (their slots only show it)
    QPointer<PDFAppToolGUIOcrBatch> guard(this);
    updateConfirmState();
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        updateStatusText();
    }
    if (guard && !PDFDeferredDeletion::isRetired(this))
    {
        Q_EMIT batchStateChanged();
    }
}

void PDFAppToolGUIOcrBatch::retire()
{
    BaseClass::retire();

    // Nothing waits: the job is given up at once (its file, its works, its lease) and tells nobody anything any more. A
    // stop() would let the run of the file end in the retired subtree.
    if (m_pollTimer)
    {
        m_pollTimer->stop();
    }
    m_pendingFolders.clear();
    if (m_job)
    {
        m_job->disconnect(this);

        // The last statement: the slots of the returned lease are foreign code
        m_job->abandon();
    }
}

}   // namespace pdf

#include "moc_pdfapptoolgui_ocrbatch.cpp"
