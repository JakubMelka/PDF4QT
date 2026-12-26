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

#ifndef PDFOCRRUNTIME_H
#define PDFOCRRUNTIME_H

#include "pdfglobal.h"
#include "pdfocrenvironment.h"
#include "pdfocrjobcontroller.h"
#include "pdfocrmodelmanager.h"

#include <QObject>
#include <QPointer>

#include <map>
#include <memory>
#include <vector>

class QNetworkAccessManager;
class QTimer;

namespace pdf
{

class PDFOCRRuntime;
class PDFOCRRuntimeLeaseLink;
class PDFOCRTaskRunner;

/// A LEASE OF A RECOGNITION HELD BY A WORK off the thread of the runtime (the preparation of a run:
/// the resolution of the models by PDFOCRModelManager::createResolveTask, the fingerprints still
/// missing). Made by PDFOCRRuntime::createRecognitionLease; the work CAPTURES the pointer, so the
/// lease lasts exactly as long as the captured data of the work - also of a work, which was
/// canceled and still runs after its owner is gone (PDFOCRTaskRunner destroys the captured data
/// in the worker when the work returns). While a lease lives, the model management is refused.
///
/// The destructor may run in any thread: it posts the release to the runtime (a queued call with
/// the runtime as the context object, under the mutex of the link, which the runtime clears in
/// shutdown); the count drops when the call runs in the thread of the runtime. After shutdown()
/// or the destruction of the runtime the release is dropped and nothing of the runtime is touched.
/// Not copyable; shared by std::shared_ptr (PDFOCRRecognitionLeasePointer).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRecognitionLease
{
public:
    ~PDFOCRRecognitionLease();

    PDFOCRRecognitionLease(const PDFOCRRecognitionLease&) = delete;
    PDFOCRRecognitionLease& operator=(const PDFOCRRecognitionLease&) = delete;

private:
    friend class PDFOCRRuntime;

    explicit PDFOCRRecognitionLease(std::shared_ptr<PDFOCRRuntimeLeaseLink> link);

    std::shared_ptr<PDFOCRRuntimeLeaseLink> m_link;
};

using PDFOCRRecognitionLeasePointer = std::shared_ptr<PDFOCRRecognitionLease>;

/// Why the runtime did not do what it was asked for (the text for the user is getRefusalText)
enum class PDFOCRRuntimeRefusal
{
    None,
    ShutDown,               ///< The application is closing: nothing starts any more
    NoEnvironment,          ///< A job needs the environment of a held revision
    StartFailed,            ///< The job controller refused the job
    RecognitionActive,      ///< Model management while a recognition is prepared or runs (W19, T4)
    NotBuiltYet,            ///< The function belongs to a later stage of the tool
    InvalidConfiguration,   ///< The configuration of the job or of one of its pages fails PDFOCRConfiguration::validate
    Busy,                   ///< Stage O5: a work of the language manager still runs (an import, a removal, Hide / Show); for a recognition: an import or a removal
    TooManyModels           ///< Stage O5: a request of the language manager names more than PDFOCRRuntime::MAXIMUM_MODELS_PER_REQUEST models
};

/// What opens the language manager. The dialog is built by stage O5 (application); the core only
/// knows that one exists.
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRLanguageManagerRequest
{
    QString engineId;                                   ///< Empty = the engine of the settings
    PDFOCRModelProfile profile = PDFOCRModelProfile::Fast;
    QStringList modelIds;                               ///< Models to show first (the missing ones of a callout); may be empty
    QPointer<QObject> requester;                        ///< Who asks (the application finds its window by it and closes the manager with it); may be null
};

class PDF4QTLIBCORESHARED_EXPORT PDFOCRLanguageManagerOpener
{
public:
    PDFOCRLanguageManagerOpener() = default;
    virtual ~PDFOCRLanguageManagerOpener();

    PDFOCRLanguageManagerOpener(const PDFOCRLanguageManagerOpener&) = delete;
    PDFOCRLanguageManagerOpener& operator=(const PDFOCRLanguageManagerOpener&) = delete;

