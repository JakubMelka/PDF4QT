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

#include "pdfwiascanner.h"
#include "pdfthreadannotations.h"

#include <QDeadlineTimer>
#include <QMutexLocker>
#include <QThread>

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <objbase.h>
#include <propidl.h>
#include <sti.h>
#include <wia.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <optional>

namespace pdf
{

using Microsoft::WRL::ComPtr;

/// A PROPVARIANT, which frees what it holds
class PDFWiaVariant
{
public:
    PDFWiaVariant() = default;
    ~PDFWiaVariant() { PropVariantClear(&value); }

    PDFWiaVariant(const PDFWiaVariant&) = delete;
    PDFWiaVariant& operator=(const PDFWiaVariant&) = delete;

    PROPVARIANT value = { };
};

/// The values a driver allows for a property. Nothing in them is trusted: a step of 0, a reversed range and a list of
/// thousands of values are borne.
class PDFWiaAllowedValues
{
public:
    enum class Kind
    {
        Unknown,    ///< The driver says nothing: any value may be tried
        Range,
        List,
        Flags
    };

    /// The value is allowed (Flags: all its bits)
    bool contains(LONG value) const;

    /// The allowed value nearest to the wanted one, of two as near the higher one
    LONG getNearest(LONG wanted) const;

    Kind kind = Kind::Unknown;
    bool isWritable = true;
    qint64 minimum = 0;
    qint64 maximum = 0;
    qint64 step = 1;
    LONG flags = 0;
    std::vector<LONG> list;
};

/// The properties of an item of WIA. A driver, which is gone, makes every other call slow and useless: the first such
/// result is kept (getLostResult), later calls ask nothing.
class PDFWiaProperties
{
public:
    explicit PDFWiaProperties(IUnknown* item);

    bool isValid() const { return m_storage != nullptr; }

    std::optional<LONG> readLong(PROPID id);
    std::optional<GUID> readGuid(PROPID id);
    QString readText(PROPID id);
    PDFWiaAllowedValues readAllowedValues(PROPID id);

    void writeGuid(PROPID id, const GUID& guid);

    /// Writes a property, which the item has and which can be written
    void writeLong(PROPID id, LONG value);

    /// Writes the allowed value nearest to the wanted one and reads it back. \returns false, when the driver has
    /// another value then; true also for a property, which the item does not have
    bool set(PROPID id, LONG wanted);

    /// Writes the value, when the driver allows exactly this one
    void setExact(PROPID id, LONG value);

    /// The result, by which the scanner was lost (S_OK = it answers)
    HRESULT getLostResult() const { return m_lostResult; }
    bool isLost() const { return FAILED(m_lostResult); }

private:
    static PROPSPEC getSpecification(PROPID id);
    bool read(PROPID id, PDFWiaVariant& variant);
    void write(PROPID id, const PROPVARIANT& value);
    void check(HRESULT result);

    /// Texts of a driver are cut before they are copied
    static constexpr UINT MAXIMUM_TEXT_LENGTH = 1024;

    ComPtr<IWiaPropertyStorage> m_storage;
    HRESULT m_lostResult = S_OK;
};

/// Functions of this file
class PDFWiaHelper
{
public:
    PDFWiaHelper() = delete;

    /// The error with the call and the code in the detail (for a log, never shown)
    static PDFScannerError createError(const char* call, HRESULT result);

    /// The service of WIA is on its way: the same question may have an answer in a moment
    static bool isServiceStarting(HRESULT result);

    /// The scanner cannot be asked anything more now
    static bool isLost(HRESULT result);

    /// The item of the source, an empty pointer = the scanner does not have it
    static HRESULT findItem(IWiaItem2* root, PDFScanSource source, ComPtr<IWiaItem2>* item);
    static GUID getCategory(PDFScanSource source);

    /// The scanner by its identifier
    static HRESULT openDevice(IWiaDevMgr2* manager, const QString& deviceId, ComPtr<IWiaItem2>* root);

    // ------------------------------------------------------------------ the capabilities

    static std::optional<PDFScanSourceCapabilities> readSource(PDFScanSource source, PDFWiaProperties& properties);
    static std::vector<PDFScanMode> readModes(PDFWiaProperties& properties);
    static std::vector<int> readResolutions(PDFWiaProperties& properties);
    static std::vector<int> getResolutions(const PDFWiaAllowedValues& allowed, std::optional<LONG> current);
    static double readLength(PDFWiaProperties& properties, PROPID thousandths, PROPID extent, PROPID resolution);
    static bool isBothSidesOffered(PDFWiaProperties& properties, IWiaItem2* root);

    // ------------------------------------------------------------------ the settings of a scan

    /// The type of the data nearest to the mode, which the scanner offers (the coder makes the rest)
    static LONG getDataType(PDFScanMode mode, const PDFWiaAllowedValues& allowed);
    static LONG getPixels(double millimeters, LONG resolution);

    /// The pages the scan can have at most, 0 = until the feeder is empty
    static int getExpectedPageCount(const PDFScanRequest& request);

    static constexpr double MILLIMETERS_PER_INCH = 25.4;

private:
    /// A list longer than this one is no list for a menu: only the usual values of it are offered
    static constexpr size_t MAXIMUM_RESOLUTION_COUNT = 24;
    static constexpr int MINIMUM_RESOLUTION = 50;
    static constexpr int MAXIMUM_RESOLUTION = 9600;

    /// A length outside of these limits (in millimeters) is a mistake of a driver
    static constexpr double MINIMUM_LENGTH = 10.0;
    static constexpr double MAXIMUM_LENGTH = 10000.0;
};

/// How the scanner was set for a scan: the values read back, not the asked ones
class PDFWiaScanSetup
{
public:
    /// Sets the item in the order data type, format, resolutions, positions, extents (a setting changes its neighbors)
    /// \returns the error, by which the scan cannot begin
    PDFScannerError apply(PDFWiaProperties& properties, const PDFScanRequest& request);

    double getResolutionX() const { return m_resolutionX; }
    double getResolutionY() const { return m_resolutionY; }

    /// A transfer of the feeder gives less pages than are wanted: it is repeated until the feeder is empty or the pages
    /// are complete
    bool isTransferRepeated() const { return m_isTransferRepeated; }

    /// Before a repeated transfer: the driver takes no more sheets in than the pages, which are missing
    void setMissingPages(PDFWiaProperties& properties, int pageCount);

private:
    void setPaperSource(PDFWiaProperties& properties, const PDFScanRequest& request);
    void setPicture(PDFWiaProperties& properties, PDFScanMode mode);

    /// \returns false, when the driver has other values than the allowed ones it was given
    bool setArea(PDFWiaProperties& properties, const PDFScanSettings& settings);
    static LONG getWholeExtent(PDFWiaProperties& properties, PROPID thousandths, PROPID extent, LONG resolution);

    double m_resolutionX = 0.0;
    double m_resolutionY = 0.0;
    LONG m_transferPageCount = 0;           ///< Pages of one transfer of the feeder, 0 = until it is empty
    bool m_isTransferRepeated = false;
    bool m_isBothSidesRefused = false;
};

/// The bytes of one page: shared by the stream, into which the driver writes, and by the scan, which takes them at the
/// end of the page. A driver, which writes later, is refused.
class PDFWiaPageData
{
public:
    explicit PDFWiaPageData(std::unique_ptr<PDFScannedRawPage> page) : page(std::move(page)) { }

    QMutex mutex;
    std::unique_ptr<PDFScannedRawPage> page;    ///< nullptr = taken or dropped
    qint64 writtenSize = 0;                     ///< The end of what the driver has written; it may have reserved more
    bool isTooLarge = false;                    ///< The driver wanted more than a page can have
};

/// The errors of a driver, which goes on after them
class PDFWiaErrorCounter
{
public:
    /// \returns S_OK, when the driver may go on, else the error, which ends the transfer
    HRESULT handle(HRESULT error)
    {
        m_sameCount = error == m_error ? m_sameCount + 1 : 1;
        m_error = error;
        ++m_count;
        return m_sameCount <= PDFWiaScannerBackend::MAXIMUM_SAME_ERROR_COUNT && m_count <= PDFWiaScannerBackend::MAXIMUM_ERROR_COUNT ? S_OK : error;
    }

    /// The page has come further than ever before
    void setProgress() { m_count = 0; }

    /// A page is there
    void reset()
    {
        m_sameCount = 0;
        m_count = 0;
    }

private:
    HRESULT m_error = S_OK;
    int m_sameCount = 0;
    int m_count = 0;
};

/// One scan as the callback of the driver sees it: the pages, the errors, the receiver. The callbacks come in any
/// thread, one lock is over everything; a page is handed over (and coded) under it, so the driver waits. After detach
/// nothing touches the receiver, a late callback ends by itself.
class PDFWiaScanState : public std::enable_shared_from_this<PDFWiaScanState>
{
public:
    /// \param receiver Who takes the pages
    /// \param setup The set scanner
    /// \param expectedPageCount The most pages, 0 = until the feeder is empty
    /// \param isGlass The page comes from the glass, which is never empty
    PDFWiaScanState(PDFScannedPageReceiver* receiver, const PDFWiaScanSetup& setup, int expectedPageCount, bool isGlass);

