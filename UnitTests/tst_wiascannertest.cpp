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

// The scanners of Windows (PDFWiaScannerBackend, GUI_overhaul/newapp_tools_scan.md 3, 6.2, 6.3) without a scanner: the
// tests give the backend their own device manager of WIA, so the search, the settings and the whole transfer run over
// fake COM objects. The fake driver behaves as the one of the try-out of 2026-12-25 (its messages, its percentages, the
// recomputed extents). The numbers of the errors and of the constants are those of the headers of the SDK (WiaDef.h).
//
// Every fake function which would open a window counts its calls; the fixture wants none, and no COM object left.

#include "pdfscannerservice.h"
#include "pdfwiascanner.h"

#include <QSemaphore>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <objbase.h>
#include <propidl.h>
#include <sti.h>
#include <wia.h>
#include <wrl/client.h>

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <thread>
#include <variant>

using Kind = pdf::PDFScannerError::Kind;
using Microsoft::WRL::ComPtr;

// ------------------------------------------------------------------ the fake WIA

class FakeDownload;

/// A property of a fake item
struct FakeProperty
{
    std::variant<LONG, GUID, QString> value = LONG(0);
    ULONG flags = WIA_PROP_RW | WIA_PROP_NONE;
    std::vector<LONG> attributes;       ///< As WIA gives them: a range = minimum, nominal, maximum, step; a list = count, nominal, values; flags = nominal, flags
    HRESULT writeResult = S_OK;
    std::optional<LONG> forced;         ///< The driver accepts every value and has this one
    int refusalCount = 0;               ///< So many settings are refused first

    static FakeProperty createList(LONG value, std::vector<LONG> values)
    {
        values.insert(values.begin(), { LONG(values.size()), value });
        return FakeProperty{ value, WIA_PROP_RW | WIA_PROP_LIST, values };
    }
    static FakeProperty createRange(LONG value, LONG minimum, LONG maximum, LONG step = 1) { return FakeProperty{ value, WIA_PROP_RW | WIA_PROP_RANGE, { minimum, value, maximum, step } }; }
    static FakeProperty createFlags(LONG value, LONG flags) { return FakeProperty{ value, WIA_PROP_RW | WIA_PROP_FLAG, { value, flags } }; }
    static FakeProperty createFixed(LONG value) { return FakeProperty{ value, WIA_PROP_READ | WIA_PROP_NONE, { } }; }
};

using FakeProperties = std::map<PROPID, FakeProperty>;

struct FakeSource
{
    GUID category = WIA_CATEGORY_FLATBED;
    FakeProperties properties;
};

struct FakeDevice
{
    LONG type = MAKELONG(0, StiDeviceTypeScanner);
    QString id;
    QString name;
    QString manufacturer;
    QString model;
    HRESULT openResult = S_OK;
    FakeProperties rootProperties;
    std::vector<FakeSource> sources;
};

/// What the tests set and what they read. The fake objects hold it by a pointer: it outlives the backend.
class FakeWorld
{
public:
    std::vector<FakeDevice> devices;
    std::vector<HRESULT> managerResults;    ///< The answers of the service one after another, then S_OK
    HRESULT listResult = S_OK;
    HRESULT propertyResult = S_OK;          ///< Of every question and setting of a property of a source from now on
    std::function<HRESULT(FakeDownload&)> driver;
    bool isEndless = false;                 ///< The enumerators begin again after their last item

    std::atomic<int> objectCount = 0;
    std::atomic<int> windowCount = 0;       ///< Calls, which would open a window
    std::atomic<int> cancelCount = 0;
    int managerCount = 0;
    int pauseCount = 0;
    int propertyCallCount = 0;
    int itemCount = 0;                      ///< Items the enumerators have given
    int downloadCount = 0;
    std::vector<std::pair<PROPID, LONG>> writes;    ///< Settings in their order (the format has the value 0)

    QSemaphore canceled;                    ///< IWiaTransfer::Cancel was called
    std::atomic<bool> isCanceled = false;
    QSemaphore entered;                     ///< The driver tells the test where it is

    LONG getLast(PROPID id) const
    {
        for (auto it = writes.crbegin(); it != writes.crend(); ++it)
        {
            if (it->first == id)
            {
                return it->second;
            }
        }
        return -1;
    }
    std::vector<PROPID> getWrittenIds() const
    {
        std::vector<PROPID> ids;
        for (const auto& [id, value] : writes)
        {
            ids.push_back(id);
        }
        return ids;
    }
};