    /// Opens the language manager (or activates the open one) without a nested event loop.
    /// \returns it is open now
    virtual bool openLanguageManager(const PDFOCRLanguageManagerRequest& request) = 0;
};

/// ONE JOB OF THE RECOGNITION in the runtime: the real PDFOCRJobController and the environment
/// of the revision its workers read. Created by PDFOCRRuntime::startJob and owned by the runtime
/// ALONE - never by the page of the tool: the controller joins its workers in its destructor,
/// which a retired page may not do in the GUI thread.
///
/// The one, who started the job, holds it by QPointer, connects its two signals with itself as the
/// context object and polls getProgress by a timer of its own. When it loses its interest (its
/// page is retired, a new revision came, the user closed the tool) it calls
/// PDFOCRRuntime::releaseJob: the job is stopped, emits nothing more and the runtime deletes it
/// from the event loop after its last worker has ended. An interested object, which is destroyed
/// without the call, releases the job the same way.
///
/// T6 (what happens with the signals the controller emits in its workers): the controller is not
/// changed - its signals stay for the old Editor and PdfTool. This class receives pageFinished and
/// jobFinished by QUEUED connections in the thread of the runtime (results: plain values, delivered
/// in the thread of the owner) and connects NOTHING to pageStateChanged, pageProgress and
/// jobProgress: the progress is the value getProgress (PDFOCRJobController::getProgress, one lock,
/// any thread), which the GUI reads by its timer. No slot of the new application ever runs in a
/// worker.
///
/// Thread: the thread of the runtime (GUI thread).
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRuntimeJob : public QObject
{
    Q_OBJECT

public:
    virtual ~PDFOCRRuntimeJob() override;

    /// The environment of the revision the job recognizes
    const PDFOCRRevisionEnvironmentPointer& getEnvironment() const { return m_environment; }

    /// The workers have not ended yet
    bool isRunning() const { return !m_isEnded; }

    /// The job was released: it is stopping (or has ended) and tells nobody anything any more
    bool isReleased() const { return m_isReleased; }

    /// The progress as values (see the class)
    PDFOCRJobController::Progress getProgress() const;

    /// A page of the job is queued or in work
    bool isPagePending(PDFInteger pageIndex) const;

    /// Asks the job to stop (JOB-05) and returns at once; pageFinished of the pages being finished
    /// and finished still come
    void stop();

Q_SIGNALS:
    /// A page has ended in any final state. Queued from the worker; never after releaseJob.
    void pageFinished(const pdf::PDFOCRPageResult& result);

    /// The last worker has ended: the last signal of the job, emitted last. The job is deleted
    /// from the event loop after it (a slot may read the job, it may not keep it).
    void finished(const pdf::PDFOCRJobSummary& summary);

private:
    friend class PDFOCRRuntime;

    explicit PDFOCRRuntimeJob(PDFOCRRuntime* runtime, PDFOCRRevisionEnvironmentPointer environment);

    void onControllerPageFinished(int generation, pdf::PDFOCRPageResult result);
    void onControllerJobFinished(int generation, pdf::PDFOCRJobSummary summary);

    QPointer<PDFOCRRuntime> m_runtime;
    PDFOCRRevisionEnvironmentPointer m_environment;
    std::unique_ptr<PDFOCRFontCacheGuard> m_fontCacheGuard; ///< The fonts of the environment are kept for the whole job; released after the controller
    PDFOCRJobController* m_controller = nullptr;    ///< A child; deleted first in the destructor (it joins its workers, which read the environment)
    QPointer<QObject> m_interested;
    bool m_hasInterested = false;                   ///< The job was started for an object (m_interested is null after its destruction)
    int m_generation = 0;
    bool m_isEnded = false;
    bool m_isReleased = false;
    bool m_isEmitting = false;                      ///< A signal of the job is being emitted (shutdown then never deletes it synchronously)
};

/// THE APPLICATION-WIDE RUNTIME OF THE RECOGNITION: one instance per application (owned by
/// PDFAppContext; a test creates its own). Widget free.
///
/// (a) The one PDFOCRModelManager. Its model list is refreshed OFF the thread of the runtime
///     (refreshModels: PDFOCRModelManager::createScanTask in a PDFOCRTaskRunner, applyScan in
///     this thread, then modelsRefreshed). Everybody reads the list through getModelManager (the
///     const queries of the manager are cheap: a copy under its lock). The bundled catalog is read
///     once, at the first refresh, in this thread (a resource of 270 KB, a few milliseconds).
/// (b) The count of the recognitions that are PREPARED OR RUN in all tabs, the batch and a run of
///     an assistant (getActiveRecognitionCount): every job of startJob counts from its start until
///     its last worker has ended; a WORK off the thread (the resolution of the models before a
///     job, the fingerprints still missing) holds a PDFOCRRecognitionLease it captures
///     (createRecognitionLease), which counts until the captured data of the work die - also
///     after its owner canceled it; an object, which waits for something without a work of its
///     own (the run without a review, the batch between their jobs), holds a lease of its own
///     (acquireRecognitionLease) until it releases it or is destroyed. While the count is not
///     zero, MODEL MANAGEMENT IS REFUSED (W19, T4): removeUserModel, setModelDirectories and -
///     from stage O5 - the import. A download is not refused: it only adds files, and a
///     resolution works on copies (PDFOCRModelManager::createResolveTask).
/// (c) The job controllers with the environment of each job (PDFOCRRuntimeJob): started and
///     released here, kept until the last worker of the job has ended, deleted from the event loop
///     then. shutdown() stops every job and JOINS its workers - the one wait of the tool, done by
///     PDFAppContext::close before the storage closes and before PDFExecutionPolicy::finalize (an
///     OCR worker rasterizes into QImage, which needs the application object).
/// (d) The one entry that opens the language manager (openLanguageManager): used by the language
///     panel and the callouts of the tool (O2), Settings (O5) and Manage… of the batch (O6). The
///     dialog registers itself by setLanguageManagerOpener (O5); without an opener the call
///     returns false and the caller hides its control.
///
/// It never asks the user, never blocks outside of shutdown() and the destructor, and no signal
/// is emitted from a destructor.
///
/// Thread: one thread (GUI). Budget: per job one controller with its pool (at most 64 workers by
/// the configuration) and one environment; the runtime itself keeps nothing per page.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRRuntime : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRRuntime(QObject* parent);
    virtual ~PDFOCRRuntime() override;

