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

#include "pdfscannerservice.h"
#include "pdfoperationcontrol.h"
#include "pdfthreadannotations.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

#include <algorithm>
#include <atomic>
#include <deque>

namespace pdf
{

/// Work of a thread of the service. The thread and the service hold it by a std::shared_ptr.
class PDFScannerTask
{
public:
    virtual ~PDFScannerTask() = default;
    virtual void run(PDFScannerBackend* backend) = 0;

    /// A wait for a condition looks at its state again after so many milliseconds
    static constexpr int CHECK_INTERVAL = 5000;
};

/// A search of the scanners
class PDFScannerSearchTask : public PDFScannerTask
{
public:
    virtual void run(PDFScannerBackend* backend) override
    {
        PDFScannerBackend::DeviceList list = backend->listDevices();
        QMutexLocker lock(&m_mutex);
        m_list = std::move(list);
    }

    std::optional<PDFScannerBackend::DeviceList> getResult() const
    {
        QMutexLocker lock(&m_mutex);
        return m_list;
    }

private:
    mutable QMutex m_mutex;
    std::optional<PDFScannerBackend::DeviceList> m_list;
};

/// The question, what a scanner offers
class PDFScannerCapabilitiesTask : public PDFScannerTask
{
public:
    explicit PDFScannerCapabilitiesTask(QString deviceId) : m_deviceId(std::move(deviceId)) { }

    virtual void run(PDFScannerBackend* backend) override
    {
        PDFScannerBackend::CapabilitiesResult result = backend->getCapabilities(m_deviceId);
        if (!result.error.isError() && !result.capabilities.isValid())
        {
            result.error = PDFScannerError(PDFScannerError::Kind::NeedsOwnProgram, QStringLiteral("no usable source"));
        }
        QMutexLocker lock(&m_mutex);
        m_result = std::move(result);
    }

    std::optional<PDFScannerBackend::CapabilitiesResult> getResult() const
    {
        QMutexLocker lock(&m_mutex);
        return m_result;
    }

private:
    const QString m_deviceId;
    mutable QMutex m_mutex;
    std::optional<PDFScannerBackend::CapabilitiesResult> m_result;
};

/// One scan: the receiver of the backend (the scan thread and the threads of the driver), the state read by the
/// service. Everything mutable is under the lock except the flag of the stop.
class PDFScannerScanTask : public PDFScannerTask, public PDFScannedPageReceiver, public PDFOperationControl
{
public:
    /// \param isBehindSearch The thread of the scan still looks for the scanners, or asks one, what it offers
    explicit PDFScannerScanTask(PDFScanRequest request, const PDFScannerServiceLimits& limits, bool isBehindSearch) :
        m_request(std::move(request)),
        m_limits(limits),
        m_isBehindSearch(isBehindSearch)
    {
        m_totalDeadline.setRemainingTime(limits.totalWaitTime);
        m_lastMessage.start();
    }

    // The scan thread
    virtual void run(PDFScannerBackend* backend) override;

    // PDFScannedPageReceiver: any thread
    virtual bool isCanceled() const override { return m_isCanceled; }
    virtual void setProgress(int percentage) override;
    virtual void setWarmingUp() override;
    virtual bool waitForWarmUp() override;
    virtual std::unique_ptr<PDFScannedRawPage> createPage() override;
    virtual bool addPage(std::unique_ptr<PDFScannedRawPage> page) override;

    // PDFOperationControl: the coding of a page ends with the scan
    virtual bool isOperationCanceled() const override { return m_isCanceled; }

    // The GUI thread

    /// The state now; ends a scan, whose limit has passed
    PDFScanSnapshot getSnapshot();
    std::vector<PDFScannedPage> takePages();
    void cancel();

    /// The cancel thread: PDFScannerBackend::cancel, when the backend scans this scan now
    void cancelBackend(PDFScannerBackend* backend);

private:
    /// Ends the scan (once); the lock is held
    void finish(PDFScannerError error);

    /// The scan waits for the scanner (the lock is held)
    void startWaiting();

    /// The scan waits, because the scanner warms up (the lock is held). \returns until when it is waited for
    QDeadlineTimer startWarmUp();