/// A fake COM object
template<typename... Interfaces>
class FakeObject : public Interfaces...
{
public:
    explicit FakeObject(FakeWorld* world) : m_world(world) { ++m_world->objectCount; }
    virtual ~FakeObject() { --m_world->objectCount; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
    {
        void* result = nullptr;
        ((iid == __uuidof(Interfaces) ? void(result = static_cast<Interfaces*>(this)) : void()), ...);
        if (iid == __uuidof(IUnknown))
        {
            result = getUnknown<Interfaces...>();
        }
        *object = result;
        if (!result)
        {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_count; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG count = --m_count;
        if (count == 0)
        {
            delete this;
        }
        return count;
    }

protected:
    template<typename First, typename...>
    void* getUnknown() { return static_cast<First*>(this); }

    FakeWorld* m_world = nullptr;

private:
    std::atomic<ULONG> m_count = 1;
};

/// An enumerator of WIA (scanners, items)
template<typename Enumerator, typename Item>
class FakeEnumerator final : public FakeObject<Enumerator>
{
public:
    FakeEnumerator(FakeWorld* world, std::vector<ComPtr<Item>> items) : FakeObject<Enumerator>(world), m_items(std::move(items)) { }

    HRESULT STDMETHODCALLTYPE Next(ULONG count, Item** item, ULONG* fetched) override
    {
        *item = nullptr;
        *fetched = 0;
        // An endless one ends after all, so that the test does
        static constexpr int ENDLESS_COUNT = 5000;
        if (this->m_world->isEndless && m_index >= m_items.size() && this->m_world->itemCount < ENDLESS_COUNT)
        {
            m_index = 0;
        }
        if (count != 1 || m_index >= m_items.size())
        {
            return S_FALSE;
        }
        ++this->m_world->itemCount;
        *fetched = 1;
        return m_items[m_index++].CopyTo(item);
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Reset() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Clone(Enumerator**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCount(ULONG*) override { return E_NOTIMPL; }

private:
    std::vector<ComPtr<Item>> m_items;
    size_t m_index = 0;
};

/// The properties of a scanner in the list, of its root or of a source
template<typename... Others>
class FakeStorage : public FakeObject<IWiaPropertyStorage, Others...>
{
public:
    FakeStorage(FakeWorld* world, FakeProperties properties, bool isSource) :
        FakeObject<IWiaPropertyStorage, Others...>(world),
        m_properties(std::move(properties)),
        m_isSource(isSource)
    {

    }

    HRESULT STDMETHODCALLTYPE ReadMultiple(ULONG count, const PROPSPEC specifications[], PROPVARIANT values[]) override
    {
        values[0] = PROPVARIANT();
        if (const HRESULT result = begin(); FAILED(result))
        {
            return result;
        }
        auto it = m_properties.find(specifications[0].propid);
        if (count != 1 || it == m_properties.end())
        {
            return S_FALSE;
        }
        const auto& value = it->second.value;
        if (const LONG* number = std::get_if<LONG>(&value))
        {
            values[0].vt = VT_I4;
            values[0].lVal = *number;
        }
        else if (const GUID* guid = std::get_if<GUID>(&value))
        {
            values[0].vt = VT_CLSID;
            values[0].puuid = static_cast<GUID*>(CoTaskMemAlloc(sizeof(GUID)));
            *values[0].puuid = *guid;
        }
        else
        {
            const QString text = std::get<QString>(value);
            values[0].vt = VT_BSTR;
            values[0].bstrVal = SysAllocStringLen(reinterpret_cast<const OLECHAR*>(text.utf16()), UINT(text.size()));
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE WriteMultiple(ULONG count, const PROPSPEC specifications[], const PROPVARIANT values[], PROPID) override
    {
        const PROPID id = specifications[0].propid;
        this->m_world->writes.emplace_back(id, values[0].vt == VT_I4 ? values[0].lVal : 0);
        if (const HRESULT result = begin(); FAILED(result))
        {
            return result;
        }
        auto it = m_properties.find(id);
        if (count != 1 || it == m_properties.end())
        {
            return E_INVALIDARG;
        }
        FakeProperty& property = it->second;
        if (FAILED(property.writeResult) || property.refusalCount > 0)
        {
            --property.refusalCount;
            return FAILED(property.writeResult) ? property.writeResult : E_INVALIDARG;
        }
        if (!(property.flags & WIA_PROP_WRITE))
        {
            return E_ACCESSDENIED;
        }
        if (values[0].vt == VT_CLSID)
        {
            property.value = *values[0].puuid;
            return S_OK;
        }
        const LONG value = values[0].lVal;
        const bool isRange = (property.flags & WIA_PROP_RANGE) != 0;
        if ((isRange && (value < property.attributes[WIA_RANGE_MIN] || value > property.attributes[WIA_RANGE_MAX])) ||
            ((property.flags & WIA_PROP_LIST) && std::find(property.attributes.begin() + WIA_LIST_VALUES, property.attributes.end(), value) == property.attributes.end()))
        {
            return E_INVALIDARG;
        }
        property.value = property.forced.value_or(value);
        update(id);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyAttributes(ULONG, PROPSPEC specifications[], ULONG flags[], PROPVARIANT values[]) override
    {
        values[0] = PROPVARIANT();
        flags[0] = 0;
        if (const HRESULT result = begin(); FAILED(result))
        {
            return result;
        }
        auto it = m_properties.find(specifications[0].propid);
        if (it == m_properties.end())
        {
            return S_FALSE;
        }
        flags[0] = it->second.flags;
        const std::vector<LONG>& attributes = it->second.attributes;
        if (!attributes.empty())
        {
            values[0].vt = VT_VECTOR | VT_I4;
            values[0].cal.cElems = ULONG(attributes.size());
            values[0].cal.pElems = static_cast<LONG*>(CoTaskMemAlloc(attributes.size() * sizeof(LONG)));
            std::copy(attributes.begin(), attributes.end(), values[0].cal.pElems);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DeleteMultiple(ULONG, const PROPSPEC[]) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE ReadPropertyNames(ULONG, const PROPID[], LPOLESTR[]) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE WritePropertyNames(ULONG, const PROPID[], const LPOLESTR[]) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DeletePropertyNames(ULONG, const PROPID[]) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Enum(IEnumSTATPROPSTG**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetTimes(const FILETIME*, const FILETIME*, const FILETIME*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetClass(REFCLSID) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Stat(STATPROPSETSTG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCount(ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPropertyStream(GUID*, IStream**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPropertyStream(GUID*, IStream*) override { return E_NOTIMPL; }

    LONG getNumber(PROPID id) const { return std::get<LONG>(m_properties.at(id).value); }

private:
    HRESULT begin()
    {
        if (m_isSource)
        {
            ++this->m_world->propertyCallCount;
            return this->m_world->propertyResult;
        }
        return S_OK;
    }

    /// A resolution recomputes the area and its limits, a position the limit of the extent, as the real driver did
    void update(PROPID id)
    {
        const bool isX = id == WIA_IPS_XRES || id == WIA_IPS_XPOS;
        auto extent = m_properties.find(isX ? WIA_IPS_XEXTENT : WIA_IPS_YEXTENT);
        auto size = m_properties.find(isX ? WIA_IPS_MAX_HORIZONTAL_SIZE : WIA_IPS_MAX_VERTICAL_SIZE);
        if ((id != WIA_IPS_XRES && id != WIA_IPS_YRES && id != WIA_IPS_XPOS && id != WIA_IPS_YPOS) || extent == m_properties.end() || size == m_properties.end() || extent->second.attributes.size() != 4)
        {
            return;
        }
        const LONG whole = LONG(qint64(std::get<LONG>(size->second.value)) * getNumber(isX ? WIA_IPS_XRES : WIA_IPS_YRES) / 1000);
        const LONG maximum = whole - getNumber(isX ? WIA_IPS_XPOS : WIA_IPS_YPOS);
        extent->second.attributes[WIA_RANGE_MAX] = maximum;
        extent->second.value = maximum;
    }

    FakeProperties m_properties;
    bool m_isSource = false;
};

/// The driver of a transfer: what a test lets it do, in terms of the messages of WIA
class FakeDownload
{
public:
    FakeDownload(FakeWorld* world, FakeStorage<IWiaItem2, IWiaTransfer>* item, IWiaTransferCallback* callback) : world(world), item(item), callback(callback) { }

    LONG get(PROPID id) const { return item->getNumber(id); }

    HRESULT sendMessage(LONG message, LONG percentage = 0, HRESULT status = S_OK)
    {
        WiaTransferParams parameters = { };
        parameters.lMessage = message;
        parameters.lPercentComplete = percentage;
        parameters.hrErrorStatus = status;
        return callback->TransferCallback(0, &parameters);
    }
    HRESULT sendStatus(LONG percentage) { return sendMessage(WIA_TRANSFER_MSG_STATUS, percentage); }
    HRESULT endStream() { return sendMessage(WIA_TRANSFER_MSG_END_OF_STREAM); }

    HRESULT openStream()
    {
        stream.Reset();
        BSTR name = SysAllocString(L"Flatbed");
        const HRESULT result = callback->GetNextStream(0, name, name, &stream);
        SysFreeString(name);
        return result;
    }

    /// Writes by pieces, before each a seek to its position
    HRESULT write(const QByteArray& bytes)
    {
        static constexpr qsizetype PIECE = 4096;
        for (qsizetype i = 0; i < bytes.size(); i += PIECE)
        {
            const ULONG size = ULONG(std::min(PIECE, bytes.size() - i));
            LARGE_INTEGER position = { };
            position.QuadPart = i;
            ULONG written = 0;
            HRESULT result = stream->Seek(position, STREAM_SEEK_SET, nullptr);
            result = FAILED(result) ? result : stream->Write(bytes.constData() + i, size, &written);
            if (FAILED(result) || written != size)
            {
                return FAILED(result) ? result : STG_E_WRITEFAULT;
            }
        }
        return S_OK;
    }

    /// One page as the real driver sent it: half of the percentages before the first byte. \returns S_OK, or how the
    /// application has ended it
    HRESULT sendPage(const QByteArray& bytes)
    {
        HRESULT result = openStream();
        for (const LONG percentage : { 0, 25, 49 })
        {
            result = result == S_OK ? sendStatus(percentage) : result;
        }
        if (result == S_OK)
        {
            result = write(bytes);
        }
        for (const LONG percentage : { 50, 100 })
        {
            result = result == S_OK ? sendStatus(percentage) : result;
        }
        stream.Reset();
        const HRESULT endResult = endStream();
        return result == S_OK ? endResult : result;
    }

    /// The driver works until Cancel
    void waitForCancel() { world->canceled.tryAcquire(1, 30000); }

    FakeWorld* world = nullptr;
    FakeStorage<IWiaItem2, IWiaTransfer>* item = nullptr;
    ComPtr<IWiaTransferCallback> callback;
    ComPtr<IStream> stream;
};

/// The scanner (root) or one of its sources
class FakeItem final : public FakeStorage<IWiaItem2, IWiaTransfer>
{
public:
    FakeItem(FakeWorld* world, const GUID& category, FakeProperties properties, std::vector<FakeSource> sources, bool isSource) :
        FakeStorage<IWiaItem2, IWiaTransfer>(world, std::move(properties), isSource),
        m_category(category),
        m_sources(std::move(sources))
    {

    }

    // IWiaItem2
    HRESULT STDMETHODCALLTYPE EnumChildItems(const GUID*, IEnumWiaItem2** enumerator) override
    {
        std::vector<ComPtr<IWiaItem2>> items;
        for (const FakeSource& source : m_sources)
        {
            ComPtr<IWiaItem2> item;
            item.Attach(new FakeItem(m_world, source.category, source.properties, { }, true));
            items.push_back(item);
        }
        *enumerator = new FakeEnumerator<IEnumWiaItem2, IWiaItem2>(m_world, std::move(items));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetItemCategory(GUID* category) override { *category = m_category; return S_OK; }
    HRESULT STDMETHODCALLTYPE DeviceDlg(LONG, HWND, BSTR, BSTR, LONG* count, BSTR** paths, IWiaItem2**) override
    {
        ++m_world->windowCount;
        *count = 0;
        *paths = nullptr;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateChildItem(LONG, LONG, BSTR, IWiaItem2**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DeleteItem(LONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE FindItemByName(LONG, BSTR, IWiaItem2**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetItemType(LONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DeviceCommand(LONG, const GUID*, IWiaItem2**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumDeviceCapabilities(LONG, IEnumWIA_DEV_CAPS**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CheckExtension(LONG, BSTR, REFIID, BOOL*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetExtension(LONG, BSTR, REFIID, void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetParentItem(IWiaItem2**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetRootItem(IWiaItem2**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPreviewComponent(LONG, IWiaPreview**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumRegisterEventInfo(LONG, const GUID*, IEnumWIA_DEV_CAPS**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Diagnostic(ULONG, BYTE*) override { return E_NOTIMPL; }

    // IWiaTransfer
    HRESULT STDMETHODCALLTYPE Download(LONG, IWiaTransferCallback* callback) override
    {
        ++m_world->downloadCount;
        FakeDownload download(m_world, this, callback);
        return m_world->driver ? m_world->driver(download) : S_OK;
    }
    HRESULT STDMETHODCALLTYPE Cancel() override
    {
        ++m_world->cancelCount;
        m_world->isCanceled = true;
        m_world->canceled.release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Upload(LONG, IStream*, IWiaTransferCallback*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumWIA_FORMAT_INFO(IEnumWIA_FORMAT_INFO**) override { return E_NOTIMPL; }

private:
    GUID m_category;
    std::vector<FakeSource> m_sources;
};

class FakeManager final : public FakeObject<IWiaDevMgr2>
{
public:
    using FakeObject<IWiaDevMgr2>::FakeObject;

    HRESULT STDMETHODCALLTYPE EnumDeviceInfo(LONG, IEnumWIA_DEV_INFO** enumerator) override
    {
        *enumerator = nullptr;
        if (m_world->listResult != S_OK)
        {
            return m_world->listResult;
        }
        std::vector<ComPtr<IWiaPropertyStorage>> storages;
        for (const FakeDevice& device : m_world->devices)
        {
            FakeProperties properties = { { WIA_DIP_DEV_TYPE, FakeProperty{ device.type } } };
            for (const auto& [id, text] : { std::pair(WIA_DIP_DEV_ID, device.id), std::pair(WIA_DIP_DEV_NAME, device.name), std::pair(WIA_DIP_VEND_DESC, device.manufacturer), std::pair(WIA_DIP_DEV_DESC, device.model) })
            {
                if (!text.isEmpty())
                {
                    properties[id] = FakeProperty{ text };
                }
            }
            ComPtr<IWiaPropertyStorage> storage;
            storage.Attach(new FakeStorage<>(m_world, properties, false));
            storages.push_back(storage);
        }
        *enumerator = new FakeEnumerator<IEnumWIA_DEV_INFO, IWiaPropertyStorage>(m_world, std::move(storages));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateDevice(LONG, BSTR deviceId, IWiaItem2** root) override
    {
        *root = nullptr;
        for (const FakeDevice& device : m_world->devices)
        {
            if (device.id == QString::fromWCharArray(deviceId))
            {
                if (SUCCEEDED(device.openResult))
                {
                    *root = new FakeItem(m_world, WIA_CATEGORY_ROOT, device.rootProperties, device.sources, false);
                }
                return device.openResult;
            }
        }
        return WIA_S_NO_DEVICE_AVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE SelectDeviceDlg(HWND, LONG, LONG, BSTR*, IWiaItem2**) override { ++m_world->windowCount; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SelectDeviceDlgID(HWND, LONG, LONG, BSTR*) override { ++m_world->windowCount; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetImageDlg(LONG, BSTR, HWND, BSTR, BSTR, LONG*, BSTR**, IWiaItem2**) override { ++m_world->windowCount; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RegisterEventCallbackInterface(LONG, BSTR, const GUID*, IWiaEventCallback*, IUnknown**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RegisterEventCallbackProgram(LONG, BSTR, const GUID*, BSTR, BSTR, BSTR, BSTR, BSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE RegisterEventCallbackCLSID(LONG, BSTR, const GUID*, const GUID*, BSTR, BSTR, BSTR) override { return E_NOTIMPL; }
};

class FakeSystem : public pdf::PDFWiaSystem
{
public:
    explicit FakeSystem(FakeWorld* world) : m_world(world) { }

    virtual long createDeviceManager(IWiaDevMgr2** manager) override
    {
        const size_t index = size_t(m_world->managerCount++);
        if (index < m_world->managerResults.size() && FAILED(m_world->managerResults[index]))
        {
            return m_world->managerResults[index];
        }
        *manager = new FakeManager(m_world);
        return S_OK;
    }
    virtual void pause(int) override { ++m_world->pauseCount; }

private:
    FakeWorld* m_world = nullptr;
};

// ------------------------------------------------------------------ the receiver and the fixture

/// Takes the pages of a scan and watches, that nobody touches it after the end
class TestReceiver : public pdf::PDFScannedPageReceiver
{
public:
    virtual bool isCanceled() const override
    {
        check();
        return m_isCanceled;
    }
    virtual void setProgress(int percentage) override
    {
        check();
        QMutexLocker lock(&m_mutex);
        progress.push_back(percentage);
    }
    virtual std::unique_ptr<pdf::PDFScannedRawPage> createPage() override
    {
        check();
        return std::make_unique<pdf::PDFScannedRawPage>(temporaryFolder, memoryLimit);
    }
    virtual bool addPage(std::unique_ptr<pdf::PDFScannedRawPage> page) override
    {
        check();
        if (isInAddPage.exchange(true))
        {
            ++violationCount;
        }
        if (onPage)
        {
            onPage();
        }
        pages.push_back(page->data.readAll());
        resolutions.push_back(QSizeF(page->resolutionX, page->resolutionY));
        isInAddPage = false;
        return pages.size() < refusedPage;
    }

    void cancel(bool isCanceled = true) { m_isCanceled = isCanceled; }

    std::vector<QByteArray> pages;
    std::vector<QSizeF> resolutions;
    std::vector<int> progress;
    std::function<void()> onPage;
    size_t refusedPage = 1000;          ///< The number of the page, which is refused
    QString temporaryFolder;
    qint64 memoryLimit = pdf::PDFScannedRawData::DEFAULT_MEMORY_LIMIT;
    std::atomic<bool> isEnded = false;
    std::atomic<bool> isInAddPage = false;
    mutable std::atomic<int> violationCount = 0;

private:
    void check() const
    {
        if (isEnded)
        {
            ++violationCount;
        }
    }

    QMutex m_mutex;
    std::atomic<bool> m_isCanceled = false;
};

/// The backend over the fake WIA with one scanner like the one of the try-out
class WiaFixture
{
public:
    explicit WiaFixture(bool isErrorHandlerUsed = false) :
        backend(std::make_shared<pdf::PDFWiaScannerBackend>(std::make_unique<FakeSystem>(&world), isErrorHandlerUsed))
    {
        world.devices = { createOfficeScanner() };
        request.deviceId = world.devices.front().id;
        request.settings.area = QRectF(0.0, 0.0, 210.0, 297.0);
    }

    ~WiaFixture()
    {
        // The hard condition of the owner, and the ownership of every COM object
        if (world.windowCount != 0 || world.objectCount != 0 || receiver.violationCount != 0)
        {
            QTest::qFail(qPrintable(QStringLiteral("windows %1, objects left %2, violations %3").arg(world.windowCount.load()).arg(world.objectCount.load()).arg(receiver.violationCount.load())), __FILE__, __LINE__);
        }
    }

    /// The list of the try-out: glass, feeder for both sides, the source "auto" with nothing to set
    static FakeDevice createOfficeScanner()
    {
        FakeDevice device;
        device.id = QStringLiteral("{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}\\0000");
        device.name = QStringLiteral("Office scanner A4");
        device.manufacturer = QStringLiteral("Maker");
        device.model = QStringLiteral("Office 100");
        device.rootProperties = { { WIA_DPS_DOCUMENT_HANDLING_CAPABILITIES, FakeProperty::createFixed(0x8007) } };

        FakeProperties glass = {
            { WIA_IPA_FORMAT, FakeProperty{ WiaImgFmt_TIFF } },
            { WIA_IPA_TYMED, FakeProperty::createList(TYMED_FILE, { TYMED_FILE }) },
            { WIA_IPA_COMPRESSION, FakeProperty::createList(0, { 0, 5 }) },
            { WIA_IPA_DATATYPE, FakeProperty::createList(3, { 3, 2, 0 }) },
            { WIA_IPS_XRES, FakeProperty::createList(300, { 75, 100, 150, 200, 300, 400, 600, 1200 }) },
            { WIA_IPS_YRES, FakeProperty::createList(300, { 75, 100, 150, 200, 300, 400, 600, 1200 }) },
            { WIA_IPS_XPOS, FakeProperty::createRange(0, 0, 2549) },
            { WIA_IPS_YPOS, FakeProperty::createRange(0, 0, 3506) },
            { WIA_IPS_XEXTENT, FakeProperty::createRange(2550, 1, 2550) },
            { WIA_IPS_YEXTENT, FakeProperty::createRange(3507, 1, 3507) },
            { WIA_IPS_MAX_HORIZONTAL_SIZE, FakeProperty::createFixed(8500) },
            { WIA_IPS_MAX_VERTICAL_SIZE, FakeProperty::createFixed(11693) },
            { WIA_IPS_MIN_HORIZONTAL_SIZE, FakeProperty::createFixed(3) },
            { WIA_IPS_MIN_VERTICAL_SIZE, FakeProperty::createFixed(3) },
            { WIA_IPS_PREVIEW, FakeProperty::createList(0, { 0, 1 }) } };
        FakeProperties feeder = glass;
        feeder[WIA_IPS_XRES] = FakeProperty::createList(300, { 75, 100, 150, 200, 300 });
        feeder[WIA_IPS_YRES] = feeder[WIA_IPS_XRES];
        feeder[WIA_IPS_YPOS] = FakeProperty::createRange(0, 0, 4199);
        feeder[WIA_IPS_YEXTENT] = FakeProperty::createRange(4200, 1, 4200);
        feeder[WIA_IPS_MAX_VERTICAL_SIZE] = FakeProperty::createFixed(14000);
        feeder[WIA_IPS_PAGE_SIZE] = FakeProperty::createList(2, { 2, 0, 1, 3 });
        feeder[WIA_IPS_PAGES] = FakeProperty::createRange(1, 0, 2147483647);
        feeder[WIA_IPS_DOCUMENT_HANDLING_SELECT] = FakeProperty::createFlags(0x20, 0x24);
        device.sources = { { WIA_CATEGORY_FLATBED, glass }, { WIA_CATEGORY_FEEDER, feeder }, { WIA_CATEGORY_AUTO, { { WIA_IPA_FORMAT, FakeProperty{ WiaImgFmt_BMP } } } } };
        return device;
    }

    FakeProperties& getGlass() { return world.devices.front().sources[0].properties; }
    FakeProperties& getFeeder() { return world.devices.front().sources[1].properties; }

    void setSource(pdf::PDFScanSource source, int sheetCount = 0)
    {
        request.settings.source = source;
        request.settings.sheetCount = sheetCount;
    }

    pdf::PDFScannerError scan()
    {
        const pdf::PDFScannerError error = backend->scan(request, &receiver);
        receiver.isEnded = true;
        return error;
    }

    /// A BMP file: rows of numbered pixels, from the bottom unless \p isTopDown
    static QByteArray createBmp(int width, int height, int number, int bitsPerPixel = 24, bool isTopDown = false)
    {
        const int bytesPerLine = (width * bitsPerPixel + 31) / 32 * 4;
        const int colorCount = bitsPerPixel <= 8 ? 1 << bitsPerPixel : 0;
        const int offset = 54 + colorCount * 4;
        QByteArray bytes(offset + bytesPerLine * height, char(number));
        std::memset(bytes.data(), 0, size_t(offset));
        uchar* header = reinterpret_cast<uchar*>(bytes.data());
        header[0] = 'B';
        header[1] = 'M';
        qToLittleEndian<quint32>(quint32(bytes.size()), header + 2);
        qToLittleEndian<quint32>(quint32(offset), header + 10);
        qToLittleEndian<quint32>(40, header + 14);
        qToLittleEndian<qint32>(width, header + 18);
        qToLittleEndian<qint32>(isTopDown ? -height : height, header + 22);
        qToLittleEndian<quint16>(1, header + 26);
        qToLittleEndian<quint16>(quint16(bitsPerPixel), header + 28);
        // The size of the picture at 34 stays 0, as the real driver left it
        qToLittleEndian<qint32>(11811, header + 38);
        qToLittleEndian<qint32>(11811, header + 42);
        for (int i = 0; i < colorCount; ++i)
        {
            const uchar level = uchar(i * 255 / (colorCount - 1));
            std::fill_n(header + 54 + i * 4, 3, level);
        }
        return bytes;
    }

    /// The driver sends the pages and ends with the result
    void setPages(std::vector<QByteArray> pages, HRESULT result = S_OK)
    {
        world.driver = [pages = std::move(pages), result](FakeDownload& download)
        {
            for (const QByteArray& page : pages)
            {
                if (const HRESULT pageResult = download.sendPage(page); pageResult != S_OK)
                {
                    return pageResult;
                }
            }
            download.sendMessage(WIA_TRANSFER_MSG_END_OF_TRANSFER);
            return result;
        };
    }

    FakeWorld world;
    TestReceiver receiver;
    pdf::PDFScanRequest request;
    std::shared_ptr<pdf::PDFWiaScannerBackend> backend;
};

class WiaScannerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void errorKinds_data();
    void errorKinds();
    void availability();

    void listTellsScanners();
    void listErrors_data();
    void listErrors();
    void listWaitsForService();
    void enumeratorsWithoutEnd();
    void errorModeOfThreads();

    void capabilities();
    void capabilitiesOfVanishedScanner();
    void capabilitiesOfLostScanner();
    void capabilitiesOfUnknownDriver();
    void resolutions_data();
    void resolutions();
    void differentResolutions();
    void sizes_data();
    void sizes();
    void modes_data();
    void modes();
    void automaticSizeIsOffered();
    void bothSidesByRoot();

    void settingsInOrder();
    void settingsOfArea();
    void settingsOfWholeArea();
    void changedResolutionIsReported();
    void refusedSettingIsTriedAgain();
    void automaticSizeIsSet();
    void dataTypes_data();
    void dataTypes();
    void driverLeavesNothingOut();
    void impossibleSettings_data();
    void impossibleSettings();
    void lostScannerIsNotAskedAgain();

    void pageOfGlass();
    void bmpKinds_data();
    void bmpKinds();
    void headerAtTheEnd();
    void feederUntilEmpty();
    void bothSides();
    void driverCountsSheets();
    void sheetsAreNotTakenInAfterLastPage_data();
    void sheetsAreNotTakenInAfterLastPage();
    void onePagePerTransfer();
    void lessPagesPerTransfer_data();
    void lessPagesPerTransfer();
    void streamsWithoutEnd();
    void previewIsOnePage();

    void emptyFeeder_data();
    void emptyFeeder();
    void noPageOfGlass();
    void errorOnThirdPage();
    void damagedPages_data();
    void damagedPages();
    void unusualHeaders();
    void tooLargePage();
    void reservedSpaceIsNoPage();
    void cutPageEndsBatch();
    void errorAfterLastPage();
    void tooMuchData_data();
    void tooMuchData();
    void fullDisk_data();
    void fullDisk();
    void refusedPageEndsScan();
    void sameErrorAgain();
    void errorsInTurn();
    void warmUpInTransfer_data();
    void warmUpInTransfer();
    void warmUpEndsTransfer();
    void warmUpBetweenTransfers();
    void recoveredErrorIsForgotten();
    void results_data();
    void results();

    void noErrorHandler();
    void errorHandlerFallback();

    void stopBeforeTransfer();
    void stopBeforeFirstMessage();
    void questionOfWindowsIsNoMessage();
    void stopBetweenTransfers();
    void stopInPage();
    void stopWithoutDriver();
    void stopBetweenPages();
    void stopWhilePageIsCoded();
    void cancelWithoutScan();

    void driverInOtherThreads();
    void messageAfterEnd();
    void objectsAreReleased_data();
    void objectsAreReleased();
    void streamInterface();

    void throughService();
    void serviceTriesBusyScanner();
    void serviceWaitsForLamp();
    void writingIsScanning();
    void serviceStops();
};

void WiaScannerTest::initTestCase()
{
    pdf::PDFWiaScannerBackend backend;
    backend.initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    APTTYPE type = APTTYPE_CURRENT;
    APTTYPEQUALIFIER qualifier = APTTYPEQUALIFIER_NONE;
    QCOMPARE(CoGetApartmentType(&type, &qualifier), S_OK);
    QCOMPARE(type, APTTYPE_MTA);
    QCOMPARE(qualifier, APTTYPEQUALIFIER_NONE);
}

void WiaScannerTest::cleanupTestCase()
{
    // The backend leaves the apartment as many times as it has entered it: the one of somebody else stays
    QCOMPARE(CoInitializeEx(nullptr, COINIT_MULTITHREADED), S_FALSE);
    pdf::PDFWiaScannerBackend backend;
    backend.finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    backend.finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    APTTYPE type = APTTYPE_CURRENT;
    APTTYPEQUALIFIER qualifier = APTTYPEQUALIFIER_NONE;
    QCOMPARE(CoGetApartmentType(&type, &qualifier), S_OK);
    CoUninitialize();
    QCOMPARE(CoGetApartmentType(&type, &qualifier), CO_E_NOTINITIALIZED);
}

// ------------------------------------------------------------------ the table of the codes

void WiaScannerTest::errorKinds_data()
{
    // The numbers of WiaDef.h (facility 33) and winerror.h, not the names: a name could be another number
    QTest::addColumn<quint32>("code");
    QTest::addColumn<Kind>("kind");
    QTest::newRow("S_OK") << 0x00000000u << Kind::None;
    QTest::newRow("S_FALSE") << 0x00000001u << Kind::None;
    QTest::newRow("GENERAL_ERROR") << 0x80210001u << Kind::Failed;
    QTest::newRow("PAPER_JAM") << 0x80210002u << Kind::PaperJam;
    QTest::newRow("PAPER_EMPTY") << 0x80210003u << Kind::FeederEmpty;
    QTest::newRow("PAPER_PROBLEM") << 0x80210004u << Kind::PaperJam;
    QTest::newRow("OFFLINE") << 0x80210005u << Kind::DeviceNotFound;
    QTest::newRow("BUSY") << 0x80210006u << Kind::Busy;
    QTest::newRow("WARMING_UP") << 0x80210007u << Kind::WarmingUp;
    QTest::newRow("USER_INTERVENTION") << 0x80210008u << Kind::NeedsOwnProgram;
    QTest::newRow("ITEM_DELETED") << 0x80210009u << Kind::DeviceNotFound;
    QTest::newRow("DEVICE_COMMUNICATION") << 0x8021000Au << Kind::DeviceNotFound;
    QTest::newRow("INVALID_COMMAND") << 0x8021000Bu << Kind::Failed;
    QTest::newRow("INCORRECT_HARDWARE_SETTING") << 0x8021000Cu << Kind::Failed;
    QTest::newRow("DEVICE_LOCKED") << 0x8021000Du << Kind::Busy;
    QTest::newRow("EXCEPTION_IN_DRIVER") << 0x8021000Eu << Kind::Failed;
    QTest::newRow("INVALID_DRIVER_RESPONSE") << 0x8021000Fu << Kind::NeedsOwnProgram;
    QTest::newRow("COVER_OPEN") << 0x80210010u << Kind::CoverOpen;
    QTest::newRow("LAMP_OFF") << 0x80210011u << Kind::Failed;
    QTest::newRow("DESTINATION") << 0x80210012u << Kind::Failed;
    QTest::newRow("NETWORK_RESERVATION_FAILED") << 0x80210013u << Kind::Busy;
    QTest::newRow("MULTI_FEED") << 0x80210014u << Kind::MultipleFeed;
    QTest::newRow("NO_DEVICE_AVAILABLE") << 0x80210015u << Kind::DeviceNotFound;
    QTest::newRow("unknown WIA") << 0x80210063u << Kind::Failed;
    QTest::newRow("END_OF_MEDIA") << 0x00210001u << Kind::FeederEmpty;
    QTest::newRow("status WARMING_UP") << 0x00210002u << Kind::None;
    QTest::newRow("status CALIBRATING") << 0x00210003u << Kind::None;
    QTest::newRow("status RESERVING_NETWORK_DEVICE") << 0x00210006u << Kind::None;
    QTest::newRow("status NETWORK_DEVICE_RESERVED") << 0x00210007u << Kind::None;
    QTest::newRow("status CLEAR") << 0x00210008u << Kind::None;
    QTest::newRow("status SKIP_ITEM") << 0x00210009u << Kind::None;
    QTest::newRow("status NOT_HANDLED") << 0x0021000Au << Kind::None;
    QTest::newRow("status CHANGE_DEVICE") << 0x0021000Bu << Kind::None;
    QTest::newRow("E_FAIL") << 0x80004005u << Kind::Failed;
    QTest::newRow("E_NOTIMPL") << 0x80004001u << Kind::NeedsOwnProgram;
    QTest::newRow("E_NOINTERFACE") << 0x80004002u << Kind::NeedsOwnProgram;
    QTest::newRow("E_INVALIDARG") << 0x80070057u << Kind::Failed;
    QTest::newRow("E_ACCESSDENIED") << 0x80070005u << Kind::AccessDenied;
    QTest::newRow("ERROR_SERVICE_DISABLED") << 0x80070422u << Kind::ServiceDisabled;
    QTest::newRow("ERROR_SERVICE_REQUEST_TIMEOUT") << 0x8007041Du << Kind::ServiceDisabled;
    QTest::newRow("ERROR_SERVICE_NOT_ACTIVE") << 0x80070426u << Kind::ServiceDisabled;
    QTest::newRow("RPC_S_SERVER_UNAVAILABLE") << 0x800706BAu << Kind::ServiceDisabled;
    QTest::newRow("RPC_S_CALL_FAILED") << 0x800706BEu << Kind::ServiceDisabled;
    QTest::newRow("RPC_E_DISCONNECTED") << 0x80010108u << Kind::ServiceDisabled;
    QTest::newRow("CO_E_SERVER_EXEC_FAILURE") << 0x80080005u << Kind::ServiceDisabled;
    QTest::newRow("REGDB_E_CLASSNOTREG") << 0x80040154u << Kind::NotAvailable;
    QTest::newRow("ERROR_BUSY") << 0x800700AAu << Kind::Busy;
    QTest::newRow("ERROR_DEVICE_NOT_CONNECTED") << 0x8007048Fu << Kind::DeviceNotFound;
    QTest::newRow("ERROR_TIMEOUT") << 0x800705B4u << Kind::NotResponding;
    QTest::newRow("STG_E_MEDIUMFULL") << 0x80030070u << Kind::StorageFailed;
    QTest::newRow("ERROR_DISK_FULL") << 0x80070070u << Kind::StorageFailed;
}

void WiaScannerTest::errorKinds()
{
    QFETCH(quint32, code);
    QTEST(pdf::PDFWiaScannerBackend::getErrorKind(long(code)), "kind");
}

void WiaScannerTest::availability()
{
    // Windows has WIA always; a service, which does not run, is an error of the search. Nothing is asked here.
    WiaFixture fixture;
    fixture.world.managerResults = { HRESULT(0x80070422) };
    QVERIFY(!fixture.backend->getAvailability().isError());
    QVERIFY(fixture.backend->isSearchConcurrent());
    QCOMPARE(fixture.world.managerCount, 0);
}

// ------------------------------------------------------------------ the list

void WiaScannerTest::listTellsScanners()
{
    // The camera and the scanner without an identifier are left out; a scanner without a name is called by its model
    WiaFixture fixture;
    FakeDevice camera = WiaFixture::createOfficeScanner();
    camera.type = MAKELONG(0, StiDeviceTypeDigitalCamera);
    camera.id = QStringLiteral("camera");
    FakeDevice broken = WiaFixture::createOfficeScanner();
    broken.id.clear();
    FakeDevice nameless;
    nameless.id = QStringLiteral("nameless");
    nameless.model = QStringLiteral("Model\t5\n") + QString(5000, QLatin1Char('x'));
    fixture.world.devices = { camera, broken, fixture.world.devices.front(), nameless };

    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QVERIFY(!list.error.isError());
    QCOMPARE(list.devices.size(), size_t(2));
    const pdf::PDFScannerDevice office{ QStringLiteral("{6BDD1FC6-810F-11D0-BEC7-08002BE2092F}\\0000"), QStringLiteral("Office scanner A4"), QStringLiteral("Maker"), QStringLiteral("Office 100") };
    QCOMPARE(list.devices[0], office);
    QVERIFY(list.devices[1].name.startsWith(QStringLiteral("Model 5 xxx")));
    QVERIFY(list.devices[1].name.size() <= pdf::PDFScannerDevice::MAXIMUM_TEXT_LENGTH);
}

void WiaScannerTest::listErrors_data()
{
    QTest::addColumn<quint32>("managerResult");
    QTest::addColumn<quint32>("listResult");
    QTest::addColumn<Kind>("kind");
    QTest::newRow("service disabled") << 0x80070422u << 0u << Kind::ServiceDisabled;
    QTest::newRow("no WIA") << 0x80040154u << 0u << Kind::NotAvailable;
    QTest::newRow("service ended") << 0u << 0x800706BAu << Kind::ServiceDisabled;
    QTest::newRow("no scanner") << 0u << 0x80210015u << Kind::None;
    QTest::newRow("no scanner, a success") << 0u << 1u << Kind::None;
}

void WiaScannerTest::listErrors()
{
    QFETCH(quint32, managerResult);
    QFETCH(quint32, listResult);
    WiaFixture fixture;
    fixture.world.managerResults = { HRESULT(managerResult) };
    fixture.world.listResult = HRESULT(listResult);
    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QTEST(list.error.kind, "kind");
    QVERIFY(list.devices.empty());

    // A disabled service will not start: nobody waits for it
    QCOMPARE(fixture.world.pauseCount, 0);
}

void WiaScannerTest::listWaitsForService()
{
    WiaFixture fixture;
    fixture.world.managerResults = { HRESULT(0x8007041D), HRESULT(0x80080005) };
    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QVERIFY(!list.error.isError());
    QCOMPARE(list.devices.size(), size_t(1));
    QCOMPARE(fixture.world.pauseCount, 2);

    // Not forever
    fixture.world.managerCount = 0;
    fixture.world.managerResults.assign(100, HRESULT(0x8007041D));
    QCOMPARE(fixture.backend->listDevices().error.kind, Kind::ServiceDisabled);
    QVERIFY(fixture.world.managerCount > 1);
    QVERIFY(fixture.world.managerCount < 10);

    // A stopped scan does not wait for the service at all
    fixture.world.managerCount = 0;
    fixture.receiver.cancel();
    fixture.scan();
    QCOMPARE(fixture.world.managerCount, 1);
}

// ------------------------------------------------------------------ the capabilities

void WiaScannerTest::capabilities()
{
    WiaFixture fixture;
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    QVERIFY(!result.error.isError());
    QVERIFY(result.capabilities.isValid());

    // The source "auto" of the scanner has nothing to choose from, so it is not offered
    QCOMPARE(result.capabilities.sources.size(), size_t(3));
    const pdf::PDFScanSourceCapabilities& glass = result.capabilities.sources[0];
    QCOMPARE(glass.source, pdf::PDFScanSource::Flatbed);
    const std::vector<pdf::PDFScanMode> modes = { pdf::PDFScanMode::Color, pdf::PDFScanMode::Grayscale, pdf::PDFScanMode::BlackAndWhite };
    QCOMPARE(glass.modes, modes);
    const std::vector<int> glassResolutions = { 75, 100, 150, 200, 300, 400, 600, 1200 };
    QCOMPARE(glass.resolutions, glassResolutions);
    // Thousandths of an inch: 8.5 x 11.693 inches
    QCOMPARE(glass.maximumSize, QSizeF(215.9, 297.0022));
    QCOMPARE(glass.minimumSize, QSizeF(0.0762, 0.0762));
    QVERIFY(glass.hasPreview);
    QVERIFY(!glass.hasAutomaticSize);

    const pdf::PDFScanSourceCapabilities& feeder = result.capabilities.sources[1];
    QCOMPARE(feeder.source, pdf::PDFScanSource::Feeder);
    const std::vector<int> feederResolutions = { 75, 100, 150, 200, 300 };
    QCOMPARE(feeder.resolutions, feederResolutions);
    QCOMPARE(feeder.maximumSize, QSizeF(215.9, 355.6));
    QVERIFY(!feeder.hasPreview);
    QVERIFY(!feeder.hasAutomaticSize);

    pdf::PDFScanSourceCapabilities bothSides = feeder;
    bothSides.source = pdf::PDFScanSource::FeederBothSides;
    QCOMPARE(result.capabilities.sources[2], bothSides);

    // A question changes nothing in the scanner
    QVERIFY(fixture.world.writes.empty());

    // A feeder for one side only
    fixture.getFeeder()[WIA_IPS_DOCUMENT_HANDLING_SELECT] = FakeProperty::createFlags(0x20, 0x20);
    QCOMPARE(fixture.backend->getCapabilities(fixture.request.deviceId).capabilities.sources.size(), size_t(2));
}

void WiaScannerTest::capabilitiesOfVanishedScanner()
{
    // The list of the try-out had a scanner, which did not exist any more
    WiaFixture fixture;
    fixture.world.devices.front().openResult = HRESULT(0x80210015);
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    QCOMPARE(result.error.kind, Kind::DeviceNotFound);
    QVERIFY(result.error.detail.contains(QStringLiteral("80210015")));
    QCOMPARE(fixture.backend->getCapabilities(QStringLiteral("other")).error.kind, Kind::DeviceNotFound);
}

void WiaScannerTest::capabilitiesOfLostScanner()
{
    // The scanner is turned off between the opening and its questions: it is not "a scanner without a source"
    WiaFixture fixture;
    fixture.world.propertyResult = HRESULT(0x80210005);
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    QVERIFY(result.capabilities.sources.empty());
    QCOMPARE(result.error.kind, Kind::DeviceNotFound);
}

void WiaScannerTest::capabilitiesOfUnknownDriver()
{
    WiaFixture fixture;
    fixture.world.devices.front().sources = { { WIA_CATEGORY_FLATBED, { } } };
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    QVERIFY(result.capabilities.sources.empty());
    QCOMPARE(result.error.kind, Kind::NeedsOwnProgram);
}

void WiaScannerTest::resolutions_data()
{
    using Values = std::vector<int>;
    using Attributes = std::vector<LONG>;

    std::vector<LONG> thousands = { 0, 300 };
    for (LONG value = 1; value <= 5000; ++value)
    {
        thousands.push_back(value);
    }
    QTest::addColumn<int>("flags");
    QTest::addColumn<Attributes>("attributes");
    QTest::addColumn<LONG>("value");
    QTest::addColumn<Values>("expected");
    const int range = WIA_PROP_RW | WIA_PROP_RANGE;
    const int list = WIA_PROP_RW | WIA_PROP_LIST;
    // A range: minimum, nominal, maximum, step
    QTest::newRow("range") << range << Attributes{ 100, 300, 600, 1 } << LONG(300) << Values{ 100, 150, 200, 240, 300, 400, 600 };
    QTest::newRow("range with a step") << range << Attributes{ 100, 300, 600, 100 } << LONG(300) << Values{ 100, 200, 300, 400, 600 };
    QTest::newRow("step 0") << range << Attributes{ 75, 300, 200, 0 } << LONG(100) << Values{ 75, 100, 150, 200 };
    QTest::newRow("negative step") << range << Attributes{ 75, 300, 200, -5 } << LONG(100) << Values{ 75, 100, 150, 200 };
    QTest::newRow("reversed range") << range << Attributes{ 300, 300, 100, 1 } << LONG(300) << Values{ 100, 150, 200, 240, 300 };
    QTest::newRow("whole range of numbers") << range << Attributes{ LONG_MIN, 300, LONG_MAX, 1 } << LONG(300) << Values{ 75, 100, 150, 200, 240, 300, 400, 600, 1200, 2400 };
    QTest::newRow("range without a usual value") << range << Attributes{ 201, 203, 210, 1 } << LONG(203) << Values{ 203 };
    QTest::newRow("cut range") << range << Attributes{ 100, 300 } << LONG(300) << Values{ 300 };
    QTest::newRow("list not sorted") << list << Attributes{ 5, 300, 600, 300, 300, 150, 75 } << LONG(300) << Values{ 75, 150, 300, 600 };
    QTest::newRow("list with nonsense") << list << Attributes{ 6, 300, 0, -300, 1, 2147483647, 200, 300 } << LONG(300) << Values{ 200, 300 };
    QTest::newRow("list of thousands") << list << thousands << LONG(300) << Values{ 75, 100, 150, 200, 240, 300, 400, 600, 1200, 2400 };
    QTest::newRow("empty list") << list << Attributes{ 0, 300 } << LONG(300) << Values{ 300 };
    QTest::newRow("fixed") << int(WIA_PROP_READ | WIA_PROP_NONE) << Attributes{ } << LONG(300) << Values{ 300 };
    QTest::newRow("nothing usable") << int(WIA_PROP_READ | WIA_PROP_NONE) << Attributes{ } << LONG(0) << Values{ };
}

void WiaScannerTest::resolutions()
{
    QFETCH(int, flags);
    QFETCH(std::vector<LONG>, attributes);
    QFETCH(LONG, value);
    QFETCH(std::vector<int>, expected);
    WiaFixture fixture;
    fixture.getGlass()[WIA_IPS_XRES] = FakeProperty{ value, ULONG(flags), attributes };
    fixture.getGlass()[WIA_IPS_YRES] = fixture.getGlass()[WIA_IPS_XRES];
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    const pdf::PDFScanSourceCapabilities* glass = result.capabilities.findSource(pdf::PDFScanSource::Flatbed);
    QCOMPARE(glass ? glass->resolutions : std::vector<int>(), expected);
    QVERIFY(result.capabilities.isValid());
}

void WiaScannerTest::differentResolutions()
{
    // Only what both directions have
    WiaFixture fixture;
    fixture.getGlass()[WIA_IPS_YRES] = FakeProperty::createList(300, { 150, 300, 2400 });
    const std::vector<int> expected = { 150, 300 };
    QCOMPARE(fixture.backend->getCapabilities(fixture.request.deviceId).capabilities.sources[0].resolutions, expected);
}

void WiaScannerTest::sizes_data()
{
    QTest::addColumn<LONG>("width");
    QTest::addColumn<bool>("isOffered");
    QTest::addColumn<double>("expected");
    QTest::newRow("given") << LONG(11700) << true << 297.18;
    // 2550 pixels at 300 dpi are 8.5 inches
    QTest::newRow("by the pixels") << LONG(-1) << true << 215.9;
    QTest::newRow("nonsense") << LONG(2147483647) << true << 215.9;
    QTest::newRow("nothing") << LONG(0) << false << 0.0;
}

void WiaScannerTest::sizes()
{
    QFETCH(LONG, width);
    QFETCH(bool, isOffered);
    QFETCH(double, expected);
    WiaFixture fixture;
    fixture.getGlass()[WIA_IPS_MAX_HORIZONTAL_SIZE] = FakeProperty::createFixed(width);
    if (!isOffered)
    {
        fixture.getGlass().erase(WIA_IPS_XEXTENT);
    }
    const pdf::PDFScannerBackend::CapabilitiesResult result = fixture.backend->getCapabilities(fixture.request.deviceId);
    const pdf::PDFScanSourceCapabilities* glass = result.capabilities.findSource(pdf::PDFScanSource::Flatbed);
    QCOMPARE(glass != nullptr, isOffered);
    QCOMPARE(glass ? glass->maximumSize.width() : 0.0, expected);
}

void WiaScannerTest::modes_data()
{
    using Modes = std::vector<pdf::PDFScanMode>;
    QTest::addColumn<std::vector<LONG>>("types");
    QTest::addColumn<Modes>("expected");
    QTest::newRow("gray only") << std::vector<LONG>{ 2 } << Modes{ pdf::PDFScanMode::Grayscale };
    QTest::newRow("without black and white") << std::vector<LONG>{ 2, 3 } << Modes{ pdf::PDFScanMode::Color, pdf::PDFScanMode::Grayscale };
    QTest::newRow("only unknown types") << std::vector<LONG>{ 6, 100 } << Modes{ pdf::PDFScanMode::Color };
}

void WiaScannerTest::modes()
{
    QFETCH(std::vector<LONG>, types);
    WiaFixture fixture;
    fixture.getGlass()[WIA_IPA_DATATYPE] = FakeProperty::createList(types.front(), types);
    QTEST(fixture.backend->getCapabilities(fixture.request.deviceId).capabilities.sources[0].modes, "expected");
}

void WiaScannerTest::automaticSizeIsOffered()
{
    WiaFixture fixture;
    fixture.getFeeder()[WIA_IPS_PAGE_SIZE] = FakeProperty::createList(2, { 2, 0, 100 });
    const pdf::PDFScannerCapabilities capabilities = fixture.backend->getCapabilities(fixture.request.deviceId).capabilities;
    QVERIFY(!capabilities.findSource(pdf::PDFScanSource::Flatbed)->hasAutomaticSize);
    QVERIFY(capabilities.findSource(pdf::PDFScanSource::Feeder)->hasAutomaticSize);
    QVERIFY(capabilities.findSource(pdf::PDFScanSource::FeederBothSides)->hasAutomaticSize);
}

void WiaScannerTest::bothSidesByRoot()
{
    // The source does not describe its flags: the scanner says it as a whole
    WiaFixture fixture;
    fixture.getFeeder()[WIA_IPS_DOCUMENT_HANDLING_SELECT] = FakeProperty{ LONG(0x20) };
    QVERIFY(fixture.backend->getCapabilities(fixture.request.deviceId).capabilities.findSource(pdf::PDFScanSource::FeederBothSides));
    fixture.world.devices.front().rootProperties[WIA_DPS_DOCUMENT_HANDLING_CAPABILITIES] = FakeProperty::createFixed(0x0003);
    QVERIFY(!fixture.backend->getCapabilities(fixture.request.deviceId).capabilities.findSource(pdf::PDFScanSource::FeederBothSides));
}

// ------------------------------------------------------------------ the settings

void WiaScannerTest::settingsInOrder()
{
    // A setting changes its neighbors, so the order is the one of the try-out: data type, format, resolutions,
    // positions, extents. A4 at 300 dpi has 2480 x 3508 pixels, the glass has 3507 rows only.
    WiaFixture fixture;
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    std::vector<PROPID> ids = fixture.world.getWrittenIds();
    std::erase_if(ids, [](PROPID id) { return id == WIA_IPA_TYMED; });
    const std::vector<PROPID> expected = { WIA_IPA_DATATYPE, WIA_IPA_FORMAT, WIA_IPS_XRES, WIA_IPS_YRES, WIA_IPS_XPOS, WIA_IPS_YPOS, WIA_IPS_XEXTENT, WIA_IPS_YEXTENT };
    QCOMPARE(ids, expected);
    QCOMPARE(fixture.world.getLast(WIA_IPA_DATATYPE), LONG(3));
    QCOMPARE(fixture.world.getLast(WIA_IPS_XRES), LONG(300));
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(2480));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YEXTENT), LONG(3507));
    QCOMPARE(fixture.receiver.resolutions, std::vector<QSizeF>{ QSizeF(300.0, 300.0) });
}

void WiaScannerTest::settingsOfArea()
{
    // 25.4 mm = 1 inch = 200 pixels
    WiaFixture fixture;
    fixture.request.settings.resolution = 200;
    fixture.request.settings.area = QRectF(25.4, 50.8, 76.2, 127.0);
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_XPOS), LONG(200));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YPOS), LONG(400));
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(600));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YEXTENT), LONG(1000));
}

void WiaScannerTest::settingsOfWholeArea()
{
    // No area = everything the source has at this resolution: 8.5 x 14 inches at 150 dpi
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder, 1);
    fixture.request.settings.resolution = 150;
    fixture.request.settings.area = QRectF();
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_XPOS), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(1275));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YEXTENT), LONG(2100));
}

void WiaScannerTest::changedResolutionIsReported()
{
    // The driver takes 300 dpi and has 200 dpi: the area is computed from what it has, and the page says it
    WiaFixture fixture;
    fixture.getGlass()[WIA_IPS_YRES].forced = 200;
    fixture.request.settings.area = QRectF(0.0, 0.0, 101.6, 101.6);
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(1200));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YEXTENT), LONG(800));
    QCOMPARE(fixture.receiver.resolutions, std::vector<QSizeF>{ QSizeF(300.0, 200.0) });
}

void WiaScannerTest::refusedSettingIsTriedAgain()
{
    // A value can be refused only because of the neighbors, which were not set yet: the second round has both
    WiaFixture fixture;
    fixture.request.settings.resolution = 200;
    fixture.getGlass()[WIA_IPS_XRES].refusalCount = 1;
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.resolutions, std::vector<QSizeF>{ QSizeF(200.0, 200.0) });
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(1654));

    // A driver, which refuses it always, is not asked forever; the page has the resolution, which has stayed
    WiaFixture refusingFixture;
    refusingFixture.request.settings.resolution = 200;
    refusingFixture.getGlass()[WIA_IPS_XRES].writeResult = E_INVALIDARG;
    refusingFixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!refusingFixture.scan().isError());
    const std::vector<PROPID> ids = refusingFixture.world.getWrittenIds();
    QCOMPARE(std::count(ids.cbegin(), ids.cend(), PROPID(WIA_IPS_XRES)), std::ptrdiff_t(2));
    QCOMPARE(refusingFixture.receiver.resolutions, std::vector<QSizeF>{ QSizeF(300.0, 200.0) });
}

void WiaScannerTest::automaticSizeIsSet()
{
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder, 1);
    fixture.request.settings.isAutomaticSize = true;
    fixture.request.settings.area = QRectF();
    fixture.getFeeder()[WIA_IPS_PAGE_SIZE] = FakeProperty::createList(2, { 2, 0, 100 });
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_PAGE_SIZE), LONG(100));
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(-1));

    // Another scan with a paper: the size left by another program does not stay
    WiaFixture paperFixture;
    paperFixture.setSource(pdf::PDFScanSource::Feeder, 1);
    paperFixture.getFeeder()[WIA_IPS_PAGE_SIZE] = FakeProperty::createList(100, { 2, 0, 100 });
    paperFixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!paperFixture.scan().isError());
    QCOMPARE(paperFixture.world.getLast(WIA_IPS_PAGE_SIZE), LONG(2));
    QCOMPARE(paperFixture.world.getLast(WIA_IPS_XEXTENT), LONG(2480));
}

void WiaScannerTest::dataTypes_data()
{
    // The coder makes gray from color and black and white from gray, never the other way
    QTest::addColumn<pdf::PDFScanMode>("mode");
    QTest::addColumn<std::vector<LONG>>("types");
    QTest::addColumn<LONG>("expected");
    QTest::newRow("black and white") << pdf::PDFScanMode::BlackAndWhite << std::vector<LONG>{ 3, 2, 0 } << LONG(0);
    QTest::newRow("black and white by gray") << pdf::PDFScanMode::BlackAndWhite << std::vector<LONG>{ 3, 2 } << LONG(2);
    QTest::newRow("black and white by color") << pdf::PDFScanMode::BlackAndWhite << std::vector<LONG>{ 3 } << LONG(3);
    QTest::newRow("gray") << pdf::PDFScanMode::Grayscale << std::vector<LONG>{ 3, 2, 0 } << LONG(2);
    QTest::newRow("gray by color") << pdf::PDFScanMode::Grayscale << std::vector<LONG>{ 0, 3 } << LONG(3);
    QTest::newRow("no dithering") << pdf::PDFScanMode::BlackAndWhite << std::vector<LONG>{ 1, 2, 3 } << LONG(2);
    QTest::newRow("no color of two levels") << pdf::PDFScanMode::Color << std::vector<LONG>{ 0, 2, 4 } << LONG(2);
    QTest::newRow("color by gray") << pdf::PDFScanMode::Color << std::vector<LONG>{ 0, 2 } << LONG(2);
}

void WiaScannerTest::dataTypes()
{
    QFETCH(pdf::PDFScanMode, mode);
    QFETCH(std::vector<LONG>, types);
    WiaFixture fixture;
    fixture.request.settings.mode = mode;
    fixture.getGlass()[WIA_IPA_DATATYPE] = FakeProperty::createList(types.front(), types);
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QTEST(fixture.world.getLast(WIA_IPA_DATATYPE), "expected");
}

void WiaScannerTest::driverLeavesNothingOut()
{
    // QS.6: a blank page is only said, never removed; one sheet is one picture; a scan is no reduced preview
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder, 1);
    fixture.getFeeder()[WIA_IPS_BLANK_PAGES] = FakeProperty::createList(1, { 0, 1 });
    fixture.getFeeder()[WIA_IPS_AUTO_CROP] = FakeProperty::createList(2, { 0, 1, 2 });
    fixture.getFeeder()[WIA_IPS_PREVIEW] = FakeProperty::createList(1, { 0, 1 });
    fixture.getFeeder()[WIA_IPA_COMPRESSION] = FakeProperty::createList(5, { 0, 5 });
    fixture.getFeeder()[WIA_IPA_DEPTH] = FakeProperty::createList(48, { 1, 8, 24, 48 });
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_BLANK_PAGES), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPS_AUTO_CROP), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPS_PREVIEW), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPA_COMPRESSION), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPA_DEPTH), LONG(24));
}

void WiaScannerTest::impossibleSettings_data()
{
    QTest::addColumn<int>("problem");
    QTest::addColumn<Kind>("kind");
    QTest::newRow("no BMP") << 0 << Kind::NeedsOwnProgram;
    QTest::newRow("both sides refused") << 1 << Kind::Failed;
    QTest::newRow("no such source") << 2 << Kind::Failed;
    QTest::newRow("scanner is off") << 3 << Kind::DeviceNotFound;
    QTest::newRow("busy") << 4 << Kind::Busy;
    QTest::newRow("cannot be opened") << 5 << Kind::Busy;
    QTest::newRow("service disabled") << 6 << Kind::ServiceDisabled;
}

void WiaScannerTest::impossibleSettings()
{
    // The transfer does not begin, so no page can come, which would be another than the asked one
    QFETCH(int, problem);
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::FeederBothSides);
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    switch (problem)
    {
        case 0:
            fixture.getFeeder()[WIA_IPA_FORMAT].writeResult = E_INVALIDARG;
            break;
        case 1:
            fixture.getFeeder()[WIA_IPS_DOCUMENT_HANDLING_SELECT].writeResult = E_INVALIDARG;
            break;
        case 2:
            fixture.world.devices.front().sources.resize(1);
            break;
        case 3:
            fixture.world.propertyResult = HRESULT(0x80210005);
            break;
        case 4:
            fixture.world.propertyResult = HRESULT(0x80210006);
            break;
        case 5:
            fixture.world.devices.front().openResult = HRESULT(0x80210006);
            break;
        case 6:
            fixture.world.managerResults = { HRESULT(0x80070422) };
            break;
    }
    QTEST(fixture.scan().kind, "kind");
    QCOMPARE(fixture.world.downloadCount, 0);
}

void WiaScannerTest::lostScannerIsNotAskedAgain()
{
    // Every call to a scanner, which is gone, can take long: the first answer is enough
    WiaFixture fixture;
    fixture.world.propertyResult = HRESULT(0x8021000A);
    QCOMPARE(fixture.scan().kind, Kind::DeviceNotFound);
    QCOMPARE(fixture.world.propertyCallCount, 1);
}

void WiaScannerTest::enumeratorsWithoutEnd()
{
    // The list of the scanners and the list of the sources never end (a broken driver): both are left after 256 items
    WiaFixture fixture;
    fixture.world.isEndless = true;
    QCOMPARE(fixture.backend->listDevices().devices.size(), size_t(256));
    QCOMPARE(fixture.world.itemCount, 256);

    fixture.world.itemCount = 0;
    fixture.world.devices.front().sources.erase(fixture.world.devices.front().sources.begin());
    QCOMPARE(fixture.scan().kind, Kind::Failed);
    QCOMPARE(fixture.world.itemCount, 256);
}

void WiaScannerTest::errorModeOfThreads()
{
    // Windows itself shows a window for a drive without a medium and for a library it cannot load, unless the thread does
    // not want it (SEM_FAILCRITICALERRORS = 1, SEM_NOOPENFILEERRORBOX = 0x8000)
    for (const auto role : { pdf::PDFScannerBackend::ThreadRole::Search, pdf::PDFScannerBackend::ThreadRole::Scan, pdf::PDFScannerBackend::ThreadRole::Cancel })
    {
        DWORD mode = 0;
        std::thread([&]()
        {
            SetThreadErrorMode(0, nullptr);
            pdf::PDFWiaScannerBackend backend;
            backend.initializeThread(role);
            mode = GetThreadErrorMode();
            backend.finalizeThread(role);
        }).join();
        QCOMPARE(mode & 0x8001u, DWORD(0x8001u));
    }
}

// ------------------------------------------------------------------ the pages

void WiaScannerTest::pageOfGlass()
{
    WiaFixture fixture;
    const QByteArray page = WiaFixture::createBmp(100, 60, 7);
    fixture.setPages({ page });
    const pdf::PDFScannerError error = fixture.scan();
    QVERIFY2(!error.isError(), qPrintable(error.detail));
    QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ page });
    QCOMPARE(fixture.world.downloadCount, 1);