    // ------------------------------------------------------------------ (a) models

    /// The model manager (never null; lives as long as the runtime), for READING only: its
    /// directories and its models are changed through the entries of the runtime, which keep the
    /// gate of the recognition count (setModelDirectories, removeUserModel, downloadModels; stage
    /// O5 adds the import and the other changes of the language manager here)
    const PDFOCRModelManager* getModelManager() const { return m_modelManager; }

    /// Starts the download of the models (PDFOCRModelManager::download). Not refused while a
    /// recognition runs: a download only adds files. Nothing after shutdown().
    void downloadModels(const QStringList& modelIds);

    /// Starts a refresh of the model list off this thread; a refresh, which still runs, is
    /// superseded. Nothing after shutdown().
    void refreshModels();

    /// The list was filled by at least one refresh (before it the manager knows no model)
    bool isModelListReady() const { return m_isModelListReady; }
    bool isModelRefreshRunning() const;

    /// Sets the directories of the models (tests, a portable installation) and refreshes the list.
    /// \returns None, or RecognitionActive / ShutDown (nothing changed)
    PDFOCRRuntimeRefusal setModelDirectories(const QString& userDirectory, const QString& builtInDirectory);

    /// Model management is allowed now (no recognition is prepared or runs)
    bool isModelManagementAllowed() const { return !m_isShutDown && getActiveRecognitionCount() == 0; }

