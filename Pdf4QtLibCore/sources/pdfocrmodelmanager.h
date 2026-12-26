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

#ifndef PDFOCRMODELMANAGER_H
#define PDFOCRMODELMANAGER_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrengine.h"
#include "pdfocrconfiguration.h"

#include <QObject>
#include <QMutex>
#include <QThreadPool>
#include <QJsonObject>

#include <map>
#include <memory>
#include <functional>

class QFile;
class QUrl;
class QLockFile;
class QNetworkReply;
class QNetworkAccessManager;

namespace pdf
{

/// Entry of the model catalog (LANG-09)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCatalogEntry
{
    QString id;
    QString engineId;
    QString language;
    QString name;
    PDFOCRModelProfile profile = PDFOCRModelProfile::Fast;
    QString family;
    QString version;
    QString url;
    QString fileName;
    qint64 size = 0;
    QString sha256;
    QString license;
    QStringList dependencies;

    bool isOrientationData() const { return language == QStringLiteral("osd"); }
};

/// Model catalog shipped with the application (LANG-09, LANG-11)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRCatalog
{
    int version = 0;
    QString engineId;
    QString generated;
    QString compatibility;
    std::map<QString, QString> sourceRepositories;
    std::map<QString, QString> sourceCommits;
    std::vector<PDFOCRCatalogEntry> entries;

    bool isValid() const { return version > 0 && !entries.empty(); }
    const PDFOCRCatalogEntry* find(const QString& id) const;

    static PDFOCRCatalog fromJson(const QJsonObject& object);
    static PDFOCRCatalog fromBytes(const QByteArray& data, QString* errorMessage);

    /// Returns identifier of the model set of the profile (derived from the commit)
    QString getSetId(PDFOCRModelProfile profile) const;
};

/// State of the model (LANG-08)
enum class PDFOCRModelState
{
    BuiltIn,
    Installed,
    Available,
    UpdateAvailable,
    Downloading,
    Verifying,
    Error,
    Incompatible
};

/// Origin of the model
enum class PDFOCRModelOrigin
{
    None,
    BuiltIn,
    Downloaded,
    Imported
};

/// Information about the model (LANG-08)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRModelInfo
{
    /// Model identifier (e.g. "tesseract/fast/ces" or "tesseract/custom/<import>/ces")
    QString id;
    QString engineId;

    /// Language code usable in the configuration (e.g. "ces" or "ces@<import>")
    QString language;
    QString name;
    PDFOCRModelProfile profile = PDFOCRModelProfile::Fast;
    QString family;
    PDFOCRModelOrigin origin = PDFOCRModelOrigin::None;
    PDFOCRModelState state = PDFOCRModelState::Available;
    QString version;
    QString installedVersion;
    qint64 size = 0;
    QString path;
    QString sha256;

    /// Checksum of the installed file (can differ from the catalog, when an update is available)
    QString installedSha256;
    QString license;
    bool isHidden = false;
    bool catalogVerified = false;
    QString errorMessage;
    int downloadProgress = 0;

    bool isOrientationData() const { return family == QStringLiteral("osd") || language == QStringLiteral("osd"); }
    bool isUsable() const { return state == PDFOCRModelState::BuiltIn || state == PDFOCRModelState::Installed || state == PDFOCRModelState::UpdateAvailable; }

    /// Returns translated name of the state
    static QString getStateName(PDFOCRModelState state);

    /// Returns translated name of the origin
    static QString getOriginName(PDFOCRModelOrigin origin);
};

/// Manager of the OCR language models (chapter 7.2 and 7.3 of the OCR
/// specification). Built-in models are located in the distribution data
/// directory, user models in the application data directory next to the
/// certificate directory. The manager builds unified runtime sets for the
/// engine, downloads and verifies models from the catalog and imports
/// local model files.
///
/// THE NEW APPLICATION (stage O5, K12): its language manager never calls a function of this class
/// that changes something - it goes through PDFOCRRuntime, part (e) (pdfocrruntime.h), which keeps
/// the gate of the running recognitions, moves the file work of an import and of a removal off the
/// GUI thread and coalesces the signals of a download. What the package LANG adds HERE, as
/// additions that leave the old Editor and PdfTool as they are: the bound of the downloaded bytes
/// for an entry of the catalog without a size and the bound of the redirects (both in the request
/// and the progress of a download), and - where the runtime needs it - the two-step form of a
/// removal as createImportTask is for an import. Read through the const queries only.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRModelManager : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRModelManager(QObject* parent);
    virtual ~PDFOCRModelManager() override;