    // The percentages of the driver, also those before the first byte; the end of the stream says 0 and is no progress
    std::vector<int> percentages = fixture.receiver.progress;
    std::erase(percentages, -1);
    const std::vector<int> expected = { 0, 25, 49, 50, 100 };
    QCOMPARE(percentages, expected);
}

void WiaScannerTest::bmpKinds_data()
{
    QTest::addColumn<int>("bitsPerPixel");
    QTest::addColumn<bool>("isTopDown");
    for (const int bitsPerPixel : { 1, 4, 8, 24, 32 })
    {
        QTest::addRow("%d bits", bitsPerPixel) << bitsPerPixel << false;
        QTest::addRow("%d bits from the top", bitsPerPixel) << bitsPerPixel << true;
    }
}

void WiaScannerTest::bmpKinds()
{
    // The whole page has exactly the bytes of its header: a row is filled to 4 bytes (13 pixels never fit)
    QFETCH(int, bitsPerPixel);
    QFETCH(bool, isTopDown);
    const QByteArray page = WiaFixture::createBmp(13, 5, 7, bitsPerPixel, isTopDown);
    WiaFixture fixture;
    fixture.setPages({ page });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ page });

    // The last byte of the last row is missing; the padding after it says nothing
    const int rowSize = (13 * bitsPerPixel + 7) / 8;
    const int paddingSize = (4 - rowSize % 4) % 4;
    WiaFixture cutFixture;
    cutFixture.setPages({ page.chopped(paddingSize + 1) });
    QCOMPARE(cutFixture.scan().kind, Kind::InvalidPage);
    QVERIFY(cutFixture.receiver.pages.empty());
}