    /// Removes a downloaded or imported model (PDFOCRModelManager::removeUserModel). Refused with
    /// an error of the code InvalidConfiguration and the text of getRefusalText(RecognitionActive)
    /// while a recognition is prepared or runs. Stage O5 moves its file work off this thread.
    PDFOCRError removeUserModel(const QString& modelId);

    /// The text of a refusal for the user (empty for None)
    static QString getRefusalText(PDFOCRRuntimeRefusal refusal);

    // ------------------------------------------------------------------ (b) the count

    /// A recognition is being prepared, or runs outside of a job of the runtime, for the holder:
    /// the count grows by one per call. The holder releases it by the same number of calls; a
    /// destroyed holder releases all of its leases. Not for a work off the thread: a holder
    /// destroyed while its canceled work still runs would end the lease too early - a work
    /// captures createRecognitionLease instead.
    void acquireRecognitionLease(QObject* holder);
    void releaseRecognitionLease(QObject* holder);

    /// A lease for a work off the thread (see PDFOCRRecognitionLease): the count grows by one at
    /// once and drops after the last copy of the pointer is destroyed and the posted release has
    /// run. nullptr after shutdown().
    PDFOCRRecognitionLeasePointer createRecognitionLease();

    /// The leases (of holders and of works) and the jobs, whose workers have not ended
    int getActiveRecognitionCount() const;

    /// Why a recognition cannot start now (R13a-5, the other half of the gate of (b)): Busy while
    /// an import or a removal of models runs (isModelImportOrRemovalRunning), ShutDown after
    /// shutdown(), otherwise None. A Hide / Show does not refuse a run (it changes no model file).
    /// Every start of a run asks it in the thread of the runtime BEFORE its first lease or work -
    /// PDFOCRRun::start, PDFOCRHeadlessRun::start, PDFOCRBatchJob::start - and refuses with the
    /// sentence getRefusalText(refusal); then neither order of a run and of a removal can meet.
    PDFOCRRuntimeRefusal getRecognitionStartRefusal() const;

    // ------------------------------------------------------------------ (c) jobs

    /// Starts a job on the environment of a held revision. \p interested is the object the job
    /// works for (see PDFOCRRuntimeJob); may be null (the caller then must call releaseJob itself).
    /// The configuration of the description and every configuration of its pages must pass
    /// PDFOCRConfiguration::validate (the job controller does not check them): otherwise the job
    /// is refused with InvalidConfiguration and nothing starts.
    /// \returns the job (owned by the runtime), or nullptr with the refusal
    PDFOCRRuntimeJob* startJob(PDFOCRRevisionEnvironmentPointer environment,
                               PDFOCRJobDescription description,
                               QObject* interested,
                               PDFOCRRuntimeRefusal* refusal);

    /// The caller drops its interest in the job (see PDFOCRRuntimeJob); nullptr and a job, which
    /// was released already, are ignored. Returns at once.
    void releaseJob(PDFOCRRuntimeJob* job);

    /// Releases every job, which was started for \p interested and is not released yet (as
    /// releaseJob of each): for the retire hook of a tool, whose objects live on until the event
    /// loop deletes them. Returns at once, emits nothing. \returns the count of the released jobs
    int releaseJobsOf(const QObject* interested);

    /// The jobs the runtime holds (running, stopping or waiting for their deletion)
    int getJobCount() const { return int(m_jobs.size()); }

    // ------------------------------------------------------------------ (d) the language manager

    /// The opener of the language manager (not owned; nullptr removes it). Stage O5.
    void setLanguageManagerOpener(PDFOCRLanguageManagerOpener* opener) { m_languageManagerOpener = opener; }
    bool hasLanguageManager() const { return m_languageManagerOpener != nullptr; }

    /// Opens the language manager. \returns false without an opener, after shutdown() and when the
    /// opener could not open it
    bool openLanguageManager(const PDFOCRLanguageManagerRequest& request);

