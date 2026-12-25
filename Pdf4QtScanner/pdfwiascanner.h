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

#ifndef PDFWIASCANNER_H
#define PDFWIASCANNER_H

#include "pdfscannerbackend.h"

#include <QMutex>
#include <QWaitCondition>

struct IWiaDevMgr2;

namespace pdf
{

class PDFWiaPublishedTransfer;

/// The one door of PDFWiaScannerBackend to Windows: everything of WIA is reached from the device manager. The tests give
/// their own manager, so the whole way (list, settings, transfer, stop) runs over COM objects without a scanner. The
/// results are HRESULT; the header does not need the headers of Windows.
class PDF4QTSCANNERSHARED_EXPORT PDFWiaSystem
{
public:
    PDFWiaSystem() = default;
    virtual ~PDFWiaSystem();

    PDFWiaSystem(const PDFWiaSystem&) = delete;
    PDFWiaSystem& operator=(const PDFWiaSystem&) = delete;

    /// The device manager of WIA for one call of the backend (Windows starts its service, when it does not run)
    virtual long createDeviceManager(IWiaDevMgr2** manager);

    /// The pause before the next question to a service, which starts slowly
    virtual void pause(int milliseconds);
};

/// The scanners of Windows by WIA 2.0: the COM interfaces are called directly, no window of Windows or of a driver opens
/// (plan chapter 3). The headers of WIA are included in the .cpp only; no COM object leaves the multithreaded apartment,
/// which initializeThread enters in each thread of the service. Every call makes its own connection to the scanner, so
/// nothing of a call stays for the next one: neither a setting, nor a scanner, which was unplugged meanwhile.
///
/// ERRORS OF THE DRIVER: Windows asks the callback of a transfer for the interface of an error handler, and shows windows
/// to an application, which has it. Ours does not have it (IS_ERROR_HANDLER_USED = false), so an error comes back as the
/// result of the transfer. The other documented way stands beside it: the handler is there and marks each message as
/// handled itself, so the windows of the driver and of Windows are not asked. In both ways the same error is accepted
/// MAXIMUM_SAME_ERROR_COUNT times (a driver may try again) and MAXIMUM_ERROR_COUNT errors without a progress between
/// them, then the code of the last one ends the transfer. "Warming up" is no error: the driver goes on by itself, so it
/// is never counted; when it ends the transfer with it, the transfer is tried again (PDFScannedPageReceiver::waitForWarmUp).
///
/// A PAGE is handed over at its END_OF_STREAM, when its header and all its rows were written (space, which a driver has
/// only reserved, is no row); the message comes with an empty stream too (a stop, an empty feeder). A cut page ends the
/// scan with InvalidPage, unless the driver says a better reason: a page in the middle never disappears silently.
///
/// THE PAGES OF A FEEDER: a driver may allow less pages a transfer than are asked, so the transfer is repeated until the
/// feeder is empty or the pages are complete.
class PDF4QTSCANNERSHARED_EXPORT PDFWiaScannerBackend : public PDFScannerBackend
{
public:
    /// The same error of a driver is accepted so many times, then it ends the transfer
    static constexpr int MAXIMUM_SAME_ERROR_COUNT = 3;

    /// So many errors of any kind are accepted without a progress between them (two errors in turn would never end)
    static constexpr int MAXIMUM_ERROR_COUNT = 10;

    /// The scanners in the list and the sources of a scanner at most: an enumerator of a driver may have no end
    static constexpr int MAXIMUM_ITEM_COUNT = 256;

    /// The scanners of this computer
    PDFWiaScannerBackend();

    /// Tests: own scanners, any of the two ways of the errors
    explicit PDFWiaScannerBackend(std::unique_ptr<PDFWiaSystem> system, bool isErrorHandlerUsed);
    virtual ~PDFWiaScannerBackend() override;

    virtual PDFScannerError getAvailability() const override;
    virtual bool isSearchConcurrent() const override;
    virtual void initializeThread(ThreadRole role) override;
    virtual void finalizeThread(ThreadRole role) override;
    virtual DeviceList listDevices() override;
    virtual CapabilitiesResult getCapabilities(const QString& deviceId) override;
    virtual PDFScannerError scan(const PDFScanRequest& request, PDFScannedPageReceiver* receiver) override;
    virtual void cancel() override;

    /// What a result of WIA, COM or Windows (HRESULT) means for the user; None = a success
    static PDFScannerError::Kind getErrorKind(long result);

private:
    static constexpr bool IS_ERROR_HANDLER_USED = false;

    /// The service of WIA may still start: it is asked so many times
    static constexpr int CONNECTION_ATTEMPT_COUNT = 5;
    static constexpr int CONNECTION_PAUSE = 1000;

    /// A stop, which came before the driver began, is said again
    static constexpr int CANCEL_ATTEMPT_COUNT = 40;
    static constexpr int CANCEL_PAUSE = 250;

    long connect(IWiaDevMgr2** manager, const PDFScannedPageReceiver* receiver) const;

    const std::unique_ptr<PDFWiaSystem> m_system;
    const bool m_isErrorHandlerUsed;

    QMutex m_mutex;
    QWaitCondition m_condition;                             ///< The transfer below has ended
    std::shared_ptr<PDFWiaPublishedTransfer> m_transfer;    ///< Runs in the scan thread, cancel stops it
};

}   // namespace pdf

#endif // PDFWIASCANNER_H