void WiaScannerTest::headerAtTheEnd()
{
    // A feeder does not know the length of the paper: the driver writes the rows, then the header with the height, and
    // reads what it has written
    WiaFixture fixture;
    const QByteArray page = WiaFixture::createBmp(20, 30, 9);
    HRESULT readResult = E_FAIL;
    QByteArray readBytes(4, '\0');
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        QByteArray unfinished = page;
        std::fill_n(unfinished.begin() + 22, 4, '\0');
        download.write(unfinished);
        LARGE_INTEGER position = { };
        position.QuadPart = 22;
        ULARGE_INTEGER newPosition = { };
        download.stream->Seek(position, STREAM_SEEK_SET, &newPosition);
        download.stream->Write(page.constData() + 22, 4, nullptr);
        position.QuadPart = -4;
        download.stream->Seek(position, STREAM_SEEK_CUR, &newPosition);
        ULONG count = 0;
        readResult = newPosition.QuadPart == 22 ? download.stream->Read(readBytes.data(), 4, &count) : E_FAIL;
        return download.endStream();
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(readResult, S_OK);
    QCOMPARE(readBytes, page.mid(22, 4));
    QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ page });
}

void WiaScannerTest::feederUntilEmpty()
{
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    std::vector<QByteArray> pages;
    for (int i = 1; i <= 5; ++i)
    {
        pages.push_back(WiaFixture::createBmp(10 + i, 10, i));
    }
    fixture.setPages(pages, HRESULT(0x80210003));

    // The service makes the normal end of it, because pages have come
    QCOMPARE(fixture.scan().kind, Kind::FeederEmpty);
    QCOMPARE(fixture.receiver.pages, pages);
    QCOMPARE(fixture.world.downloadCount, 1);
    QCOMPARE(fixture.world.getLast(WIA_IPS_PAGES), LONG(0));
    QCOMPARE(fixture.world.getLast(WIA_IPS_DOCUMENT_HANDLING_SELECT), LONG(0x20));

    // A driver may end the same by a success
    WiaFixture successFixture;
    successFixture.setSource(pdf::PDFScanSource::Feeder);
    successFixture.setPages(pages, S_OK);
    QVERIFY(!successFixture.scan().isError());
    QCOMPARE(successFixture.receiver.pages, pages);
}