    // ------------------------------------------------------------------ (e) the work of the language manager
    //
    // THE CONTRACT OF STAGE O5 (K12; package LANG builds exactly this). The dialog of the
    // application (frames convert-ocr-languages*) reads the models through getModelManager and
    // PDFOCRModelView and CHANGES them only through the entries below - never through the manager.
    // Until LANG builds them, each entry that changes something answers NotBuiltYet.
    //
    // THE NETWORK. The QNetworkAccessManager of the downloads is the one of the model manager (made
    // at the first download, a child of the manager, so it dies with the runtime and no reply
    // outlives it); nothing else of the tool uses the network. A test supplies its own by
    // setNetworkAccessManager BEFORE the first download - a row of a test never reaches the
    // network: its manager answers every request from the memory of the test. What a download
    // obeys (the old manager does the first five - read by K12 in pdfocrmodelmanager.cpp,
    // startNextDownloads to installDownloadedModel; the two marked LANG are additions LANG makes
    // there):
    //  - only an entry of the catalog shipped with the application is downloaded, from its URL,
    //    which must be https (plain http only for a loopback address when a test allows it);
    //  - the bytes go to a temporary file of the user directory, never to the place of a model;
    //  - the file is installed only when its size AND its SHA-256 are those of the catalog and
    //    the engine opens it (the validator); the installation puts the new file beside the old
    //    one and swaps them by renames with the old one kept as a backup until it succeeded -
    //    "A failed download never touches a working older version";
    //  - a failed or canceled download removes its temporary file; what a process that died left
    //    behind is removed by the housekeeping of a later scan;
    //  - a bounded count of downloads runs at once, the others wait in a queue; a reply that
    //    brings more bytes than the size of the catalog is aborted while the bytes come;
    //  - LANG, THE BOUND OF THE BYTES for an entry of the catalog without a size: aborted past
    //    MAXIMUM_MODEL_BYTES (today such an entry has no bound);
    //  - LANG, REDIRECTS: at most MAXIMUM_DOWNLOAD_REDIRECTS, each to https (today: the policy
    //    NoLessSafeRedirectPolicy with the count of Qt).
    //
    // AN IMPORTED MODEL is a file nobody verified (frame -imported: "Its origin is not verified –
    // use it only if you trust its source."): it is copied into a folder of its own, offered as a
    // language of its own ("ces@import1"), never replaces a built-in or a downloaded model, and
    // is marked by PDFOCRModelOrigin::Imported with catalogVerified == false. Checked before
    // Tesseract opens it: it is a regular file with the suffix .traineddata, of at most
    // MAXIMUM_MODEL_BYTES, with a language code of the allowed characters. NOT checked, because it
    // cannot be: what the file contains - the engine parses it (a risk named in the report of the
    // stage; SECURITY_TODO.md).
    //
    // THE THREADS. The copy, the hash and the validation of an import and the file work of a
    // removal run OFF this thread (one PDFOCRTaskRunner of the runtime for both; one work at a
    // time - a second request is refused with Busy while one runs); their end is applied in this
    // thread and followed by ONE refresh of the list (refreshModels), so every languages list of
    // the application hears modelsRefreshed and reads the list again. THE ORDER (R13a-11): the end
    // of an import or a removal (modelImportFinished / modelRemovalFinished) is emitted AFTER the
    // modelsRefreshed of that refresh - a slot of the end finds the imported model in the list of
    // now. The end is kept pending in the runtime until the refresh has returned; a refresh that
    // fails or changes nothing still ends it (the end comes without a modelsRefreshed), and a
    // refresh superseded by a newer one hands it over to the newer one. Until the end is told the
    // work counts as running (isModelWorkRunning, Busy). shutdown() drops a pending end (it emits
    // nothing). The refresh after a finished
    // download is the same asynchronous refresh (the old manager's synchronous refresh() after a
    // download is replaced by it in the path of the runtime). modelStatesChanged is the coalesced
    // form of the manager's modelStateChanged and downloadProgress: emitted at most once per
    // STATE_SIGNAL_INTERVAL milliseconds however many chunks came (the manager emits one per
    // network chunk).
    //
    // A MODEL REMOVED WHILE A RUN USES IT cannot happen, by two gates of the one thread of the
    // runtime: a removal and an import are refused with RecognitionActive while a recognition is
    // prepared or runs (the count of (b)), and a run is refused with Busy while a removal or an
    // import runs (getRecognitionStartRefusal, asked by every start of a run before its lease); a
    // download is not refused (it only adds files, and a run works on a resolved runtime set with
    // its lease).

