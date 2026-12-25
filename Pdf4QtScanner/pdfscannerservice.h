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

#ifndef PDFSCANNERSERVICE_H
#define PDFSCANNERSERVICE_H

#include "pdfscannerbackend.h"

#include <QObject>
#include <QPointer>

#include <map>
#include <memory>
#include <optional>
#include <vector>

class QTimer;

namespace pdf
{

class PDFScannerCapabilitiesTask;
class PDFScannerScanTask;
class PDFScannerSearchTask;
class PDFScannerWorker;

/// The time limits of the service in milliseconds (the tests shorten them)
class PDF4QTSCANNERSHARED_EXPORT PDFScannerServiceLimits
{
public:
    int pollInterval = 100;             ///< The user interface reads the state of the threads (only while something runs)
    int endTimeout = 5000;              ///< The end of the application waits so long for all threads together
    int busyRetryTime = 8000;           ///< A scanner, which is busy, is asked again for so long (after a stop it moves for some seconds); counted from the moment the thread of the scan has the scan in its hands
    int busyRetryInterval = 500;        ///< Also between two questions to a scanner, which warms up
    int totalWaitTime = 60000;          ///< The whole wait of a scan for its begin: behind a search or behind the scan before it, and the retries of a busy scanner
    int warmUpTime = 120000;            ///< A scanner, whose lamp warms up, is asked again for so long (before each page)
    int notRespondingTime = 30000;      ///< No message of the driver for so long: PDFScanSnapshot::isResponding is false
    int previewNotRespondingTime = 15000;   ///< The same for a preview, which takes a few seconds
    int stopTime = 3000;                ///< A stopped scan waits so long for its driver, then it has ended for the user
};

/// THE SCANNERS OF THE APPLICATION (plan 6.2): one service, a child of PDFAppContext, made when the tool Scan to PDF is
/// opened for the first time. It has the list of the scanners and what they offer, and runs ONE SCAN AT A TIME: a
/// second user gets Refusal::InUse and hears by busyChanged, when the scanner is free.
///
/// THREADS: a QObject of the GUI thread. It gives the work to at most three threads of its own (search, scan, cancel -
/// see PDFScannerBackend), started when they are needed first. A thread shares with the service only objects held by
/// std::shared_ptr and guarded by a lock; it never calls the service. The service reads the state by a timer, which
/// runs only while a thread works, and emits its signals in the GUI thread, the last thing it does. A slot may delete
/// anything, the service too.
///
/// A SCAN belongs to who has started it, by its number (never used again). Its pages wait until takePages; the scan
/// stays Finished until releaseScan. releaseScan of a running scan stops it and forgets it: NOBODY WAITS for the driver,
/// what comes later is dropped with its files, no signal is emitted for it. A stopped scan waits for its driver only for
/// stopTime (a driver of a network scanner hears the stop up to 30 s later): then it is Finished and the driver is left
/// to itself in the same way.
///
/// THE WAIT (State::Waiting): the next scan waits until the driver has returned from the one before it, or until the
/// search in the same thread has ended, at most totalWaitTime; then a scanner, which is busy, is asked again for
/// busyRetryTime. A scanner, which warms up, is waited for on its own (warmUpTime). The stop ends every wait at once.
///
/// THE END: shutDown (PDFAppContext::close, the destructor) stops everything and waits at most endTimeout for all
/// threads together. A thread, whose driver does not return, is abandoned: it goes with the process. When the driver
/// returns after all, the thread sees it before anything else and ends; it has only its own task and the backend, which
/// it holds itself. This is the one exception from the rule, that jobs are waited for at the end.
class PDF4QTSCANNERSHARED_EXPORT PDFScannerService : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param backend The scanners of the system (PDFScannerBackendFactory::create) or a fake one, never nullptr
    /// \param limits The time limits
    /// \param parent Parent object
    explicit PDFScannerService(std::shared_ptr<PDFScannerBackend> backend, const PDFScannerServiceLimits& limits, QObject* parent);
    explicit PDFScannerService(std::shared_ptr<PDFScannerBackend> backend, QObject* parent);
    virtual ~PDFScannerService() override;

    /// The scanners cannot be used on this computer at all (NotAvailable, LibraryMissing); None = they can. Found out in
    /// the constructor and again by each refreshDevices, until they can.
    const PDFScannerError& getUnavailability() const { return m_unavailability; }
    bool isAvailable() const { return !m_unavailability.isError(); }

    // ------------------------------------------------------------------ the scanners