    // ------------------------------------------------------------------ the callbacks, any thread

    HRESULT handleMessage(const WiaTransferParams& parameters);
    HRESULT createStream(IStream** stream);

    /// A message for the error handler (the fallback, see PDFWiaScannerBackend)
    HRESULT handleStatus(HRESULT status, LONG percentage);

    /// The driver lives (it writes data)
    void setAlive();

    /// The driver has begun to work (a message of the transfer has come): a stop, which comes now, is known to it
    bool isHeard() const { return m_isHeard; }

    // ------------------------------------------------------------------ the thread of the scan

    void beginTransfer();

    /// Ends one transfer with its result. \returns why the scan has ended early, None also for a feeder with less
    /// sheets than asked
    PDFScannerError endTransfer(HRESULT result);

    /// Every page asked for is there
    bool isComplete() const;
    int getPageCount() const;

    void detach();

private:
    /// The page in work is handed over, when it is whole (the lock is held). \returns false = the scan ends
    bool finishPage();

    /// The page in work is forgotten, only why it could not be stored is kept (the lock is held)
    void dropPage();

    /// Takes the page in work out of its stream: the driver cannot write into it any more (the lock is held)
    std::unique_ptr<PDFScannedRawPage> takePage();

    /// Tells the receiver, what a message of the driver without a percentage says (the lock is held)
    void tellStatus(HRESULT status);

    /// The driver warms the scanner up and goes on by itself (the lock is held)
    void handleWarmUp();

    /// A driver says it as an error, or as a status
    static bool isWarmingUp(HRESULT status) { return status == WIA_ERROR_WARMING_UP || status == WIA_STATUS_WARMING_UP; }

    bool isEnded() const { return !m_receiver || m_receiver->isCanceled(); }
    bool isCompleteLocked() const { return m_expectedPageCount > 0 && m_pageCount >= m_expectedPageCount; }

    mutable QMutex m_mutex;
    PDFScannedPageReceiver* m_receiver = nullptr;   ///< nullptr = the scan has ended
    const double m_resolutionX;
    const double m_resolutionY;
    const int m_expectedPageCount;
    const bool m_isGlass;
    std::atomic<bool> m_isHeard = false;

    std::shared_ptr<PDFWiaPageData> m_page;         ///< The page in work
    int m_pageCount = 0;                            ///< Pages handed over
    int m_percentage = 0;                           ///< The highest one told since the last page
    bool m_isPercentageTold = false;                ///< The driver has told one for the page in work
    bool m_isRefused = false;                       ///< The receiver has refused a page
    bool m_isPageLost = false;                      ///< A page came, which is not whole or too large
    bool m_isPageTooLarge = false;
    PDFScannerError m_storageError;
    HRESULT m_reportedError = S_OK;                 ///< The last error the driver told, no page came after it
    PDFWiaErrorCounter m_transferErrors;
    PDFWiaErrorCounter m_handlerErrors;
};

/// The stream, into which a driver writes one page
class PDFWiaPageStream final : public IStream
{
public:
    explicit PDFWiaPageStream(std::shared_ptr<PDFWiaPageData> data, std::shared_ptr<PDFWiaScanState> state) :
        m_data(std::move(data)),
        m_state(std::move(state))
    {

    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_referenceCount; }
    ULONG STDMETHODCALLTYPE Release() override;
    HRESULT STDMETHODCALLTYPE Read(void* data, ULONG size, ULONG* readSize) override;
    HRESULT STDMETHODCALLTYPE Write(const void* data, ULONG size, ULONG* writtenSize) override;
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* position) override;
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER size) override;
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* information, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE Clone(IStream** clone) override;

private:
    ~PDFWiaPageStream() = default;

    std::atomic<ULONG> m_referenceCount = 1;
    std::shared_ptr<PDFWiaPageData> m_data;
    std::shared_ptr<PDFWiaScanState> m_state;
};

/// The callback of a transfer. IWiaAppErrorHandler is answered only in the fallback (PDFWiaScannerBackend); the
/// interface of the error windows of a driver never.
class PDFWiaTransferCallback final : public IWiaTransferCallback, public IWiaAppErrorHandler
{
public:
    explicit PDFWiaTransferCallback(std::shared_ptr<PDFWiaScanState> state, bool isErrorHandlerUsed) :
        m_state(std::move(state)),
        m_isErrorHandlerUsed(isErrorHandlerUsed)
    {

    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override;
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_referenceCount; }
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE TransferCallback(LONG flags, WiaTransferParams* parameters) override;
    HRESULT STDMETHODCALLTYPE GetNextStream(LONG flags, BSTR itemName, BSTR fullItemName, IStream** destination) override;

    HRESULT STDMETHODCALLTYPE GetWindow(HWND* window) override;
    HRESULT STDMETHODCALLTYPE ReportStatus(LONG flags, IWiaItem2* item, HRESULT status, LONG percentage) override;

private:
    ~PDFWiaTransferCallback() = default;

    std::atomic<ULONG> m_referenceCount = 1;
    std::shared_ptr<PDFWiaScanState> m_state;
    const bool m_isErrorHandlerUsed;
};

/// The transfer, which cancel can stop
class PDFWiaPublishedTransfer
{
public:
    ComPtr<IWiaTransfer> transfer;
    std::shared_ptr<PDFWiaScanState> state;
};

/// The apartment of a thread of the service
class PDFWiaApartment
{
public:
    static thread_local bool s_isEntered;
};

thread_local bool PDFWiaApartment::s_isEntered = false;

// ------------------------------------------------------------------ PDFWiaAllowedValues

bool PDFWiaAllowedValues::contains(LONG value) const
{
    switch (kind)
    {
        case Kind::Unknown:
            return true;
        case Kind::Range:
            return value >= minimum && value <= maximum && (qint64(value) - minimum) % step == 0;
        case Kind::List:
            return std::find(list.cbegin(), list.cend(), value) != list.cend();
        case Kind::Flags:
            return (value & ~flags) == 0;
    }
    return false;
}

LONG PDFWiaAllowedValues::getNearest(LONG wanted) const
{
    switch (kind)
    {
        case Kind::Unknown:
        case Kind::Flags:
            return wanted;

        case Kind::Range:
        {
            const qint64 value = std::clamp<qint64>(wanted, minimum, maximum);
            const qint64 lower = minimum + (value - minimum) / step * step;
            const qint64 upper = std::min(lower + step, maximum);
            return LONG(value - lower < upper - value || (upper - minimum) % step != 0 ? lower : upper);
        }

        case Kind::List:
        {
            LONG nearest = list.front();
            for (const LONG value : list)
            {
                const qint64 distance = std::abs(qint64(value) - wanted);
                const qint64 nearestDistance = std::abs(qint64(nearest) - wanted);
                if (distance < nearestDistance || (distance == nearestDistance && value > nearest))
                {
                    nearest = value;
                }
            }
            return nearest;
        }
    }
    return wanted;
}

// ------------------------------------------------------------------ PDFWiaProperties

PDFWiaProperties::PDFWiaProperties(IUnknown* item)
{
    if (item)
    {
        check(item->QueryInterface(IID_PPV_ARGS(&m_storage)));
    }
}

PROPSPEC PDFWiaProperties::getSpecification(PROPID id)
{
    PROPSPEC specification = { };
    specification.ulKind = PRSPEC_PROPID;
    specification.propid = id;
    return specification;
}

void PDFWiaProperties::check(HRESULT result)
{
    if (!isLost() && PDFWiaHelper::isLost(result))
    {
        m_lostResult = result;
    }
}

bool PDFWiaProperties::read(PROPID id, PDFWiaVariant& variant)
{
    if (!m_storage || isLost())
    {
        return false;
    }

    // S_FALSE = the item does not have the property
    const PROPSPEC specification = getSpecification(id);
    const HRESULT result = m_storage->ReadMultiple(1, &specification, &variant.value);
    check(result);
    return result == S_OK;
}

std::optional<LONG> PDFWiaProperties::readLong(PROPID id)
{
    PDFWiaVariant variant;
    if (read(id, variant) && variant.value.vt == VT_I4)
    {
        return variant.value.lVal;
    }
    return std::nullopt;
}

std::optional<GUID> PDFWiaProperties::readGuid(PROPID id)
{
    PDFWiaVariant variant;
    if (read(id, variant) && variant.value.vt == VT_CLSID && variant.value.puuid)
    {
        return *variant.value.puuid;
    }
    return std::nullopt;
}

QString PDFWiaProperties::readText(PROPID id)
{
    PDFWiaVariant variant;
    if (read(id, variant) && variant.value.vt == VT_BSTR && variant.value.bstrVal)
    {
        return QString::fromWCharArray(variant.value.bstrVal, qsizetype(std::min(SysStringLen(variant.value.bstrVal), MAXIMUM_TEXT_LENGTH)));
    }
    return QString();
}