    /// Waits before the next question to the scanner (the lock is held). \returns false = stopped, or the deadline has
    /// passed: the scanner is not asked any more
    bool waitForRetry(QDeadlineTimer deadline);

    const PDFScanRequest m_request;
    const PDFScannerServiceLimits m_limits;
    const bool m_isBehindSearch;
    std::atomic<bool> m_isCanceled = false;

    mutable QMutex m_mutex;
    QWaitCondition m_condition;             ///< A stop, the end of a call of cancel
    QDeadlineTimer m_totalDeadline;         ///< The thread must have the scan and the scanner must be free until then
    std::optional<QDeadlineTimer> m_warmUpDeadline;     ///< Since the first word about a lamp, which warms up, before the page in work
    QElapsedTimer m_lastMessage;
    QDeadlineTimer m_stopDeadline;          ///< Since the stop: the driver is not waited for after it
    std::vector<PDFScannedPage> m_pages;    ///< Finished and not taken
    PDFScannerError m_pageError;            ///< The page, which could not be used
    PDFScanSnapshot m_snapshot;
    bool m_isStarted = false;               ///< The scan thread has taken the task
    bool m_isFinished = false;
    bool m_isInBackend = false;             ///< PDFScannerBackend::scan runs for this scan
    int m_cancelCallCount = 0;              ///< Calls of PDFScannerBackend::cancel, which have not returned
};

void PDFScannerScanTask::finish(PDFScannerError error)
{
    if (m_isFinished)
    {
        return;
    }
    m_isFinished = true;
    m_snapshot.state = PDFScanSnapshot::State::Finished;
    m_snapshot.isResponding = true;
    m_snapshot.isStopped = m_isCanceled;

    // A stop is no error; a feeder, which is empty after some pages, is the normal end of the scan
    const bool isNormalEnd = m_isCanceled || (error.kind == PDFScannerError::Kind::FeederEmpty && m_snapshot.pageCount > 0);
    m_snapshot.error = isNormalEnd ? PDFScannerError() : std::move(error);
}

void PDFScannerScanTask::startWaiting()
{
    m_lastMessage.restart();
    if (!m_isFinished)
    {
        m_snapshot.state = PDFScanSnapshot::State::Waiting;
        m_snapshot.percentage = 0;
    }
}

QDeadlineTimer PDFScannerScanTask::startWarmUp()
{
    startWaiting();
    if (!m_warmUpDeadline)
    {
        m_warmUpDeadline = QDeadlineTimer(m_limits.warmUpTime);
    }
    return *m_warmUpDeadline;
}

bool PDFScannerScanTask::waitForRetry(QDeadlineTimer deadline)
{
    if (m_isCanceled || deadline.hasExpired())
    {
        return false;
    }
    const QDeadlineTimer retry(m_limits.busyRetryInterval);
    while (!m_isCanceled && !retry.hasExpired())
    {
        PDFThreadAnnotations::wait(m_condition, &m_mutex, retry);
    }
    return !m_isCanceled;
}

void PDFScannerScanTask::run(PDFScannerBackend* backend)
{
    // The time for a busy scanner begins here: the wait in the queue has taken nothing of it, only of the total one
    QMutexLocker lock(&m_mutex);
    m_isStarted = true;
    const QDeadlineTimer busyDeadline(std::min<qint64>(m_limits.busyRetryTime, m_totalDeadline.remainingTime()));
    PDFScannerError error;
    while (!m_isFinished && !m_isCanceled)
    {
        m_isInBackend = true;
        m_snapshot.percentage = 0;
        m_lastMessage.restart();
        lock.unlock();
        error = backend->scan(m_request, this);
        lock.relock();
        m_isInBackend = false;
        if (m_pageError.isError())
        {
            error = m_pageError;
        }

        // A scanner moves for some seconds after a stop and says busy: it is asked again, unless it has worked already.
        // One, which cannot be opened while it warms up, has its own time; the backend waits itself before a page.
        const bool isBusy = error.kind == PDFScannerError::Kind::Busy;
        const bool isWarmingUp = error.kind == PDFScannerError::Kind::WarmingUp;
        if ((!isBusy && !isWarmingUp) || m_snapshot.pageCount > 0)
        {
            break;
        }
        startWaiting();
        if (!waitForRetry(isWarmingUp ? startWarmUp() : busyDeadline))
        {
            break;
        }
    }
    finish(std::move(error));

    // The next scan begins only when no call of cancel is on its way (it would stop the next one)
    while (m_cancelCallCount > 0)
    {
        PDFThreadAnnotations::wait(m_condition, &m_mutex, QDeadlineTimer(CHECK_INTERVAL));
    }
}

void PDFScannerScanTask::setProgress(int percentage)
{
    // A sign of life alone is no scan yet: a busy scanner gives it too, each time it is asked
    QMutexLocker lock(&m_mutex);
    m_lastMessage.restart();
    if (percentage >= 0 && !m_isFinished)
    {
        m_snapshot.state = PDFScanSnapshot::State::Scanning;
        m_snapshot.percentage = std::min(percentage, 100);
    }
}

void PDFScannerScanTask::setWarmingUp()
{
    QMutexLocker lock(&m_mutex);
    startWarmUp();
}

bool PDFScannerScanTask::waitForWarmUp()
{
    QMutexLocker lock(&m_mutex);
    return waitForRetry(startWarmUp());
}

std::unique_ptr<PDFScannedRawPage> PDFScannerScanTask::createPage()
{
    std::unique_ptr<PDFScannedRawPage> page = std::make_unique<PDFScannedRawPage>(m_request.temporaryFolder);
    page->resolutionX = m_request.settings.resolution;
    page->resolutionY = m_request.settings.resolution;
    return page;
}

bool PDFScannerScanTask::addPage(std::unique_ptr<PDFScannedRawPage> page)
{
    if (!page || m_isCanceled)
    {
        return false;
    }

    PDFScannedPageCoder::Settings settings;
    settings.quality = m_request.quality;
    settings.temporaryFolder = m_request.temporaryFolder;
    settings.control = this;
    switch (m_request.settings.mode)
    {
        case PDFScanMode::Color:
            settings.color = PDFScannedPage::Color::Color;
            break;
        case PDFScanMode::Grayscale:
            settings.color = PDFScannedPage::Color::Grayscale;
            break;
        case PDFScanMode::BlackAndWhite:
            settings.color = PDFScannedPage::Color::BlackAndWhite;
            break;
    }

    // The coding runs without the lock: the service reads the state meanwhile. The raw data go before the page is told.
    QString message;
    PDFScannedPage scannedPage = PDFScannedPageCoder::encode(*page, settings, &message);
    PDFScannerError::Kind pageErrorKind = PDFScannerError::Kind::InvalidPage;
    if (!scannedPage.isValid())
    {
        const bool isTooLarge = PDFScannedPageCoder::checkPage(*page) == PDFScannedPageCoder::PageCheck::TooLarge;
        pageErrorKind = page->data.hasFailed() ? PDFScannerError::Kind::StorageFailed : isTooLarge ? PDFScannerError::Kind::PageTooLarge : PDFScannerError::Kind::InvalidPage;
    }
    page.reset();

    QMutexLocker lock(&m_mutex);
    m_lastMessage.restart();
    if (m_isCanceled)
    {
        return false;
    }
    if (!scannedPage.isValid())
    {
        m_pageError = PDFScannerError(pageErrorKind, message);
        return false;
    }
    m_pages.push_back(std::move(scannedPage));
    ++m_snapshot.pageCount;
    m_snapshot.percentage = 0;
    m_snapshot.state = PDFScanSnapshot::State::Scanning;
    m_warmUpDeadline.reset();
    return true;
}

PDFScanSnapshot PDFScannerScanTask::getSnapshot()
{
    QMutexLocker lock(&m_mutex);
    if (!m_isStarted && !m_isFinished && m_totalDeadline.hasExpired())
    {
        // The driver has not returned from the scan before this one, or from the search: the scan thread will find this
        // scan finished. After a search nobody else holds the scanner.
        finish(m_isBehindSearch ? PDFScannerError(PDFScannerError::Kind::NotResponding, QStringLiteral("the search has not ended"))
                                : PDFScannerError(PDFScannerError::Kind::Busy, QStringLiteral("the last scan has not ended")));
    }
    else if (!m_isFinished && m_isCanceled && m_stopDeadline.hasExpired())
    {
        // The driver does not hear the stop (WIA of a network scanner looks at it only after an answer of the scanner, or
        // after 30 s). Nothing more comes from this scan, so nobody waits; the next one waits for the driver.
        finish(PDFScannerError());
    }

    PDFScanSnapshot snapshot = m_snapshot;
    if (!m_isFinished)
    {
        snapshot.isResponding = !m_isInBackend || m_lastMessage.elapsed() < (m_request.isPreview ? m_limits.previewNotRespondingTime : m_limits.notRespondingTime);
        if (m_isCanceled)
        {
            snapshot.state = PDFScanSnapshot::State::Stopping;
        }
        else if (snapshot.state == PDFScanSnapshot::State::None)
        {
            snapshot.state = m_isStarted ? PDFScanSnapshot::State::Scanning : PDFScanSnapshot::State::Waiting;
        }
    }
    return snapshot;
}

std::vector<PDFScannedPage> PDFScannerScanTask::takePages()
{
    std::vector<PDFScannedPage> pages;
    QMutexLocker lock(&m_mutex);
    pages.swap(m_pages);
    return pages;
}

void PDFScannerScanTask::cancel()
{
    QMutexLocker lock(&m_mutex);
    if (!m_isCanceled)
    {
        m_stopDeadline.setRemainingTime(m_limits.stopTime);
    }
    m_isCanceled = true;
    if (!m_isStarted)
    {
        // Nothing of it has begun: it ends now
        finish(PDFScannerError());
    }
    m_condition.wakeAll();
}

void PDFScannerScanTask::cancelBackend(PDFScannerBackend* backend)
{
    QMutexLocker lock(&m_mutex);
    if (!m_isInBackend)
    {
        return;
    }
    ++m_cancelCallCount;
    lock.unlock();
    backend->cancel();
    lock.relock();
    --m_cancelCallCount;
    m_condition.wakeAll();
}

/// The stop of a scan in the cancel thread
class PDFScannerCancelTask : public PDFScannerTask
{
public:
    explicit PDFScannerCancelTask(std::shared_ptr<PDFScannerScanTask> scan) : m_scan(std::move(scan)) { }