    /// Looks for the scanners; devicesChanged comes at the begin and at the end. \returns false, when it cannot start
    /// now: canRefreshDevices is false, or the library is still missing (it is looked for again first, because it may
    /// have been installed meanwhile). A search, which runs already, is the one asked for (true).
    bool refreshDevices();

    /// A call of refreshDevices now begins a search, or a search runs already. False after shutDown, for a build without
    /// scanners, and beside a scan for a backend, which does not search then. True also for a missing library: only
    /// refreshDevices finds out, whether it is still missing. The answer may change with devicesChanged and busyChanged
    /// (shutDown emits nothing).
    bool canRefreshDevices() const;
    bool isSearching() const { return m_searchTask != nullptr; }

    /// A search has ended (also with an error): the list below is valid
    bool isSearched() const { return m_isSearched; }
    const std::vector<PDFScannerDevice>& getDevices() const { return m_devices; }
    const PDFScannerError& getSearchError() const { return m_searchError; }

    /// Asks what the scanner offers; capabilitiesChanged comes at the end. Nothing, when it is known or asked already;
    /// the answers are forgotten by the next search.
    void requestCapabilities(const QString& deviceId);

    /// What the scanner offers with the error of the question; nullptr = not known yet
    const PDFScannerBackend::CapabilitiesResult* getCapabilities(const QString& deviceId) const;

    // ------------------------------------------------------------------ the scan

    /// Why a scan has not started
    enum class Refusal
    {
        None,
        InUse,          ///< Another user of the service scans
        Unavailable     ///< No scanner can be used (getUnavailability), the service has ended
    };

    struct StartResult
    {
        quint64 scanId = 0;     ///< 0 = refused
        Refusal refusal = Refusal::None;
    };

    /// Starts a scan; its progress comes by the signals with its number
    StartResult startScan(const PDFScanRequest& request);

    /// A scan runs, which nobody has released (the menus of another tab: the scanner is used in another tab)
    bool isInUse() const;

    PDFScanSnapshot getScan(quint64 scanId) const;

    /// The pages finished since the last call, in their order
    std::vector<PDFScannedPage> takePages(quint64 scanId);

    /// Stops the scan: the finished pages stay, the page in work is dropped, scanFinished comes, when the driver has
    /// returned
    void stopScan(quint64 scanId);

    /// The user of the scan has gone or has read its end (see the class)
    void releaseScan(quint64 scanId);

    // ------------------------------------------------------------------ the end

    /// Ends the service (see the class). Later calls are refused, no signal is emitted.
    void shutDown();
    bool isShutDown() const { return m_isShutDown; }

    /// Threads left behind in this process (tests)
    static int getAbandonedThreadCount();

Q_SIGNALS:
    /// A search has begun or ended
    void devicesChanged();

    /// The scanner has answered (or refused) what it offers
    void capabilitiesChanged(const QString& deviceId);

    /// isInUse has changed
    void busyChanged();

    /// The snapshot of the scan has changed; its pages may be taken
    void scanChanged(quint64 scanId);

    /// The scan has ended: its last pages and its snapshot can be read. Comes once, after scanChanged.
    void scanFinished(quint64 scanId);

private:
    struct Scan
    {
        std::shared_ptr<PDFScannerScanTask> task;
        PDFScanSnapshot snapshot;       ///< As it was told last
        bool isFinishTold = false;
    };

    void onPoll();
    bool pollSearch();
    bool pollCapabilities();
    bool pollScans();
    void updateTimer();
    void updateInUse();

    PDFScannerWorker* getWorker(PDFScannerBackend::ThreadRole role);

    std::shared_ptr<PDFScannerBackend> m_backend;
    PDFScannerServiceLimits m_limits;
    PDFScannerError m_unavailability;
    QTimer* m_timer = nullptr;                              ///< A child

    std::map<PDFScannerBackend::ThreadRole, std::unique_ptr<PDFScannerWorker>> m_workers;

    std::shared_ptr<PDFScannerSearchTask> m_searchTask;
    std::vector<PDFScannerDevice> m_devices;
    PDFScannerError m_searchError;
    bool m_isSearched = false;

    std::map<QString, std::shared_ptr<PDFScannerCapabilitiesTask>> m_capabilitiesTasks;
    std::map<QString, PDFScannerBackend::CapabilitiesResult> m_capabilities;

    std::map<quint64, Scan> m_scans;                        ///< The scans, which were not released
    quint64 m_lastScanId = 0;
    bool m_isInUseTold = false;
    bool m_isShutDown = false;
};

}   // namespace pdf

#endif // PDFSCANNERSERVICE_H