PDFWiaAllowedValues PDFWiaProperties::readAllowedValues(PROPID id)
{
    PDFWiaAllowedValues allowed;
    if (!m_storage || isLost())
    {
        return allowed;
    }

    PROPSPEC specification = getSpecification(id);
    ULONG flags = 0;
    PDFWiaVariant variant;
    const HRESULT result = m_storage->GetPropertyAttributes(1, &specification, &flags, &variant.value);
    check(result);
    if (result != S_OK)
    {
        return allowed;
    }

    allowed.isWritable = (flags & WIA_PROP_WRITE) != 0;
    if (variant.value.vt != (VT_VECTOR | VT_I4) || !variant.value.cal.pElems)
    {
        return allowed;
    }
    const LONG* values = variant.value.cal.pElems;
    const ULONG count = variant.value.cal.cElems;
    if ((flags & WIA_PROP_RANGE) && count >= WIA_RANGE_NUM_ELEMS)
    {
        allowed.kind = PDFWiaAllowedValues::Kind::Range;
        allowed.minimum = std::min(values[WIA_RANGE_MIN], values[WIA_RANGE_MAX]);
        allowed.maximum = std::max(values[WIA_RANGE_MIN], values[WIA_RANGE_MAX]);
        allowed.step = std::max<qint64>(values[WIA_RANGE_STEP], 1);
    }
    else if ((flags & WIA_PROP_LIST) && count > WIA_LIST_VALUES)
    {
        allowed.kind = PDFWiaAllowedValues::Kind::List;
        allowed.list.assign(values + WIA_LIST_VALUES, values + count);
    }
    else if ((flags & WIA_PROP_FLAG) && count >= WIA_FLAG_NUM_ELEMS)
    {
        allowed.kind = PDFWiaAllowedValues::Kind::Flags;
        allowed.flags = values[WIA_FLAG_VALUES];
    }
    return allowed;
}

void PDFWiaProperties::write(PROPID id, const PROPVARIANT& value)
{
    if (m_storage && !isLost())
    {
        const PROPSPEC specification = getSpecification(id);
        check(m_storage->WriteMultiple(1, &specification, &value, WIA_IPA_FIRST));
    }
}

void PDFWiaProperties::writeGuid(PROPID id, const GUID& guid)
{
    GUID copy = guid;
    PROPVARIANT value = { };
    value.vt = VT_CLSID;
    value.puuid = &copy;
    write(id, value);
}

void PDFWiaProperties::writeLong(PROPID id, LONG value)
{
    PROPVARIANT variant = { };
    variant.vt = VT_I4;
    variant.lVal = value;
    write(id, variant);
}

bool PDFWiaProperties::set(PROPID id, LONG wanted)
{
    const std::optional<LONG> current = readLong(id);
    if (!current)
    {
        return true;
    }
    const PDFWiaAllowedValues allowed = readAllowedValues(id);
    if (!allowed.isWritable)
    {
        return *current == wanted;
    }
    const LONG value = allowed.getNearest(wanted);
    writeLong(id, value);
    return readLong(id) == value;
}

void PDFWiaProperties::setExact(PROPID id, LONG value)
{
    const std::optional<LONG> current = readLong(id);
    if (current && current != value)
    {
        const PDFWiaAllowedValues allowed = readAllowedValues(id);
        if (allowed.isWritable && allowed.contains(value))
        {
            writeLong(id, value);
        }
    }
}

// ------------------------------------------------------------------ PDFWiaHelper

PDFScannerError PDFWiaHelper::createError(const char* call, HRESULT result)
{
    const PDFScannerError::Kind kind = PDFWiaScannerBackend::getErrorKind(result);
    return PDFScannerError(kind == PDFScannerError::Kind::None ? PDFScannerError::Kind::Failed : kind,
                           QStringLiteral("%1: 0x%2").arg(QLatin1StringView(call)).arg(quint32(result), 8, 16, QLatin1Char('0')));
}

bool PDFWiaHelper::isServiceStarting(HRESULT result)
{
    return result == HRESULT_FROM_WIN32(ERROR_SERVICE_REQUEST_TIMEOUT) ||
           result == HRESULT_FROM_WIN32(ERROR_SERVICE_CANNOT_ACCEPT_CTRL) ||
           result == HRESULT_FROM_WIN32(ERROR_SERVICE_ALREADY_RUNNING) ||
           result == HRESULT_FROM_WIN32(ERROR_SERVICE_NOT_ACTIVE) ||
           result == HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE) ||
           result == HRESULT_FROM_WIN32(RPC_S_CALL_FAILED) ||
           result == HRESULT_FROM_WIN32(RPC_S_CALL_FAILED_DNE) ||
           result == CO_E_SERVER_EXEC_FAILURE ||
           result == CO_E_SERVER_STOPPING;
}

bool PDFWiaHelper::isLost(HRESULT result)
{
    // A denied access is not here: a driver answers so to a value it does not want
    switch (PDFWiaScannerBackend::getErrorKind(result))
    {
        case PDFScannerError::Kind::ServiceDisabled:
        case PDFScannerError::Kind::DeviceNotFound:
        case PDFScannerError::Kind::Busy:
        case PDFScannerError::Kind::WarmingUp:
        case PDFScannerError::Kind::NotResponding:
            return true;
        default:
            return false;
    }
}

GUID PDFWiaHelper::getCategory(PDFScanSource source)
{
    switch (source)
    {
        case PDFScanSource::Automatic:
            return WIA_CATEGORY_AUTO;
        case PDFScanSource::Flatbed:
            return WIA_CATEGORY_FLATBED;
        case PDFScanSource::Feeder:
        case PDFScanSource::FeederBothSides:
            return WIA_CATEGORY_FEEDER;
    }
    return GUID_NULL;
}

HRESULT PDFWiaHelper::findItem(IWiaItem2* root, PDFScanSource source, ComPtr<IWiaItem2>* item)
{
    item->Reset();
    ComPtr<IEnumWiaItem2> enumerator;
    const HRESULT result = root->EnumChildItems(nullptr, &enumerator);
    if (FAILED(result) || !enumerator)
    {
        return result;
    }

    const GUID category = getCategory(source);
    ComPtr<IWiaItem2> child;
    ULONG count = 0;
    for (int i = 0; i < PDFWiaScannerBackend::MAXIMUM_ITEM_COUNT && enumerator->Next(1, child.ReleaseAndGetAddressOf(), &count) == S_OK && child; ++i)
    {
        GUID childCategory = GUID_NULL;
        if (SUCCEEDED(child->GetItemCategory(&childCategory)) && childCategory == category)
        {
            *item = child;
            break;
        }
    }
    return S_OK;
}

HRESULT PDFWiaHelper::openDevice(IWiaDevMgr2* manager, const QString& deviceId, ComPtr<IWiaItem2>* root)
{
    BSTR identifier = SysAllocStringLen(reinterpret_cast<const OLECHAR*>(deviceId.utf16()), UINT(deviceId.size()));
    const HRESULT result = manager->CreateDevice(0, identifier, root->ReleaseAndGetAddressOf());
    SysFreeString(identifier);
    return SUCCEEDED(result) && !*root ? E_FAIL : result;
}

std::vector<PDFScanMode> PDFWiaHelper::readModes(PDFWiaProperties& properties)
{
    const PDFWiaAllowedValues allowed = properties.readAllowedValues(WIA_IPA_DATATYPE);
    const std::optional<LONG> current = properties.readLong(WIA_IPA_DATATYPE);
    const std::array<std::pair<LONG, PDFScanMode>, 3> types = { { { WIA_DATA_COLOR, PDFScanMode::Color }, { WIA_DATA_GRAYSCALE, PDFScanMode::Grayscale }, { WIA_DATA_THRESHOLD, PDFScanMode::BlackAndWhite } } };

    std::vector<PDFScanMode> modes;
    for (const auto& [type, mode] : types)
    {
        if (allowed.kind != PDFWiaAllowedValues::Kind::Unknown ? allowed.contains(type) : current == type)
        {
            modes.push_back(mode);
        }
    }
    if (modes.empty())
    {
        // Nothing is known: the header of the page will say what it is
        modes.push_back(PDFScanMode::Color);
    }
    return modes;
}

std::vector<int> PDFWiaHelper::getResolutions(const PDFWiaAllowedValues& allowed, std::optional<LONG> current)
{
    static constexpr int USUAL_RESOLUTIONS[] = { 75, 100, 150, 200, 240, 300, 400, 600, 1200, 2400 };

    std::vector<int> resolutions;
    if (allowed.kind == PDFWiaAllowedValues::Kind::List)
    {
        for (const LONG value : allowed.list)
        {
            if (value >= MINIMUM_RESOLUTION && value <= MAXIMUM_RESOLUTION)
            {
                resolutions.push_back(int(value));
            }
        }
        std::sort(resolutions.begin(), resolutions.end());
        resolutions.erase(std::unique(resolutions.begin(), resolutions.end()), resolutions.end());
    }

    const bool isRange = allowed.kind == PDFWiaAllowedValues::Kind::Range;
    if (isRange || resolutions.size() > MAXIMUM_RESOLUTION_COUNT)
    {
        std::vector<int> usual;
        for (const int resolution : USUAL_RESOLUTIONS)
        {
            if (allowed.contains(resolution))
            {
                usual.push_back(resolution);
            }
        }
        if (usual.empty() && !resolutions.empty())
        {
            resolutions.resize(MAXIMUM_RESOLUTION_COUNT);
        }
        else
        {
            resolutions = std::move(usual);
        }
    }
    if (resolutions.empty() && (allowed.kind == PDFWiaAllowedValues::Kind::Unknown || isRange) && current && *current >= MINIMUM_RESOLUTION && *current <= MAXIMUM_RESOLUTION)
    {
        // One fixed resolution, or a range without a usual value
        resolutions.push_back(int(*current));
    }
    return resolutions;
}

