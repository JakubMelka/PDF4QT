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

#ifndef PDFOCRJOBCONTROLLER_H
#define PDFOCRJOBCONTROLLER_H

#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrengine.h"
#include "pdfocrconfiguration.h"
#include "pdfocrpagepreparer.h"
#include "pdfoperationcontrol.h"

#include <QObject>
#include <QMutex>
#include <QThreadPool>
#include <QSemaphore>
#include <QWaitCondition>

#include <set>
#include <map>
#include <atomic>
#include <memory>
#include <deque>
#include <vector>
#include <utility>

#include <QElapsedTimer>
#include <QDeadlineTimer>

class QLockFile;

namespace pdf
{
class PDFCMS;
class PDFDocument;
class PDFFontCache;
class PDFICCProfileCache;
class PDFOptionalContentActivity;
struct PDFMeshQualitySettings;

/// Cancellation token shared by the job and the workers (JOB-05)
class PDF4QTLIBCORESHARED_EXPORT PDFOCRCancelToken : public PDFOperationControl
{
public:
    virtual bool isOperationCanceled() const override { return m_canceled.load(std::memory_order_acquire); }
    void cancel() { m_canceled.store(true, std::memory_order_release); }

private:
    std::atomic<bool> m_canceled = { false };
};

/// Task of one page
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRPageTask
{
    PDFInteger pageIndex = -1;

    /// Effective configuration of the page (PAGE-06)
    PDFOCRConfiguration configuration;

    /// Regions of the page
    std::vector<PDFOCRRegion> regions;

    /// Rectangles which must be masked (annotations, unapplied redactions), page space
    std::vector<QRectF> maskedRectangles;

    /// Page analysis (already performed)
    PDFOCRPageAnalysis analysis;

    /// Page label
    QString pageLabel;

    /// Page fingerprint
    QByteArray pageFingerprint;

    /// Blank page detection is disabled for this page (IMAGE-07)
    bool skipBlankDetection = false;

    /// Recognition generation (result generation)
    int generation = 0;
};

/// Description of the job (JOB-02)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRJobDescription
{
    QString jobId;
    QByteArray documentFingerprint;
    PDFOCRConfiguration configuration;
    PDFOCRResolvedModelSet models;
    std::vector<PDFOCRPageTask> pages;
    qint64 maximumRasterPixels = PDFOCRPagePreparer::DefaultMaximumPixels;
};

/// Summary of the finished job (JOB-04, JOB-07)
struct PDF4QTLIBCORESHARED_EXPORT PDFOCRJobSummary
{
    int generation = 0;
    int totalPages = 0;
    int donePages = 0;
    int noTextPages = 0;
    int errorPages = 0;
    int canceledPages = 0;
    int skippedPages = 0;
    qint64 elapsedMilliseconds = 0;
    bool canceled = false;

    /// Critical error, which stopped the job (initialization, models, ...)
    PDFOCRError criticalError;

    /// Number of workers requested by the configuration (limited by the page count)
    int requestedWorkerCount = 0;

    /// Number of workers actually used. Lower than requested, when the models of all
    /// workers do not fit into the memory budget (JOB-09, JOB-10, R13).
    int workerCount = 0;

    /// Estimated memory of the model set of one worker in bytes
    qint64 modelMemoryBytes = 0;

    bool isPartial() const { return errorPages > 0 || canceledPages > 0; }
};

/// Controller of the OCR jobs (chapter 11 of the OCR specification). Runs the
/// pipeline (rasterization, preprocessing, recognition, conversion) on worker
/// threads and delivers immutable results via queued signals. The document is
/// never modified from the worker threads.
///
/// Thread affinity: the control functions (setEnvironment, start, stop,
/// waitForFinished) must be called from the thread of the controller. The query
/// functions (isRunning, isStopping, getGeneration, getPendingPages, isPageInProgress,
/// isPagePending) can be called from any thread. isRunning() == false means, that
/// the workers have finished, not that the receiver has processed all queued results
/// and the signal jobFinished.
class PDF4QTLIBCORESHARED_EXPORT PDFOCRJobController : public QObject
{
    Q_OBJECT

public:
    explicit PDFOCRJobController(QObject* parent);
    virtual ~PDFOCRJobController() override;

    /// Sets the rendering environment (must be valid during the job). The environment
    /// is taken by the job at its start; it can't be changed, while a job is running.
    void setEnvironment(const PDFDocument* document,
                        const PDFFontCache* fontCache,
                        const PDFICCProfileCache* iccProfileCache,
                        const PDFCMS* cms,
                        const PDFOptionalContentActivity* optionalContentActivity,
                        const PDFMeshQualitySettings* meshQualitySettings,
                        RendererEngine rendererEngine);

    /// Starts the job. Returns false, if a job is already running. Generation
    /// of the job is returned via the reference.
    bool start(PDFOCRJobDescription description, int* generation);

    /// Requests the stop of the job (JOB-05). Returns immediately.
    void stop();

    /// Waits until all workers finish (used before the destruction)
    void waitForFinished();

    bool isRunning() const { return m_running.load(std::memory_order_acquire); }

    /// Returns true, if the stop of the running job was requested
    bool isStopping() const;

    int getGeneration() const { return m_generation.load(std::memory_order_acquire); }