    static constexpr qint64 MAXIMUM_MODEL_BYTES = qint64(256) << 20;
    static constexpr int MAXIMUM_DOWNLOAD_REDIRECTS = 5;
    static constexpr int MAXIMUM_MODELS_PER_REQUEST = 512;
    static constexpr int STATE_SIGNAL_INTERVAL = 100;

    /// The network access manager of the downloads (not owned; must outlive the runtime or be
    /// removed by nullptr). For tests; see above.
    void setNetworkAccessManager(QNetworkAccessManager* manager);

    /// Cancels the downloads of the models (an empty list: all of them). Never refused by a
    /// recognition. \returns None, ShutDown or NotBuiltYet
    PDFOCRRuntimeRefusal cancelDownloads(const QStringList& modelIds);

    /// A download runs or waits (PDFOCRModelManager::isDownloading)
    bool isDownloading() const;

    /// "Downloading 2 models… 62 %": the downloads that run or wait, as values
    struct DownloadProgress
    {
        int models = 0;             ///< Running and waiting
        qint64 receivedBytes = 0;
        qint64 totalBytes = 0;      ///< By the catalog; 0 = not known
    };
    DownloadProgress getDownloadProgress() const;

    /// "Hide / Show": hides the models in the language lists of the tools or shows them again
    /// (PDFOCRModelManager::setModelHidden; the file of the state is written off this thread).
    /// At most MAXIMUM_MODELS_PER_REQUEST models: a longer request is refused with TooManyModels
    /// and changes nothing. \returns None, ShutDown, Busy or TooManyModels
    PDFOCRRuntimeRefusal setModelsHidden(const QStringList& modelIds, bool isHidden);

    /// "Import from File…": starts the import off this thread; modelImportFinished comes when it
    /// has ended. \returns None (started), RecognitionActive, ShutDown, Busy or NotBuiltYet
    PDFOCRRuntimeRefusal importModel(const QString& fileName, const QString& engineId, PDFOCRModelProfile profile);

    /// "Remove User Model": removes downloaded or imported models off this thread;
    /// modelRemovalFinished comes when it has ended. At most MAXIMUM_MODELS_PER_REQUEST models; a
    /// built-in model and an unknown identifier fail the whole request before anything is removed.
    /// \returns None (started), RecognitionActive, ShutDown, Busy or NotBuiltYet
    PDFOCRRuntimeRefusal removeUserModels(const QStringList& modelIds);

    /// A work of the language manager runs (an import, a removal or the state file of Hide / Show)
    /// or its end has not been told yet (see THE ORDER above)
    bool isModelWorkRunning() const;

    /// An import or a removal runs or its end has not been told yet: a recognition does not start
    /// (getRecognitionStartRefusal)
    bool isModelImportOrRemovalRunning() const;

    // ------------------------------------------------------------------ the end

    /// The end of the application: every job is stopped and its workers are JOINED (the wait can
    /// take as long as one page of the engine needs to notice the stop - Tesseract cannot be
    /// interrupted while it loads a model or detects the orientation), the running refresh is
    /// dropped, the leases are forgotten (a lease of a work, which still runs, posts nothing any
    /// more). The works of other runners are NOT joined: they hold only their own data (a
    /// resolution works on copies, never on the model manager) and PDFExecutionPolicy::finalize
    /// waits for the global pool at the very end. Afterwards nothing starts any more and no job
    /// tells anything. Emits nothing. Called once by the owner; the destructor calls it too. It may
    /// be called from a slot of a job (pageFinished, finished) or of activeRecognitionCountChanged:
    /// the job, whose signal runs, is joined like the others but deleted from the event loop (it is
    /// the sender).
    void shutdown();
    bool isShutDown() const { return m_isShutDown; }

Q_SIGNALS:
    /// A refresh started by refreshModels was applied (the list of the manager is new)
    void modelsRefreshed();