std::vector<int> PDFWiaHelper::readResolutions(PDFWiaProperties& properties)
{
    const std::vector<int> horizontal = getResolutions(properties.readAllowedValues(WIA_IPS_XRES), properties.readLong(WIA_IPS_XRES));
    const std::vector<int> vertical = getResolutions(properties.readAllowedValues(WIA_IPS_YRES), properties.readLong(WIA_IPS_YRES));
    std::vector<int> common;
    std::set_intersection(horizontal.cbegin(), horizontal.cend(), vertical.cbegin(), vertical.cend(), std::back_inserter(common));

    // A fax-like scanner has no common value: the vertical resolution follows the horizontal one by its nearest value
    return common.empty() ? horizontal : common;
}

double PDFWiaHelper::readLength(PDFWiaProperties& properties, PROPID thousandths, PROPID extent, PROPID resolution)
{
    if (const std::optional<LONG> value = properties.readLong(thousandths))
    {
        const double length = *value * MILLIMETERS_PER_INCH / 1000.0;
        if (length >= MINIMUM_LENGTH && length <= MAXIMUM_LENGTH)
        {
            return length;
        }
    }

    // By the pixels at the present resolution
    const PDFWiaAllowedValues allowed = properties.readAllowedValues(extent);
    const std::optional<LONG> currentExtent = properties.readLong(extent);
    const std::optional<LONG> currentResolution = properties.readLong(resolution);
    if (currentExtent && currentResolution && *currentResolution > 0)
    {
        const double pixels = allowed.kind == PDFWiaAllowedValues::Kind::Range ? double(allowed.maximum) : double(*currentExtent);
        const double length = pixels * MILLIMETERS_PER_INCH / *currentResolution;
        if (length >= MINIMUM_LENGTH && length <= MAXIMUM_LENGTH)
        {
            return length;
        }
    }
    return 0.0;
}

std::optional<PDFScanSourceCapabilities> PDFWiaHelper::readSource(PDFScanSource source, PDFWiaProperties& properties)
{
    PDFScanSourceCapabilities capabilities;
    capabilities.source = source;
    capabilities.modes = readModes(properties);
    capabilities.resolutions = readResolutions(properties);
    capabilities.maximumSize = QSizeF(readLength(properties, WIA_IPS_MAX_HORIZONTAL_SIZE, WIA_IPS_XEXTENT, WIA_IPS_XRES),
                                      readLength(properties, WIA_IPS_MAX_VERTICAL_SIZE, WIA_IPS_YEXTENT, WIA_IPS_YRES));
    const double minimumWidth = properties.readLong(WIA_IPS_MIN_HORIZONTAL_SIZE).value_or(0) * MILLIMETERS_PER_INCH / 1000.0;
    const double minimumHeight = properties.readLong(WIA_IPS_MIN_VERTICAL_SIZE).value_or(0) * MILLIMETERS_PER_INCH / 1000.0;
    capabilities.minimumSize = QSizeF(std::clamp(minimumWidth, 0.0, capabilities.maximumSize.width()), std::clamp(minimumHeight, 0.0, capabilities.maximumSize.height()));
    capabilities.hasPreview = source == PDFScanSource::Flatbed;

    const PDFWiaAllowedValues pageSizes = properties.readAllowedValues(WIA_IPS_PAGE_SIZE);
    capabilities.hasAutomaticSize = pageSizes.kind == PDFWiaAllowedValues::Kind::List && pageSizes.isWritable && pageSizes.contains(WIA_PAGE_AUTO);

    // An item, which leaves everything to the scanner (the source "auto" of some of them), has nothing to choose from
    if (capabilities.resolutions.empty() || capabilities.maximumSize.isEmpty())
    {
        return std::nullopt;
    }
    return capabilities;
}

bool PDFWiaHelper::isBothSidesOffered(PDFWiaProperties& properties, IWiaItem2* root)
{
    if (!properties.readLong(WIA_IPS_DOCUMENT_HANDLING_SELECT))
    {
        return false;
    }
    const PDFWiaAllowedValues allowed = properties.readAllowedValues(WIA_IPS_DOCUMENT_HANDLING_SELECT);
    if (allowed.kind == PDFWiaAllowedValues::Kind::Flags)
    {
        return allowed.isWritable && allowed.contains(DUPLEX);
    }
    PDFWiaProperties rootProperties(root);
    return allowed.isWritable && (rootProperties.readLong(WIA_DPS_DOCUMENT_HANDLING_CAPABILITIES).value_or(0) & DUP) != 0;
}

LONG PDFWiaHelper::getDataType(PDFScanMode mode, const PDFWiaAllowedValues& allowed)
{
    // Black and white of a scanner without it is made from gray, gray from color
    std::vector<LONG> types;
    switch (mode)
    {
        case PDFScanMode::Color:
            types = { WIA_DATA_COLOR, WIA_DATA_GRAYSCALE, WIA_DATA_THRESHOLD };
            break;
        case PDFScanMode::Grayscale:
            types = { WIA_DATA_GRAYSCALE, WIA_DATA_COLOR, WIA_DATA_THRESHOLD };
            break;
        case PDFScanMode::BlackAndWhite:
            types = { WIA_DATA_THRESHOLD, WIA_DATA_GRAYSCALE, WIA_DATA_COLOR };
            break;
    }
    for (const LONG type : types)
    {
        if (allowed.contains(type))
        {
            return type;
        }
    }
    return types.front();
}

LONG PDFWiaHelper::getPixels(double millimeters, LONG resolution)
{
    const double pixels = std::round(millimeters / MILLIMETERS_PER_INCH * resolution);
    return LONG(std::clamp(pixels, 0.0, double(std::numeric_limits<LONG>::max())));
}

int PDFWiaHelper::getExpectedPageCount(const PDFScanRequest& request)
{
    if (request.isPreview)
    {
        return 1;
    }
    const qint64 sheetCount = std::max(request.settings.sheetCount, 0);
    switch (request.settings.source)
    {
        case PDFScanSource::Automatic:
            return 0;
        case PDFScanSource::Flatbed:
            return 1;
        case PDFScanSource::Feeder:
            return int(sheetCount);
        case PDFScanSource::FeederBothSides:
            return int(std::min<qint64>(sheetCount * 2, std::numeric_limits<int>::max()));
    }
    return 0;
}

// ------------------------------------------------------------------ PDFWiaScanSetup

void PDFWiaScanSetup::setPaperSource(PDFWiaProperties& properties, const PDFScanRequest& request)
{
    // A scan, not the preview of the driver (its picture may be reduced)
    properties.setExact(WIA_IPS_PREVIEW, WIA_FINAL_SCAN);

    const PDFScanSource source = request.settings.source;
    if (source != PDFScanSource::Feeder && source != PDFScanSource::FeederBothSides)
    {
        return;
    }

    const PDFWiaAllowedValues allowed = properties.readAllowedValues(WIA_IPS_DOCUMENT_HANDLING_SELECT);
    if (source == PDFScanSource::FeederBothSides)
    {
        properties.writeLong(WIA_IPS_DOCUMENT_HANDLING_SELECT, allowed.kind == PDFWiaAllowedValues::Kind::Flags && allowed.contains(DUPLEX | FRONT_FIRST) ? DUPLEX | FRONT_FIRST : DUPLEX);
        m_isBothSidesRefused = (properties.readLong(WIA_IPS_DOCUMENT_HANDLING_SELECT).value_or(0) & DUPLEX) == 0;
    }
    else if (properties.readLong(WIA_IPS_DOCUMENT_HANDLING_SELECT) && allowed.isWritable)
    {
        properties.writeLong(WIA_IPS_DOCUMENT_HANDLING_SELECT, FRONT_ONLY);
    }

    // The sides are counted; a driver, which counts sheets, is ended by the callback after the last page
    const int pageCount = PDFWiaHelper::getExpectedPageCount(request);
    LONG wanted = pageCount > 0 ? pageCount : ALL_PAGES;
    const PDFWiaAllowedValues allowedPages = properties.readAllowedValues(WIA_IPS_PAGES);
    if (wanted == ALL_PAGES && allowedPages.kind == PDFWiaAllowedValues::Kind::Range && !allowedPages.contains(ALL_PAGES))
    {
        wanted = LONG(allowedPages.maximum);
    }
    properties.set(WIA_IPS_PAGES, wanted);

    // A driver, which allows less pages, ends the transfer after them with a success: the rest of the stack would stay in
    // the feeder and nobody would say it
    m_transferPageCount = properties.readLong(WIA_IPS_PAGES).value_or(1);
    m_isTransferRepeated = m_transferPageCount != ALL_PAGES && (pageCount == 0 || m_transferPageCount < pageCount);
}