    /// Returns the application data root (same as used for the certificates of
    /// the editor). The root is shared by all PDF4QT applications - the editor and
    /// the command line tool see the same downloaded models - so for the applications
    /// of PDF4QT (organization "MelkaJ") the application name in the standard data
    /// location is replaced by the name of the editor.
    static QString getApplicationDataRoot();

    /// Returns the OCR data directory of the user (<AppDataLocation>/ocr). The directory
    /// can be changed by the environment variable PDF4QT_OCR_USER_DIRECTORY (for example,
    /// a test of a dialog, which creates its own manager, keeps the data in a temporary
    /// directory).
    static QString getDefaultUserDirectory();

    /// Returns the default built-in data directory (distribution data)
    static QString getDefaultBuiltInDirectory();

    void setUserDirectory(const QString& directory);
    QString getUserDirectory() const { return m_userDirectory; }

    void setBuiltInDirectory(const QString& directory);
    QString getBuiltInDirectory() const { return m_builtInDirectory; }

    /// Loads the catalog bundled with the application
    void loadBundledCatalog();

    void setCatalog(PDFOCRCatalog catalog);
    const PDFOCRCatalog& getCatalog() const { return m_catalog; }

    /// Rescans the directories and updates the model list
    void refresh();

    class ScanData;

    /// The refresh in two steps for a caller, whose thread must not do the file system work (the
    /// new application: PDFOCRRuntime). createScanTask is called in the thread of the manager and
    /// copies what the scan needs (the two directories, the catalog, whether the housekeeping is
    /// due); the task runs in ANY thread, touches only the file system and never the manager, and
    /// returns plain data; applyScan is called in the thread of the manager and does what refresh
    /// does after its scan (the model list, modelsChanged). refresh() is exactly
    /// applyScan(createScanTask()()). The rule of resolveModelSet holds for the task too: the
    /// directories of the manager must not be changed while it runs - applyScan refuses the data
    /// of other directories than those of now (\returns false, nothing changes). Bounds: the task
    /// lists the model folders once (no recursion below the fixed layout of the folders).
    /// \p withBundledCatalog: the task also reads the catalog bundled with the application (as
    /// loadBundledCatalog, but off the thread of the manager) and scans with it; applyScan then
    /// makes it the catalog of the manager. A caller of the default (false) has set the catalog
    /// before.
    using ScanTask = std::function<ScanData()>;
    ScanTask createScanTask(bool withBundledCatalog = false);
    bool applyScan(const ScanData& scan);

    /// The catalog bundled with the application (a resource; any thread). Invalid, when the
    /// resource cannot be read.
    static PDFOCRCatalog readBundledCatalog();

    /// Returns all models
    std::vector<PDFOCRModelInfo> getModels() const;

    /// Returns model by identifier
    std::optional<PDFOCRModelInfo> getModel(const QString& id) const;

    /// Returns usable (built-in or installed) language models of the engine and profile,
    /// without orientation data. Hidden models are excluded, if requested.
    std::vector<PDFOCRModelInfo> getUsableLanguageModels(const QString& engineId, PDFOCRModelProfile profile, bool includeHidden) const;

    /// Returns true, if language model is usable in the profile
    bool isLanguageUsable(const QString& engineId, const QString& language, PDFOCRModelProfile profile) const;

    /// Returns true, if orientation data are usable
    bool isOrientationDataUsable(const QString& engineId, PDFOCRModelProfile profile) const;

    /// Returns human readable display text of the language model, e.g. "Czech (ces) - built-in - Fast"
    static QString getModelDisplayText(const PDFOCRModelInfo& model);

    /// Returns display name of the language code (from catalog), or the code itself
    QString getLanguageName(const QString& engineId, const QString& language) const;

    /// Hides/unhides the model in the language selection (LANG-12)
    void setModelHidden(const QString& id, bool hidden);

    /// Resolves the model set for the recognition (LANG-05, LANG-06). Builds
    /// an immutable unified runtime set from the built-in and user models,
    /// including the installed dependencies of the selected models (from the
    /// catalog). Never falls back to a different model silently.
    ///
    /// The function can be called from a worker thread (R12): it works on a
    /// snapshot of the model list and of the catalog taken under the mutex and
    /// touches only the file system. The directories of the manager must not be
    /// changed while it runs. For the old callers (the old dialog, PdfTool, the old
    /// runner): a worker of the new application never calls it - the manager may
    /// be deleted or get other directories while a canceled work still runs - it
    /// takes createResolveTask instead.
    PDFOCRResolvedModelSet resolveModelSet(const QString& engineId,
                                           const QStringList& languages,
                                           PDFOCRModelProfile profile,
                                           PDFOCRError* error);