void WiaScannerTest::bothSides()
{
    // Two sheets = four pages, the front first
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::FeederBothSides, 2);
    fixture.world.driver = [](FakeDownload& download)
    {
        for (LONG i = 0; i < download.get(WIA_IPS_PAGES); ++i)
        {
            download.sendPage(WiaFixture::createBmp(10, 10, i + 1));
        }
        return S_OK;
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.world.getLast(WIA_IPS_DOCUMENT_HANDLING_SELECT), LONG(0x04));
    QCOMPARE(fixture.receiver.pages.size(), size_t(4));
    QCOMPARE(fixture.receiver.pages.back(), WiaFixture::createBmp(10, 10, 4));

    // A scanner, which can choose the first side, is told
    WiaFixture orderFixture;
    orderFixture.setSource(pdf::PDFScanSource::FeederBothSides, 1);
    orderFixture.getFeeder()[WIA_IPS_DOCUMENT_HANDLING_SELECT] = FakeProperty::createFlags(0x20, 0x3C);
    orderFixture.setPages({ WiaFixture::createBmp(10, 10, 1), WiaFixture::createBmp(10, 10, 2) });
    QVERIFY(!orderFixture.scan().isError());
    QCOMPARE(orderFixture.world.getLast(WIA_IPS_DOCUMENT_HANDLING_SELECT), LONG(0x0C));
}

void WiaScannerTest::driverCountsSheets()
{
    // The driver takes the number for sheets and would give twice as much: it is ended after the pages asked for
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::FeederBothSides, 1);
    HRESULT nextResult = S_OK;
    fixture.world.driver = [&](FakeDownload& download)
    {
        for (int i = 1; i <= 2; ++i)
        {
            download.sendPage(WiaFixture::createBmp(10, 10, i));
        }
        nextResult = download.openStream();
        return nextResult;
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(nextResult, S_FALSE);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
}

void WiaScannerTest::sheetsAreNotTakenInAfterLastPage_data()
{
    QTest::addColumn<pdf::PDFScanSource>("source");
    QTest::addColumn<int>("sidesPerSheet");
    QTest::newRow("both sides") << pdf::PDFScanSource::FeederBothSides << 2;
    QTest::newRow("one side") << pdf::PDFScanSource::Feeder << 1;
}

void WiaScannerTest::sheetsAreNotTakenInAfterLastPage()
{
    // Two sheets are wanted and the driver goes on for ever: it hears the end already with the end of the last page, so
    // the third sheet stays in the feeder
    QFETCH(pdf::PDFScanSource, source);
    QFETCH(int, sidesPerSheet);
    WiaFixture fixture;
    fixture.setSource(source, 2);
    int sheetCount = 0;
    fixture.world.driver = [&](FakeDownload& download)
    {
        while (sheetCount < 10)
        {
            ++sheetCount;
            for (int side = 0; side < sidesPerSheet; ++side)
            {
                if (const HRESULT result = download.sendPage(WiaFixture::createBmp(10, 10, 1)); result != S_OK)
                {
                    return result;
                }
            }
        }
        return S_OK;
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(sheetCount, 2);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2 * sidesPerSheet));

    // The glass has no next page: its driver is not interrupted at the end of the only one
    WiaFixture glassFixture;
    HRESULT glassResult = E_FAIL;
    glassFixture.world.driver = [&](FakeDownload& download) { return glassResult = download.sendPage(WiaFixture::createBmp(10, 10, 1)); };
    QVERIFY(!glassFixture.scan().isError());
    QCOMPARE(glassResult, S_OK);
}

void WiaScannerTest::lessPagesPerTransfer_data()
{
    // Ten sheets in the feeder, the driver allows five pages a transfer
    QTest::addColumn<int>("asked");
    QTest::addColumn<int>("pageCount");
    QTest::addColumn<QList<int>>("transfers");
    QTest::newRow("all") << 0 << 10 << QList<int>{ 5, 5, 5 };
    QTest::newRow("eight") << 8 << 8 << QList<int>{ 5, 3 };
    QTest::newRow("five") << 5 << 5 << QList<int>{ 5 };
    QTest::newRow("four") << 4 << 4 << QList<int>{ 4 };
    QTest::newRow("twenty") << 20 << 10 << QList<int>{ 5, 5, 5 };
}