void PDFWiaScanSetup::setMissingPages(PDFWiaProperties& properties, int pageCount)
{
    if (pageCount > 0 && pageCount < m_transferPageCount)
    {
        properties.set(WIA_IPS_PAGES, pageCount);
        m_transferPageCount = pageCount;
    }
}

void PDFWiaScanSetup::setPicture(PDFWiaProperties& properties, PDFScanMode mode)
{
    const LONG dataType = PDFWiaHelper::getDataType(mode, properties.readAllowedValues(WIA_IPA_DATATYPE));
    properties.set(WIA_IPA_DATATYPE, dataType);

    // Some drivers offer 48 bits; the depth of the usual ones follows the type and cannot be written
    properties.setExact(WIA_IPA_DEPTH, dataType == WIA_DATA_COLOR ? 24 : dataType == WIA_DATA_GRAYSCALE ? 8 : 1);

    properties.writeGuid(WIA_IPA_FORMAT, WiaImgFmt_BMP);
    properties.setExact(WIA_IPA_TYMED, TYMED_FILE);
    properties.setExact(WIA_IPA_COMPRESSION, WIA_COMPRESSION_NONE);

    // A page is never left out and never cut to more pictures by the driver
    properties.setExact(WIA_IPS_BLANK_PAGES, WIA_BLANK_PAGE_DETECTION_DISABLED);
    properties.setExact(WIA_IPS_AUTO_CROP, WIA_AUTO_CROP_DISABLED);
}

LONG PDFWiaScanSetup::getWholeExtent(PDFWiaProperties& properties, PROPID thousandths, PROPID extent, LONG resolution)
{
    const PDFWiaAllowedValues allowed = properties.readAllowedValues(extent);
    if (allowed.kind == PDFWiaAllowedValues::Kind::Range)
    {
        return LONG(allowed.maximum);
    }
    const std::optional<LONG> length = properties.readLong(thousandths);
    return length && *length > 0 ? PDFWiaHelper::getPixels(*length * PDFWiaHelper::MILLIMETERS_PER_INCH / 1000.0, resolution) : properties.readLong(extent).value_or(1);
}

bool PDFWiaScanSetup::setArea(PDFWiaProperties& properties, const PDFScanSettings& settings)
{
    const LONG resolution = std::max(settings.resolution, 1);
    bool isExact = properties.set(WIA_IPS_XRES, resolution);
    isExact = properties.set(WIA_IPS_YRES, resolution) && isExact;
    const LONG resolutionX = std::max<LONG>(properties.readLong(WIA_IPS_XRES).value_or(resolution), 1);
    const LONG resolutionY = std::max<LONG>(properties.readLong(WIA_IPS_YRES).value_or(resolution), 1);
    m_resolutionX = resolutionX;
    m_resolutionY = resolutionY;

    if (settings.isAutomaticSize && properties.readAllowedValues(WIA_IPS_PAGE_SIZE).contains(WIA_PAGE_AUTO) && properties.readLong(WIA_IPS_PAGE_SIZE))
    {
        properties.writeLong(WIA_IPS_PAGE_SIZE, WIA_PAGE_AUTO);
        if (properties.readLong(WIA_IPS_PAGE_SIZE) == LONG(WIA_PAGE_AUTO))
        {
            return isExact;
        }
    }
    properties.setExact(WIA_IPS_PAGE_SIZE, WIA_PAGE_CUSTOM);

    const QRectF area = settings.area.normalized();
    const bool isWhole = area.isEmpty();
    isExact = properties.set(WIA_IPS_XPOS, isWhole ? 0 : PDFWiaHelper::getPixels(area.left(), resolutionX)) && isExact;
    isExact = properties.set(WIA_IPS_YPOS, isWhole ? 0 : PDFWiaHelper::getPixels(area.top(), resolutionY)) && isExact;
    const LONG width = isWhole ? getWholeExtent(properties, WIA_IPS_MAX_HORIZONTAL_SIZE, WIA_IPS_XEXTENT, resolutionX) : std::max<LONG>(PDFWiaHelper::getPixels(area.width(), resolutionX), 1);
    const LONG height = isWhole ? getWholeExtent(properties, WIA_IPS_MAX_VERTICAL_SIZE, WIA_IPS_YEXTENT, resolutionY) : std::max<LONG>(PDFWiaHelper::getPixels(area.height(), resolutionY), 1);
    isExact = properties.set(WIA_IPS_XEXTENT, width) && isExact;
    isExact = properties.set(WIA_IPS_YEXTENT, height) && isExact;
    return isExact;
}

PDFScannerError PDFWiaScanSetup::apply(PDFWiaProperties& properties, const PDFScanRequest& request)
{
    setPaperSource(properties, request);
    setPicture(properties, request.settings.mode);

    // A value may be refused only because of the neighbors, which were not set yet
    if (!setArea(properties, request.settings))
    {
        setArea(properties, request.settings);
    }

    const std::optional<GUID> format = properties.readGuid(WIA_IPA_FORMAT);
    if (properties.isLost())
    {
        return PDFWiaHelper::createError("settings", properties.getLostResult());
    }
    if (!format || *format != WiaImgFmt_BMP)
    {
        return PDFScannerError(PDFScannerError::Kind::NeedsOwnProgram, QStringLiteral("no BMP"));
    }
    if (m_isBothSidesRefused)
    {
        return PDFScannerError(PDFScannerError::Kind::Failed, QStringLiteral("both sides refused"));
    }
    return PDFScannerError();
}

// ------------------------------------------------------------------ PDFWiaScanState

PDFWiaScanState::PDFWiaScanState(PDFScannedPageReceiver* receiver, const PDFWiaScanSetup& setup, int expectedPageCount, bool isGlass) :
    m_receiver(receiver),
    m_resolutionX(setup.getResolutionX()),
    m_resolutionY(setup.getResolutionY()),
    m_expectedPageCount(expectedPageCount),
    m_isGlass(isGlass)
{

}

void PDFWiaScanState::beginTransfer()
{
    // An error of the transfer before this one (the lamp was not ready) is no error of this one
    QMutexLocker lock(&m_mutex);
    m_isHeard = false;
    m_reportedError = S_OK;
    m_transferErrors.reset();
    m_handlerErrors.reset();
}

void PDFWiaScanState::setAlive()
{
    m_isHeard = true;
    QMutexLocker lock(&m_mutex);
    if (m_receiver)
    {
        // A driver, which tells no percentages, scans when it writes
        m_receiver->setProgress(m_isPercentageTold ? -1 : 0);
        m_isPercentageTold = true;
    }
}

void PDFWiaScanState::tellStatus(HRESULT status)
{
    if (isWarmingUp(status))
    {
        m_receiver->setWarmingUp();
    }
    else
    {
        m_receiver->setProgress(-1);
    }
}

void PDFWiaScanState::handleWarmUp()
{
    // It is the reason of the end only when the driver has told nothing worse
    if (SUCCEEDED(m_reportedError))
    {
        m_reportedError = WIA_ERROR_WARMING_UP;
    }
}

HRESULT PDFWiaScanState::handleMessage(const WiaTransferParams& parameters)
{
    m_isHeard = true;
    QMutexLocker lock(&m_mutex);

    // Only a status has the percentage of the page: 0 of the end of a stream or beside an error is no progress
    const bool isError = FAILED(parameters.hrErrorStatus);
    const bool isStatus = parameters.lMessage == WIA_TRANSFER_MSG_STATUS && !isError && !isWarmingUp(parameters.hrErrorStatus);
    if (!isEnded())
    {
        if (isStatus)
        {
            const int percentage = int(std::clamp<LONG>(parameters.lPercentComplete, 0, 100));
            m_receiver->setProgress(percentage);
            m_isPercentageTold = true;
            if (percentage > m_percentage)
            {
                m_percentage = percentage;
                m_transferErrors.setProgress();
                m_handlerErrors.setProgress();
            }
        }
        else
        {
            tellStatus(parameters.hrErrorStatus);
        }
    }
    if (isEnded())
    {
        dropPage();
        return S_FALSE;
    }

    if (parameters.lMessage == WIA_TRANSFER_MSG_END_OF_STREAM && !isError)
    {
        // After the last page asked for a driver, which counts sheets instead of sides, hears the end before it takes
        // the next sheet in. The glass has no next one, its driver ends by itself.
        if (!finishPage() || (!m_isGlass && isCompleteLocked()))
        {
            return S_FALSE;
        }
    }
    if (parameters.hrErrorStatus == WIA_ERROR_WARMING_UP)
    {
        handleWarmUp();
        return S_OK;
    }
    if (isStatus && m_reportedError == WIA_ERROR_WARMING_UP)
    {
        m_reportedError = S_OK;
    }
    if (isError)
    {
        m_reportedError = parameters.hrErrorStatus;
        return m_transferErrors.handle(parameters.hrErrorStatus);
    }
    return S_OK;
}

HRESULT PDFWiaScanState::handleStatus(HRESULT status, LONG percentage)
{
    m_isHeard = true;
    Q_UNUSED(percentage);
    QMutexLocker lock(&m_mutex);
    if (isEnded())
    {
        return S_FALSE;
    }
    tellStatus(status);
    if (status == WIA_ERROR_WARMING_UP)
    {
        handleWarmUp();
        return S_OK;
    }
    if (FAILED(status))
    {
        m_reportedError = status;
        return m_handlerErrors.handle(status);
    }
    return S_OK;
}