    /// What one resolution of a model set has found (createResolveTask): plain data
    struct ResolveData
    {
        PDFOCRResolvedModelSet set;     ///< Invalid, when the resolution failed (error)
        PDFOCRError error;
    };

    /// The resolution of resolveModelSet as plain data, for work off the thread of the manager
    /// (the preparation of a run of the new application). createResolveTask is called in the
    /// thread of the manager and copies what the resolution needs: the user directory, the model
    /// list and the catalog. The task runs in ANY thread, touches only the file system and those
    /// copies - never the manager, which may be deleted or get other directories meanwhile - and
    /// returns the resolved set (with its lease of the runtime set, LANG-07) or the error. Nothing
    /// is applied to the manager afterwards: the set is used by the job as it is. A model removed
    /// or replaced after the copy is reported by the task as changed (as resolveModelSet does).
    using ResolveTask = std::function<ResolveData()>;
    ResolveTask createResolveTask(const QString& engineId, const QStringList& languages, PDFOCRModelProfile profile) const;

    /// Returns model identifiers, which are missing for the languages and the profile
    QStringList getMissingModels(const QString& engineId, const QStringList& languages, PDFOCRModelProfile profile) const;

    /// Starts the download of the models (LANG-10, LANG-11). Models already
    /// being downloaded are ignored.
    void download(const QStringList& modelIds);

    /// Cancels the download
    void cancelDownload(const QString& modelId);

    /// Cancels all downloads
    void cancelAllDownloads();

    /// THE ONE SENTENCE OF A CANCELED DOWNLOAD: a download that ended by cancelDownload or
    /// cancelAllDownloads (queued or receiving) ends with exactly this message - in the state of
    /// the model (Error, PDFOCRModelInfo::errorMessage) and in downloadFinished. Every other end
    /// has a message of its own: a download whose bytes are being verified has no reply any more,
    /// a cancel does not reach it and its verification ends as it ends (an error of the size or
    /// of the hash is kept).
    static QString getDownloadCanceledText();

    /// Returns true, if any download is in progress or queued
    bool isDownloading() const;

    /// Returns identifiers of the models being downloaded or queued
    QStringList getDownloadQueue() const;

    void setMaximumParallelDownloads(int count);

    /// Imports the model file (LANG-13). The model is copied into the custom directory.
    PDFOCRError importModel(const QString& filePath, const QString& engineId, PDFOCRModelProfile profile, QString* modelId);

    /// Task of the import, which can run on a worker thread (JOB-01): it validates the
    /// model by the engine, takes the lock of the data directory, copies and hashes the
    /// file. It does not touch the state of the manager; call refresh() on the thread
    /// of the manager after a successful import.
    using ImportTask = std::function<PDFOCRError(QString* modelId)>;
    ImportTask createImportTask(const QString& filePath, const QString& engineId, PDFOCRModelProfile profile) const;

    /// Removes the user model (downloaded or imported), never a built-in model (LANG-12)
    PDFOCRError removeUserModel(const QString& modelId);

    /// Removes all runtime sets (cache); models are preserved (OPS-06). Sets leased
    /// by a running recognition are kept (LANG-07).
    PDFOCRError cleanRuntimeSets();

    /// Acquires the lease of the runtime set (LANG-07): a running recognition holds
    /// the lease for its lifetime, so the housekeeping and the cache cleanup (also of
    /// another instance of the application) do not remove the set. The lease is the
    /// lock file "<set directory>/in-use.<pid>.<counter>.lock", the set directory is
    /// the parent of the data path ("tessdata"). Returns nullptr, if the data path is
    /// not a runtime set of the manager (for example the data of a test engine).
    /// The caller must hold the lock of the data directory, otherwise the cleanup can
    /// remove the set between its decision and the lease. The set returned by
    /// \p resolveModelSet is already leased this way.
    static std::unique_ptr<QLockFile> acquireRuntimeSetLease(const QString& dataPath);

    /// Returns true, if any lease of the runtime set is held by a living process.
    /// Stale leases of dead processes are removed.
    static bool isRuntimeSetInUse(const QString& setDirectory);

    /// Returns the runtime directory
    QString getRuntimeDirectory(const QString& engineId) const;