void WiaScannerTest::lessPagesPerTransfer()
{
    // Each transfer ends with a success after its pages: nobody would hear, that the rest of the stack was not scanned
    QFETCH(int, asked);
    QFETCH(int, pageCount);
    QFETCH(QList<int>, transfers);
    WiaFixture fixture;
    fixture.getFeeder()[WIA_IPS_PAGES] = FakeProperty::createRange(1, 1, 5);
    fixture.setSource(pdf::PDFScanSource::Feeder, asked);
    int sheetCount = 10;
    QList<int> askedPages;
    fixture.world.driver = [&](FakeDownload& download)
    {
        askedPages << int(download.get(WIA_IPS_PAGES));
        for (int i = 0; i < askedPages.back(); ++i, --sheetCount)
        {
            if (sheetCount == 0)
            {
                return HRESULT(0x80210003);
            }
            if (const HRESULT result = download.sendPage(WiaFixture::createBmp(10, 10, i + 1)); result != S_OK)
            {
                --sheetCount;
                return result;
            }
        }
        return S_OK;
    };
    const Kind kind = fixture.scan().kind;
    QCOMPARE(kind, asked == 0 || asked == 20 ? Kind::FeederEmpty : Kind::None);
    QCOMPARE(fixture.receiver.pages.size(), size_t(pageCount));
    QCOMPARE(sheetCount, 10 - pageCount);
    QCOMPARE(askedPages, transfers);
}

void WiaScannerTest::onePagePerTransfer()
{
    // A driver, which gives one page a transfer whatever is asked, is asked until its feeder is empty...
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.getFeeder()[WIA_IPS_PAGES].forced = 1;
    fixture.world.driver = [&](FakeDownload& download)
    {
        return fixture.world.downloadCount <= 3 ? download.sendPage(WiaFixture::createBmp(10, 10, fixture.world.downloadCount)) : HRESULT(0x80210003);
    };
    QCOMPARE(fixture.scan().kind, Kind::FeederEmpty);
    QCOMPARE(fixture.receiver.pages.size(), size_t(3));

    // ... or until the sheets asked for are there
    WiaFixture sheetFixture;
    sheetFixture.setSource(pdf::PDFScanSource::Feeder, 2);
    sheetFixture.getFeeder().erase(WIA_IPS_PAGES);
    sheetFixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!sheetFixture.scan().isError());
    QCOMPARE(sheetFixture.receiver.pages.size(), size_t(2));

    // One sheet is one transfer, and so is the glass
    WiaFixture oneFixture;
    oneFixture.setSource(pdf::PDFScanSource::Feeder, 1);
    oneFixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!oneFixture.scan().isError());
    QCOMPARE(oneFixture.world.downloadCount, 1);
}

void WiaScannerTest::streamsWithoutEnd()
{
    // A driver, which does not say the end of its streams: the next stream and the end of the transfer say it
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.world.driver = [](FakeDownload& download)
    {
        for (int i = 1; i <= 2; ++i)
        {
            download.openStream();
            download.write(WiaFixture::createBmp(10, 10, i));
        }
        return S_OK;
    };
    QVERIFY(!fixture.scan().isError());
    const std::vector<QByteArray> expected = { WiaFixture::createBmp(10, 10, 1), WiaFixture::createBmp(10, 10, 2) };
    QCOMPARE(fixture.receiver.pages, expected);
}

void WiaScannerTest::previewIsOnePage()
{
    WiaFixture fixture;
    fixture.request.isPreview = true;
    fixture.request.settings.resolution = 75;
    fixture.request.settings.area = QRectF(0.0, 0.0, 215.9, 297.0022);
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
    // 8.5 x 11.693 inches at 75 dpi; the picture is a scan, not the reduced preview of the driver
    QCOMPARE(fixture.world.getLast(WIA_IPS_XEXTENT), LONG(637));
    QCOMPARE(fixture.world.getLast(WIA_IPS_YEXTENT), LONG(876));
    QCOMPARE(fixture.world.getLast(WIA_IPS_PREVIEW), LONG(-1));
}

// ------------------------------------------------------------------ the errors

void WiaScannerTest::emptyFeeder_data()
{
    QTest::addColumn<bool>("isStreamOpened");
    QTest::addColumn<quint32>("result");
    QTest::newRow("at once") << false << 0x80210003u;
    QTest::newRow("after an empty stream") << true << 0x80210003u;
    QTest::newRow("success without a page") << false << 0u;
    QTest::newRow("success with an empty stream") << true << 0u;
    QTest::newRow("end of media") << true << 0x00210001u;
}


void WiaScannerTest::emptyFeeder()
{
    // Whatever number of sheets is asked: one sheet is one page, as the glass has, but the feeder can be empty
    QFETCH(bool, isStreamOpened);
    QFETCH(quint32, result);
    for (const int sheetCount : { 0, 1, 2 })
    {
        WiaFixture fixture;
        fixture.setSource(pdf::PDFScanSource::Feeder, sheetCount);
        fixture.world.driver = [=](FakeDownload& download)
        {
            if (isStreamOpened)
            {
                download.openStream();
                download.endStream();
            }
            return HRESULT(result);
        };
        QCOMPARE(fixture.scan().kind, Kind::FeederEmpty);
        QVERIFY(fixture.receiver.pages.empty());
    }
}

void WiaScannerTest::noPageOfGlass()
{
    // The glass is never empty: a success without a page is an error
    WiaFixture fixture;
    fixture.setPages({ });
    QCOMPARE(fixture.scan().kind, Kind::Failed);

    // The user has pressed Cancel at the scanner
    WiaFixture deviceFixture;
    deviceFixture.setPages({ }, S_FALSE);
    QCOMPARE(deviceFixture.scan().kind, Kind::Failed);
}

void WiaScannerTest::errorOnThirdPage()
{
    // The paper is jammed in the middle of the third sheet: the two pages stay, the cut one is not taken for a page
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.world.driver = [](FakeDownload& download)
    {
        download.sendPage(WiaFixture::createBmp(40, 40, 1));
        download.sendPage(WiaFixture::createBmp(40, 40, 2));
        download.openStream();
        download.write(WiaFixture::createBmp(40, 40, 3).first(2000));
        download.stream.Reset();
        download.endStream();
        return HRESULT(0x80210002);
    };
    QCOMPARE(fixture.scan().kind, Kind::PaperJam);
    const std::vector<QByteArray> expected = { WiaFixture::createBmp(40, 40, 1), WiaFixture::createBmp(40, 40, 2) };
    QCOMPARE(fixture.receiver.pages, expected);
}

void WiaScannerTest::damagedPages_data()
{
    // Numbers of the header, which the data do not have
    QTest::addColumn<QByteArray>("page");
    const QByteArray page = WiaFixture::createBmp(16, 16, 5);
    auto changed = [&page](int offset, quint32 value)
    {
        QByteArray bytes = page;
        qToLittleEndian<quint32>(value, bytes.data() + offset);
        return bytes;
    };
    QTest::newRow("header only") << page.first(54);
    QTest::newRow("part of the header") << page.first(30);
    QTest::newRow("no BMP") << QByteArray(1000, 'x');
    QTest::newRow("one row more") << changed(22, 17);
    QTest::newRow("largest height") << changed(22, 0x7FFFFFFF);
    QTest::newRow("smallest height") << changed(22, 0x80000000);
    QTest::newRow("height 0") << changed(22, 0);
    QTest::newRow("width 0") << changed(18, 0);
    QTest::newRow("negative width") << changed(18, quint32(-16));
    QTest::newRow("largest width") << changed(18, 0x7FFFFFFF);
    QTest::newRow("data behind the end") << changed(10, 0xFFFFFFFF);
    QTest::newRow("data in the header") << changed(10, 20);
    QTest::newRow("header of another kind") << changed(14, 12);
    QTest::newRow("JPEG in BMP") << changed(30, 4);
    QTest::newRow("0 bits") << changed(26, 1);
    QTest::newRow("65535 bits") << changed(26, 0xFFFF0001);
}

void WiaScannerTest::damagedPages()
{
    QFETCH(QByteArray, page);
    WiaFixture fixture;
    fixture.setPages({ page });
    QCOMPARE(fixture.scan().kind, Kind::InvalidPage);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::unusualHeaders()
{
    // What the coder can read is a whole page: no position of the rows, the old header of OS/2, no padding of the last row
    const QByteArray page = WiaFixture::createBmp(15, 4, 5);
    QByteArray withoutPosition = page;
    qToLittleEndian<quint32>(0, withoutPosition.data() + 10);
    QByteArray core("BM");
    core.append(12, '\0');
    core.append(12, '\0');
    qToLittleEndian<quint32>(26, core.data() + 10);
    qToLittleEndian<quint32>(12, core.data() + 14);
    qToLittleEndian<quint16>(15, core.data() + 18);
    qToLittleEndian<quint16>(4, core.data() + 20);
    qToLittleEndian<quint16>(1, core.data() + 22);
    qToLittleEndian<quint16>(24, core.data() + 24);
    core.append(page.mid(54));
    for (const QByteArray& bytes : { withoutPosition, core, page.chopped(3) })
    {
        WiaFixture fixture;
        fixture.setPages({ bytes });
        QCOMPARE(fixture.scan().kind, Kind::None);
        QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ bytes });
    }
}

void WiaScannerTest::tooLargePage()
{
    // 65501 points in a row, all of them came: another scan would only repeat it
    WiaFixture fixture;
    fixture.setPages({ WiaFixture::createBmp(65501, 1, 5, 1) });
    QCOMPARE(fixture.scan().kind, Kind::PageTooLarge);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::reservedSpaceIsNoPage()
{
    // The driver sets the size of the stream first. The paper is jammed after 30 of 100 rows: the rows, which were never
    // written, are no black part of the page.
    for (const bool isJammed : { true, false })
    {
        WiaFixture fixture;
        fixture.setSource(pdf::PDFScanSource::Feeder);
        const QByteArray bytes = WiaFixture::createBmp(100, 100, 200);
        fixture.world.driver = [&](FakeDownload& download)
        {
            download.openStream();
            ULARGE_INTEGER size = { };
            size.QuadPart = ULONGLONG(bytes.size()) + 100;
            download.stream->SetSize(size);
            download.write(isJammed ? bytes.first(54 + 300 * 30) : bytes);
            download.stream.Reset();
            download.endStream();
            return isJammed ? HRESULT(0x80210002) : HRESULT(0x80210003);
        };
        QCOMPARE(fixture.scan().kind, isJammed ? Kind::PaperJam : Kind::FeederEmpty);
        QCOMPARE(fixture.receiver.pages, isJammed ? std::vector<QByteArray>() : std::vector<QByteArray>{ bytes });
    }
}

void WiaScannerTest::cutPageEndsBatch()
{
    // Pages 1, 3 would be a document without page 2: nothing comes after a page, which was lost, and the driver hears it
    // before it takes the next sheet in. It ends with a success.
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    std::vector<HRESULT> results;
    fixture.world.driver = [&](FakeDownload& download)
    {
        results = { download.sendPage(WiaFixture::createBmp(10, 10, 1)), download.sendPage(WiaFixture::createBmp(10, 10, 2).chopped(50)), download.openStream() };
        return S_OK;
    };
    QCOMPARE(fixture.scan().kind, Kind::InvalidPage);
    const std::vector<HRESULT> expected = { S_OK, S_OK, S_FALSE };
    QCOMPARE(results, expected);
    QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ WiaFixture::createBmp(10, 10, 1) });
}

void WiaScannerTest::errorAfterLastPage()
{
    // Everything asked for is there: what the scanner says while it goes back is no error of the scan
    WiaFixture fixture;
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) }, HRESULT(0x8021000A));
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
}

void WiaScannerTest::tooMuchData_data()
{
    QTest::addColumn<bool>("isStreamEnded");
    QTest::newRow("with the end of the stream") << true;
    QTest::newRow("without the end of the stream") << false;
}

void WiaScannerTest::tooMuchData()
{
    // More than 1 GB for a page is refused by its position, nothing is written. The driver gives back our own code of a
    // full disk, but the disk is not full.
    QFETCH(bool, isStreamEnded);
    WiaFixture fixture;
    HRESULT writeResult = S_OK;
    HRESULT sizeResult = S_OK;
    HRESULT seekResult = S_OK;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        LARGE_INTEGER position = { };
        position.QuadPart = pdf::PDFScannedRawData::MAXIMUM_SIZE + 1;
        seekResult = download.stream->Seek(position, STREAM_SEEK_SET, nullptr);
        ULARGE_INTEGER size = { };
        size.QuadPart = ULONGLONG(-1);
        sizeResult = download.stream->SetSize(size);
        position.QuadPart = pdf::PDFScannedRawData::MAXIMUM_SIZE - 1;
        download.stream->Seek(position, STREAM_SEEK_SET, nullptr);
        writeResult = download.stream->Write("ab", 2, nullptr);
        if (isStreamEnded)
        {
            download.endStream();
        }
        return writeResult;
    };
    QCOMPARE(fixture.scan().kind, Kind::PageTooLarge);
    QCOMPARE(seekResult, STG_E_INVALIDFUNCTION);
    QCOMPARE(sizeResult, STG_E_MEDIUMFULL);
    QCOMPARE(writeResult, STG_E_MEDIUMFULL);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::fullDisk_data()
{
    tooMuchData_data();
}

void WiaScannerTest::fullDisk()
{
    // The page cannot be stored: the reason is the disk, whatever the driver makes of the refused write
    QFETCH(bool, isStreamEnded);
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.receiver.temporaryFolder = folder.filePath(QStringLiteral("missing/folder"));
    fixture.receiver.memoryLimit = 100;
    HRESULT writeResult = S_OK;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        writeResult = download.write(WiaFixture::createBmp(10, 10, 1));
        if (isStreamEnded)
        {
            download.endStream();
        }
        return E_FAIL;
    };
    const pdf::PDFScannerError error = fixture.scan();
    QCOMPARE(writeResult, STG_E_MEDIUMFULL);
    QCOMPARE(error.kind, Kind::StorageFailed);
    QVERIFY(!error.detail.isEmpty());
}

void WiaScannerTest::refusedPageEndsScan()
{
    // The coder cannot use the second page: the driver is told to end, no other page comes
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.receiver.refusedPage = 2;
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1), WiaFixture::createBmp(10, 10, 2), WiaFixture::createBmp(10, 10, 3) });
    fixture.scan();
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
}

void WiaScannerTest::sameErrorAgain()
{
    // The driver asks again and again: three times it may go on, then its own code ends it. Its result says less than
    // its message.
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    std::vector<HRESULT> results;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.sendPage(WiaFixture::createBmp(10, 10, 1));
        results.push_back(download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x00210002)));
        results.push_back(download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210002)));
        while (results.size() < 100 && results.back() == S_OK)
        {
            results.push_back(download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210010)));
        }
        return E_FAIL;
    };
    QCOMPARE(fixture.scan().kind, Kind::CoverOpen);
    const std::vector<HRESULT> expected = { S_OK, S_OK, S_OK, S_OK, S_OK, HRESULT(0x80210010) };
    QCOMPARE(results, expected);
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
}