HRESULT PDFWiaScanState::createStream(IStream** stream)
{
    m_isHeard = true;
    QMutexLocker lock(&m_mutex);
    if (isEnded())
    {
        dropPage();
        return S_FALSE;
    }

    // A driver, which does not say the end of a stream, begins the next one. No page follows a lost one and the last
    // one asked for.
    if (!finishPage() || m_isPageLost || isCompleteLocked())
    {
        return S_FALSE;
    }

    std::unique_ptr<PDFScannedRawPage> page = m_receiver->createPage();
    page->format = PDFScannedRawPage::Format::Bmp;
    page->resolutionX = m_resolutionX;
    page->resolutionY = m_resolutionY;
    m_isPercentageTold = false;
    m_page = std::make_shared<PDFWiaPageData>(std::move(page));
    *stream = new PDFWiaPageStream(m_page, shared_from_this());
    return S_OK;
}

std::unique_ptr<PDFScannedRawPage> PDFWiaScanState::takePage()
{
    if (!m_page)
    {
        return nullptr;
    }

    QMutexLocker lock(&m_page->mutex);
    std::unique_ptr<PDFScannedRawPage> page = std::move(m_page->page);
    m_isPageTooLarge = m_isPageTooLarge || m_page->isTooLarge;
    m_isPageLost = m_isPageLost || m_page->isTooLarge;
    const qint64 writtenSize = m_page->writtenSize;
    lock.unlock();
    m_page.reset();

    // What the driver has only reserved is not a part of the page: after a jam it would be black rows
    if (page->data.getSize() > writtenSize)
    {
        page->data.setSize(writtenSize);
    }
    if (page->data.hasFailed())
    {
        m_storageError = PDFScannerError(PDFScannerError::Kind::StorageFailed, page->data.getErrorMessage());
    }
    return page;
}

void PDFWiaScanState::dropPage()
{
    takePage();
}

bool PDFWiaScanState::finishPage()
{
    std::unique_ptr<PDFScannedRawPage> page = takePage();
    if (m_storageError.isError())
    {
        return false;
    }
    if (!page || m_isPageLost || page->data.getSize() == 0)
    {
        // An empty stream: a stop, or a feeder, which has found out that it is empty
        return true;
    }
    const PDFScannedPageCoder::PageCheck check = PDFScannedPageCoder::checkPage(*page);
    if (check != PDFScannedPageCoder::PageCheck::Readable)
    {
        // The driver may still say why (a jam); the scan does not go on with the next page. A header without a height is
        // one, which the driver writes again after the last row: it has not come to it.
        m_isPageTooLarge = m_isPageTooLarge || check == PDFScannedPageCoder::PageCheck::TooLarge;
        m_isPageLost = true;
        return true;
    }

    page->data.seek(0);
    if (!m_receiver->addPage(std::move(page)))
    {
        m_isRefused = true;
        return false;
    }
    ++m_pageCount;
    m_percentage = 0;
    m_reportedError = S_OK;
    m_transferErrors.reset();
    m_handlerErrors.reset();
    return true;
}

PDFScannerError PDFWiaScanState::endTransfer(HRESULT result)
{
    QMutexLocker lock(&m_mutex);
    if (SUCCEEDED(result) && result != S_FALSE && !isEnded())
    {
        // A driver, which has not said the end of its last page
        finishPage();
    }
    dropPage();

    if (isEnded())
    {
        return PDFScannerError();
    }
    if (m_storageError.isError())
    {
        return m_storageError;
    }
    if (m_isRefused)
    {
        return PDFScannerError(PDFScannerError::Kind::InvalidPage, QStringLiteral("page refused"));
    }
    if (isCompleteLocked())
    {
        return PDFScannerError();
    }

    // The driver has often told more than the result of the transfer says (E_FAIL, S_FALSE, our own code of the stream)
    const PDFScannerError::Kind kind = PDFWiaScannerBackend::getErrorKind(result);
    const bool isVague = kind == PDFScannerError::Kind::None || kind == PDFScannerError::Kind::Failed || kind == PDFScannerError::Kind::StorageFailed;
    if (FAILED(m_reportedError) && isVague)
    {
        return PDFWiaHelper::createError("status", m_reportedError);
    }
    if (m_isPageLost && isVague)
    {
        return m_isPageTooLarge ? PDFScannerError(PDFScannerError::Kind::PageTooLarge, QStringLiteral("page over the limits"))
                                : PDFScannerError(PDFScannerError::Kind::InvalidPage, QStringLiteral("page not whole"));
    }
    if (kind == PDFScannerError::Kind::None && m_pageCount == 0)
    {
        // A success without a page: an empty feeder, or a stop by a button of the scanner
        return result == S_OK && !m_isGlass ? PDFScannerError(PDFScannerError::Kind::FeederEmpty, QStringLiteral("no page")) : PDFWiaHelper::createError("Download without a page", result);
    }
    return kind == PDFScannerError::Kind::None ? PDFScannerError() : PDFWiaHelper::createError("Download", result);
}

bool PDFWiaScanState::isComplete() const
{
    QMutexLocker lock(&m_mutex);
    return isCompleteLocked();
}

int PDFWiaScanState::getPageCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_pageCount;
}

void PDFWiaScanState::detach()
{
    // Waits for a callback, which is still inside
    QMutexLocker lock(&m_mutex);
    dropPage();
    m_receiver = nullptr;
}

// ------------------------------------------------------------------ PDFWiaPageStream

HRESULT PDFWiaPageStream::QueryInterface(REFIID iid, void** object)
{
    if (!object)
    {
        return E_POINTER;
    }
    if (iid == __uuidof(IUnknown) || iid == __uuidof(ISequentialStream) || iid == __uuidof(IStream))
    {
        *object = static_cast<IStream*>(this);
        AddRef();
        return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
}

ULONG PDFWiaPageStream::Release()
{
    const ULONG count = --m_referenceCount;
    if (count == 0)
    {
        delete this;
    }
    return count;
}

HRESULT PDFWiaPageStream::Read(void* data, ULONG size, ULONG* readSize)
{
    if (readSize)
    {
        *readSize = 0;
    }
    if (!data)
    {
        return STG_E_INVALIDPOINTER;
    }
    QMutexLocker lock(&m_data->mutex);
    if (!m_data->page)
    {
        return STG_E_REVERTED;
    }
    const qint64 count = m_data->page->data.read(data, size);
    if (count < 0)
    {
        return STG_E_READFAULT;
    }
    if (readSize)
    {
        *readSize = ULONG(count);
    }
    return count == qint64(size) ? S_OK : S_FALSE;
}

HRESULT PDFWiaPageStream::Write(const void* data, ULONG size, ULONG* writtenSize)
{
    if (writtenSize)
    {
        *writtenSize = 0;
    }
    if (!data)
    {
        return STG_E_INVALIDPOINTER;
    }
    m_state->setAlive();

    QMutexLocker lock(&m_data->mutex);
    if (!m_data->page)
    {
        return STG_E_REVERTED;
    }
    PDFScannedRawData& pageData = m_data->page->data;
    if (qint64(size) > PDFScannedRawData::MAXIMUM_SIZE - pageData.getPosition())
    {
        m_data->isTooLarge = true;
        return STG_E_MEDIUMFULL;
    }
    if (!pageData.write(data, size))
    {
        return STG_E_MEDIUMFULL;
    }
    m_data->writtenSize = std::max(m_data->writtenSize, pageData.getPosition());
    if (writtenSize)
    {
        *writtenSize = size;
    }
    return S_OK;
}

HRESULT PDFWiaPageStream::Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* position)
{
    QMutexLocker lock(&m_data->mutex);
    if (!m_data->page)
    {
        return STG_E_REVERTED;
    }
    PDFScannedRawData& pageData = m_data->page->data;
    qint64 base = 0;
    switch (origin)
    {
        case STREAM_SEEK_SET:
            break;
        case STREAM_SEEK_CUR:
            base = pageData.getPosition();
            break;
        case STREAM_SEEK_END:
            base = pageData.getSize();
            break;
        default:
            return STG_E_INVALIDFUNCTION;
    }
    if (move.QuadPart < -base || move.QuadPart > PDFScannedRawData::MAXIMUM_SIZE - base || !pageData.seek(base + move.QuadPart))
    {
        return STG_E_INVALIDFUNCTION;
    }
    if (position)
    {
        position->QuadPart = ULONGLONG(pageData.getPosition());
    }
    return S_OK;
}

HRESULT PDFWiaPageStream::SetSize(ULARGE_INTEGER size)
{
    QMutexLocker lock(&m_data->mutex);
    if (!m_data->page)
    {
        return STG_E_REVERTED;
    }
    if (size.QuadPart > ULONGLONG(PDFScannedRawData::MAXIMUM_SIZE))
    {
        m_data->isTooLarge = true;
        return STG_E_MEDIUMFULL;
    }
    return m_data->page->data.setSize(qint64(size.QuadPart)) ? S_OK : STG_E_MEDIUMFULL;
}