    /// Returns the directory of the user models of the engine
    QString getEngineUserDirectory(const QString& engineId) const;

    /// Returns free space in the user directory in bytes (-1 if unknown)
    qint64 getAvailableSpace() const;

    /// Sets the network access manager (owned by the caller). If not set,
    /// an internal manager is created.
    void setNetworkAccessManager(QNetworkAccessManager* manager);

    /// Allows plain http for tests (loopback only)
    void setAllowInsecureLoopback(bool allow) { m_allowInsecureLoopback = allow; }

    /// Returns the version of the built-in model set (from the manifest)
    QString getBuiltInSetId(const QString& engineId) const;

    /// Validator of the model (engine dependent). If not set, the engine factory
    /// registered in the registry is used.
    using ModelValidator = std::function<PDFOCRError(const QString& engineId, const QString& dataPath, const QString& language)>;
    void setModelValidator(ModelValidator validator) { m_validator = std::move(validator); }

    // ------------------------------------------------------------------ stage O5 (package LANG)
    //
    // Additions for the language manager of the new application (PDFOCRRuntime, part (e)). The
    // three bounds hold for every caller (also the old Editor and PdfTool); the rest is used only
    // by the runtime.

    /// The bound of the bytes of one model file: a download of an entry of the catalog without a
    /// size is aborted past it, an imported file larger than it is refused before it is copied or
    /// hashed (the same value as PDFOCRRuntime::MAXIMUM_MODEL_BYTES)
    static constexpr qint64 MAXIMUM_MODEL_BYTES = qint64(256) << 20;

    /// The bound of the redirects of one download (PDFOCRRuntime::MAXIMUM_DOWNLOAD_REDIRECTS)
    static constexpr int MAXIMUM_DOWNLOAD_REDIRECTS = 5;

    /// What a request of a download tells the server besides its address: the User-Agent and the
    /// Accept-Language. The language is a constant: without the header Qt sends the language of the
    /// system (QLocale::system), which says something about the user the download has no use for.
    /// Nothing else is set (no name of a user, of the system, of a document or of a folder).
    static constexpr const char* DOWNLOAD_USER_AGENT = "PDF4QT OCR model downloader";
    static constexpr const char* DOWNLOAD_ACCEPT_LANGUAGE = "en";

    /// The bytes received so far stay within the bound of the download: the size of the entry of
    /// the catalog, or MAXIMUM_MODEL_BYTES for an entry without a size (\p catalogBytes <= 0)
    static bool isDownloadWithinBound(qint64 receivedBytes, qint64 catalogBytes);

    /// The redirect number \p redirectCount (1 = the first one) of a download to \p target may be
    /// followed: at most MAXIMUM_DOWNLOAD_REDIRECTS of them, each to https (plain http only to a
    /// loopback address, when \p allowInsecureLoopback - the tests of the old manager)
    static bool isRedirectAllowed(int redirectCount, const QUrl& target, bool allowInsecureLoopback);

    /// A file of \p fileBytes bytes may be imported (0 to MAXIMUM_MODEL_BYTES)
    static bool isImportSizeAllowed(qint64 fileBytes);

    /// R13a-10: ONE copy of \p source into \p target (a new file; an existing one is refused), read in
    /// chunks of 1 MiB and stopped past \p maximumBytes - a source that grows or is replaced while it is
    /// copied never puts more than the bound onto the disk. The import validates and hashes THIS copy.
    /// A failed copy leaves no \p target. \returns false with \p errorText (the sentence of the import)
    static bool copyBounded(const QString& source, const QString& target, qint64 maximumBytes, QString* errorText);

    /// The refresh of the list after a finished or canceled download: false (default) - refresh()
    /// at once, as the old callers know it; true - only refreshRequested is emitted and the caller
    /// refreshes the list off its thread (PDFOCRRuntime::refreshModels)
    void setRefreshDeferred(bool isDeferred) { m_isRefreshDeferred = isDeferred; }

    /// The downloads that run or wait, as values ("Downloading 2 models… 62 %")
    struct DownloadTotals
    {
        int models = 0;
        qint64 receivedBytes = 0;
        qint64 totalBytes = 0;      ///< By the catalog; 0 = the size of one of them is not known
    };
    DownloadTotals getDownloadTotals() const;