    virtual void run(PDFScannerBackend* backend) override { m_scan->cancelBackend(backend); }

private:
    std::shared_ptr<PDFScannerScanTask> m_scan;
};

/// What a thread shares with its worker: the queue. The thread holds it and the backend itself, so a thread left behind
/// needs nothing of the service.
class PDFScannerThreadState
{
public:
    QMutex mutex;
    QWaitCondition condition;
    std::deque<std::shared_ptr<PDFScannerTask>> tasks;
    bool isEnding = false;          ///< No task is taken any more
    bool isAbandoned = false;       ///< Nobody waits: the thread returns and calls nothing
    std::shared_ptr<PDFScannerBackend> backend;
    PDFScannerBackend::ThreadRole role = PDFScannerBackend::ThreadRole::Search;
};

/// A thread of the service
class PDFScannerThread : public QThread
{
public:
    explicit PDFScannerThread(std::shared_ptr<PDFScannerThreadState> state) : m_state(std::move(state)) { }

protected:
    virtual void run() override
    {
        // The state goes to the stack of the thread: nothing below reads this object, and the object of a thread left
        // behind, which is never deleted, does not keep the backend
        const std::shared_ptr<PDFScannerThreadState> state = std::move(m_state);
        state->backend->initializeThread(state->role);

        QMutexLocker lock(&state->mutex);
        while (!state->isAbandoned)
        {
            if (!state->tasks.empty())
            {
                std::shared_ptr<PDFScannerTask> task = std::move(state->tasks.front());
                state->tasks.pop_front();
                lock.unlock();
                task->run(state->backend.get());
                task.reset();
                lock.relock();
            }
            else if (state->isEnding)
            {
                lock.unlock();
                state->backend->finalizeThread(state->role);
                return;
            }
            else
            {
                PDFThreadAnnotations::wait(state->condition, &state->mutex, QDeadlineTimer(PDFScannerTask::CHECK_INTERVAL));
            }
        }
    }

private:
    std::shared_ptr<PDFScannerThreadState> m_state;     ///< Until the start of the thread
};

/// The threads left behind: their objects are never deleted (a QThread must not be deleted while it runs), the list
/// neither, so the end of the process touches nothing a thread could use
class PDFScannerAbandonedThreads
{
public:
    static std::vector<PDFScannerThread*>& getThreads()
    {
        static std::vector<PDFScannerThread*>* threads = new std::vector<PDFScannerThread*>();
        return *threads;
    }
};

/// The service's side of a thread (the GUI thread)
class PDFScannerWorker
{
public:
    explicit PDFScannerWorker(const std::shared_ptr<PDFScannerBackend>& backend, PDFScannerBackend::ThreadRole role) :
        m_state(std::make_shared<PDFScannerThreadState>())
    {
        m_state->backend = backend;
        m_state->role = role;
        m_thread = new PDFScannerThread(m_state);
        m_thread->start();
    }