HRESULT PDFWiaPageStream::Stat(STATSTG* information, DWORD flags)
{
    Q_UNUSED(flags);
    if (!information)
    {
        return STG_E_INVALIDPOINTER;
    }
    QMutexLocker lock(&m_data->mutex);
    if (!m_data->page)
    {
        return STG_E_REVERTED;
    }
    *information = STATSTG();
    information->type = STGTY_STREAM;
    information->cbSize.QuadPart = ULONGLONG(m_data->page->data.getSize());
    information->grfMode = STGM_READWRITE;
    return S_OK;
}

HRESULT PDFWiaPageStream::Clone(IStream** clone)
{
    if (clone)
    {
        *clone = nullptr;
    }
    return E_NOTIMPL;
}

// ------------------------------------------------------------------ PDFWiaTransferCallback

HRESULT PDFWiaTransferCallback::QueryInterface(REFIID iid, void** object)
{
    if (!object)
    {
        return E_POINTER;
    }
    *object = nullptr;
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IWiaTransferCallback))
    {
        *object = static_cast<IWiaTransferCallback*>(this);
    }
    else if (iid == __uuidof(IWiaAppErrorHandler))
    {
        // Windows asks at the begin of the transfer; it says nothing about the driver
        if (m_isErrorHandlerUsed)
        {
            *object = static_cast<IWiaAppErrorHandler*>(this);
        }
    }
    if (!*object)
    {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

ULONG PDFWiaTransferCallback::Release()
{
    const ULONG count = --m_referenceCount;
    if (count == 0)
    {
        delete this;
    }
    return count;
}

HRESULT PDFWiaTransferCallback::TransferCallback(LONG flags, WiaTransferParams* parameters)
{
    Q_UNUSED(flags);
    return parameters ? m_state->handleMessage(*parameters) : E_POINTER;
}

HRESULT PDFWiaTransferCallback::GetNextStream(LONG flags, BSTR itemName, BSTR fullItemName, IStream** destination)
{
    Q_UNUSED(flags);
    Q_UNUSED(itemName);
    Q_UNUSED(fullItemName);
    if (!destination)
    {
        return E_POINTER;
    }
    *destination = nullptr;
    return m_state->createStream(destination);
}

HRESULT PDFWiaTransferCallback::GetWindow(HWND* window)
{
    // There is no window, to which another one could belong
    if (!window)
    {
        return E_POINTER;
    }
    *window = nullptr;
    return S_OK;
}

HRESULT PDFWiaTransferCallback::ReportStatus(LONG flags, IWiaItem2* item, HRESULT status, LONG percentage)
{
    // WIA_STATUS_NOT_HANDLED is never returned: it gives the message to the windows of the driver and of Windows
    Q_UNUSED(flags);
    Q_UNUSED(item);
    return m_state->handleStatus(status, percentage);
}

// ------------------------------------------------------------------ PDFWiaSystem

PDFWiaSystem::~PDFWiaSystem() = default;

long PDFWiaSystem::createDeviceManager(IWiaDevMgr2** manager)
{
    return CoCreateInstance(CLSID_WiaDevMgr2, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(manager));
}

void PDFWiaSystem::pause(int milliseconds)
{
    QThread::msleep(ulong(milliseconds));
}

// ------------------------------------------------------------------ PDFWiaScannerBackend

PDFWiaScannerBackend::PDFWiaScannerBackend() :
    PDFWiaScannerBackend(std::make_unique<PDFWiaSystem>(), IS_ERROR_HANDLER_USED)
{

}

PDFWiaScannerBackend::PDFWiaScannerBackend(std::unique_ptr<PDFWiaSystem> system, bool isErrorHandlerUsed) :
    m_system(std::move(system)),
    m_isErrorHandlerUsed(isErrorHandlerUsed)
{

}

PDFWiaScannerBackend::~PDFWiaScannerBackend() = default;

PDFScannerError::Kind PDFWiaScannerBackend::getErrorKind(long result)
{
    using Kind = PDFScannerError::Kind;

    switch (result)
    {
        case WIA_STATUS_END_OF_MEDIA:
        case WIA_ERROR_PAPER_EMPTY:
            return Kind::FeederEmpty;

        case WIA_ERROR_PAPER_JAM:
        case WIA_ERROR_PAPER_PROBLEM:
            return Kind::PaperJam;

        case WIA_ERROR_MULTI_FEED:
            return Kind::MultipleFeed;

        case WIA_ERROR_COVER_OPEN:
            return Kind::CoverOpen;

        case WIA_ERROR_WARMING_UP:
            return Kind::WarmingUp;

        case WIA_ERROR_BUSY:
        case WIA_ERROR_DEVICE_LOCKED:
        case WIA_ERROR_NETWORK_RESERVATION_FAILED:
        case __HRESULT_FROM_WIN32(ERROR_BUSY):
        case __HRESULT_FROM_WIN32(ERROR_DEVICE_IN_USE):
        case __HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION):
        case RPC_E_SERVERCALL_RETRYLATER:
            return Kind::Busy;

        case WIA_ERROR_OFFLINE:
        case WIA_ERROR_ITEM_DELETED:
        case WIA_ERROR_DEVICE_COMMUNICATION:
        case WIA_S_NO_DEVICE_AVAILABLE:         // The number is also the one of the counter of a printer in a scanner, which is never used
        case __HRESULT_FROM_WIN32(ERROR_DEV_NOT_EXIST):
        case __HRESULT_FROM_WIN32(ERROR_NO_SUCH_DEVICE):
        case __HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED):
        case __HRESULT_FROM_WIN32(ERROR_NOT_READY):
            return Kind::DeviceNotFound;

        case WIA_ERROR_USER_INTERVENTION:
        case WIA_ERROR_INVALID_DRIVER_RESPONSE:
        case E_NOTIMPL:
        case E_NOINTERFACE:
            return Kind::NeedsOwnProgram;

        case E_ACCESSDENIED:
            return Kind::AccessDenied;

        case __HRESULT_FROM_WIN32(ERROR_TIMEOUT):
        case __HRESULT_FROM_WIN32(ERROR_SEM_TIMEOUT):
        case RPC_E_TIMEOUT:
            return Kind::NotResponding;

        case STG_E_MEDIUMFULL:
        case STG_E_WRITEFAULT:
        case __HRESULT_FROM_WIN32(ERROR_DISK_FULL):
        case __HRESULT_FROM_WIN32(ERROR_HANDLE_DISK_FULL):
            return Kind::StorageFailed;

        // The service does not run, is disabled, or has ended during the call
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_DISABLED):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_NOT_ACTIVE):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_REQUEST_TIMEOUT):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_ALREADY_RUNNING):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_CANNOT_ACCEPT_CTRL):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_DEPENDENCY_FAIL):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_DEPENDENCY_DELETED):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_LOGON_FAILED):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_START_HANG):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_NEVER_STARTED):
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_SPECIFIC_ERROR):
        case __HRESULT_FROM_WIN32(ERROR_SHUTDOWN_IN_PROGRESS):
        case __HRESULT_FROM_WIN32(RPC_S_SERVER_UNAVAILABLE):
        case __HRESULT_FROM_WIN32(RPC_S_CALL_FAILED):
        case __HRESULT_FROM_WIN32(RPC_S_CALL_FAILED_DNE):
        case CO_E_SERVER_EXEC_FAILURE:
        case CO_E_SERVER_STOPPING:
        case CO_E_OBJNOTCONNECTED:
        case RPC_E_DISCONNECTED:
        case RPC_E_SERVER_DIED:
        case RPC_E_SERVER_DIED_DNE:
            return Kind::ServiceDisabled;

        // A Windows without this part (a server), or without its service
        case REGDB_E_CLASSNOTREG:
        case __HRESULT_FROM_WIN32(ERROR_SERVICE_DOES_NOT_EXIST):
            return Kind::NotAvailable;

        default:
            // Also WIA_ERROR_GENERAL_ERROR, WIA_ERROR_INVALID_COMMAND, WIA_ERROR_INCORRECT_HARDWARE_SETTING,
            // WIA_ERROR_EXCEPTION_IN_DRIVER, WIA_ERROR_LAMP_OFF, WIA_ERROR_DESTINATION: nothing better can be said
            return FAILED(result) ? Kind::Failed : Kind::None;
    }
}

PDFScannerError PDFWiaScannerBackend::getAvailability() const
{
    // WIA is a part of Windows; a service, which does not run, is found by the search
    return PDFScannerError();
}

bool PDFWiaScannerBackend::isSearchConcurrent() const
{
    return true;
}

void PDFWiaScannerBackend::initializeThread(ThreadRole role)
{
    Q_UNUSED(role);

    // Windows itself would show a window for a drive without a medium, or for a library it cannot load. Every thread of
    // the service comes here first.
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, nullptr);
    PDFWiaApartment::s_isEntered = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED | COINIT_DISABLE_OLE1DDE));
}

void PDFWiaScannerBackend::finalizeThread(ThreadRole role)
{
    Q_UNUSED(role);
    if (PDFWiaApartment::s_isEntered)
    {
        PDFWiaApartment::s_isEntered = false;
        CoUninitialize();
    }
}

