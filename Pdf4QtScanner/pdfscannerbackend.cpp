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

#include "pdfscannerbackend.h"

#ifdef PDF4QT_SCANNER_WIA
#include "pdfwiascanner.h"
#endif

#ifdef PDF4QT_SCANNER_SANE
#include "pdfsanescanner.h"
#endif

#include <atomic>

namespace pdf
{

/// The backend of a build without scanners
class PDFNoScannerBackend : public PDFScannerBackend
{
public:
    virtual PDFScannerError getAvailability() const override { return PDFScannerError(PDFScannerError::Kind::NotAvailable); }
    virtual bool isSearchConcurrent() const override { return true; }
    virtual DeviceList listDevices() override { return DeviceList{ {}, getAvailability() }; }
    virtual CapabilitiesResult getCapabilities(const QString&) override { return CapabilitiesResult{ {}, getAvailability() }; }
    virtual PDFScannerError scan(const PDFScanRequest&, PDFScannedPageReceiver*) override { return getAvailability(); }
    virtual void cancel() override { }
};

/// The state of the factory
class PDFScannerBackendFactoryState
{
public:
    static std::atomic<bool> s_isRealBackendRefused;
};

std::atomic<bool> PDFScannerBackendFactoryState::s_isRealBackendRefused = false;

PDFScannedPageReceiver::~PDFScannedPageReceiver() = default;

void PDFScannedPageReceiver::setWarmingUp()
{
    setProgress(-1);
}

bool PDFScannedPageReceiver::waitForWarmUp()
{
    return false;
}

PDFScannerBackend::~PDFScannerBackend() = default;

PDFScannerError PDFScannerBackend::updateAvailability()
{
    return getAvailability();
}

void PDFScannerBackend::initializeThread(ThreadRole role)
{
    Q_UNUSED(role);
}

void PDFScannerBackend::finalizeThread(ThreadRole role)
{
    Q_UNUSED(role);
}

bool PDFScannerBackendFactory::isBuilt()
{
#if defined(PDF4QT_SCANNER_WIA) || defined(PDF4QT_SCANNER_SANE)
    return true;
#else
    return false;
#endif
}

std::shared_ptr<PDFScannerBackend> PDFScannerBackendFactory::create()
{
    if (isRealBackendRefused())
    {
        qFatal("A test has created the backend of the real scanners (PDFAppContext::setScannerBackend gives a fake one).");
    }

#if defined(PDF4QT_SCANNER_WIA)
    return std::make_shared<PDFWiaScannerBackend>();
#elif defined(PDF4QT_SCANNER_SANE)
    return std::make_shared<PDFSaneScannerBackend>();
#else
    return std::make_shared<PDFNoScannerBackend>();
#endif
}

void PDFScannerBackendFactory::setRealBackendRefused(bool isRefused)
{
    PDFScannerBackendFactoryState::s_isRealBackendRefused = isRefused;
}

bool PDFScannerBackendFactory::isRealBackendRefused()
{
    return PDFScannerBackendFactoryState::s_isRealBackendRefused;
}

}   // namespace pdf
