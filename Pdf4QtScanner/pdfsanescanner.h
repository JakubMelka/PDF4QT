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

#ifndef PDFSANESCANNER_H
#define PDFSANESCANNER_H

#include "pdfscannerbackend.h"

#include <QByteArray>
#include <QMutex>
#include <QWaitCondition>

#include <functional>
#include <map>

namespace pdf
{

class PDFSaneDevice;
struct PDFSaneFunctions;

/// The scanners of Linux by SANE: the library is loaded at run time (PDFSaneFunctions), it is never linked. The library
/// has no windows; it can only ask for a password, and nobody answers it (AccessDenied).
///
/// THREADS: SANE promises nothing about more threads, so everything is called by the scan thread (isSearchConcurrent is
/// false). The scan thread also stops the scan: it looks at the receiver between two calls. Only when it stays inside
/// of a call of the driver for longer than the time given to it, cancel calls sane_cancel from the cancel thread, which
/// the standard allows. A device is open only for the time of one call of the backend.
///
/// The drivers differ in the names and the values of their options, so an option is taken by its name, type and unit
/// and a value by its meaning (getSourceKind and its neighbors in the .cpp). Everything of a driver is checked before
/// it is used.
class PDF4QTSCANNERSHARED_EXPORT PDFSaneScannerBackend : public PDFScannerBackend
{
public:
    /// Time in milliseconds, which the scan thread has to notice a stop itself, before cancel interrupts the driver
    static constexpr int STOP_TIME = 1000;

    /// The library of the system
    PDFSaneScannerBackend();

    /// Loads the library, nullptr = it is missing
    using Loader = std::function<std::shared_ptr<const PDFSaneFunctions>()>;

    /// \param loader Is asked now and, while the library is missing, by each updateAvailability
    explicit PDFSaneScannerBackend(Loader loader);

    /// \param functions The library, nullptr = it is missing
    /// \param stopTime See STOP_TIME (tests set a short one)
    explicit PDFSaneScannerBackend(std::shared_ptr<const PDFSaneFunctions> functions, int stopTime = STOP_TIME);
    virtual ~PDFSaneScannerBackend() override;

    virtual PDFScannerError getAvailability() const override;
    virtual PDFScannerError updateAvailability() override;
    virtual bool isSearchConcurrent() const override;
    virtual void initializeThread(ThreadRole role) override;
    virtual void finalizeThread(ThreadRole role) override;
    virtual DeviceList listDevices() override;
    virtual CapabilitiesResult getCapabilities(const QString& deviceId) override;
    virtual PDFScannerError scan(const PDFScanRequest& request, PDFScannedPageReceiver* receiver) override;
    virtual void cancel() override;

private:
    /// A device of the last search
    struct DeviceEntry
    {
        QByteArray name;            ///< The bytes, which SANE knows (the identifier is their text)
        bool isSheetFed = false;    ///< Its type says that it has no glass
    };

    PDFScannerError initialize();
    void finalize();
    QByteArray getDeviceName(const QString& deviceId) const;
    PDFScannerError scanPages(PDFSaneDevice& device, const PDFScanRequest& request, PDFScannedPageReceiver* receiver) const;

    const Loader m_loader;                                  ///< Empty = the functions are given
    std::shared_ptr<const PDFSaneFunctions> m_functions;    ///< Changes only from nullptr, before a thread uses the backend (updateAvailability)
    const int m_stopTime;

    // The scan thread only
    bool m_isInitialized = false;
    bool m_isSearched = false;                  ///< The drivers were asked for their devices since sane_init
    std::map<QString, DeviceEntry> m_devices;

    // The scan which can be stopped now; under the lock
    QMutex m_mutex;
    QWaitCondition m_condition;                 ///< The scan has ended
    void* m_scanHandle = nullptr;
    quint64 m_scanNumber = 0;
};

}   // namespace pdf

#endif // PDFSANESCANNER_H
