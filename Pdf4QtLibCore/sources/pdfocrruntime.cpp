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

#include "pdfocrruntime.h"
#include "pdfocrtask.h"
#include "pdfthreadannotations.h"
#include "pdfutils.h"

#include <QMutex>
#include <QTimer>

#include <algorithm>
#include <any>
#include <utility>

namespace pdf
{

PDFOCRLanguageManagerOpener::~PDFOCRLanguageManagerOpener() = default;

/// Helpers of the runtime
class PDFOCRRuntimeHelper
{
public:
    PDFOCRRuntimeHelper() = delete;

    /// The configuration of the job and every configuration of its pages pass their bounds (the
    /// job controller itself does not check them). Bounded by the pages of the job.
    static bool isValidDescription(const PDFOCRJobDescription& description)
    {
        if (!description.configuration.validate().isEmpty())
        {
            return false;
        }

        return std::all_of(description.pages.cbegin(), description.pages.cend(), [](const PDFOCRPageTask& task) { return task.configuration.validate().isEmpty(); });
    }
};

/// What an import or a removal of part (e) returns from its work (plain values)
struct PDFOCRRuntimeModelWorkResult
{
    PDFOCRError error;
    QString modelId;        ///< The new model of an import
    int removedModels = 0;  ///< The models a removal has removed
};

// The bounds of part (e) live in the model manager, which applies them; the runtime declares the same values
static_assert(PDFOCRRuntime::MAXIMUM_MODEL_BYTES == PDFOCRModelManager::MAXIMUM_MODEL_BYTES, "The bound of a model file is one value");
static_assert(PDFOCRRuntime::MAXIMUM_DOWNLOAD_REDIRECTS == PDFOCRModelManager::MAXIMUM_DOWNLOAD_REDIRECTS, "The bound of the redirects is one value");

/// What the runtime and the leases of the works share: the runtime is reached only under the
/// mutex, and the runtime clears the pointer under the same mutex in shutdown, so a lease never
/// posts to a runtime, which is being destroyed
class PDFOCRRuntimeLeaseLink
{
public:
    QMutex mutex;
    PDFOCRRuntime* runtime = nullptr;   ///< Guarded by the mutex; nullptr = the runtime is shut down
};

// -------------------------------------------------------------------------
// PDFOCRRecognitionLease
// -------------------------------------------------------------------------

PDFOCRRecognitionLease::PDFOCRRecognitionLease(std::shared_ptr<PDFOCRRuntimeLeaseLink> link) :
    m_link(std::move(link))
{

}

PDFOCRRecognitionLease::~PDFOCRRecognitionLease()
{
    // Any thread: the release is a queued call into the thread of the runtime
    QMutexLocker lock(&m_link->mutex);
    if (PDFOCRRuntime* runtime = m_link->runtime)
    {
        // This thread (a worker of the pool as a rule) writes the functor into the posted event, the thread of
        // the runtime reads it when the event is delivered: the queue of posted events of Qt orders the two, which
        // the race detectors do not see. The functor carries only the pointer; what the slot touches belongs to
        // the thread of the runtime. The event is posted under the mutex, so before shutdown clears the pointer:
        // an event not delivered yet is removed with its receiver (~QObject), never called on a dead runtime.
        PDFThreadAnnotations::TransportScope transportScope;
        QMetaObject::invokeMethod(runtime, [runtime]() { runtime->onRecognitionLeaseEnded(); }, Qt::QueuedConnection);
    }
}

// -------------------------------------------------------------------------
// PDFOCRRuntimeJob
// -------------------------------------------------------------------------

PDFOCRRuntimeJob::PDFOCRRuntimeJob(PDFOCRRuntime* runtime, PDFOCRRevisionEnvironmentPointer environment) :
    QObject(runtime),
    m_runtime(runtime),
    m_environment(std::move(environment))
{
    m_fontCacheGuard = std::make_unique<PDFOCRFontCacheGuard>(m_environment.get());
    m_controller = new PDFOCRJobController(this);

    // The controller emits in its workers: the results come by queued calls into this thread
    // (the arguments are registered values). Its progress signals are not connected at all - the
    // progress is polled (getProgress).
    connect(m_controller, &PDFOCRJobController::pageFinished, this, &PDFOCRRuntimeJob::onControllerPageFinished, Qt::QueuedConnection);
    connect(m_controller, &PDFOCRJobController::jobFinished, this, &PDFOCRRuntimeJob::onControllerJobFinished, Qt::QueuedConnection);
}

PDFOCRRuntimeJob::~PDFOCRRuntimeJob()
{
    // The controller first: its destructor stops the job and joins its workers, which read the
    // environment (a member, destroyed after this body). After an ended job the join returns at
    // once; a job, which still runs, is deleted only by PDFOCRRuntime::shutdown.
    delete m_controller;
    m_controller = nullptr;

    // No worker reads the fonts any more: the cache may shrink
    m_fontCacheGuard.reset();
}

PDFOCRJobController::Progress PDFOCRRuntimeJob::getProgress() const
{
    // The controller is gone after a shutdown from a slot of this job (joined, see shutdown)
    return m_controller ? m_controller->getProgress() : PDFOCRJobController::Progress();
}

bool PDFOCRRuntimeJob::isPagePending(PDFInteger pageIndex) const
{
    return !m_isEnded && m_controller && m_controller->isPagePending(pageIndex);
}

void PDFOCRRuntimeJob::stop()
{
    if (!m_isEnded && m_controller)
    {
        m_controller->stop();
    }
}

void PDFOCRRuntimeJob::onControllerPageFinished(int generation, pdf::PDFOCRPageResult result)
{
    if (generation != m_generation || m_isReleased)
    {
        return;
    }

    // A slot may shut the runtime down: it joins the workers, but leaves this job, the sender,
    // to the event loop (m_isEmitting)
    m_isEmitting = true;
    QPointer<PDFOCRRuntimeJob> self(this);
    Q_EMIT pageFinished(result);
    if (self)
    {
        m_isEmitting = false;
    }
}

void PDFOCRRuntimeJob::onControllerJobFinished(int generation, pdf::PDFOCRJobSummary summary)
{
    if (generation != m_generation || m_isEnded)
    {
        return;
    }

    m_isEnded = true;

    // The runtime forgets the job, schedules its deletion and tells the new count; its slots may
    // run code of the application - also shut the runtime down, after which nothing is told
    QPointer<PDFOCRRuntimeJob> self(this);
    if (m_runtime)
    {
        m_runtime->onJobEnded(this);
    }

    if (self && !m_isReleased && !(m_runtime && m_runtime->isShutDown()))
    {
        m_isEmitting = true;
        Q_EMIT finished(summary);
        if (self)
        {
            m_isEmitting = false;
        }
    }
}

// -------------------------------------------------------------------------
// PDFOCRRuntime
// -------------------------------------------------------------------------

PDFOCRRuntime::PDFOCRRuntime(QObject* parent) :
    QObject(parent),
    m_leaseLink(std::make_shared<PDFOCRRuntimeLeaseLink>())
{
    m_leaseLink->runtime = this;
    m_modelManager = new PDFOCRModelManager(this);
    m_scanRunner = new PDFOCRTaskRunner(this);
    connect(m_scanRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRRuntime::onScanFinished);

    // Part (e): the work of the language manager and the signals of the model manager. The manager
    // emits in this thread (its verification posts its outcome back); its refresh after a download
    // becomes the asynchronous refresh of the runtime, its state signals are coalesced by the single
    // shot timer (a rate bound of the GUI, not a poll: the timer runs only after a change), and the
    // end of a download is forwarded from the event loop - a call of the dialog into the runtime
    // (cancelDownloads) never runs code of the application inside of it.
    m_modelWorkRunner = new PDFOCRTaskRunner(this);
    connect(m_modelWorkRunner, &PDFOCRTaskRunner::finished, this, &PDFOCRRuntime::onModelWorkFinished);
    m_stateTimer = new QTimer(this);
    m_stateTimer->setSingleShot(true);
    m_stateTimer->setInterval(STATE_SIGNAL_INTERVAL);
    connect(m_stateTimer, &QTimer::timeout, this, &PDFOCRRuntime::onStateTimeout);

    m_modelManager->setRefreshDeferred(true);
    connect(m_modelManager, &PDFOCRModelManager::refreshRequested, this, &PDFOCRRuntime::onManagerRefreshRequested);
    connect(m_modelManager, &PDFOCRModelManager::modelStateChanged, this, &PDFOCRRuntime::onManagerStateChanged);
    connect(m_modelManager, &PDFOCRModelManager::downloadProgress, this, &PDFOCRRuntime::onManagerStateChanged);
    connect(m_modelManager, &PDFOCRModelManager::downloadQueueChanged, this, &PDFOCRRuntime::onManagerStateChanged);
    connect(m_modelManager, &PDFOCRModelManager::downloadFinished, this, &PDFOCRRuntime::onManagerDownloadFinished, Qt::QueuedConnection);
}

PDFOCRRuntime::~PDFOCRRuntime()
{
    shutdown();
}

void PDFOCRRuntime::refreshModels()
{
    if (m_isShutDown)
    {
        return;
    }

    // The first scan brings the bundled catalog with it; the task touches only the file system
    PDFOCRModelManager::ScanTask task = m_modelManager->createScanTask(!m_isCatalogLoaded);
    m_scanRunner->start([task](PDFOCRTaskControl*) -> std::any { return std::any(task()); });
}

bool PDFOCRRuntime::isModelRefreshRunning() const
{
    return m_scanRunner->isRunning();
}

void PDFOCRRuntime::onScanFinished(int generation)
{
    Q_UNUSED(generation);

    if (m_isShutDown)
    {
        return;
    }

    const PDFOCRModelManager::ScanData* scan = m_scanRunner->getResultOf<PDFOCRModelManager::ScanData>();
    if (!scan)
    {
        // A failed scan changed nothing: the pending end of an import or a removal is told all the same
        finishPendingModelWork();
        return;
    }

    // applyScan emits modelsChanged of the manager: its slots may run code of the application.
    // The flags are set before, so a slot sees the list ready, and a slot, which changes the
    // directories (the list is not ready again), is not overwritten afterwards.
    const bool wasCatalogLoaded = m_isCatalogLoaded;
    const bool wasModelListReady = m_isModelListReady;
    m_isCatalogLoaded = true;
    m_isModelListReady = true;

    QPointer<PDFOCRRuntime> self(this);
    const bool isApplied = m_modelManager->applyScan(*scan);
    if (!self)
    {
        return;
    }

    if (!isApplied)
    {
        // A scan of other directories changed nothing (and emitted nothing); a pending end is told
        m_isCatalogLoaded = wasCatalogLoaded;
        m_isModelListReady = wasModelListReady;
        finishPendingModelWork();
        return;
    }

    // THE ORDER of (e): the list first, then the end of the import or the removal it carries - its
    // slots may run code of the application, which may shut the runtime down
    Q_EMIT modelsRefreshed();
    if (self)
    {
        finishPendingModelWork();
    }
}

void PDFOCRRuntime::finishPendingModelWork()
{
    if (!m_isModelWorkEndPending || m_isShutDown)
    {
        return;
    }

    // The state first: a slot of the end may start the next work at once
    const ModelWork work = m_modelWork;
    const PDFOCRError error = m_pendingModelWorkError;
    const QString modelId = m_pendingModelWorkModelId;
    const int removedModels = m_pendingModelWorkRemovedModels;
    m_isModelWorkEndPending = false;
    m_modelWork = ModelWork::None;
    m_pendingModelWorkError = PDFOCRError();
    m_pendingModelWorkModelId.clear();
    m_pendingModelWorkRemovedModels = 0;

    switch (work)
    {
        case ModelWork::Import:
            Q_EMIT modelImportFinished(error, modelId);
            break;

        case ModelWork::Removal:
            Q_EMIT modelRemovalFinished(error, removedModels);
            break;

        case ModelWork::None:
        case ModelWork::Hidden:
            // Hide / Show has no signal of its own: the list says it after the refresh. A state file,
            // which could not be written, leaves the list as it was (the refresh reads the old file).
            break;
    }
}

PDFOCRRuntimeRefusal PDFOCRRuntime::setModelDirectories(const QString& userDirectory, const QString& builtInDirectory)
{
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    if (getActiveRecognitionCount() != 0)
    {
        return PDFOCRRuntimeRefusal::RecognitionActive;
    }

    // A scan of the old directories is dropped (applyScan would refuse it anyway)
    m_scanRunner->cancel();
    m_modelManager->setUserDirectory(userDirectory);
    m_modelManager->setBuiltInDirectory(builtInDirectory);
    m_isModelListReady = false;
    refreshModels();
    return PDFOCRRuntimeRefusal::None;
}

PDFOCRError PDFOCRRuntime::removeUserModel(const QString& modelId)
{
    if (m_isShutDown)
    {
        return PDFOCRError::create(PDFOCRErrorCode::InvalidConfiguration, getRefusalText(PDFOCRRuntimeRefusal::ShutDown), PDFTranslationContext::tr("Model removal"));
    }

    if (getActiveRecognitionCount() != 0)
    {
        return PDFOCRError::create(PDFOCRErrorCode::InvalidConfiguration, getRefusalText(PDFOCRRuntimeRefusal::RecognitionActive), PDFTranslationContext::tr("Model removal"));
    }

    return m_modelManager->removeUserModel(modelId);
}

void PDFOCRRuntime::downloadModels(const QStringList& modelIds)
{
    // The bound of one request (part (e)); the manager queues them and runs a few at once
    if (!m_isShutDown)
    {
        m_modelManager->download(modelIds.mid(0, MAXIMUM_MODELS_PER_REQUEST));
    }
}

// ---- (e) the work of the language manager: stage O5, package LANG (the contract is the header)

void PDFOCRRuntime::setNetworkAccessManager(QNetworkAccessManager* manager)
{
    m_modelManager->setNetworkAccessManager(manager);
}

PDFOCRRuntimeRefusal PDFOCRRuntime::cancelDownloads(const QStringList& modelIds)
{
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    // The manager emits nothing of the application inside of the calls (its end of a download reaches
    // the runtime queued, its refresh is the asynchronous one); bounded by the request
    if (modelIds.isEmpty())
    {
        m_modelManager->cancelAllDownloads();
    }
    else
    {
        for (const QString& modelId : modelIds.mid(0, MAXIMUM_MODELS_PER_REQUEST))
        {
            m_modelManager->cancelDownload(modelId);
        }
    }
    return PDFOCRRuntimeRefusal::None;
}

bool PDFOCRRuntime::isDownloading() const
{
    return m_modelManager->isDownloading();
}

PDFOCRRuntime::DownloadProgress PDFOCRRuntime::getDownloadProgress() const
{
    const PDFOCRModelManager::DownloadTotals totals = m_modelManager->getDownloadTotals();
    DownloadProgress progress;
    progress.models = totals.models;
    progress.receivedBytes = totals.receivedBytes;
    progress.totalBytes = totals.totalBytes;
    return progress;
}

PDFOCRRuntimeRefusal PDFOCRRuntime::setModelsHidden(const QStringList& modelIds, bool isHidden)
{
    // Hiding changes no model file: not refused by a recognition (a run works on its resolved set)
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    if (isModelWorkRunning())
    {
        return PDFOCRRuntimeRefusal::Busy;
    }

    if (modelIds.size() > MAXIMUM_MODELS_PER_REQUEST)
    {
        // The dialog never asks for more (its button says why); nothing is changed
        return PDFOCRRuntimeRefusal::TooManyModels;
    }

    if (modelIds.isEmpty())
    {
        return PDFOCRRuntimeRefusal::None;
    }

    // The new list is made here, the state file is written off this thread; then one refresh
    PDFOCRModelManager::HiddenModelsTask task = m_modelManager->createHiddenModelsTask(modelIds, isHidden);
    m_modelWork = ModelWork::Hidden;
    m_modelWorkRunner->start([task](PDFOCRTaskControl*) -> std::any { return std::any(task()); });
    return PDFOCRRuntimeRefusal::None;
}

PDFOCRRuntimeRefusal PDFOCRRuntime::importModel(const QString& fileName, const QString& engineId, PDFOCRModelProfile profile)
{
    // The order of the refusals is the contract: the end of the application, then the gate of the
    // recognition count (W19, T4), then the work itself
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    if (getActiveRecognitionCount() != 0)
    {
        return PDFOCRRuntimeRefusal::RecognitionActive;
    }

    if (isModelWorkRunning())
    {
        return PDFOCRRuntimeRefusal::Busy;
    }

    // The task copies what it needs here (it never touches the manager); the checks of the file, its
    // bound, the validation by the engine, the copy and the hash run off this thread. The managed
    // models are those of Tesseract (an empty engine = Tesseract, as the scans of the manager read).
    const QString engine = engineId.isEmpty() ? QStringLiteral("tesseract") : engineId;
    PDFOCRModelManager::ImportTask task = m_modelManager->createImportTask(fileName, engine, profile);
    m_modelWork = ModelWork::Import;
    m_modelWorkRunner->start([task](PDFOCRTaskControl*) -> std::any
    {
        PDFOCRRuntimeModelWorkResult result;
        result.error = task(&result.modelId);
        return std::any(result);
    });
    return PDFOCRRuntimeRefusal::None;
}

PDFOCRRuntimeRefusal PDFOCRRuntime::removeUserModels(const QStringList& modelIds)
{
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    if (getActiveRecognitionCount() != 0)
    {
        return PDFOCRRuntimeRefusal::RecognitionActive;
    }

    if (isModelWorkRunning())
    {
        return PDFOCRRuntimeRefusal::Busy;
    }

    // The whole request is checked by the task before anything is removed (more than
    // MAXIMUM_MODELS_PER_REQUEST, a built-in model, an unknown identifier); its end is
    // modelRemovalFinished
    PDFOCRModelManager::RemovalTask task = m_modelManager->createRemovalTask(modelIds, MAXIMUM_MODELS_PER_REQUEST);
    m_modelWork = ModelWork::Removal;
    m_modelWorkRunner->start([task](PDFOCRTaskControl*) -> std::any
    {
        const PDFOCRModelManager::RemovalData data = task();
        PDFOCRRuntimeModelWorkResult result;
        result.error = data.error;
        result.removedModels = data.removedModels;
        return std::any(result);
    });
    return PDFOCRRuntimeRefusal::None;
}

bool PDFOCRRuntime::isModelWorkRunning() const
{
    return m_modelWorkRunner->isRunning() || m_isModelWorkEndPending;
}

bool PDFOCRRuntime::isModelImportOrRemovalRunning() const
{
    return (m_modelWork == ModelWork::Import || m_modelWork == ModelWork::Removal) && isModelWorkRunning();
}

PDFOCRRuntimeRefusal PDFOCRRuntime::getRecognitionStartRefusal() const
{
    if (m_isShutDown)
    {
        return PDFOCRRuntimeRefusal::ShutDown;
    }

    return isModelImportOrRemovalRunning() ? PDFOCRRuntimeRefusal::Busy : PDFOCRRuntimeRefusal::None;
}

void PDFOCRRuntime::onModelWorkFinished(int generation)
{
    Q_UNUSED(generation);

    const ModelWork work = m_modelWork;
    if (m_isShutDown)
    {
        m_modelWork = ModelWork::None;
        return;
    }

    // The result as values (a work, which threw, has none: its reason is the error)
    PDFOCRRuntimeModelWorkResult result;
    if (work == ModelWork::Hidden)
    {
        if (const PDFOCRError* error = m_modelWorkRunner->getResultOf<PDFOCRError>())
        {
            result.error = *error;
        }
    }
    else if (const PDFOCRRuntimeModelWorkResult* workResult = m_modelWorkRunner->getResultOf<PDFOCRRuntimeModelWorkResult>())
    {
        result = *workResult;
    }
    else
    {
        result.error = PDFOCRError::create(PDFOCRErrorCode::WriteFailed, m_modelWorkRunner->getErrorText(), PDFTranslationContext::tr("Model management"));
    }

    // ONE refresh of the list (every languages list hears modelsRefreshed); the end waits for it and
    // is told by onScanFinished after modelsRefreshed (THE ORDER of (e)). Nothing is emitted here.
    m_isModelWorkEndPending = true;
    m_pendingModelWorkError = result.error;
    m_pendingModelWorkModelId = result.modelId;
    m_pendingModelWorkRemovedModels = result.removedModels;
    refreshModels();
}

void PDFOCRRuntime::onManagerStateChanged()
{
    // At most one modelStatesChanged per STATE_SIGNAL_INTERVAL, however many chunks of the network came
    if (!m_isShutDown && !m_stateTimer->isActive())
    {
        m_stateTimer->start();
    }
}

void PDFOCRRuntime::onStateTimeout()
{
    if (!m_isShutDown)
    {
        Q_EMIT modelStatesChanged();
    }
}

void PDFOCRRuntime::onManagerRefreshRequested()
{
    // The refresh after a finished or canceled download, off this thread (the synchronous refresh of
    // the old manager is not used by the runtime)
    refreshModels();
}

void PDFOCRRuntime::onManagerDownloadFinished(const QString& modelId, bool isSuccess, const QString& message)
{
    // Queued from the manager: the state of the model changed too (coalesced), the list follows by the
    // refresh the manager requested
    if (!m_isShutDown)
    {
        onManagerStateChanged();
        Q_EMIT modelDownloadFinished(modelId, isSuccess, message);
    }
}

QString PDFOCRRuntime::getRefusalText(PDFOCRRuntimeRefusal refusal)
{
    switch (refusal)
    {
        case PDFOCRRuntimeRefusal::None:
            return QString();

        case PDFOCRRuntimeRefusal::ShutDown:
            return PDFTranslationContext::tr("The application is closing.");

        case PDFOCRRuntimeRefusal::NoEnvironment:
            return PDFTranslationContext::tr("The recognition has no document to work on.");

        case PDFOCRRuntimeRefusal::StartFailed:
            return PDFTranslationContext::tr("Recognition cannot be started.");

        case PDFOCRRuntimeRefusal::RecognitionActive:
            return PDFTranslationContext::tr("A recognition is being prepared or is running. The language models can be changed after it finishes.");

        case PDFOCRRuntimeRefusal::NotBuiltYet:
            return PDFTranslationContext::tr("This function is not available yet.");

        case PDFOCRRuntimeRefusal::InvalidConfiguration:
            return PDFTranslationContext::tr("The settings of the recognition are not valid.");

        case PDFOCRRuntimeRefusal::Busy:
            // True for each work of the language manager: an import, a removal and Hide / Show (R13b-8),
            // and for a recognition refused by an import or a removal (R13a-5)
            return PDFTranslationContext::tr("Language models are being changed. Try it again after it finishes.");

        case PDFOCRRuntimeRefusal::TooManyModels:
            return PDFTranslationContext::tr("At most %1 language models can be changed at once.").arg(MAXIMUM_MODELS_PER_REQUEST);
    }

    return QString();
}

void PDFOCRRuntime::acquireRecognitionLease(QObject* holder)
{
    if (!holder || m_isShutDown)
    {
        return;
    }

    auto it = m_leases.find(holder);
    if (it == m_leases.end())
    {
        // The slot only forgets the pointer
        connect(holder, &QObject::destroyed, this, &PDFOCRRuntime::onLeaseHolderDestroyed);
        m_leases.emplace(holder, 1);
    }
    else
    {
        ++it->second;
    }

    Q_EMIT activeRecognitionCountChanged();
}

void PDFOCRRuntime::releaseRecognitionLease(QObject* holder)
{
    auto it = m_leases.find(holder);
    if (it == m_leases.end())
    {
        return;
    }

    if (--it->second <= 0)
    {
        m_leases.erase(it);
        disconnect(holder, &QObject::destroyed, this, &PDFOCRRuntime::onLeaseHolderDestroyed);
    }

    Q_EMIT activeRecognitionCountChanged();
}

void PDFOCRRuntime::onLeaseHolderDestroyed(QObject* holder)
{
    if (m_leases.erase(holder) > 0)
    {
        Q_EMIT activeRecognitionCountChanged();
    }
}

PDFOCRRecognitionLeasePointer PDFOCRRuntime::createRecognitionLease()
{
    if (m_isShutDown)
    {
        return nullptr;
    }

    PDFOCRRecognitionLeasePointer lease(new PDFOCRRecognitionLease(m_leaseLink));
    ++m_workLeases;
    Q_EMIT activeRecognitionCountChanged();
    return lease;
}

void PDFOCRRuntime::onRecognitionLeaseEnded()
{
    if (m_isShutDown || m_workLeases <= 0)
    {
        return;
    }

    --m_workLeases;
    Q_EMIT activeRecognitionCountChanged();
}

int PDFOCRRuntime::getActiveRecognitionCount() const
{
    int count = int(m_jobs.size()) + m_workLeases;
    for (const auto& lease : m_leases)
    {
        count += lease.second;
    }
    return count;
}

PDFOCRRuntimeJob* PDFOCRRuntime::startJob(PDFOCRRevisionEnvironmentPointer environment,
                                          PDFOCRJobDescription description,
                                          QObject* interested,
                                          PDFOCRRuntimeRefusal* refusal)
{
    PDFOCRRuntimeRefusal reason = PDFOCRRuntimeRefusal::None;
    if (m_isShutDown)
    {
        reason = PDFOCRRuntimeRefusal::ShutDown;
    }
    else if (!environment)
    {
        reason = PDFOCRRuntimeRefusal::NoEnvironment;
    }
    else if (!PDFOCRRuntimeHelper::isValidDescription(description))
    {
        reason = PDFOCRRuntimeRefusal::InvalidConfiguration;
    }

    PDFOCRRuntimeJob* job = nullptr;
    if (reason == PDFOCRRuntimeRefusal::None)
    {
        job = new PDFOCRRuntimeJob(this, environment);
        environment->applyTo(job->m_controller);

        int generation = 0;
        if (job->m_controller->start(std::move(description), &generation))
        {
            job->m_generation = generation;
            job->m_interested = interested;
            job->m_hasInterested = interested != nullptr;
        }
        else
        {
            // No worker was started and nobody has seen the job
            delete job;
            job = nullptr;
            reason = PDFOCRRuntimeRefusal::StartFailed;
        }
    }

    if (refusal)
    {
        *refusal = reason;
    }

    if (!job)
    {
        return nullptr;
    }

    if (interested)
    {
        // The slot only forgets the pointer and stops the jobs of the object
        connect(interested, &QObject::destroyed, this, &PDFOCRRuntime::onInterestedDestroyed, Qt::UniqueConnection);
    }
    m_jobs.push_back(job);

    // A slot may shut the runtime down: the job is then gone
    QPointer<PDFOCRRuntimeJob> guard(job);
    Q_EMIT activeRecognitionCountChanged();
    return guard.data();
}

void PDFOCRRuntime::releaseJob(PDFOCRRuntimeJob* job)
{
    // The membership first: the pointer may be of a job deleted long ago
    if (!job || std::find(m_jobs.begin(), m_jobs.end(), job) == m_jobs.end() || job->m_isReleased)
    {
        return;
    }

    job->m_isReleased = true;
    job->stop();
}

int PDFOCRRuntime::releaseJobsOf(const QObject* interested)
{
    int count = 0;
    if (!interested)
    {
        return count;
    }

    // Bounded by the jobs of the runtime (one per run)
    for (PDFOCRRuntimeJob* job : m_jobs)
    {
        if (!job->m_isReleased && job->m_interested.data() == interested)
        {
            job->m_isReleased = true;
            job->stop();
            ++count;
        }
    }
    return count;
}

void PDFOCRRuntime::onInterestedDestroyed(QObject* interested)
{
    // The QPointer of the job is null already; a released job has nobody to compare with. So every
    // job without a living interested object, which was started for one, is released.
    Q_UNUSED(interested);
    for (PDFOCRRuntimeJob* job : m_jobs)
    {
        if (!job->m_isReleased && job->m_hasInterested && !job->m_interested)
        {
            job->m_isReleased = true;
            job->stop();
        }
    }
}

void PDFOCRRuntime::onJobEnded(PDFOCRRuntimeJob* job)
{
    auto it = std::find(m_jobs.begin(), m_jobs.end(), job);
    if (it == m_jobs.end())
    {
        return;
    }

    m_jobs.erase(it);

    // The last worker has emitted its last signal: the controller and the environment go from
    // the event loop (the join of the controller's destructor returns at once)
    job->deleteLater();

    Q_EMIT activeRecognitionCountChanged();
}

bool PDFOCRRuntime::openLanguageManager(const PDFOCRLanguageManagerRequest& request)
{
    if (m_isShutDown || !m_languageManagerOpener)
    {
        return false;
    }

    return m_languageManagerOpener->openLanguageManager(request);
}

void PDFOCRRuntime::shutdown()
{
    if (m_isShutDown)
    {
        return;
    }
    m_isShutDown = true;

    m_scanRunner->cancel();
    m_languageManagerOpener = nullptr;
    m_leases.clear();

    // Part (e): nothing of the model manager reaches the runtime any more (the shutdown emits nothing);
    // the downloads are aborted (their temporary files removed), a verification, which runs, ends in
    // the destructor of the manager; the work of an import or a removal holds only copies and ends by
    // itself, its result is dropped
    m_stateTimer->stop();
    m_modelWorkRunner->cancel();
    m_modelWork = ModelWork::None;
    m_isModelWorkEndPending = false;
    disconnect(m_modelManager, nullptr, this, nullptr);
    m_modelManager->cancelAllDownloads();

    // A lease of a work, which still runs, posts nothing any more (its release is dropped)
    {
        QMutexLocker lock(&m_leaseLink->mutex);
        m_leaseLink->runtime = nullptr;
    }
    m_workLeases = 0;

    // Every job is asked to stop first, so the waits of the joins overlap
    std::vector<PDFOCRRuntimeJob*> jobs = std::move(m_jobs);
    m_jobs.clear();
    for (PDFOCRRuntimeJob* job : jobs)
    {
        job->m_isReleased = true;
        job->stop();
    }

    // The join: the destructor of each job deletes its controller, which waits for its workers.
    // The queued results of the deleted jobs are discarded with them. A job, from whose signal
    // this shutdown was called, is the sender of the running emission: only its controller is
    // deleted (the join) and the job goes from the event loop.
    for (PDFOCRRuntimeJob* job : jobs)
    {
        if (job->m_isEmitting)
        {
            job->m_isEnded = true;
            delete job->m_controller;
            job->m_controller = nullptr;
            job->m_fontCacheGuard.reset();
            job->deleteLater();
        }
        else
        {
            delete job;
        }
    }
}

}   // namespace pdf

#include "moc_pdfocrruntime.cpp"