long PDFWiaScannerBackend::connect(IWiaDevMgr2** manager, const PDFScannedPageReceiver* receiver) const
{
    HRESULT result = E_FAIL;
    for (int i = 0; i < CONNECTION_ATTEMPT_COUNT; ++i)
    {
        if (i > 0)
        {
            m_system->pause(CONNECTION_PAUSE);
        }
        result = m_system->createDeviceManager(manager);
        if (!PDFWiaHelper::isServiceStarting(result) || (receiver && receiver->isCanceled()))
        {
            break;
        }
    }
    return result;
}

PDFScannerBackend::DeviceList PDFWiaScannerBackend::listDevices()
{
    DeviceList list;
    ComPtr<IWiaDevMgr2> manager;
    HRESULT result = connect(&manager, nullptr);
    if (FAILED(result))
    {
        list.error = PDFWiaHelper::createError("CoCreateInstance", result);
        return list;
    }

    ComPtr<IEnumWIA_DEV_INFO> enumerator;
    result = manager->EnumDeviceInfo(WIA_DEVINFO_ENUM_LOCAL, &enumerator);
    if (FAILED(result) && result != WIA_S_NO_DEVICE_AVAILABLE)
    {
        list.error = PDFWiaHelper::createError("EnumDeviceInfo", result);
        return list;
    }

    ComPtr<IWiaPropertyStorage> storage;
    ULONG count = 0;
    for (int i = 0; i < MAXIMUM_ITEM_COUNT && enumerator && enumerator->Next(1, storage.ReleaseAndGetAddressOf(), &count) == S_OK && storage; ++i)
    {
        // A camera is no scanner; a scanner, which cannot say its identifier, cannot be opened
        PDFWiaProperties properties(storage.Get());
        PDFScannerDevice device;
        device.id = properties.readText(WIA_DIP_DEV_ID);
        if (HIWORD(properties.readLong(WIA_DIP_DEV_TYPE).value_or(0)) != StiDeviceTypeScanner || device.id.isEmpty())
        {
            continue;
        }
        device.manufacturer = PDFScannerDevice::cleanText(properties.readText(WIA_DIP_VEND_DESC));
        device.model = PDFScannerDevice::cleanText(properties.readText(WIA_DIP_DEV_DESC));
        device.name = PDFScannerDevice::cleanText(properties.readText(WIA_DIP_DEV_NAME));
        if (device.name.isEmpty())
        {
            device.name = device.model.isEmpty() ? device.manufacturer : device.model;
        }
        list.devices.push_back(std::move(device));
    }
    return list;
}

PDFScannerBackend::CapabilitiesResult PDFWiaScannerBackend::getCapabilities(const QString& deviceId)
{
    CapabilitiesResult capabilities;
    ComPtr<IWiaDevMgr2> manager;
    HRESULT result = connect(&manager, nullptr);
    if (FAILED(result))
    {
        capabilities.error = PDFWiaHelper::createError("CoCreateInstance", result);
        return capabilities;
    }
    ComPtr<IWiaItem2> root;
    result = PDFWiaHelper::openDevice(manager.Get(), deviceId, &root);
    if (FAILED(result))
    {
        capabilities.error = PDFWiaHelper::createError("CreateDevice", result);
        return capabilities;
    }

    for (const PDFScanSource source : { PDFScanSource::Automatic, PDFScanSource::Flatbed, PDFScanSource::Feeder })
    {
        ComPtr<IWiaItem2> item;
        result = PDFWiaHelper::findItem(root.Get(), source, &item);
        if (FAILED(result))
        {
            capabilities.capabilities.sources.clear();
            capabilities.error = PDFWiaHelper::createError("EnumChildItems", result);
            return capabilities;
        }
        if (!item)
        {
            continue;
        }

        PDFWiaProperties properties(item.Get());
        std::optional<PDFScanSourceCapabilities> sourceCapabilities = PDFWiaHelper::readSource(source, properties);
        const bool isBothSidesOffered = sourceCapabilities && source == PDFScanSource::Feeder && PDFWiaHelper::isBothSidesOffered(properties, root.Get());
        if (properties.isLost())
        {
            // What was read before it is worth nothing: the scanner went away meanwhile
            capabilities.capabilities.sources.clear();
            capabilities.error = PDFWiaHelper::createError("ReadMultiple", properties.getLostResult());
            return capabilities;
        }
        if (sourceCapabilities)
        {
            capabilities.capabilities.sources.push_back(*sourceCapabilities);
        }
        if (isBothSidesOffered)
        {
            sourceCapabilities->source = PDFScanSource::FeederBothSides;
            capabilities.capabilities.sources.push_back(*sourceCapabilities);
        }
    }

    if (capabilities.capabilities.sources.empty())
    {
        capabilities.error = PDFScannerError(PDFScannerError::Kind::NeedsOwnProgram, QStringLiteral("no usable source"));
    }
    return capabilities;
}

PDFScannerError PDFWiaScannerBackend::scan(const PDFScanRequest& request, PDFScannedPageReceiver* receiver)
{
    ComPtr<IWiaDevMgr2> manager;
    HRESULT result = connect(&manager, receiver);
    if (FAILED(result))
    {
        return PDFWiaHelper::createError("CoCreateInstance", result);
    }
    receiver->setProgress(-1);
    ComPtr<IWiaItem2> root;
    result = PDFWiaHelper::openDevice(manager.Get(), request.deviceId, &root);
    if (FAILED(result))
    {
        return PDFWiaHelper::createError("CreateDevice", result);
    }
    ComPtr<IWiaItem2> item;
    result = PDFWiaHelper::findItem(root.Get(), request.settings.source, &item);
    if (FAILED(result) || !item)
    {
        return FAILED(result) ? PDFWiaHelper::createError("EnumChildItems", result) : PDFScannerError(PDFScannerError::Kind::Failed, QStringLiteral("no such source"));
    }
    if (receiver->isCanceled())
    {
        return PDFScannerError();
    }

    PDFWiaProperties properties(item.Get());
    PDFWiaScanSetup setup;
    const PDFScannerError setupError = properties.isValid() ? setup.apply(properties, request) : PDFScannerError(PDFScannerError::Kind::NeedsOwnProgram, QStringLiteral("no properties"));
    if (setupError.isError())
    {
        return setupError;
    }
    receiver->setProgress(-1);

    std::shared_ptr<PDFWiaPublishedTransfer> transfer = std::make_shared<PDFWiaPublishedTransfer>();
    result = item.As(&transfer->transfer);
    if (FAILED(result))
    {
        return PDFWiaHelper::createError("IWiaTransfer", result);
    }
    const int expectedPageCount = PDFWiaHelper::getExpectedPageCount(request);
    const bool isGlass = request.settings.source == PDFScanSource::Flatbed;
    const std::shared_ptr<PDFWiaScanState> state = std::make_shared<PDFWiaScanState>(receiver, setup, expectedPageCount, isGlass);
    transfer->state = state;
    {
        QMutexLocker lock(&m_mutex);
        m_transfer = transfer;
    }

    // A stop before the publication is seen here, a later one calls Cancel
    PDFScannerError error;
    bool isNextTransfer = !receiver->isCanceled();
    while (isNextTransfer)
    {
        const int pageCount = state->getPageCount();
        setup.setMissingPages(properties, expectedPageCount - pageCount);
        state->beginTransfer();
        if (receiver->isCanceled())
        {
            // A stop between two transfers was said to a driver, which was doing nothing, and only once
            break;
        }
        ComPtr<PDFWiaTransferCallback> callback;
        callback.Attach(new PDFWiaTransferCallback(state, m_isErrorHandlerUsed));
        result = transfer->transfer->Download(0, callback.Get());
        error = state->endTransfer(result);
        if (error.kind == PDFScannerError::Kind::WarmingUp)
        {
            // The driver has not waited for its lamp: the pages, which came before, stay
            isNextTransfer = receiver->waitForWarmUp();
        }
        else
        {
            isNextTransfer = setup.isTransferRepeated() && !error.isError() && !receiver->isCanceled() && !state->isComplete() && state->getPageCount() > pageCount;
        }
    }

    // Nobody touches the receiver from now on
    state->detach();
    {
        QMutexLocker lock(&m_mutex);
        m_transfer.reset();
        m_condition.wakeAll();
    }
    return error;
}

void PDFWiaScannerBackend::cancel()
{
    QMutexLocker lock(&m_mutex);
    const std::shared_ptr<PDFWiaPublishedTransfer> transfer = m_transfer;
    for (int i = 0; transfer && m_transfer == transfer && i < CANCEL_ATTEMPT_COUNT; ++i)
    {
        // Between the publication and the begin of the work the driver knows nothing about the transfer and forgets the
        // stop; the callback would tell it only with its first message, some seconds later
        const bool isHeard = transfer->state->isHeard();
        lock.unlock();
        transfer->transfer->Cancel();
        lock.relock();
        if (isHeard)
        {
            break;
        }
        if (m_transfer == transfer)
        {
            PDFThreadAnnotations::wait(m_condition, &m_mutex, QDeadlineTimer(CANCEL_PAUSE));
        }
    }
}

}   // namespace pdf