    /// Progress of the job started last, as values (the new application polls them by a timer of
    /// its thread instead of counting the progress signals, which are emitted in the workers).
    /// Any thread; one lock of the controller, no foreign code. The active pages are at most as
    /// many as the workers (64).
    struct Progress
    {
        int generation = 0;                 ///< 0 = no job was started yet
        bool isRunning = false;
        bool isStopping = false;
        int totalPages = 0;
        int finishedPages = 0;              ///< Pages in any final state
        int failedPages = 0;                ///< Of them the pages, which ended with an error
        qint64 elapsedMilliseconds = 0;     ///< Since the start; of the whole job, when it has ended
        int workerCount = 0;                ///< Workers actually used by the job (PDFOCRJobSummary::workerCount, set at its start)

        /// Pages being processed with their percent (-1 = indeterminate), ascending by the page
        std::vector<std::pair<PDFInteger, int>> activePages;
    };
    Progress getProgress() const;

    /// Returns page indices, which are still queued or being processed
    std::vector<PDFInteger> getPendingPages() const;

    /// Returns true, if page is currently being processed
    bool isPageInProgress(PDFInteger pageIndex) const;

    /// Returns true, if page is queued or being processed
    bool isPagePending(PDFInteger pageIndex) const;

    /// Estimates the memory of the model set (sum of the sizes of the model files
    /// of the data path, recursively). Returns 0 for an unknown or empty path.
    static qint64 estimateModelBytes(const QString& dataPath);

signals:
    /// Page entered a new state (Preparing, Recognizing)
    void pageStateChanged(int generation, qint64 pageIndex, int state, QString phase);

    /// Progress of the page (percent, -1 = indeterminate)
    void pageProgress(int generation, qint64 pageIndex, int percent);

    /// Page was finished (in any final state)
    void pageFinished(int generation, pdf::PDFOCRPageResult result);

    /// Job progress (finished pages / total)
    void jobProgress(int generation, int finished, int total);

    /// Job finished
    void jobFinished(int generation, pdf::PDFOCRJobSummary summary);

private:
    /// Rendering environment of a job (a snapshot taken at the start of the job)
    struct Environment
    {
        const PDFDocument* document = nullptr;
        const PDFFontCache* fontCache = nullptr;
        const PDFICCProfileCache* iccProfileCache = nullptr;
        const PDFCMS* cms = nullptr;
        const PDFOptionalContentActivity* optionalContentActivity = nullptr;
        const PDFMeshQualitySettings* meshQualitySettings = nullptr;
        RendererEngine rendererEngine = RendererEngine::QPainter;
    };

    struct Job
    {
        PDFOCRJobDescription description;
        Environment environment;
        int generation = 0;
        std::shared_ptr<PDFOCRCancelToken> cancelToken;
        std::deque<size_t> queue;
        std::set<PDFInteger> inProgress;

        /// Percent of the pages in progress, which have reported one (getProgress)
        std::map<PDFInteger, int> pagePercent;
        PDFOCRJobSummary summary;
        int finishedPages = 0;
        int activeWorkers = 0;
        QElapsedTimer timer;
        bool criticalErrorReported = false;

        /// Stop of this job was requested (the flag belongs to the job, so a finishing
        /// job can't clear the flag of a newer job)
        std::atomic<bool> stopRequested = { false };

        /// Lease of the runtime model set, held for the lifetime of the job (LANG-07)
        std::shared_ptr<QLockFile> runtimeSetLease;
    };

    void workerMain(std::shared_ptr<Job> job);
    PDFOCRPageResult processPage(Job& job, const PDFOCRPageTask& task, PDFOCREngine* engine, const PDFOperationControl* operationControl);
    void finishPage(Job& job, PDFOCRPageResult result);
    void finishJob(Job& job);

    /// Acquires the memory for the page rasters. A request larger than the budget
    /// available for the rasters is refused with an OutOfMemory error (never waited
    /// for, never let through, R13), otherwise the function waits until the memory
    /// is released by other workers, the operation is canceled, or the deadline
    /// of the page expires (Timeout error).
    bool acquireMemory(Job& job, qint64 bytes, const PDFOperationControl* operationControl, QDeadlineTimer deadline, PDFOCRError* error);
    void releaseMemory(qint64 bytes);

    Environment m_environment;

    QThreadPool m_threadPool;
    mutable QMutex m_mutex;

    /// Serializes the publication of the finished pages, so the signals pageFinished
    /// and jobProgress are emitted in the order of the finished page counter. It is
    /// never locked by other code, so a slot connected directly can still call
    /// the methods of the controller locking m_mutex.
    QMutex m_publishMutex;
    QWaitCondition m_memoryCondition;
    std::shared_ptr<Job> m_job;
    std::atomic<bool> m_running = { false };
    std::atomic<int> m_generation = { 0 };
    qint64 m_memoryUsed = 0;
    qint64 m_memoryBudget = PDFOCRConfiguration::DefaultMemoryBudget;

    /// Memory reserved for the models of the workers (part of m_memoryUsed)
    qint64 m_memoryReserved = 0;
};

}   // namespace pdf

Q_DECLARE_METATYPE(pdf::PDFOCRPageResult)
Q_DECLARE_METATYPE(pdf::PDFOCRJobSummary)

#endif // PDFOCRJOBCONTROLLER_H