    /// The removal of user models in two steps (as createImportTask is for an import):
    /// createRemovalTask is called in the thread of the manager and copies the user directory and
    /// the models of the request; the task runs in ANY thread and touches only the file system. It
    /// checks the whole request first - more than \p maximumModels models, an unknown identifier,
    /// a built-in model, a model being downloaded or a file outside of the user directory fail it
    /// before anything is removed - then removes the files under the lock of the data directory.
    /// Refresh the list afterwards.
    struct RemovalData
    {
        PDFOCRError error;
        int removedModels = 0;
    };
    using RemovalTask = std::function<RemovalData()>;
    RemovalTask createRemovalTask(const QStringList& modelIds, int maximumModels) const;

    /// "Hide / Show" in two steps: createHiddenModelsTask is called in the thread of the manager and
    /// makes the new list of the hidden models; the task (any thread) writes the state file of the
    /// user directory. Refresh the list afterwards (the scan reads the file).
    using HiddenModelsTask = std::function<PDFOCRError()>;
    HiddenModelsTask createHiddenModelsTask(const QStringList& modelIds, bool isHidden) const;

signals:
    void modelsChanged();
    void modelStateChanged(const QString& modelId);
    void downloadProgress(const QString& modelId, qint64 received, qint64 total);
    void downloadFinished(const QString& modelId, bool success, const QString& message);
    void downloadQueueChanged();

    /// Stage O5: the list should be refreshed (instead of refresh(), see setRefreshDeferred)
    void refreshRequested();

private:
    struct Download
    {
        QString modelId;
        PDFOCRCatalogEntry entry;
        QNetworkReply* reply = nullptr;
        std::unique_ptr<QFile> file;
        QString temporaryPath;
        qint64 received = 0;
        bool canceled = false;
        bool writeFailed = false;   ///< Data cannot be written (full disk), reported as such and not as a wrong checksum
        bool verifying = false;     ///< Hash, verification and installation run in the worker thread
        int redirects = 0;          ///< Stage O5: the redirects followed so far
        QString failureMessage;     ///< Stage O5: the reason of an abort of the manager (a bound, a redirect, a cancel)
    };

    /// Outcome of the verification and the installation of the downloaded file
    struct VerificationOutcome
    {
        bool success = false;
        PDFOCRModelState failureState = PDFOCRModelState::Error;
        QString message;
    };

    struct InstalledFile
    {
        QString id;
        QString language;
        PDFOCRModelProfile profile = PDFOCRModelProfile::Fast;
        PDFOCRModelOrigin origin = PDFOCRModelOrigin::None;
        QString path;
        QString version;
        QString sha256;
        QString name;
        QString license;
        qint64 size = 0;
        bool verified = false;

        /// Version of the engine, for which the model was installed (LANG-12)
        QString engineVersion;
    };

    /// The scans read the file system only (createScanTask runs them in any thread)
    static void scanBuiltIn(const QString& builtInDirectory, std::vector<InstalledFile>& files);
    static void scanUser(const QString& userDirectory, const PDFOCRCatalog& catalog, std::vector<InstalledFile>& files);
    static QStringList readHiddenModels(const QString& userDirectory);
    static void performHousekeeping(const QString& userDirectory);
    void saveState() const;
    void startNextDownloads();
    void onDownloadReadyRead(Download* download);
    void onDownloadFinished(Download* download);
    void completeDownload(Download* download, const VerificationOutcome& outcome);
    void finishDownload(std::unique_ptr<Download> download, bool success, const QString& message, PDFOCRModelState failureState = PDFOCRModelState::Error);

    /// Verifies the hash and the loadability of the downloaded file and installs it
    /// (runs in the worker thread, R12). All inputs are copies, the manager is not touched.
    static VerificationOutcome verifyAndInstall(const QString& userDirectory,
                                                const ModelValidator& validator,
                                                const PDFOCRCatalogEntry& entry,
                                                const QString& temporaryPath,
                                                const QString& targetPath,
                                                const QString& engineVersion);

    static PDFOCRError validateModelFile(const QString& userDirectory, const ModelValidator& validator, const QString& engineId, const QString& filePath, const QString& language);

    /// Activates the model file. The caller must hold the lock of the data directory.
    static PDFOCRError installModelFileLocked(const QString& temporaryPath, const QString& targetPath);
    QString getModelTargetPath(const PDFOCRCatalogEntry& entry) const;
    void updateModelState(const QString& id, PDFOCRModelState state, const QString& errorMessage, int progress);
    static QString sanitizeIdentifier(const QString& identifier);
    static QString computeSha256(const QString& filePath);
    static bool isValidLanguageCode(const QString& language);
    static QString getProfileDirectoryName(PDFOCRModelProfile profile);
    static PDFOCRError acquireLock(const QString& userDirectory, std::unique_ptr<QLockFile>& lock);
    PDFOCRError acquireLock(std::unique_ptr<QLockFile>& lock) const { return acquireLock(m_userDirectory, lock); }