void WiaScannerTest::errorsInTurn()
{
    // A, B, A, B: no error comes twice in a row, but the page does not go on. Ten are accepted, then the last code ends it.
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    int acceptedCount = 0;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        for (int i = 0; i < 1000; ++i)
        {
            download.sendStatus(10);
            const HRESULT result = download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, i % 2 == 0 ? HRESULT(0x80210010) : HRESULT(0x80210002));
            if (result != S_OK)
            {
                return result;
            }
            ++acceptedCount;
        }
        return S_OK;
    };
    QCOMPARE(fixture.scan().kind, Kind::CoverOpen);
    QCOMPARE(acceptedCount, 10);

    // The page goes on between them: the driver has recovered each time
    WiaFixture progressFixture;
    progressFixture.world.driver = [](FakeDownload& download)
    {
        download.openStream();
        for (int i = 0; i < 40; ++i)
        {
            download.sendStatus(i + 1);
            if (const HRESULT result = download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, i % 2 == 0 ? HRESULT(0x80210010) : HRESULT(0x80210002)); result != S_OK)
            {
                return result;
            }
        }
        download.write(WiaFixture::createBmp(10, 10, 1));
        return download.endStream();
    };
    QCOMPARE(progressFixture.scan().kind, Kind::None);
    QCOMPARE(progressFixture.receiver.pages.size(), size_t(1));
}

void WiaScannerTest::warmUpInTransfer_data()
{
    QTest::addColumn<bool>("isErrorHandlerUsed");
    QTest::newRow("message of the transfer") << false;
    QTest::newRow("message for the error handler") << true;
}

void WiaScannerTest::warmUpInTransfer()
{
    // The driver waits for the lamp itself and says it again and again: it is no error, however often it comes
    QFETCH(bool, isErrorHandlerUsed);
    WiaFixture fixture(isErrorHandlerUsed);
    fixture.world.driver = [=](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        download.callback.As(&handler);
        for (int i = 0; i < 100; ++i)
        {
            const HRESULT result = handler ? handler->ReportStatus(0, nullptr, HRESULT(0x80210007), 0) : download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
            if (result != S_OK)
            {
                return result;
            }
        }
        return download.sendPage(WiaFixture::createBmp(10, 10, 1));
    };
    QCOMPARE(fixture.scan().kind, Kind::None);
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));

    // The stop is told by the next one
    WiaFixture stoppedFixture(isErrorHandlerUsed);
    int messageCount = 0;
    stoppedFixture.world.driver = [&](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        download.callback.As(&handler);
        HRESULT result = S_OK;
        for (; messageCount < 100 && result == S_OK; ++messageCount)
        {
            result = handler ? handler->ReportStatus(0, nullptr, HRESULT(0x80210007), 0) : download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
            stoppedFixture.receiver.cancel();
        }
        return result;
    };
    stoppedFixture.scan();
    QCOMPARE(messageCount, 2);
}

/// Waits for the lamp as the service does, without its time
class WarmUpReceiver : public TestReceiver
{
public:
    virtual bool waitForWarmUp() override { return ++waitCount <= largestWaitCount && !isCanceled(); }

    int waitCount = 0;
    int largestWaitCount = 1000;
};

void WiaScannerTest::warmUpEndsTransfer()
{
    // The driver does not wait: the transfer is tried again on the same connection, until the receiver has had enough.
    // The result of some drivers says nothing, only their message.
    for (const quint32 transferResult : { 0x80210007u, 0x80004005u, 0u })
    {
        WiaFixture fixture;
        WarmUpReceiver receiver;
        fixture.world.driver = [&](FakeDownload& download)
        {
            if (fixture.world.downloadCount > 3)
            {
                return download.sendPage(WiaFixture::createBmp(10, 10, 1));
            }
            download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
            return HRESULT(transferResult);
        };
        QCOMPARE(fixture.backend->scan(fixture.request, &receiver).kind, Kind::None);
        QCOMPARE(receiver.waitCount, 3);
        QCOMPARE(receiver.pages.size(), size_t(1));
        QCOMPARE(fixture.world.managerCount, 1);

        WiaFixture coldFixture;
        WarmUpReceiver coldReceiver;
        coldReceiver.largestWaitCount = 5;
        coldFixture.setPages({ }, HRESULT(0x80210007));
        QCOMPARE(coldFixture.backend->scan(coldFixture.request, &coldReceiver).kind, Kind::WarmingUp);
        QCOMPARE(coldFixture.world.downloadCount, 6);
    }

    // The lamp was ready, but there is no paper: what the first transfer has said is no reason of the second one
    WiaFixture emptyFixture;
    WarmUpReceiver emptyReceiver;
    emptyFixture.setSource(pdf::PDFScanSource::Feeder);
    emptyFixture.world.driver = [&](FakeDownload& download)
    {
        if (emptyFixture.world.downloadCount == 1)
        {
            download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
            return HRESULT(0x80210007);
        }
        return S_OK;
    };
    QCOMPARE(emptyFixture.backend->scan(emptyFixture.request, &emptyReceiver).kind, Kind::FeederEmpty);
    QCOMPARE(emptyReceiver.waitCount, 1);

    // The lamp was ready, what came then is another error
    WiaFixture failedFixture;
    failedFixture.world.driver = [](FakeDownload& download)
    {
        download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
        download.sendStatus(10);
        return E_FAIL;
    };
    QCOMPARE(failedFixture.scan().kind, Kind::Failed);
}

void WiaScannerTest::warmUpBetweenTransfers()
{
    // One page a transfer, the lamp goes out before the second one: the pages stay in their number and order
    WiaFixture fixture;
    WarmUpReceiver receiver;
    fixture.setSource(pdf::PDFScanSource::Feeder, 3);
    fixture.getFeeder()[WIA_IPS_PAGES].forced = 1;
    int pageCount = 0;
    fixture.world.driver = [&](FakeDownload& download)
    {
        return fixture.world.downloadCount == 2 ? HRESULT(0x80210007) : download.sendPage(WiaFixture::createBmp(10, 10, ++pageCount));
    };
    QCOMPARE(fixture.backend->scan(fixture.request, &receiver).kind, Kind::None);
    const std::vector<QByteArray> expected = { WiaFixture::createBmp(10, 10, 1), WiaFixture::createBmp(10, 10, 2), WiaFixture::createBmp(10, 10, 3) };
    QCOMPARE(receiver.pages, expected);
    QCOMPARE(fixture.world.downloadCount, 4);
}

void WiaScannerTest::recoveredErrorIsForgotten()
{
    // The user has closed the cover, the page came: the error of the page after it is another one
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.world.driver = [](FakeDownload& download)
    {
        for (int i = 1; i <= 3; ++i)
        {
            for (int j = 0; j < 2; ++j)
            {
                if (const HRESULT result = download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210010)); result != S_OK)
                {
                    return result;
                }
            }
            download.sendPage(WiaFixture::createBmp(10, 10, i));
        }
        return E_FAIL;
    };
    QCOMPARE(fixture.scan().kind, Kind::Failed);
    QCOMPARE(fixture.receiver.pages.size(), size_t(3));
}

void WiaScannerTest::results_data()
{
    QTest::addColumn<quint32>("result");
    QTest::addColumn<Kind>("kind");
    QTest::newRow("unplugged") << 0x8021000Au << Kind::DeviceNotFound;
    QTest::newRow("turned off") << 0x80210005u << Kind::DeviceNotFound;
    QTest::newRow("service stopped") << 0x800706BAu << Kind::ServiceDisabled;
    QTest::newRow("service restarted") << 0x80010108u << Kind::ServiceDisabled;
    QTest::newRow("multiple feed") << 0x80210014u << Kind::MultipleFeed;
    QTest::newRow("own window wanted") << 0x80210008u << Kind::NeedsOwnProgram;
    QTest::newRow("stopped at the scanner") << 0x00000001u << Kind::None;
}

void WiaScannerTest::results()
{
    // In the middle of the second page: the first one stays, the reason is told
    QFETCH(quint32, result);
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.world.driver = [=](FakeDownload& download)
    {
        download.sendPage(WiaFixture::createBmp(10, 10, 1));
        download.openStream();
        download.write(WiaFixture::createBmp(10, 10, 2));
        return HRESULT(result);
    };
    const pdf::PDFScannerError error = fixture.scan();
    QTEST(error.kind, "kind");
    QCOMPARE(error.detail.contains(QString::number(result, 16)), error.isError());

    // No END_OF_STREAM has come: the page in work is not taken, though its rows are there
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
}

// ------------------------------------------------------------------ no window

void WiaScannerTest::noErrorHandler()
{
    // Windows shows its error windows only to an application, which has an error handler: the backend of the
    // application (the factory makes this one) has none, also after an error
    WiaFixture fixture;
    std::vector<HRESULT> results;
    fixture.world.driver = [&](FakeDownload& download)
    {
        for (int i = 0; i < 2; ++i)
        {
            for (const IID& iid : { __uuidof(IWiaAppErrorHandler), __uuidof(IWiaErrorHandler) })
            {
                void* object = &object;
                results.push_back(download.callback->QueryInterface(iid, &object));
                results.push_back(object ? E_UNEXPECTED : S_OK);
            }
            download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210002));
        }
        ComPtr<IUnknown> unknown;
        results.push_back(download.callback.As(&unknown));
        return HRESULT(0x80210002);
    };
    QCOMPARE(fixture.scan().kind, Kind::PaperJam);
    const std::vector<HRESULT> expected = { E_NOINTERFACE, S_OK, E_NOINTERFACE, S_OK, E_NOINTERFACE, S_OK, E_NOINTERFACE, S_OK, S_OK };
    QCOMPARE(results, expected);
}

void WiaScannerTest::errorHandlerFallback()
{
    // The other documented way: the handler is there, shows nothing and never says "not handled" (0x0021000A), which
    // would give the message to the windows of the driver
    WiaFixture fixture(true);
    std::vector<HRESULT> results;
    HWND window = reinterpret_cast<HWND>(1);
    bool hasDriverHandler = true;
    fixture.world.driver = [&](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        ComPtr<IWiaErrorHandler> driverHandler;
        hasDriverHandler = SUCCEEDED(download.callback.As(&driverHandler));
        if (FAILED(download.callback.As(&handler)) || handler->GetWindow(&window) != S_OK)
        {
            return E_UNEXPECTED;
        }
        results.push_back(handler->ReportStatus(0, nullptr, HRESULT(0x00210002), 10));
        while (results.size() < 100 && results.back() == S_OK)
        {
            results.push_back(handler->ReportStatus(0, nullptr, HRESULT(0x80210002), 0));
        }
        return E_ABORT;
    };
    QCOMPARE(fixture.scan().kind, Kind::PaperJam);
    QVERIFY(!hasDriverHandler);
    QVERIFY(!window);
    const std::vector<HRESULT> expected = { S_OK, S_OK, S_OK, S_OK, HRESULT(0x80210002) };
    QCOMPARE(results, expected);

    // A stopped scan ends at the next message
    WiaFixture stoppedFixture(true);
    HRESULT stoppedResult = S_OK;
    stoppedFixture.world.driver = [&](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        download.callback.As(&handler);
        stoppedFixture.receiver.cancel();
        stoppedResult = handler->ReportStatus(0, nullptr, HRESULT(0x80210002), 0);
        return stoppedResult;
    };
    stoppedFixture.scan();
    QCOMPARE(stoppedResult, S_FALSE);
}

// ------------------------------------------------------------------ the stop

void WiaScannerTest::stopBeforeTransfer()
{
    // Stopped, while the scanner was being opened: the transfer does not begin
    WiaFixture fixture;
    fixture.receiver.cancel();
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    fixture.scan();
    QCOMPARE(fixture.world.downloadCount, 0);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::stopBeforeFirstMessage()
{
    // The driver heats its lamp and says nothing, Cancel ends it. The first Cancel came too early for it (before its
    // work began), so it is said again.
    WiaFixture fixture;
    fixture.world.driver = [&](FakeDownload& download)
    {
        fixture.world.entered.release();
        for (int i = 0; i < 2; ++i)
        {
            download.waitForCancel();
        }
        return S_FALSE;
    };
    std::thread canceler([&fixture]()
    {
        fixture.world.entered.acquire();
        fixture.receiver.cancel();
        fixture.backend->cancel();
    });
    const pdf::PDFScannerError error = fixture.scan();
    canceler.join();
    QVERIFY(!error.isError());
    QVERIFY(fixture.world.cancelCount >= 2);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::questionOfWindowsIsNoMessage()
{
    // Windows asks for the error handler at the begin of the transfer. The driver knows nothing of the transfer yet and
    // forgets the first Cancel, so it is said again.
    WiaFixture fixture;
    fixture.world.driver = [&](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        download.callback.As(&handler);
        fixture.world.entered.release();
        for (int i = 0; i < 2; ++i)
        {
            fixture.world.canceled.tryAcquire(1, 5000);
        }
        return S_FALSE;
    };
    std::thread canceler([&fixture]()
    {
        fixture.world.entered.acquire();
        fixture.receiver.cancel();
        fixture.backend->cancel();
    });
    fixture.scan();
    canceler.join();
    QVERIFY(fixture.world.cancelCount >= 2);
}

/// Stops the scan just after the backend has asked for it \p count times
class StopReceiver : public TestReceiver
{
public:
    virtual bool isCanceled() const override
    {
        const bool result = TestReceiver::isCanceled();
        if (count > 0 && --count == 0)
        {
            onAsked();
        }
        return result;
    }

    mutable std::atomic<int> count = 0;
    std::function<void()> onAsked;
};

void WiaScannerTest::stopBetweenTransfers()
{
    // The feeder gives one page a transfer. The stop comes, when the driver does nothing: it says nothing to it, so the
    // next transfer must not begin (the sheet would be taken in). The stop is tried after every look of the backend.
    for (int count = 1; count <= 6; ++count)
    {
        WiaFixture fixture;
        StopReceiver receiver;
        fixture.getFeeder()[WIA_IPS_PAGES] = FakeProperty::createFixed(1);
        fixture.setSource(pdf::PDFScanSource::Feeder);
        bool isStopped = false;
        bool isHeard = true;
        std::thread canceler;
        receiver.onAsked = [&]()
        {
            // The first Cancel comes, before the backend goes on
            isStopped = true;
            receiver.cancel();
            canceler = std::thread([&fixture]() { fixture.backend->cancel(); });
            fixture.world.canceled.tryAcquire(1, 30000);
        };
        fixture.world.driver = [&](FakeDownload& download)
        {
            if (isStopped)
            {
                // The driver works before its first message: only another Cancel tells it, that it should not
                isHeard = fixture.world.canceled.tryAcquire(1, 3000);
                return S_FALSE;
            }
            if (fixture.world.downloadCount > 1)
            {
                return HRESULT(0x80210003);
            }
            const HRESULT result = download.sendPage(WiaFixture::createBmp(10, 10, 1));
            receiver.count = count;
            return result;
        };
        fixture.backend->scan(fixture.request, &receiver);
        if (canceler.joinable())
        {
            canceler.join();
        }
        QVERIFY(isStopped || count > 4);
        QVERIFY2(isHeard, qPrintable(QString::number(count)));
    }
}

void WiaScannerTest::stopInPage()
{
    // As in the try-out: Cancel in the middle, then END_OF_STREAM with an empty stream and S_FALSE. Here half of the
    // page is written already.
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.world.driver = [&](FakeDownload& download)
    {
        ComPtr<IWiaAppErrorHandler> handler;
        download.callback.As(&handler);
        download.sendPage(WiaFixture::createBmp(40, 40, 1));
        download.openStream();
        download.sendStatus(49);
        download.write(WiaFixture::createBmp(40, 40, 2).first(1000));
        fixture.world.entered.release();
        download.waitForCancel();
        download.stream.Reset();
        download.endStream();
        download.sendMessage(WIA_TRANSFER_MSG_END_OF_TRANSFER);
        return S_FALSE;
    };
    std::thread canceler([&fixture]()
    {
        fixture.world.entered.acquire();
        fixture.receiver.cancel();
        fixture.backend->cancel();
    });
    const pdf::PDFScannerError error = fixture.scan();
    canceler.join();
    QVERIFY(!error.isError());
    QCOMPARE(fixture.world.cancelCount.load(), 1);
    QCOMPARE(fixture.receiver.pages, std::vector<QByteArray>{ WiaFixture::createBmp(40, 40, 1) });
}

void WiaScannerTest::stopWithoutDriver()
{
    // The driver does not listen to Cancel: the next message ends it, a page finished after the stop is dropped
    WiaFixture fixture;
    std::vector<HRESULT> results;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        download.write(WiaFixture::createBmp(10, 10, 1));
        fixture.receiver.cancel();
        results = { download.sendStatus(60), download.endStream(), download.openStream() };
        return S_OK;
    };
    QVERIFY(!fixture.scan().isError());
    const std::vector<HRESULT> expected = { S_FALSE, S_FALSE, S_FALSE };
    QCOMPARE(results, expected);
    QVERIFY(fixture.receiver.pages.empty());
}

void WiaScannerTest::stopBetweenPages()
{
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    HRESULT nextResult = S_OK;
    bool isStreamGiven = true;
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.sendPage(WiaFixture::createBmp(10, 10, 1));
        fixture.receiver.cancel();
        nextResult = download.openStream();
        isStreamGiven = download.stream != nullptr;
        return nextResult;
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(nextResult, S_FALSE);
    QVERIFY(!isStreamGiven);
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
}

void WiaScannerTest::stopWhilePageIsCoded()
{
    // Cancel comes from its thread, while the page is being coded inside of the callback: it does not wait for it
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    bool isCancelInTime = false;
    fixture.receiver.onPage = [&]()
    {
        fixture.world.entered.release();
        isCancelInTime = fixture.world.canceled.tryAcquire(1, 30000);
    };
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1), WiaFixture::createBmp(10, 10, 2) });
    std::thread canceler([&fixture]()
    {
        fixture.world.entered.acquire();
        fixture.receiver.cancel();
        fixture.backend->cancel();
    });
    QVERIFY(!fixture.scan().isError());
    canceler.join();
    QVERIFY(isCancelInTime);
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
}