    ~PDFScannerWorker()
    {
        requestEnd(false);
        end(QDeadlineTimer(0));
    }

    PDFScannerWorker(const PDFScannerWorker&) = delete;
    PDFScannerWorker& operator=(const PDFScannerWorker&) = delete;

    void post(std::shared_ptr<PDFScannerTask> task)
    {
        QMutexLocker lock(&m_state->mutex);
        m_state->tasks.push_back(std::move(task));
        m_state->condition.wakeAll();
    }

    /// The thread ends after its task; \p isQueueKept = after the tasks of its queue
    void requestEnd(bool isQueueKept)
    {
        std::deque<std::shared_ptr<PDFScannerTask>> dropped;
        QMutexLocker lock(&m_state->mutex);
        m_state->isEnding = true;
        if (!isQueueKept)
        {
            dropped.swap(m_state->tasks);
        }
        m_state->condition.wakeAll();
    }

    /// Waits for the thread, leaves it behind after the deadline
    void end(QDeadlineTimer deadline)
    {
        if (!m_thread)
        {
            return;
        }
        if (m_thread->wait(deadline))
        {
            delete m_thread;
        }
        else
        {
            {
                QMutexLocker lock(&m_state->mutex);
                m_state->isAbandoned = true;
                m_state->condition.wakeAll();
            }
            PDFScannerAbandonedThreads::getThreads().push_back(m_thread);
        }
        m_thread = nullptr;
    }

private:
    std::shared_ptr<PDFScannerThreadState> m_state;
    PDFScannerThread* m_thread = nullptr;
};

// ------------------------------------------------------------------ PDFScannerService

PDFScannerService::PDFScannerService(std::shared_ptr<PDFScannerBackend> backend, const PDFScannerServiceLimits& limits, QObject* parent) :
    BaseClass(parent),
    m_backend(std::move(backend)),
    m_limits(limits),
    m_unavailability(m_backend->getAvailability()),
    m_timer(new QTimer(this))
{
    m_timer->setInterval(limits.pollInterval);
    connect(m_timer, &QTimer::timeout, this, &PDFScannerService::onPoll);
}

PDFScannerService::PDFScannerService(std::shared_ptr<PDFScannerBackend> backend, QObject* parent) :
    PDFScannerService(std::move(backend), PDFScannerServiceLimits(), parent)
{

}

PDFScannerService::~PDFScannerService()
{
    shutDown();
}

PDFScannerWorker* PDFScannerService::getWorker(PDFScannerBackend::ThreadRole role)
{
    if (role == PDFScannerBackend::ThreadRole::Search && !m_backend->isSearchConcurrent())
    {
        role = PDFScannerBackend::ThreadRole::Scan;
    }
    std::unique_ptr<PDFScannerWorker>& worker = m_workers[role];
    if (!worker)
    {
        worker = std::make_unique<PDFScannerWorker>(m_backend, role);
    }
    return worker.get();
}

bool PDFScannerService::canRefreshDevices() const
{
    if (m_isShutDown || (!isAvailable() && m_unavailability.kind != PDFScannerError::Kind::LibraryMissing))
    {
        return false;
    }
    return m_searchTask || m_backend->isSearchConcurrent() || !isInUse();
}

bool PDFScannerService::refreshDevices()
{
    if (!canRefreshDevices())
    {
        return false;
    }
    if (!isAvailable())
    {
        // The library of the scanners may have been installed since the last question
        m_unavailability = m_backend->updateAvailability();
        if (!isAvailable())
        {
            return false;
        }
    }
    if (m_searchTask)
    {
        return true;
    }

    m_searchTask = std::make_shared<PDFScannerSearchTask>();
    getWorker(PDFScannerBackend::ThreadRole::Search)->post(m_searchTask);
    updateTimer();
    Q_EMIT devicesChanged();
    return true;
}

void PDFScannerService::requestCapabilities(const QString& deviceId)
{
    if (m_isShutDown || !isAvailable() || deviceId.isEmpty() || m_capabilities.contains(deviceId) || m_capabilitiesTasks.contains(deviceId))
    {
        return;
    }

    std::shared_ptr<PDFScannerCapabilitiesTask> task = std::make_shared<PDFScannerCapabilitiesTask>(deviceId);
    m_capabilitiesTasks[deviceId] = task;
    getWorker(PDFScannerBackend::ThreadRole::Search)->post(std::move(task));
    updateTimer();
}

const PDFScannerBackend::CapabilitiesResult* PDFScannerService::getCapabilities(const QString& deviceId) const
{
    auto it = m_capabilities.find(deviceId);
    return it != m_capabilities.cend() ? &it->second : nullptr;
}

PDFScannerService::StartResult PDFScannerService::startScan(const PDFScanRequest& request)
{
    if (m_isShutDown || !isAvailable())
    {
        return StartResult{ 0, Refusal::Unavailable };
    }
    if (isInUse())
    {
        return StartResult{ 0, Refusal::InUse };
    }

    // A released scan, whose driver has not returned, holds the scan thread, and so does a search, which shares it: this
    // scan waits in its queue
    const bool isBehindSearch = !m_backend->isSearchConcurrent() && (m_searchTask || !m_capabilitiesTasks.empty());
    Scan scan;
    scan.task = std::make_shared<PDFScannerScanTask>(request, m_limits, isBehindSearch);
    scan.snapshot = scan.task->getSnapshot();
    getWorker(PDFScannerBackend::ThreadRole::Scan)->post(scan.task);
    const quint64 scanId = ++m_lastScanId;
    m_scans[scanId] = std::move(scan);
    updateTimer();
    updateInUse();
    return StartResult{ scanId, Refusal::None };
}

bool PDFScannerService::isInUse() const
{
    for (const auto& [scanId, scan] : m_scans)
    {
        if (!scan.isFinishTold)
        {
            return true;
        }
    }
    return false;
}

PDFScanSnapshot PDFScannerService::getScan(quint64 scanId) const
{
    auto it = m_scans.find(scanId);
    return it != m_scans.cend() ? it->second.task->getSnapshot() : PDFScanSnapshot();
}

std::vector<PDFScannedPage> PDFScannerService::takePages(quint64 scanId)
{
    auto it = m_scans.find(scanId);
    return it != m_scans.end() ? it->second.task->takePages() : std::vector<PDFScannedPage>();
}

void PDFScannerService::stopScan(quint64 scanId)
{
    auto it = m_scans.find(scanId);
    if (it == m_scans.end() || it->second.task->isCanceled() || it->second.task->getSnapshot().state == PDFScanSnapshot::State::Finished)
    {
        return;
    }
    it->second.task->cancel();
    getWorker(PDFScannerBackend::ThreadRole::Cancel)->post(std::make_shared<PDFScannerCancelTask>(it->second.task));
}

void PDFScannerService::releaseScan(quint64 scanId)
{
    stopScan(scanId);
    if (m_scans.erase(scanId) > 0)
    {
        updateTimer();
        updateInUse();
    }
}

void PDFScannerService::updateTimer()
{
    const bool isActive = !m_isShutDown && (m_searchTask || !m_capabilitiesTasks.empty() || isInUse());
    if (isActive != m_timer->isActive())
    {
        isActive ? m_timer->start() : m_timer->stop();
    }
}

void PDFScannerService::updateInUse()
{
    const bool isUsed = isInUse();
    if (isUsed != m_isInUseTold && !m_isShutDown)
    {
        m_isInUseTold = isUsed;
        Q_EMIT busyChanged();
    }
}

void PDFScannerService::onPoll()
{
    // Each step emits at most one signal as its last call; false = a slot has ended or deleted the service
    QPointer<PDFScannerService> guard(this);
    if (pollSearch() && guard && pollCapabilities() && guard && pollScans() && guard)
    {
        updateTimer();
    }
}

bool PDFScannerService::pollSearch()
{
    std::optional<PDFScannerBackend::DeviceList> list = m_searchTask ? m_searchTask->getResult() : std::nullopt;
    if (!list)
    {
        return true;
    }

    m_searchTask.reset();
    m_devices.clear();
    for (PDFScannerDevice device : list->devices)
    {
        // The texts are those of a driver; two scanners of one identifier could not be told apart
        const bool isKnown = std::any_of(m_devices.cbegin(), m_devices.cend(), [&device](const PDFScannerDevice& other) { return other.id == device.id; });
        if (device.id.isEmpty() || isKnown)
        {
            continue;
        }
        device.name = PDFScannerDevice::cleanText(device.name);
        device.manufacturer = PDFScannerDevice::cleanText(device.manufacturer);
        device.model = PDFScannerDevice::cleanText(device.model);
        m_devices.push_back(std::move(device));
    }
    m_searchError = std::move(list->error);
    m_isSearched = true;
    m_capabilities.clear();

    QPointer<PDFScannerService> guard(this);
    Q_EMIT devicesChanged();
    return guard && !m_isShutDown;
}

bool PDFScannerService::pollCapabilities()
{
    for (auto it = m_capabilitiesTasks.begin(); it != m_capabilitiesTasks.end(); ++it)
    {
        std::optional<PDFScannerBackend::CapabilitiesResult> result = it->second->getResult();
        if (result)
        {
            // One answer a poll: a slot may ask for another scanner (the map changes)
            const QString deviceId = it->first;
            m_capabilitiesTasks.erase(it);
            m_capabilities[deviceId] = std::move(*result);
            QPointer<PDFScannerService> guard(this);
            Q_EMIT capabilitiesChanged(deviceId);
            return guard && !m_isShutDown;
        }
    }
    return true;
}

bool PDFScannerService::pollScans()
{
    for (auto& [id, scan] : m_scans)
    {
        const PDFScanSnapshot snapshot = scan.task->getSnapshot();
        const bool isFinished = snapshot.state == PDFScanSnapshot::State::Finished && !scan.isFinishTold;
        if (snapshot == scan.snapshot && !isFinished)
        {
            continue;
        }

        // At most one scan is not finished (isInUse), so one is told a poll; a slot may release it or start another
        const quint64 scanId = id;
        scan.snapshot = snapshot;
        scan.isFinishTold = scan.isFinishTold || isFinished;
        QPointer<PDFScannerService> guard(this);
        Q_EMIT scanChanged(scanId);
        if (guard && !m_isShutDown && isFinished && m_scans.contains(scanId))
        {
            Q_EMIT scanFinished(scanId);
        }
        if (guard && !m_isShutDown)
        {
            updateInUse();
        }
        return guard && !m_isShutDown;
    }
    return true;
}

void PDFScannerService::shutDown()
{
    if (m_isShutDown)
    {
        return;
    }
    m_isShutDown = true;
    m_timer->stop();

    // Every scan is stopped, also a released one is stopped already; the cancel thread still asks the driver
    for (const auto& [scanId, scan] : m_scans)
    {
        stopScan(scanId);
    }
    for (const auto& [role, worker] : m_workers)
    {
        worker->requestEnd(role == PDFScannerBackend::ThreadRole::Cancel);
    }

    // One limit for all threads: a driver, which does not return, does not hold the application
    const QDeadlineTimer deadline(m_limits.endTimeout);
    for (const auto& [role, worker] : m_workers)
    {
        worker->end(deadline);
    }
    m_workers.clear();
    m_scans.clear();
    m_searchTask.reset();
    m_capabilitiesTasks.clear();
}

int PDFScannerService::getAbandonedThreadCount()
{
    return int(PDFScannerAbandonedThreads::getThreads().size());
}

}   // namespace pdf

#include "moc_pdfscannerservice.cpp"