    /// The resolution of resolveModelSet on copies (any thread; the file system only)
    static PDFOCRResolvedModelSet resolveModelSet(const QString& userDirectory,
                                                  const std::vector<PDFOCRModelInfo>& models,
                                                  const PDFOCRCatalog& catalog,
                                                  const QString& engineId,
                                                  const QStringList& languages,
                                                  PDFOCRModelProfile profile,
                                                  PDFOCRError* error);
    static QString getRuntimeDirectory(const QString& userDirectory, const QString& engineId);
    static qint64 getAvailableSpace(const QString& userDirectory);

    /// The language code without the import suffix ("ces@import" -> "ces")
    static QString getLanguageCode(const QString& language);

    /// Returns the version of the engine registered in the registry (empty, if the engine is not registered)
    static QString getEngineVersion(const QString& engineId);

    /// Returns the major version of the version string ("5.3.1" -> 5), or -1
    static int getMajorVersion(const QString& version);

    /// Returns the path of the installation metadata of the downloaded model
    static QString getInstallMetadataPath(const QString& modelPath);

    /// Returns true, if the path lies inside of the directory
    static bool isInsideDirectory(const QString& path, const QString& directory);

    /// Repairs the leftovers of an interrupted installation and removes stale
    /// temporary files and runtime sets, which were not used for a long time
    /// (LANG-07, OPS-04). It is done once, when no other instance holds the lock.
    /// \returns true, when the housekeeping is due now (decided in the thread of the manager;
    /// the work is the static function with the directory)
    bool isHousekeepingDue() const;

    /// Removes the runtime set (its models are read-only). The marker of the complete
    /// set is removed first, so a partially removed set is never taken as complete.
    static bool removeRuntimeSet(const QString& setDirectory);
    QString getLanguageWithoutImport(const QString& language, QString* importId) const;

    /// Stage O5: a redirect of the reply of the download (counted, see isRedirectAllowed)
    void onDownloadRedirected(Download* download, const QUrl& target);

    /// Stage O5: refresh() or refreshRequested (setRefreshDeferred)
    void requestRefresh();

    /// Stage O5: removes the files of one user model (the work of removeUserModel; any thread, the
    /// lock of the data directory held by the caller)
    static PDFOCRError removeUserModelFiles(const QString& userDirectory, const PDFOCRModelInfo& model);

    /// Stage O5: writes the state file with the hidden models (the work of saveState; any thread)
    static PDFOCRError writeHiddenModels(const QString& userDirectory, const QStringList& hiddenModels);

    bool m_isRefreshDeferred = false;

    mutable QMutex m_mutex;
    QString m_userDirectory;
    QString m_builtInDirectory;
    PDFOCRCatalog m_catalog;
    std::vector<PDFOCRModelInfo> m_models;
    QStringList m_hiddenModels;

    /// Failure states of the last download attempts (Error or Incompatible) with the message
    std::map<QString, std::pair<PDFOCRModelState, QString>> m_errorStates;
    QNetworkAccessManager* m_networkAccessManager = nullptr;
    bool m_ownsNetworkAccessManager = false;
    bool m_housekeepingDone = false;
    std::vector<QString> m_downloadQueue;
    std::vector<std::unique_ptr<Download>> m_activeDownloads;
    int m_maximumParallelDownloads = 2;
    bool m_allowInsecureLoopback = false;
    ModelValidator m_validator;

    /// Worker of the verification and installation of the downloads (R12)
    QThreadPool m_verificationPool;
};

/// What one scan of the model folders has found (PDFOCRModelManager::createScanTask): plain
/// data, copied between threads as a value. Only the manager reads it.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRModelManager::ScanData
{
public:
    /// The scan has run (a default value has not)
    bool isValid() const { return m_isValid; }

private:
    friend class PDFOCRModelManager;

    bool m_isValid = false;
    bool m_isHousekeepingDone = false;
    bool m_hasCatalog = false;
    PDFOCRCatalog m_catalog;
    QString m_userDirectory;
    QString m_builtInDirectory;
    QStringList m_hiddenModels;
    std::vector<InstalledFile> m_files;
};

}   // namespace pdf

#endif // PDFOCRMODELMANAGER_H