void WiaScannerTest::cancelWithoutScan()
{
    // Before the first scan and after the last one there is nothing to stop; the scan after it is a whole one
    WiaFixture fixture;
    fixture.backend->cancel();
    fixture.setPages({ WiaFixture::createBmp(10, 10, 1) });
    QVERIFY(!fixture.scan().isError());
    fixture.backend->cancel();
    QCOMPARE(fixture.world.cancelCount.load(), 0);
    fixture.receiver.isEnded = false;
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
}

// ------------------------------------------------------------------ the threads and the end

void WiaScannerTest::driverInOtherThreads()
{
    // The messages come in threads of COM: the pages in one, other messages at the same time in another
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.receiver.memoryLimit = 1000;
    std::vector<QByteArray> pages;
    for (int i = 1; i <= 20; ++i)
    {
        pages.push_back(WiaFixture::createBmp(40, 40, i));
    }
    fixture.world.driver = [&pages](FakeDownload& download)
    {
        std::atomic<bool> isEnd = false;
        FakeDownload other = download;
        std::thread messages([&other, &isEnd]()
        {
            while (!isEnd)
            {
                other.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x00210002));
            }
        });
        HRESULT result = S_OK;
        std::thread transfer([&]()
        {
            for (const QByteArray& page : pages)
            {
                result = result == S_OK ? download.sendPage(page) : result;
            }
        });
        transfer.join();
        isEnd = true;
        messages.join();
        return result;
    };
    QVERIFY(!fixture.scan().isError());
    QCOMPARE(fixture.receiver.pages, pages);
}

void WiaScannerTest::objectsAreReleased_data()
{
    QTest::addColumn<int>("end");
    QTest::newRow("page") << 0;
    QTest::newRow("stop") << 1;
    QTest::newRow("error") << 2;
    QTest::newRow("no answer") << 3;
}

void WiaScannerTest::objectsAreReleased()
{
    // After each scan the application holds nothing: the objects of the driver (the count of the fixture) and its own
    // ones, which the driver has got. The test has the last reference of each of them, so its release destroys them.
    QFETCH(int, end);
    WiaFixture fixture;
    fixture.setSource(pdf::PDFScanSource::Flatbed);
    std::vector<IUnknown*> objects;
    fixture.world.driver = [&](FakeDownload& download) -> HRESULT
    {
        download.callback->AddRef();
        objects.push_back(download.callback.Get());
        if (end == 3)
        {
            // The scanner of the owner: the scan was taken, then nothing until the limit of the driver
            return E_FAIL;
        }
        if (const HRESULT result = download.openStream(); result != S_OK)
        {
            return result;
        }
        download.stream->AddRef();
        objects.push_back(download.stream.Get());
        if (end == 1)
        {
            fixture.receiver.cancel();
            download.stream.Reset();
            return download.endStream();
        }
        if (end == 2)
        {
            return WIA_ERROR_PAPER_JAM;
        }
        const HRESULT result = download.write(WiaFixture::createBmp(40, 30, 1));
        download.stream.Reset();
        return result == S_OK ? download.endStream() : result;
    };

    for (int i = 0; i < 3; ++i)
    {
        fixture.receiver.cancel(false);
        fixture.receiver.isEnded = false;
        const pdf::PDFScannerError error = fixture.scan();
        QCOMPARE(error.isError(), end >= 2);
        QCOMPARE(fixture.world.objectCount.load(), 0);
        QCOMPARE(objects.size(), size_t(end == 3 ? 1 : 2));
        for (IUnknown* object : objects)
        {
            QCOMPARE(object->Release(), ULONG(0));
        }
        objects.clear();
    }
    QCOMPARE(fixture.receiver.pages.size(), size_t(end == 0 ? 3 : 0));
}

void WiaScannerTest::messageAfterEnd()
{
    // The driver keeps the callback and the stream and uses them after the end (the fixture watches the receiver)
    WiaFixture fixture;
    std::unique_ptr<FakeDownload> late;
    fixture.world.driver = [&late](FakeDownload& download)
    {
        late = std::make_unique<FakeDownload>(download);
        download.openStream();
        late->stream = download.stream;
        download.write(WiaFixture::createBmp(10, 10, 1).first(100));
        return HRESULT(0x8021000A);
    };
    QCOMPARE(fixture.scan().kind, Kind::DeviceNotFound);
    QCOMPARE(late->sendStatus(70), S_FALSE);
    QCOMPARE(late->stream->Write("a", 1, nullptr), STG_E_REVERTED);
    QCOMPARE(late->endStream(), S_FALSE);
    QCOMPARE(late->openStream(), S_FALSE);
    QVERIFY(!late->stream);

    // Also after the backend itself
    fixture.backend.reset();
    QCOMPARE(late->sendStatus(80), S_FALSE);
    late.reset();
}

void WiaScannerTest::streamInterface()
{
    // What a driver may ask of its stream
    WiaFixture fixture;
    fixture.world.driver = [](FakeDownload& download)
    {
        download.openStream();
        IStream* stream = download.stream.Get();
        ComPtr<ISequentialStream> sequential;
        ComPtr<IPersist> other;
        ULARGE_INTEGER size = { };
        size.QuadPart = 10;
        STATSTG information = { };
        LARGE_INTEGER position = { };
        ULARGE_INTEGER newPosition = { };
        char bytes[4] = { };
        ULONG count = 0;
        position.QuadPart = -2;
        const bool isCorrect = download.stream.As(&sequential) == S_OK && download.stream.As(&other) == E_NOINTERFACE &&
                               stream->SetSize(size) == S_OK && stream->Stat(&information, STATFLAG_NONAME) == S_OK && information.cbSize.QuadPart == 10 && information.type == STGTY_STREAM &&
                               stream->Seek(position, STREAM_SEEK_END, &newPosition) == S_OK && newPosition.QuadPart == 8 &&
                               stream->Read(bytes, 4, &count) == S_FALSE && count == 2 &&
                               stream->Seek(position, STREAM_SEEK_SET, nullptr) == STG_E_INVALIDFUNCTION && stream->Commit(STGC_DEFAULT) == S_OK;
        return isCorrect ? HRESULT(0x80210014) : E_UNEXPECTED;
    };
    QCOMPARE(fixture.scan().kind, Kind::MultipleFeed);
}

// ------------------------------------------------------------------ the whole way with the service and the coder

void WiaScannerTest::throughService()
{
    // The search, the question and the scan of the application in its threads; the pages are coded
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.setSource(pdf::PDFScanSource::Feeder);
    fixture.request.temporaryFolder = folder.path();
    fixture.setPages({ WiaFixture::createBmp(40, 60, 1), WiaFixture::createBmp(50, 60, 2), WiaFixture::createBmp(60, 60, 3) }, HRESULT(0x80210003));
    pdf::PDFScannerService service(fixture.backend, nullptr);
    QVERIFY(service.isAvailable());
    QVERIFY(service.refreshDevices());
    QTRY_COMPARE(service.getDevices().size(), size_t(1));
    service.requestCapabilities(fixture.request.deviceId);
    QTRY_VERIFY(service.getCapabilities(fixture.request.deviceId));
    QVERIFY(service.getCapabilities(fixture.request.deviceId)->capabilities.isValid());
    const quint64 scanId = service.startScan(fixture.request).scanId;
    QTRY_COMPARE_WITH_TIMEOUT(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Finished, 30000);
    QVERIFY2(!service.getScan(scanId).error.isError(), qPrintable(service.getScan(scanId).error.detail));
    const std::vector<pdf::PDFScannedPage> pages = service.takePages(scanId);
    QCOMPARE(pages.size(), size_t(3));
    QCOMPARE(pages[1].getPixelSize(), QSize(50, 60));
    QVERIFY(std::abs(pages[1].getResolutionX() - 300.0) < 0.1);
    service.shutDown();
}

void WiaScannerTest::serviceTriesBusyScanner()
{
    // The scanner still goes back after a stop and says busy: the backend says it at once, the service tries again
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.request.temporaryFolder = folder.path();
    fixture.world.driver = [&](FakeDownload& download)
    {
        return fixture.world.downloadCount < 3 ? HRESULT(0x80210006) : download.sendPage(WiaFixture::createBmp(40, 60, 1));
    };
    pdf::PDFScannerServiceLimits limits;
    limits.busyRetryInterval = 2;
    pdf::PDFScannerService service(fixture.backend, limits, nullptr);
    const quint64 scanId = service.startScan(fixture.request).scanId;
    QTRY_COMPARE_WITH_TIMEOUT(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Finished, 30000);
    QVERIFY(!service.getScan(scanId).error.isError());
    QCOMPARE(service.takePages(scanId).size(), size_t(1));
    service.shutDown();
}

void WiaScannerTest::serviceWaitsForLamp()
{
    // The lamp needs longer than a busy scanner is waited for; the state is Waiting, then the page comes
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.request.temporaryFolder = folder.path();
    QSemaphore lamp;
    fixture.world.driver = [&](FakeDownload& download)
    {
        HRESULT result = S_OK;
        while (result == S_OK && !lamp.tryAcquire(1, 5))
        {
            result = download.sendMessage(WIA_TRANSFER_MSG_DEVICE_STATUS, 0, HRESULT(0x80210007));
        }
        return result == S_OK ? download.sendPage(WiaFixture::createBmp(40, 60, 1)) : result;
    };
    pdf::PDFScannerServiceLimits limits;
    limits.busyRetryTime = 1;
    limits.warmUpTime = 1;
    pdf::PDFScannerService service(fixture.backend, limits, nullptr);
    const quint64 scanId = service.startScan(fixture.request).scanId;
    QTRY_COMPARE(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Waiting);
    QTest::qWait(100);
    QCOMPARE(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Waiting);
    lamp.release();
    QTRY_COMPARE_WITH_TIMEOUT(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Finished, 30000);
    QCOMPARE(service.getScan(scanId).error.kind, Kind::None);
    QCOMPARE(service.takePages(scanId).size(), size_t(1));
    service.shutDown();
}

void WiaScannerTest::writingIsScanning()
{
    // A driver, which tells no percentages, was busy first: when it writes a page, the scan does not wait any more
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.request.temporaryFolder = folder.path();
    QSemaphore end;
    fixture.world.driver = [&](FakeDownload& download)
    {
        if (fixture.world.downloadCount == 1)
        {
            return HRESULT(0x80210006);
        }
        const QByteArray page = WiaFixture::createBmp(40, 60, 1);
        download.openStream();
        download.write(page.first(100));
        end.tryAcquire(1, 30000);
        download.write(page);
        return download.endStream();
    };
    pdf::PDFScannerServiceLimits limits;
    limits.busyRetryInterval = 100;
    pdf::PDFScannerService service(fixture.backend, limits, nullptr);
    const quint64 scanId = service.startScan(fixture.request).scanId;
    QTRY_COMPARE(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Waiting);
    QTRY_COMPARE(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Scanning);
    end.release();
    QTRY_COMPARE_WITH_TIMEOUT(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Finished, 30000);
    QCOMPARE(service.takePages(scanId).size(), size_t(1));
    service.shutDown();
}

void WiaScannerTest::serviceStops()
{
    WiaFixture fixture;
    QTemporaryDir folder;
    fixture.request.temporaryFolder = folder.path();
    fixture.world.driver = [&](FakeDownload& download)
    {
        download.openStream();
        download.sendStatus(30);
        fixture.world.entered.release();
        download.waitForCancel();
        download.endStream();
        return S_FALSE;
    };
    pdf::PDFScannerService service(fixture.backend, nullptr);
    const quint64 scanId = service.startScan(fixture.request).scanId;
    QVERIFY(fixture.world.entered.tryAcquire(1, 30000));
    QTRY_COMPARE(service.getScan(scanId).percentage, 30);
    service.stopScan(scanId);
    QTRY_COMPARE_WITH_TIMEOUT(service.getScan(scanId).state, pdf::PDFScanSnapshot::State::Finished, 30000);
    QVERIFY(service.getScan(scanId).isStopped);
    QVERIFY(!service.getScan(scanId).error.isError());
    QVERIFY(service.takePages(scanId).empty());
    service.shutDown();
}

QTEST_GUILESS_MAIN(WiaScannerTest)

#include "tst_wiascannertest.moc"
