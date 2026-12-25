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

#ifndef PDFSCANNERBACKEND_H
#define PDFSCANNERBACKEND_H

#include "pdfscannertypes.h"

#include <memory>
#include <vector>

namespace pdf
{

/// Who takes the pages of a running scan (PDFScannerService implements it, a test may). Every function may be called
/// by any thread, one call of createPage / addPage at a time. It lives until PDFScannerBackend::scan has returned: a
/// callback of a driver, which comes later, must not use it.
class PDF4QTSCANNERSHARED_EXPORT PDFScannedPageReceiver
{
public:
    virtual ~PDFScannedPageReceiver();

    /// The scan is stopped: the backend ends as soon as the driver lets it. It never becomes false again.
    virtual bool isCanceled() const = 0;

    /// The driver is alive and has done \p percentage (0 to 100) of the page in work, as the driver says it (not by the
    /// amount of the data: half of the time passes before the first byte). -1 = alive, the percentage is not known.
    virtual void setProgress(int percentage) = 0;

    /// The driver says itself, that the scanner warms up, and goes on alone: it is no error and has no limit, the user
    /// sees that the scan waits and can stop it
    virtual void setWarmingUp();

    /// The driver has refused to begin, because the scanner warms up: waits a moment, then the backend asks the driver
    /// again, on the same connection when it can. The stop ends the wait at once.
    /// \returns false = stopped, or the scanner had enough time; the backend ends (then with PDFScannerError::Kind::WarmingUp)
    virtual bool waitForWarmUp();

    /// A new empty page to write into (its data go to the memory, then to a file); the backend sets its format
    virtual std::unique_ptr<PDFScannedRawPage> createPage() = 0;

    /// A page, WHOSE DATA ARE WHOLE, is handed over; it is coded inside of the call, so the driver waits and never more
    /// than one page is not coded (plan 6.3 point 4). A page after a stop, an empty or a cut one is never handed over.
    /// \returns false = the scan ends (stopped, the page cannot be used or stored): the backend returns from scan, what
    /// it returns then is not important.
    virtual bool addPage(std::unique_ptr<PDFScannedRawPage> page) = 0;
};

/// The connection to the scanners of a system: Windows (PDFWiaScannerBackend), Linux (PDFSaneScannerBackend), a fake
/// one in the tests. It knows no document and no user interface.
///
/// NO WINDOW: no function of a backend may open a window or start a program; a driver, which wants one, is an error
/// NeedsOwnProgram (plan chapter 3; the gate UnitTests/scanner_no_dialogs.py).
///
/// THREADS: PDFScannerService calls it in its threads, never in the GUI thread (except getAvailability, updateAvailability,
/// isSearchConcurrent and the constructor):
///  - the search thread: listDevices, getCapabilities;
///  - the scan thread: scan. A backend, whose isSearchConcurrent is false, gets all three in the scan thread;
///  - the cancel thread: cancel, while scan runs in the scan thread.
/// Each thread begins by initializeThread and ends by finalizeThread (COM, sane_init); an object of a thread is
/// released there. One call per thread at a time, so only cancel meets another function.
///
/// THE END: the service waits for its threads only for a limited time. A thread, whose driver does not return, is left
/// behind with the process: it holds the backend by a std::shared_ptr and nothing else, so after the return of the
/// driver the backend may use only its own members. The destructor of a backend talks to no driver (it may run in any
/// thread, or never).
class PDF4QTSCANNERSHARED_EXPORT PDFScannerBackend
{
public:
    enum class ThreadRole
    {
        Search,
        Scan,
        Cancel
    };

    struct DeviceList
    {
        std::vector<PDFScannerDevice> devices;
        PDFScannerError error;      ///< Why there is no list; one broken scanner is left out, it is no error of the list
    };

    struct CapabilitiesResult
    {
        PDFScannerCapabilities capabilities;
        PDFScannerError error;
    };

    PDFScannerBackend() = default;
    virtual ~PDFScannerBackend();

    PDFScannerBackend(const PDFScannerBackend&) = delete;
    PDFScannerBackend& operator=(const PDFScannerBackend&) = delete;

    /// The backend can work on this computer (LibraryMissing, NotAvailable). Returns at once and looks for no scanner.
    virtual PDFScannerError getAvailability() const = 0;

    /// Finds out again, whether the backend can work (the library was installed meanwhile), and returns it as
    /// getAvailability. Called by the thread of the service, only while the backend is not available: no other thread
    /// uses it then.
    virtual PDFScannerError updateAvailability();

    /// The search may run beside a scan in another thread (false = SANE)
    virtual bool isSearchConcurrent() const = 0;

    virtual void initializeThread(ThreadRole role);
    virtual void finalizeThread(ThreadRole role);

    /// The scanners of the system; it may take a minute (a scanner of the network wakes up)
    virtual DeviceList listDevices() = 0;

    /// What the scanner offers, DeviceNotFound for a scanner, which is only in an old list
    virtual CapabilitiesResult getCapabilities(const QString& deviceId) = 0;

    /// Scans and hands the pages over one by one; returns when the driver is ready for the next scan. The settings were
    /// checked with the capabilities; the pages may still differ from them (a glass has 3507 rows, not 3508).
    /// \returns None = as asked; FeederEmpty also when it comes after some pages (the service makes the normal end of
    /// it); any error = the pages handed over before stay
    virtual PDFScannerError scan(const PDFScanRequest& request, PDFScannedPageReceiver* receiver) = 0;

    /// Asks the driver to stop the scan, which runs in the scan thread now. It may block, nobody waits for it. A scan
    /// between its start and the first call of the driver has nothing to stop yet: the backend publishes its transfer
    /// under its own lock and looks at PDFScannedPageReceiver::isCanceled after it, so no stop is lost. The service
    /// starts no other scan before cancel has returned.
    virtual void cancel() = 0;
};

/// The backend of this build
class PDF4QTSCANNERSHARED_EXPORT PDFScannerBackendFactory
{
public:
    PDFScannerBackendFactory() = delete;

    /// This build has a backend (a scanner needs not be connected): the availability of the tool in the catalog
    static bool isBuilt();

    /// Creates the backend of this build (a backend, which says NotAvailable, when there is none); never nullptr
    static std::shared_ptr<PDFScannerBackend> create();

    /// Tests: no test looks for a real scanner (the search goes past Qt, testnetworkguard.cpp does not see it). create
    /// ends the program then, so a test, which has forgotten its fake scanner, fails.
    static void setRealBackendRefused(bool isRefused);
    static bool isRealBackendRefused();
};

}   // namespace pdf

#endif // PDFSCANNERBACKEND_H