    /// getActiveRecognitionCount has changed
    void activeRecognitionCountChanged();

    /// Stage O5: the state or the download progress of a model changed (coalesced, see (e)); the
    /// list itself (which models exist) changes only with modelsRefreshed
    void modelStatesChanged();

    /// Stage O5: a download has ended (PDFOCRModelManager::downloadFinished, forwarded)
    void modelDownloadFinished(const QString& modelId, bool isSuccess, const QString& message);

    /// Stage O5: the import started by importModel has ended; \p modelId is the new model. Emitted
    /// after the modelsRefreshed of the refresh that follows the import (see THE ORDER in (e)): the
    /// list of the manager holds the model already.
    void modelImportFinished(const pdf::PDFOCRError& error, const QString& modelId);

    /// Stage O5: the removal started by removeUserModels has ended. Emitted after the
    /// modelsRefreshed of the refresh that follows it (see THE ORDER in (e)).
    void modelRemovalFinished(const pdf::PDFOCRError& error, int removedModels);

private:
    friend class PDFOCRRuntimeJob;
    friend class PDFOCRRecognitionLease;

    void onScanFinished(int generation);
    void onLeaseHolderDestroyed(QObject* holder);

    /// The posted release of a PDFOCRRecognitionLease
    void onRecognitionLeaseEnded();
    void onInterestedDestroyed(QObject* interested);

    /// The last worker of the job has ended (called by the job before its last signal)
    void onJobEnded(PDFOCRRuntimeJob* job);

    // Stage O5 (package LANG), part (e): the one work of the language manager off the thread and the
    // signals of the model manager (connected in the constructor, cut by shutdown)
    enum class ModelWork
    {
        None,
        Import,
        Removal,
        Hidden
    };

    void onModelWorkFinished(int generation);

    /// Tells the pending end of an import or a removal (after the refresh that followed it), last
    void finishPendingModelWork();

    void onManagerStateChanged();
    void onManagerRefreshRequested();
    void onManagerDownloadFinished(const QString& modelId, bool isSuccess, const QString& message);
    void onStateTimeout();

    PDFOCRTaskRunner* m_modelWorkRunner = nullptr;      ///< A child: the import, the removal, the state file of Hide / Show
    QTimer* m_stateTimer = nullptr;                     ///< A child: the coalescing of modelStatesChanged (single shot)
    ModelWork m_modelWork = ModelWork::None;            ///< The kind of the work of m_modelWorkRunner; stays until its end is told
    bool m_isModelWorkEndPending = false;               ///< The work has returned, its end waits for the refresh (THE ORDER of (e))
    PDFOCRError m_pendingModelWorkError;                ///< The end that waits: its error
    QString m_pendingModelWorkModelId;                  ///< ... the new model of an import
    int m_pendingModelWorkRemovedModels = 0;            ///< ... the models a removal removed

    PDFOCRModelManager* m_modelManager = nullptr;       ///< A child
    PDFOCRTaskRunner* m_scanRunner = nullptr;           ///< A child
    PDFOCRLanguageManagerOpener* m_languageManagerOpener = nullptr;
    std::vector<PDFOCRRuntimeJob*> m_jobs;              ///< Children, in the order of their start
    std::map<QObject*, int> m_leases;
    std::shared_ptr<PDFOCRRuntimeLeaseLink> m_leaseLink;    ///< Shared with the leases of the works; cleared by shutdown
    int m_workLeases = 0;                                   ///< Leases of works, whose release has not run yet
    bool m_isCatalogLoaded = false;
    bool m_isModelListReady = false;
    bool m_isShutDown = false;
};

}   // namespace pdf

#endif // PDFOCRRUNTIME_H
