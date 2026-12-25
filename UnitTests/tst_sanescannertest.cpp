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

// PDFSaneScannerBackend (GUI_overhaul/newapp_tools_scan.md 6.2, 6.4, 9.4; the SANE standard) over a library made here:
// a table of functions, whose devices have the options of real drivers and whose pages are scripts. No test looks for a
// scanner. The rows virtualDevice* use the driver "test" of the real library, when PDF4QT_TEST_SANE_LIBRARY_DIR names
// its folder (libsane.so.1 and sane/libsane-test.so.1), with an own configuration, which names only this driver.

#include "pdfsanelibrary.h"
#include "pdfsanescanner.h"
#include "pdfscannerservice.h"

#include <QElapsedTimer>
#include <QFile>
#include <QLibrary>
#include <QMutex>
#include <QTemporaryDir>
#include <QWaitCondition>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>

#include <unistd.h>

using Kind = pdf::PDFScannerError::Kind;
using Source = pdf::PDFScanSource;
using Mode = pdf::PDFScanMode;

Q_DECLARE_METATYPE(SANE_Parameters)

/// The library of the tests: at most one at a time, because the functions of SANE have no context
class FakeSane
{
public:
    static constexpr SANE_Int CAP_SET = SANE_CAP_SOFT_SELECT | SANE_CAP_SOFT_DETECT;

    struct Option
    {
        QByteArray name;
        int type = SANE_TYPE_INT;                   ///< SANE_Value_Type, or a number, which it does not have
        int unit = SANE_UNIT_NONE;                  ///< SANE_Unit, or a number, which it does not have
        std::optional<int> constraintType;          ///< Another one than of the values below
        std::vector<QByteArray> strings;
        std::vector<SANE_Word> words;
        std::optional<SANE_Range> range;
        SANE_Word word = 0;
        QByteArray text;
        SANE_Int capabilities = CAP_SET;
        SANE_Int size = sizeof(SANE_Word);
    };

    struct Device
    {
        QByteArray name;
        QByteArray vendor;
        QByteArray model;
        QByteArray type = "flatbed scanner";
    };

    /// One call of sane_start and the picture after it
    struct Frame
    {
        SANE_Status startStatus = SANE_STATUS_GOOD;
        SANE_Parameters parameters = { };
        QByteArray data;
        SANE_Status endStatus = SANE_STATUS_EOF;    ///< After the data
        int chunkSize = 0;                          ///< Bytes of one reading, 0 = as many as there are
        int emptyReadCount = 0;                     ///< Readings without data before the data
        std::optional<SANE_Int> linesAtEnd;         ///< The driver knows the height only at the end
        bool isEndless = false;
        bool isStartBlocked = false;                ///< sane_start returns only after sane_cancel
        bool isEndBlocked = false;                  ///< sane_read returns after the data only after sane_cancel
    };

    FakeSane() { s_instance = this; }
    ~FakeSane() { s_instance = nullptr; }

    static std::shared_ptr<const pdf::PDFSaneFunctions> createFunctions()
    {
        auto functions = std::make_shared<pdf::PDFSaneFunctions>();
        functions->init = &FakeSane::init;
        functions->exit = &FakeSane::exit;
        functions->getDevices = &FakeSane::getDevices;
        functions->open = &FakeSane::open;
        functions->close = &FakeSane::close;
        functions->getOptionDescriptor = &FakeSane::getOptionDescriptor;
        functions->controlOption = &FakeSane::controlOption;
        functions->getParameters = &FakeSane::getParameters;
        functions->start = &FakeSane::start;
        functions->read = &FakeSane::read;
        functions->cancel = &FakeSane::cancel;
        return functions;
    }

    static Option createString(const char* name, std::vector<QByteArray> values, const char* value = nullptr)
    {
        Option option;
        option.name = name;
        option.type = SANE_TYPE_STRING;
        option.text = value ? QByteArray(value) : values.front();
        option.size = 1;
        for (const QByteArray& text : values)
        {
            option.size = std::max(option.size, SANE_Int(text.size()) + 1);
        }
        option.strings = std::move(values);
        return option;
    }

    static Option createBool(const char* name, bool value = false)
    {
        Option option;
        option.name = name;
        option.type = SANE_TYPE_BOOL;
        option.word = value;
        return option;
    }

    /// A length in millimeters with the step of 0.1 mm
    static Option createLength(const char* name, double minimum, double maximum, double value)
    {
        Option option;
        option.name = name;
        option.type = SANE_TYPE_FIXED;
        option.unit = SANE_UNIT_MM;
        option.range = SANE_Range{ SANE_FIX(minimum), SANE_FIX(maximum), SANE_FIX(0.1) };
        option.word = SANE_FIX(value);
        return option;
    }

    static Option createResolution(const char* name, std::vector<SANE_Word> words)
    {
        Option option;
        option.name = name;
        option.unit = SANE_UNIT_DPI;
        option.word = words.front();
        option.words = std::move(words);
        return option;
    }

    /// An office scanner: glass, feeder, both sides
    void createOffice()
    {
        devices = { Device{ "office:libusb:001:004", "Canon", "LiDE 400" } };

        Option group;
        group.type = SANE_TYPE_GROUP;
        Option button;
        button.name = "calibrate";
        button.type = SANE_TYPE_BUTTON;
        button.size = 0;
        Option gamma;
        gamma.name = "gamma-table";
        gamma.size = 256 * sizeof(SANE_Word);
        options = { group, button, gamma,
                    createString("mode", { "Lineart", "Gray", "Color" }, "Gray"),
                    createString("source", { "Flatbed", "Automatic Document Feeder", "ADF Duplex" }),
                    createResolution("resolution", { 75, 150, 300, 600 }),
                    createBool("preview"),
                    createLength("tl-x", 0.0, 215.9, 0.0), createLength("tl-y", 0.0, 297.0, 0.0),
                    createLength("br-x", 0.0, 215.9, 215.9), createLength("br-y", 0.0, 297.0, 297.0) };
    }

    Option& find(const QByteArray& name)
    {
        return *std::find_if(options.begin(), options.end(), [&name](const Option& option) { return option.name == name; });
    }

    void remove(const QByteArray& name)
    {
        std::erase_if(options, [&name](const Option& option) { return option.name == name; });
    }

    /// Writes the number into an enumerated field as a driver in C does: also one, which the type does not have
    template<typename T>
    static void setNumber(T& field, int number)
    {
        static_assert(std::is_enum_v<T> && sizeof(T) == sizeof(int));
        std::memcpy(&field, &number, sizeof(number));
    }

    /// Parameters with a format, which SANE_Frame may not have
    static SANE_Parameters createParameters(int format, SANE_Bool isLast, SANE_Int bytesPerLine, SANE_Int width, SANE_Int height, SANE_Int depth)
    {
        SANE_Parameters parameters{ SANE_FRAME_GRAY, isLast, bytesPerLine, width, height, depth };
        setNumber(parameters.format, format);
        return parameters;
    }

    /// A picture of the parameters; its bytes are 1, 2, 3, ...
    static Frame createFrame(int format, int width, int height, int depth, int padding = 0, SANE_Bool isLast = SANE_TRUE)
    {
        Frame frame;
        const int lineSize = (width * depth * (format == SANE_FRAME_RGB ? 3 : 1) + 7) / 8 + padding;
        frame.parameters = createParameters(format, isLast, lineSize, width, height, depth);
        for (int i = 0; i < lineSize * height; ++i)
        {
            frame.data.append(char(i % 251 + 1));
        }
        return frame;
    }

    QStringList getCalls() const
    {
        QMutexLocker lock(&mutex);
        return calls;
    }

    /// How many times the call is in the log
    qsizetype getCallCount(const QString& call) const { return getCalls().count(call); }

    void waitForCall(const QString& call) const { QTRY_VERIFY_WITH_TIMEOUT(getCallCount(call) > 0, 30000); }

    // The script; not changed while a thread uses it
    std::vector<Device> devices;
    std::vector<Option> options;
    std::vector<Frame> frames;                                      ///< After the last one: "no documents"
    std::function<SANE_Int(const QByteArray&)> onSet;               ///< An option was set. \returns the information for it
    std::map<QByteArray, SANE_Status> setStatuses;
    std::function<void()> onRead;
    std::function<void()> onInit;
    SANE_Status initStatus = SANE_STATUS_GOOD;
    SANE_Status searchStatus = SANE_STATUS_GOOD;
    SANE_Status openStatus = SANE_STATUS_GOOD;
    SANE_Int version = SANE_VERSION_CODE(1, 0, 32);
    SANE_Parameters estimate = { SANE_FRAME_GRAY, SANE_TRUE, 0, 0, 0, 8 };
    int cancelTime = 0;                                             ///< Milliseconds of sane_cancel

    // What has happened
    bool isPasswordOffered = false;
    bool isLocalOnly = false;
    std::atomic<int> refusedCount = 0;                              ///< Values, which the options do not allow
    std::atomic<int> violationCount = 0;                            ///< Calls against the standard

private:
    struct Descriptor
    {
        SANE_Option_Descriptor data = { };
        QByteArray name;
        std::vector<QByteArray> strings;
        std::vector<SANE_String_Const> stringPointers;
        std::vector<SANE_Word> words;
        SANE_Range range = { };
    };

    void log(const QString& call)
    {
        QMutexLocker lock(&mutex);
        calls.append(call);
        condition.wakeAll();
    }

    /// Everything but sane_cancel comes from one thread and with the opened handle
    void check(bool isAllowed)
    {
        if (!isAllowed || std::this_thread::get_id() != m_thread)
        {
            ++violationCount;
        }
    }

    bool isOpen(SANE_Handle handle) const { return m_isOpen && handle == this; }

    void createDescriptors()
    {
        // The old ones are gone: a pointer kept over a reload is a use of freed memory
        m_descriptors.clear();
        for (const Option& option : options)
        {
            auto descriptor = std::make_unique<Descriptor>();
            descriptor->name = option.name;
            descriptor->strings = option.strings;
            descriptor->data.name = descriptor->name.constData();
            descriptor->data.title = "";
            descriptor->data.desc = "";
            setNumber(descriptor->data.type, option.type);
            setNumber(descriptor->data.unit, option.unit);
            descriptor->data.size = option.size;
            descriptor->data.cap = option.capabilities;
            if (option.range)
            {
                descriptor->range = *option.range;
                descriptor->data.constraint_type = SANE_CONSTRAINT_RANGE;
                descriptor->data.constraint.range = &descriptor->range;
            }
            else if (!option.words.empty())
            {
                descriptor->words = option.words;
                descriptor->words.insert(descriptor->words.begin(), SANE_Word(option.words.size()));
                descriptor->data.constraint_type = SANE_CONSTRAINT_WORD_LIST;
                descriptor->data.constraint.word_list = descriptor->words.data();
            }
            else if (!option.strings.empty())
            {
                for (const QByteArray& text : descriptor->strings)
                {
                    descriptor->stringPointers.push_back(text.constData());
                }
                descriptor->stringPointers.push_back(nullptr);
                descriptor->data.constraint_type = SANE_CONSTRAINT_STRING_LIST;
                descriptor->data.constraint.string_list = descriptor->stringPointers.data();
            }
            if (option.constraintType)
            {
                setNumber(descriptor->data.constraint_type, *option.constraintType);
            }
            m_descriptors.push_back(std::move(descriptor));
        }
    }

    static SANE_Status init(SANE_Int* versionCode, SANE_Auth_Callback authorize)
    {
        FakeSane& self = *s_instance;
        self.m_thread = std::this_thread::get_id();
        self.check(!self.m_isInitialized);
        self.log("init");
        self.isPasswordOffered = self.isPasswordOffered || authorize;
        *versionCode = self.version;
        self.m_isInitialized = self.initStatus == SANE_STATUS_GOOD;
        if (self.onInit)
        {
            self.onInit();
        }
        return self.initStatus;
    }

    static void exit()
    {
        FakeSane& self = *s_instance;
        self.check(self.m_isInitialized && !self.m_isOpen);
        self.m_isInitialized = false;
        self.log("exit");
    }

    static SANE_Status getDevices(const SANE_Device*** list, SANE_Bool isLocal)
    {
        FakeSane& self = *s_instance;
        self.check(self.m_isInitialized);
        self.log("search");
        self.isLocalOnly = isLocal;
        self.m_saneDevices.clear();
        self.m_devicePointers.clear();
        self.m_listedDevices = self.devices;
        for (const Device& device : self.m_listedDevices)
        {
            self.m_saneDevices.push_back(SANE_Device{ device.name.constData(), device.vendor.constData(), device.model.constData(), device.type.constData() });
        }
        for (const SANE_Device& device : self.m_saneDevices)
        {
            self.m_devicePointers.push_back(&device);
        }
        self.m_devicePointers.push_back(nullptr);
        *list = self.m_devicePointers.data();
        return self.searchStatus;
    }

    static SANE_Status open(SANE_String_Const name, SANE_Handle* handle)
    {
        FakeSane& self = *s_instance;
        self.check(self.m_isInitialized && !self.m_isOpen);
        self.log(QStringLiteral("open ") + QString::fromLatin1(name));
        if (self.openStatus != SANE_STATUS_GOOD)
        {
            return self.openStatus;
        }
        self.m_isOpen = true;
        self.m_frameIndex = -1;
        self.createDescriptors();
        *handle = &self;
        return SANE_STATUS_GOOD;
    }

    static void close(SANE_Handle handle)
    {
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle) && !self.m_isInCancel);
        self.m_isOpen = false;
        self.m_descriptors.clear();
        self.log("close");
    }

    static const SANE_Option_Descriptor* getOptionDescriptor(SANE_Handle handle, SANE_Int index)
    {
        static const SANE_Option_Descriptor count = { "", "", "", SANE_TYPE_INT, SANE_UNIT_NONE, sizeof(SANE_Word), SANE_CAP_SOFT_DETECT, SANE_CONSTRAINT_NONE, { nullptr } };
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle));
        if (index == 0)
        {
            return &count;
        }
        return index > 0 && size_t(index) <= self.m_descriptors.size() ? &self.m_descriptors[size_t(index) - 1]->data : nullptr;
    }

    static SANE_Status controlOption(SANE_Handle handle, SANE_Int index, SANE_Action action, void* value, SANE_Int* info)
    {
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle));
        if (index == 0)
        {
            *static_cast<SANE_Word*>(value) = SANE_Word(self.options.size()) + 1;
            return SANE_STATUS_GOOD;
        }

        Option& option = self.options[size_t(index) - 1];
        const bool isString = option.type == SANE_TYPE_STRING;
        if (action == SANE_ACTION_GET_VALUE)
        {
            self.check(SANE_OPTION_IS_ACTIVE(option.capabilities) && (option.capabilities & SANE_CAP_SOFT_DETECT));
            isString ? void(std::memcpy(value, option.text.constData(), size_t(option.text.size()) + 1)) : void(*static_cast<SANE_Word*>(value) = option.word);
            return SANE_STATUS_GOOD;
        }

        self.check(SANE_OPTION_IS_ACTIVE(option.capabilities) && SANE_OPTION_IS_SETTABLE(option.capabilities));
        const QString text = isString ? QString::fromUtf8(static_cast<const char*>(value)) : QString::number(option.type == SANE_TYPE_FIXED ? SANE_UNFIX(*static_cast<SANE_Word*>(value)) : *static_cast<SANE_Word*>(value), 'f', option.type == SANE_TYPE_FIXED ? 1 : 0);
        self.log(QStringLiteral("set %1=%2").arg(QString::fromLatin1(option.name), text));
        if (auto it = self.setStatuses.find(option.name); it != self.setStatuses.cend())
        {
            return it->second;
        }
        if (isString)
        {
            const QByteArray string(static_cast<const char*>(value));
            if (std::find(option.strings.cbegin(), option.strings.cend(), string) == option.strings.cend())
            {
                ++self.refusedCount;
                return SANE_STATUS_INVAL;
            }
            option.text = string;
        }
        else
        {
            const SANE_Word word = *static_cast<SANE_Word*>(value);
            const bool isInRange = !option.range || (word >= option.range->min && word <= option.range->max && (option.range->quant == 0 || (word - option.range->min) % option.range->quant == 0));
            const bool isInList = option.words.empty() || std::find(option.words.cbegin(), option.words.cend(), word) != option.words.cend();
            if (!isInRange || !isInList)
            {
                ++self.refusedCount;
                return SANE_STATUS_INVAL;
            }
            option.word = word;
        }

        SANE_Int result = self.onSet ? self.onSet(option.name) : 0;
        if (result & SANE_INFO_RELOAD_OPTIONS)
        {
            self.createDescriptors();
        }
        if (info)
        {
            *info = result;
        }
        return SANE_STATUS_GOOD;
    }

    static SANE_Status getParameters(SANE_Handle handle, SANE_Parameters* parameters)
    {
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle));
        const bool isStarted = self.m_frameIndex >= 0 && size_t(self.m_frameIndex) < self.frames.size();
        *parameters = isStarted ? self.frames[size_t(self.m_frameIndex)].parameters : self.estimate;
        return SANE_STATUS_GOOD;
    }

    static SANE_Status start(SANE_Handle handle)
    {
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle) && !self.m_isReading);
        self.log("start");
        ++self.m_frameIndex;
        self.m_position = 0;
        self.m_emptyReadCount = 0;
        if (size_t(self.m_frameIndex) >= self.frames.size())
        {
            return SANE_STATUS_NO_DOCS;
        }
        const Frame& frame = self.frames[size_t(self.m_frameIndex)];
        if (frame.isStartBlocked)
        {
            self.waitForCancel();
            return SANE_STATUS_CANCELLED;
        }
        self.m_isReading = frame.startStatus == SANE_STATUS_GOOD;
        return frame.startStatus;
    }

    static SANE_Status read(SANE_Handle handle, SANE_Byte* data, SANE_Int maximumLength, SANE_Int* length)
    {
        FakeSane& self = *s_instance;
        self.check(self.isOpen(handle) && self.m_isReading);
        *length = 0;
        if (self.onRead)
        {
            self.onRead();
        }
        Frame& frame = self.frames[size_t(self.m_frameIndex)];
        if (frame.isEndless)
        {
            *length = maximumLength;
            return SANE_STATUS_GOOD;
        }
        if (self.m_emptyReadCount < frame.emptyReadCount)
        {
            ++self.m_emptyReadCount;
            return SANE_STATUS_GOOD;
        }
        const qsizetype size = std::min({ frame.data.size() - self.m_position, qsizetype(maximumLength), qsizetype(frame.chunkSize > 0 ? frame.chunkSize : maximumLength) });
        if (size > 0)
        {
            std::memcpy(data, frame.data.constData() + self.m_position, size_t(size));
            self.m_position += size;
            *length = SANE_Int(size);
            return SANE_STATUS_GOOD;
        }
        if (frame.isEndBlocked)
        {
            self.log("blocked");
            self.waitForCancel();
            self.m_isReading = false;
            return SANE_STATUS_CANCELLED;
        }
        self.m_isReading = false;
        frame.parameters.lines = frame.linesAtEnd.value_or(frame.parameters.lines);
        return frame.endStatus;
    }

    static void cancel(SANE_Handle handle)
    {
        FakeSane& self = *s_instance;
        if (!self.isOpen(handle) || self.m_isInCancel.exchange(true))
        {
            ++self.violationCount;
        }
        const bool isScanThread = std::this_thread::get_id() == self.m_thread;
        self.log(isScanThread ? "cancel" : "interrupt");
        if (isScanThread)
        {
            self.m_isReading = false;
        }
        QThread::msleep(ulong(self.cancelTime));
        QMutexLocker lock(&self.mutex);
        self.m_isInCancel = false;
        self.m_isCanceled = true;
        self.condition.wakeAll();
    }

    void waitForCancel()
    {
        QMutexLocker lock(&mutex);
        while (!m_isCanceled)
        {
            condition.wait(&mutex);
        }
    }

    static FakeSane* s_instance;

    mutable QMutex mutex;
    QWaitCondition condition;
    QStringList calls;
    std::thread::id m_thread;
    bool m_isInitialized = false;
    std::atomic<bool> m_isOpen = false;
    bool m_isReading = false;
    bool m_isCanceled = false;
    std::atomic<bool> m_isInCancel = false;
    int m_frameIndex = -1;
    qsizetype m_position = 0;
    int m_emptyReadCount = 0;
    std::vector<std::unique_ptr<Descriptor>> m_descriptors;
    std::vector<Device> m_listedDevices;
    std::vector<SANE_Device> m_saneDevices;
    std::vector<const SANE_Device*> m_devicePointers;
};

FakeSane* FakeSane::s_instance = nullptr;

/// Takes the pages as they are
class TestPageReceiver : public pdf::PDFScannedPageReceiver
{
public:
    struct Page
    {
        QByteArray data;
        QSize size;
        qint64 bytesPerLine = 0;
        int bitsPerSample = 0;
        int channels = 0;
        double resolutionX = 0.0;
        double resolutionY = 0.0;
        bool isRowsOneBlack = false;
    };

    virtual bool isCanceled() const override { return isStopped; }

    virtual void setProgress(int percentage) override
    {
        progress.push_back(percentage);
        if (onProgress)
        {
            onProgress(percentage);
        }
    }

    virtual std::unique_ptr<pdf::PDFScannedRawPage> createPage() override
    {
        auto page = std::make_unique<pdf::PDFScannedRawPage>(QString());
        page->resolutionX = 11.0;
        page->resolutionY = 11.0;
        return page;
    }

    virtual bool addPage(std::unique_ptr<pdf::PDFScannedRawPage> page) override
    {
        pages.push_back(Page{ page->data.readAll(), page->size, page->bytesPerLine, page->bitsPerSample, page->channels, page->resolutionX, page->resolutionY, page->format == pdf::PDFScannedRawPage::Format::Rows && page->isOneBlack });
        return int(pages.size()) != refusedPage;
    }

    std::atomic<bool> isStopped = false;
    int refusedPage = 0;                        ///< The number of the page, after which addPage says no
    std::function<void(int)> onProgress;
    std::vector<int> progress;
    std::vector<Page> pages;
};

/// The backend over the library of the test, used by one thread as the scan thread of the service does
class SaneFixture
{
public:
    static constexpr const char* OFFICE_ID = "office:libusb:001:004";

    SaneFixture() :
        backend(std::make_shared<pdf::PDFSaneScannerBackend>(FakeSane::createFunctions(), 20))
    {
        sane.createOffice();
    }

    ~SaneFixture()
    {
        backend->finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    }

    static pdf::PDFScanRequest createRequest(Source source = Source::Flatbed, Mode mode = Mode::Color)
    {
        pdf::PDFScanRequest request;
        request.deviceId = QString::fromLatin1(OFFICE_ID);
        request.settings.source = source;
        request.settings.mode = mode;
        request.settings.resolution = 300;
        return request;
    }

    pdf::PDFScannerCapabilities getCapabilities()
    {
        const pdf::PDFScannerBackend::CapabilitiesResult result = backend->getCapabilities(QString::fromLatin1(OFFICE_ID));
        error = result.error;
        return result.capabilities;
    }

    Kind scan(const pdf::PDFScanRequest& request = createRequest())
    {
        error = backend->scan(request, &receiver);
        return error.kind;
    }

    /// The settings of the options in their order without the other calls
    QStringList getSettings() const { return sane.getCalls().filter(QRegularExpression("^set ")); }

    FakeSane sane;
    std::shared_ptr<pdf::PDFSaneScannerBackend> backend;
    TestPageReceiver receiver;
    pdf::PDFScannerError error;
};

class SaneScannerTest : public QObject
{
    Q_OBJECT

private slots:
    void missingLibrary();
    void libraryInstalledLater();
    void systemLibrary();
    void wrongVersion();
    void failedInitialization();
    void deviceList();
    void searchAfterEmptySearch();
    void searchError();
    void statusCodes_data();
    void statusCodes();
    void warmingUp_data();
    void warmingUp();
    void sources_data();
    void sources();
    void sheetFedDevice();
    void sideSwitch_data();
    void sideSwitch();
    void wrongSourceIsNotScanned();
    void modes_data();
    void modes();
    void modeOfPicture();
    void depth_data();
    void depth();
    void resolutions_data();
    void resolutions();
    void realResolution();
    void otherOptionsOfSameName();
    void unknownNumbersOfOptions();
    void area();
    void areaInPixels();
    void sheetSize();
    void settingsOrder();
    void previewAndCrop();
    void lostDeviceWhileSetting();
    void rows_data();
    void rows();
    void unknownHeight();
    void planes_data();
    void planes();
    void wrongPlanes_data();
    void wrongPlanes();
    void unusedFrame();
    void wrongParameters_data();
    void wrongParameters();
    void shorterPicture_data();
    void shorterPicture();
    void longerPicture();
    void endlessPicture_data();
    void endlessPicture();
    void slowDriver();
    void progress();
    void feederBatch();
    void sheetCount();
    void errorKeepsPages();
    void refusedPageEndsScan();
    void stopBetweenReads();
    void stopWithoutInterruption();
    void stopBeforeStart();
    void stopInsideOfDriver_data();
    void stopInsideOfDriver();
    void closeWaitsForInterruption();
    void closedConnection();
    void serviceScansFeeder();
    void serviceWaitsForBusyScanner();
    void serviceWaitsForLamp();
    void serviceStopsBlockedDriver();
    void virtualDevice_data();
    void virtualDevice();

private:
    static std::vector<Source> getSources(const pdf::PDFScannerCapabilities& capabilities);
    static QByteArray repeat(std::initializer_list<int> bytes, int count);
};

std::vector<Source> SaneScannerTest::getSources(const pdf::PDFScannerCapabilities& capabilities)
{
    std::vector<Source> sources;
    for (const pdf::PDFScanSourceCapabilities& source : capabilities.sources)
    {
        sources.push_back(source.source);
    }
    return sources;
}

QByteArray SaneScannerTest::repeat(std::initializer_list<int> bytes, int count)
{
    QByteArray result;
    for (int i = 0; i < count; ++i)
    {
        for (const int byte : bytes)
        {
            result.append(char(byte));
        }
    }
    return result;
}

// ------------------------------------------------------------------ The library

void SaneScannerTest::missingLibrary()
{
    QVERIFY(!pdf::PDFSaneFunctions::load("libsane-which-does-not-exist.so.1"));

    // A library without the functions of SANE is as good as none
    QVERIFY(!pdf::PDFSaneFunctions::load("libm.so.6"));

    pdf::PDFSaneScannerBackend backend(std::shared_ptr<const pdf::PDFSaneFunctions>{ });
    backend.initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    QCOMPARE(backend.getAvailability().kind, Kind::LibraryMissing);
    QCOMPARE(backend.listDevices().error.kind, Kind::LibraryMissing);
    QCOMPARE(backend.getCapabilities("test").error.kind, Kind::LibraryMissing);
    TestPageReceiver receiver;
    QCOMPARE(backend.scan(pdf::PDFScanRequest(), &receiver).kind, Kind::LibraryMissing);
    backend.cancel();
    backend.finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
}

void SaneScannerTest::libraryInstalledLater()
{
    // The library is looked for at the start and by each question until it is there, then never again
    FakeSane sane;
    sane.createOffice();
    int loadCount = 0;
    bool isInstalled = false;
    std::shared_ptr<pdf::PDFSaneScannerBackend> backend = std::make_shared<pdf::PDFSaneScannerBackend>(pdf::PDFSaneScannerBackend::Loader([&]()
    {
        ++loadCount;
        return isInstalled ? FakeSane::createFunctions() : nullptr;
    }));
    pdf::PDFScannerService service(backend, nullptr);
    QCOMPARE(service.getUnavailability().kind, Kind::LibraryMissing);
    QVERIFY(!service.refreshDevices());
    QCOMPARE(loadCount, 2);
    isInstalled = true;
    QVERIFY(service.refreshDevices());
    QVERIFY(service.isAvailable());
    QTRY_COMPARE_WITH_TIMEOUT(service.getDevices().size(), size_t(1), 30000);
    QVERIFY(service.refreshDevices());
    service.shutDown();

    // The functions in use are never exchanged
    QVERIFY(!backend->updateAvailability().isError());
    QCOMPARE(loadCount, 3);
    QCOMPARE(sane.violationCount.load(), 0);
}

void SaneScannerTest::systemLibrary()
{
    // The library is found by its name, as in an installed system; nothing of it is called. The loader reads the variable
    // at the start of the program, so the test cannot set it.
    const QByteArray libraryFolder = qgetenv("PDF4QT_TEST_SANE_LIBRARY_DIR");
    if (libraryFolder.isEmpty() || !qgetenv("LD_LIBRARY_PATH").split(':').contains(libraryFolder))
    {
        QSKIP("LD_LIBRARY_PATH does not have PDF4QT_TEST_SANE_LIBRARY_DIR");
    }
    QCOMPARE(pdf::PDFSaneScannerBackend().getAvailability().kind, Kind::None);
}

void SaneScannerTest::wrongVersion()
{
    SaneFixture fixture;
    fixture.sane.version = SANE_VERSION_CODE(2, 0, 0);
    QCOMPARE(fixture.backend->getAvailability().kind, Kind::None);
    QCOMPARE(fixture.backend->listDevices().error.kind, Kind::LibraryMissing);
    QCOMPARE(fixture.sane.getCalls(), QStringList({ "init", "exit" }));
}

void SaneScannerTest::failedInitialization()
{
    // The next search tries it again
    SaneFixture fixture;
    fixture.sane.initStatus = SANE_STATUS_ACCESS_DENIED;
    fixture.backend->initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    QCOMPARE(fixture.backend->listDevices().error.kind, Kind::AccessDenied);
    QCOMPARE(fixture.scan(), Kind::AccessDenied);
    fixture.sane.initStatus = SANE_STATUS_GOOD;
    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QCOMPARE(list.error.kind, Kind::None);
    QCOMPARE(list.devices.size(), size_t(1));
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

// ------------------------------------------------------------------ The search

void SaneScannerTest::deviceList()
{
    SaneFixture fixture;
    fixture.sane.devices = {
        { "genesys:libusb:001:004", "Canon", "LiDE 210" },
        { "epson2:net:10.0.0.7", "Epson", "EPSON WF-3520" },
        { "airscan:e0:HP ENVY", "eSCL", "HP ENVY 4500 series" },
        { "hpaio:/usb/OfficeJet", "Hewlett-Packard", "OfficeJet_4500" },
        { "v4l:/dev/video0", "Noname", "Integrated Camera", "virtual device" },
        { "net:host:v4l:/dev/video1", "Noname", "Webcam", "virtual device" },
        { "gphoto2:usb", "Nikon", "D70", "still camera" },
        { "", "Nobody", "Nothing" },
        { "avision:libusb:001:009", "Noname", "" },
        { "genesys:libusb:001:005", "Canon", "LiDE 210" },
        { "genesys:libusb:001:004", "Canon", "LiDE 210" },
        { "plustek:\xE9", "Soci\xE9t\xE9", "A\nB" }
    };
    fixture.backend->initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QCOMPARE(list.error.kind, Kind::None);

    QStringList names;
    for (const pdf::PDFScannerDevice& device : list.devices)
    {
        names.append(device.name);
    }
    QCOMPARE(names, QStringList({ "Canon LiDE 210", "EPSON WF-3520", "HP ENVY 4500 series", "Hewlett-Packard OfficeJet 4500", "avision:libusb:001:009", "Canon LiDE 210 (2)", QStringLiteral("Soci\u00E9t\u00E9 A B") }));
    QCOMPARE(list.devices.front().id, QString("genesys:libusb:001:004"));
    QCOMPARE(list.devices.front().manufacturer, QString("Canon"));
    QCOMPARE(list.devices.front().model, QString("LiDE 210"));
    QCOMPARE(list.devices[2].manufacturer, QString());

    // Scanners of the network too; nobody answers a question for a password
    QVERIFY(!fixture.sane.isLocalOnly);
    QVERIFY(!fixture.sane.isPasswordOffered);

    // The driver gets the bytes of its own name back, though they are no UTF-8
    fixture.sane.openStatus = SANE_STATUS_INVAL;
    QCOMPARE(fixture.backend->getCapabilities(list.devices.back().id).error.kind, Kind::DeviceNotFound);
    QCOMPARE(fixture.sane.getCalls().last(), QStringLiteral("open plustek:\u00E9"));
}

void SaneScannerTest::searchAfterEmptySearch()
{
    // A driver, which looks for its scanners only in sane_init: the scanner is turned on after the first search
    SaneFixture fixture;
    const std::vector<FakeSane::Device> devices = fixture.sane.devices;
    fixture.sane.devices.clear();
    QCOMPARE(fixture.backend->listDevices().devices.size(), size_t(0));
    QCOMPARE(fixture.sane.getCalls(), QStringList({ "init", "search" }));

    fixture.sane.onInit = [&]() { fixture.sane.devices = devices; };
    QCOMPARE(fixture.backend->listDevices().devices.size(), size_t(1));
    QCOMPARE(fixture.sane.getCalls(), QStringList({ "init", "search", "search", "exit", "init", "search" }));

    // A search, which finds something, leaves the drivers alone
    QCOMPARE(fixture.backend->listDevices().devices.size(), size_t(1));
    QCOMPARE(fixture.sane.getCallCount("init"), 2);
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::searchError()
{
    SaneFixture fixture;
    fixture.sane.searchStatus = SANE_STATUS_NO_MEM;
    const pdf::PDFScannerBackend::DeviceList list = fixture.backend->listDevices();
    QCOMPARE(list.error.kind, Kind::Failed);
    QVERIFY(list.devices.empty());
}

void SaneScannerTest::statusCodes_data()
{
    // The numbers of the SANE standard, 4.2.7
    QTest::addColumn<int>("status");
    QTest::addColumn<int>("openKind");
    QTest::addColumn<int>("scanKind");

    QTest::newRow("unsupported") << 1 << int(Kind::Failed) << int(Kind::Failed);
    QTest::newRow("canceled") << 2 << int(Kind::Failed) << int(Kind::Failed);
    QTest::newRow("busy") << 3 << int(Kind::Busy) << int(Kind::Busy);
    QTest::newRow("invalid") << 4 << int(Kind::DeviceNotFound) << int(Kind::Failed);
    QTest::newRow("jammed") << 6 << int(Kind::PaperJam) << int(Kind::PaperJam);
    QTest::newRow("no-documents") << 7 << int(Kind::FeederEmpty) << int(Kind::FeederEmpty);
    QTest::newRow("cover-open") << 8 << int(Kind::CoverOpen) << int(Kind::CoverOpen);
    QTest::newRow("io-error") << 9 << int(Kind::DeviceNotFound) << int(Kind::NotResponding);
    QTest::newRow("no-memory") << 10 << int(Kind::Failed) << int(Kind::Failed);
    QTest::newRow("access-denied") << 11 << int(Kind::AccessDenied) << int(Kind::AccessDenied);
    QTest::newRow("warming-up") << 12 << int(Kind::WarmingUp) << int(Kind::WarmingUp);
    QTest::newRow("locked") << 13 << int(Kind::Failed) << int(Kind::Failed);
}

void SaneScannerTest::statusCodes()
{
    QFETCH(int, status);
    QFETCH(int, openKind);
    QFETCH(int, scanKind);

    SaneFixture fixture;
    fixture.sane.openStatus = SANE_Status(status);
    QCOMPARE(int(fixture.scan()), openKind);
    QCOMPARE(fixture.sane.getCallCount("close"), 0);
    fixture.getCapabilities();
    QCOMPARE(int(fixture.error.kind), openKind);
    fixture.sane.openStatus = SANE_STATUS_GOOD;

    // sane_start
    fixture.sane.frames = { FakeSane::Frame{ SANE_Status(status) } };
    QCOMPARE(int(fixture.scan()), scanKind);
    QCOMPARE(fixture.sane.getCalls().last(2), QStringList({ "cancel", "close" }));

    // sane_read before the first byte and inside of the picture: a cut page is never given
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    fixture.sane.frames.front().endStatus = SANE_Status(status);
    fixture.sane.frames.front().data.clear();
    QCOMPARE(int(fixture.scan()), scanKind);
    fixture.sane.frames.front().data = QByteArray(4, 'x');
    QCOMPARE(int(fixture.scan()), status == SANE_STATUS_NO_DOCS ? int(Kind::InvalidPage) : scanKind);
    QVERIFY(fixture.receiver.pages.empty());
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

/// Waits for the lamp as the service does, without its time
class WarmUpReceiver : public TestPageReceiver
{
public:
    virtual bool waitForWarmUp() override
    {
        isStopped = isStopped || waitCount == stoppedWait;
        return ++waitCount <= largestWaitCount && !isStopped;
    }

    int waitCount = 0;
    int largestWaitCount = 1000;
    int stoppedWait = -1;
};

void SaneScannerTest::warmingUp_data()
{
    QTest::addColumn<int>("largestWaitCount");
    QTest::addColumn<int>("stoppedWait");
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("pageCount");
    QTest::newRow("ready-in-time") << 1000 << -1 << int(Kind::None) << 2;
    QTest::newRow("too-long") << 2 << -1 << int(Kind::WarmingUp) << 1;
    QTest::newRow("stopped") << 1000 << 1 << int(Kind::None) << 1;
}

void SaneScannerTest::warmingUp()
{
    // sane_start says before the second page three times, that the lamp warms up (12): it is asked again on the open
    // device, a closed one would turn the lamp off
    QFETCH(int, largestWaitCount);
    QFETCH(int, stoppedWait);
    QFETCH(int, kind);
    QFETCH(int, pageCount);
    SaneFixture fixture;
    const FakeSane::Frame page = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8);
    const FakeSane::Frame warmUp{ SANE_Status(12) };
    fixture.sane.frames = { page, warmUp, warmUp, warmUp, page };
    WarmUpReceiver receiver;
    receiver.largestWaitCount = largestWaitCount;
    receiver.stoppedWait = stoppedWait;
    pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder);
    request.settings.sheetCount = 2;
    QCOMPARE(int(fixture.backend->scan(request, &receiver).kind), kind);
    QCOMPARE(receiver.pages.size(), size_t(pageCount));
    QCOMPARE(fixture.sane.getCallCount(QStringLiteral("open ") + SaneFixture::OFFICE_ID), 1);
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

// ------------------------------------------------------------------ The options

void SaneScannerTest::sources_data()
{
    // The names of the sources in drivers of SANE; an empty text = the source is not offered
    QTest::addColumn<QByteArrayList>("values");
    QTest::addColumn<QByteArray>("glass");
    QTest::addColumn<QByteArray>("feeder");
    QTest::addColumn<QByteArray>("bothSides");

    QTest::newRow("epson") << QByteArrayList{ "Flatbed", "Automatic Document Feeder", "Transparency Unit", "TPU8x10" } << QByteArray("Flatbed") << QByteArray("Automatic Document Feeder") << QByteArray();
    QTest::newRow("fujitsu") << QByteArrayList{ "ADF Back", "ADF Front", "ADF Duplex", "Card Front", "Card Duplex" } << QByteArray() << QByteArray("ADF Front") << QByteArray("ADF Duplex");
    QTest::newRow("airscan") << QByteArrayList{ "Flatbed", "ADF", "ADF Duplex" } << QByteArray("Flatbed") << QByteArray("ADF") << QByteArray("ADF Duplex");
    QTest::newRow("hp") << QByteArrayList{ "Auto", "Flatbed", "ADF", "Duplex" } << QByteArray("Flatbed") << QByteArray("ADF") << QByteArray("Duplex");
    QTest::newRow("brother") << QByteArrayList{ "FlatBed", "Automatic Document Feeder(left aligned)", "Automatic Document Feeder(left aligned,Duplex)" } << QByteArray("FlatBed") << QByteArray("Automatic Document Feeder(left aligned)") << QByteArray("Automatic Document Feeder(left aligned,Duplex)");
    QTest::newRow("avision") << QByteArrayList{ "Normal", "Transparency", "ADF" } << QByteArray("Normal") << QByteArray("ADF") << QByteArray();
    QTest::newRow("panasonic") << QByteArrayList{ "adf", "fb" } << QByteArray("fb") << QByteArray("adf") << QByteArray();
    QTest::newRow("manual-duplex") << QByteArrayList{ "Flatbed", "ADF", "ADF Manual Duplex" } << QByteArray("Flatbed") << QByteArray("ADF") << QByteArray();
    QTest::newRow("films") << QByteArrayList{ "Flatbed", "Slide(s)", "Film Strip", "Negative" } << QByteArray("Flatbed") << QByteArray() << QByteArray();
}

void SaneScannerTest::sources()
{
    QFETCH(QByteArrayList, values);
    QFETCH(QByteArray, glass);
    QFETCH(QByteArray, feeder);
    QFETCH(QByteArray, bothSides);

    SaneFixture fixture;
    fixture.sane.find("source") = FakeSane::createString("source", std::vector<QByteArray>(values.cbegin(), values.cend()));
    const pdf::PDFScannerCapabilities capabilities = fixture.getCapabilities();
    QCOMPARE(fixture.error.kind, Kind::None);

    std::vector<Source> expected;
    for (const auto& [source, value] : { std::make_pair(Source::Flatbed, glass), std::make_pair(Source::Feeder, feeder), std::make_pair(Source::FeederBothSides, bothSides) })
    {
        const Kind kind = fixture.scan(SaneFixture::createRequest(source));
        if (value.isEmpty())
        {
            QCOMPARE(kind, Kind::Failed);
            continue;
        }
        expected.push_back(source);
        QCOMPARE(fixture.sane.find("source").text, value);
        QCOMPARE(kind, Kind::FeederEmpty);
    }
    QVERIFY(getSources(capabilities) == expected);
    QVERIFY(capabilities.isValid());
    for (const pdf::PDFScanSourceCapabilities& source : capabilities.sources)
    {
        QCOMPARE(source.hasPreview, source.source == Source::Flatbed);
    }
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::sheetFedDevice()
{
    // No choice of the source: the type of the device says what it is
    SaneFixture fixture;
    fixture.sane.remove("source");
    fixture.backend->listDevices();
    QVERIFY(getSources(fixture.getCapabilities()) == std::vector<Source>{ Source::Flatbed });

    fixture.sane.devices.front().type = "sheetfed scanner";
    fixture.backend->listDevices();
    QVERIFY(getSources(fixture.getCapabilities()) == std::vector<Source>{ Source::Feeder });

    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8), FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::FeederEmpty);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
}

void SaneScannerTest::sideSwitch_data()
{
    QTest::addColumn<bool>("isBool");
    QTest::newRow("duplex") << true;
    QTest::newRow("adf-mode") << false;
}

void SaneScannerTest::sideSwitch()
{
    // Both sides are an option beside the source, which is active only with the feeder
    QFETCH(bool, isBool);

    SaneFixture fixture;
    fixture.sane.find("source") = FakeSane::createString("source", { "Flatbed", "Automatic Document Feeder" });
    FakeSane::Option option = isBool ? FakeSane::createBool("duplex", true) : FakeSane::createString("adf-mode", { "Simplex", "Duplex" }, "Duplex");
    option.capabilities |= SANE_CAP_INACTIVE;
    fixture.sane.options.push_back(option);
    fixture.sane.onSet = [&](const QByteArray& name) -> SANE_Int
    {
        if (name != "source")
        {
            return 0;
        }
        const bool isFeeder = fixture.sane.find("source").text != "Flatbed";
        fixture.sane.options.back().capabilities = isFeeder ? FakeSane::CAP_SET : FakeSane::CAP_SET | SANE_CAP_INACTIVE;
        return SANE_INFO_RELOAD_OPTIONS;
    };

    QVERIFY(getSources(fixture.getCapabilities()) == std::vector<Source>({ Source::Flatbed, Source::Feeder, Source::FeederBothSides }));

    const auto isDuplex = [&]() { return isBool ? fixture.sane.options.back().word == SANE_TRUE : fixture.sane.options.back().text == "Duplex"; };
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::FeederEmpty);
    QVERIFY(!isDuplex());
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::FeederBothSides)), Kind::FeederEmpty);
    QVERIFY(isDuplex());
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::wrongSourceIsNotScanned()
{
    // The driver takes the feeder and stays at the glass: nothing is scanned
    SaneFixture fixture;
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    fixture.sane.onSet = [&](const QByteArray& name) -> SANE_Int
    {
        if (name == "source")
        {
            fixture.sane.find("source").text = "Flatbed";
        }
        return SANE_INFO_INEXACT;
    };
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::Failed);
    QCOMPARE(fixture.sane.getCallCount("start"), 0);
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Flatbed)), Kind::None);
}

void SaneScannerTest::modes_data()
{
    // The names of the modes in drivers of SANE; an empty text = the mode is not offered
    QTest::addColumn<QByteArrayList>("values");
    QTest::addColumn<QByteArray>("color");
    QTest::addColumn<QByteArray>("gray");
    QTest::addColumn<QByteArray>("blackAndWhite");

    QTest::newRow("common") << QByteArrayList{ "Lineart", "Halftone", "Gray", "Color" } << QByteArray("Color") << QByteArray("Gray") << QByteArray("Lineart");
    QTest::newRow("epson") << QByteArrayList{ "Binary", "Gray", "Color" } << QByteArray("Color") << QByteArray("Gray") << QByteArray("Binary");
    QTest::newRow("brother") << QByteArrayList{ "Black & White", "Gray[Error Diffusion]", "True Gray", "24bit Color[Fast]", "24bit Color" } << QByteArray("24bit Color") << QByteArray("True Gray") << QByteArray("Black & White");
    QTest::newRow("pixma") << QByteArrayList{ "48 bits color", "16 bits gray", "Color", "Gray" } << QByteArray("Color") << QByteArray("Gray") << QByteArray();
    QTest::newRow("only-deep") << QByteArrayList{ "48 bits color" } << QByteArray("48 bits color") << QByteArray() << QByteArray();
    QTest::newRow("color-lineart") << QByteArrayList{ "Color Lineart", "Color Halftone", "Grayscale" } << QByteArray() << QByteArray("Grayscale") << QByteArray();
}

void SaneScannerTest::modes()
{
    QFETCH(QByteArrayList, values);
    QFETCH(QByteArray, color);
    QFETCH(QByteArray, gray);
    QFETCH(QByteArray, blackAndWhite);

    SaneFixture fixture;
    fixture.sane.find("mode") = FakeSane::createString("mode", std::vector<QByteArray>(values.cbegin(), values.cend()));
    const std::vector<Mode> offered = fixture.getCapabilities().sources.front().modes;
    std::vector<Mode> expected;
    for (const auto& [mode, value] : { std::make_pair(Mode::Color, color), std::make_pair(Mode::Grayscale, gray), std::make_pair(Mode::BlackAndWhite, blackAndWhite) })
    {
        fixture.scan(SaneFixture::createRequest(Source::Flatbed, mode));
        if (!value.isEmpty())
        {
            expected.push_back(mode);
            QCOMPARE(fixture.sane.find("mode").text, value);
        }
        else if (mode == Mode::BlackAndWhite)
        {
            // Gray is made black and white by the coder, color when there is no gray
            QCOMPARE(fixture.sane.find("mode").text, gray.isEmpty() ? color : gray);
        }
    }
    QVERIFY(offered == expected);
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
}

void SaneScannerTest::modeOfPicture()
{
    // No option of the mode: what the driver says about its picture
    SaneFixture fixture;
    fixture.sane.remove("mode");
    QVERIFY(fixture.getCapabilities().sources.front().modes == std::vector<Mode>{ Mode::Grayscale });
    fixture.sane.estimate.depth = 1;
    QVERIFY(fixture.getCapabilities().sources.front().modes == std::vector<Mode>{ Mode::BlackAndWhite });
    fixture.sane.estimate.depth = 8;
    fixture.sane.estimate.format = SANE_FRAME_RGB;
    QVERIFY(fixture.getCapabilities().sources.front().modes == std::vector<Mode>{ Mode::Color });
}

void SaneScannerTest::depth_data()
{
    QTest::addColumn<QList<int>>("depths");
    QTest::addColumn<bool>("hasLineart");
    QTest::addColumn<int>("colorDepth");
    QTest::addColumn<int>("blackAndWhiteDepth");

    QTest::newRow("8-of-more") << QList<int>{ 16, 8 } << true << 8 << 16;
    QTest::newRow("only-16") << QList<int>{ 1, 16 } << true << 16 << 16;
    QTest::newRow("one-bit-gray") << QList<int>{ 1, 8, 16 } << false << 8 << 1;
    QTest::newRow("no-one-bit") << QList<int>{ 8, 16 } << false << 8 << 8;
}

void SaneScannerTest::depth()
{
    // 8 bits when the scanner has them; black and white is the mode of the scanner, or gray of one bit. In a mode of
    // black and white the depth is not touched (it stays as it was before).
    QFETCH(QList<int>, depths);
    QFETCH(bool, hasLineart);
    QFETCH(int, colorDepth);
    QFETCH(int, blackAndWhiteDepth);

    SaneFixture fixture;
    if (!hasLineart)
    {
        fixture.sane.find("mode") = FakeSane::createString("mode", { "Gray", "Color" });
    }
    FakeSane::Option option;
    option.name = "depth";
    option.unit = SANE_UNIT_BIT;
    option.words.assign(depths.cbegin(), depths.cend());
    option.word = 16;
    fixture.sane.options.push_back(option);

    const std::vector<Mode> modes = fixture.getCapabilities().sources.front().modes;
    QCOMPARE(std::find(modes.cbegin(), modes.cend(), Mode::BlackAndWhite) != modes.cend(), hasLineart || depths.contains(1));

    fixture.sane.find("depth").word = 16;
    fixture.scan(SaneFixture::createRequest(Source::Flatbed, Mode::BlackAndWhite));
    QCOMPARE(fixture.sane.find("depth").word, blackAndWhiteDepth);
    fixture.scan(SaneFixture::createRequest(Source::Flatbed, Mode::Color));
    QCOMPARE(fixture.sane.find("depth").word, colorDepth);
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
}

void SaneScannerTest::resolutions_data()
{
    QTest::addColumn<QList<double>>("words");
    QTest::addColumn<QList<double>>("range");
    QTest::addColumn<bool>("isFixed");
    QTest::addColumn<QList<int>>("expected");
    QTest::addColumn<int>("scanned");

    QList<double> all;
    for (int resolution = 50; resolution <= 1200; ++resolution)
    {
        all.append(resolution);
    }
    QTest::newRow("list") << QList<double>{ 600, 75, 300, 150, 300 } << QList<double>() << false << QList<int>{ 75, 150, 300, 600 } << 300;
    QTest::newRow("list-with-nonsense") << QList<double>{ 0, -5, 200, 1000000 } << QList<double>() << false << QList<int>{ 200 } << 200;
    QTest::newRow("long-list") << all << QList<double>() << false << QList<int>{ 75, 100, 150, 200, 300, 400, 600, 1200 } << 300;
    QTest::newRow("range") << QList<double>() << QList<double>{ 50, 600, 0 } << false << QList<int>{ 75, 100, 150, 200, 300, 400, 600 } << 300;
    QTest::newRow("range-with-step") << QList<double>() << QList<double>{ 100, 1200, 100 } << false << QList<int>{ 100, 200, 300, 400, 600, 1200 } << 300;
    QTest::newRow("fixed-range") << QList<double>() << QList<double>{ 1, 1200, 1 } << true << QList<int>{ 75, 100, 150, 200, 300, 400, 600, 1200 } << 300;
    QTest::newRow("narrow-range") << QList<double>() << QList<double>{ 203, 203, 0 } << false << QList<int>{ 203 } << 203;
}

void SaneScannerTest::resolutions()
{
    QFETCH(QList<double>, words);
    QFETCH(QList<double>, range);
    QFETCH(bool, isFixed);
    QFETCH(QList<int>, expected);
    QFETCH(int, scanned);

    const auto toWord = [isFixed](double value) { return isFixed ? SANE_FIX(value) : SANE_Word(value); };
    SaneFixture fixture;
    FakeSane::Option& option = fixture.sane.find("resolution");
    option.type = isFixed ? SANE_TYPE_FIXED : SANE_TYPE_INT;
    option.words.clear();
    for (const double word : words)
    {
        option.words.push_back(toWord(word));
    }
    if (!range.isEmpty())
    {
        option.range = SANE_Range{ toWord(range[0]), toWord(range[1]), toWord(range[2]) };
    }

    const std::vector<int> resolutions = fixture.getCapabilities().sources.front().resolutions;
    QCOMPARE(QList<int>(resolutions.cbegin(), resolutions.cend()), expected);

    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().resolutionX, double(scanned));
    QCOMPARE(fixture.receiver.pages.front().resolutionY, double(scanned));
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
}

void SaneScannerTest::realResolution()
{
    // The driver changes what it was asked for: the page has the resolution of the driver, not the asked one
    SaneFixture fixture;
    fixture.sane.remove("resolution");
    FakeSane::Option x = FakeSane::createResolution("x-resolution", { 300, 400 });
    FakeSane::Option y = FakeSane::createResolution("y-resolution", { 300, 400 });
    fixture.sane.options.push_back(x);
    fixture.sane.options.push_back(y);
    fixture.sane.onSet = [&](const QByteArray& name) -> SANE_Int
    {
        if (name == "x-resolution")
        {
            fixture.sane.find(name).word = 400;
            return SANE_INFO_INEXACT;
        }
        return 0;
    };
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().resolutionX, 400.0);
    QCOMPARE(fixture.receiver.pages.front().resolutionY, 300.0);
}

void SaneScannerTest::unknownNumbersOfOptions()
{
    // The enumerated fields of a driver may have a number, which the types of SANE do not have: such an option is not
    // used and an unknown kind of the limit is no limit (UBSan watches how the fields are read)
    constexpr int UNKNOWN = 9;
    SaneFixture fixture;
    FakeSane::Option otherType = FakeSane::createResolution("resolution", { 42 });
    otherType.type = UNKNOWN;
    FakeSane::Option otherUnit = FakeSane::createResolution("resolution", { 43 });
    otherUnit.unit = UNKNOWN;
    fixture.sane.options.insert(fixture.sane.options.begin(), { otherType, otherUnit });
    QVERIFY(fixture.getCapabilities().sources.front().resolutions == std::vector<int>({ 75, 150, 300, 600 }));

    fixture.sane.remove("resolution");
    FakeSane::Option otherLimit = FakeSane::createResolution("resolution", { 44 });
    otherLimit.constraintType = UNKNOWN;
    fixture.sane.options.push_back(otherLimit);
    QVERIFY(fixture.getCapabilities().sources.front().resolutions == std::vector<int>({ 75, 100, 150, 200, 300, 400, 600, 1200, 2400 }));
}

void SaneScannerTest::otherOptionsOfSameName()
{
    // An option is what its name, its type and its unit say together: nothing of these is set
    SaneFixture fixture;
    fixture.sane.remove("mode");
    fixture.sane.remove("source");
    FakeSane::Option mode;
    mode.name = "mode";
    FakeSane::Option source = FakeSane::createBool("source");
    FakeSane::Option resolution = FakeSane::createLength("resolution", 0.0, 10.0, 1.0);
    FakeSane::Option vector = FakeSane::createResolution("x-resolution", { 100 });
    vector.size = 3 * sizeof(SANE_Word);
    fixture.sane.options.insert(fixture.sane.options.begin(), { mode, source, resolution, vector });

    const pdf::PDFScannerCapabilities capabilities = fixture.getCapabilities();
    QCOMPARE(capabilities.sources.size(), size_t(1));
    QVERIFY(capabilities.sources.front().resolutions == std::vector<int>({ 75, 150, 300, 600 }));
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().resolutionX, 300.0);
    for (const char* name : { "mode", "source" })
    {
        QVERIFY(fixture.getSettings().filter(QStringLiteral("set %1=").arg(QString::fromLatin1(name))).isEmpty());
    }
    QCOMPARE(fixture.getSettings().filter("set resolution="), QStringList("set resolution=300"));
}

void SaneScannerTest::area()
{
    SaneFixture fixture;
    const pdf::PDFScanSourceCapabilities source = fixture.getCapabilities().sources.front();
    QVERIFY(std::abs(source.maximumSize.width() - 215.9) < 0.01);
    QVERIFY(std::abs(source.maximumSize.height() - 297.0) < 0.01);
    QVERIFY(source.minimumSize.width() > 0.0 && source.minimumSize.width() <= 1.0);

    const auto getSides = [&]()
    {
        QStringList sides;
        for (const char* name : { "tl-x", "tl-y", "br-x", "br-y" })
        {
            sides.append(QString::number(SANE_UNFIX(fixture.sane.find(name).word), 'f', 1));
        }
        return sides;
    };

    pdf::PDFScanRequest request = SaneFixture::createRequest();
    request.settings.area = QRectF(10.0, 20.0, 105.02, 148.0);
    fixture.scan(request);
    QCOMPARE(getSides(), QStringList({ "10.0", "20.0", "115.0", "168.0" }));

    // Empty = everything
    fixture.scan();
    QCOMPARE(getSides(), QStringList({ "0.0", "0.0", "215.9", "297.0" }));

    // The begin of the glass is not zero: the area is measured from its corner; what is outside is cut (the last step
    // of the driver from 5.0 is 215.88)
    for (const char* name : { "tl-x", "br-x" })
    {
        fixture.sane.find(name).range->min = SANE_FIX(5.0);
        fixture.sane.find(name).word = SANE_FIX(5.0);
    }
    fixture.scan(request);
    QCOMPARE(getSides(), QStringList({ "15.0", "20.0", "120.0", "168.0" }));
    request.settings.area = QRectF(0.0, 0.0, 500.0, 500.0);
    fixture.scan(request);
    QCOMPARE(getSides(), QStringList({ "5.0", "0.0", "215.9", "297.0" }));
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
}

void SaneScannerTest::areaInPixels()
{
    // 2550 x 3300 pixels at 300 dpi are 8.5 x 11 inches; the ranges change with the resolution
    SaneFixture fixture;
    const auto setRanges = [&](int resolution)
    {
        for (const char* name : { "tl-x", "tl-y", "br-x", "br-y" })
        {
            FakeSane::Option& option = fixture.sane.find(name);
            option.type = SANE_TYPE_INT;
            option.unit = SANE_UNIT_PIXEL;
            option.range = SANE_Range{ 0, (option.name.endsWith("-x") ? 17 : 22) * resolution / 2, 0 };
        }
    };
    setRanges(75);
    fixture.sane.onSet = [&](const QByteArray& name) -> SANE_Int
    {
        if (name != "resolution")
        {
            return 0;
        }
        setRanges(fixture.sane.find(name).word);
        return SANE_INFO_RELOAD_OPTIONS;
    };

    const QSizeF size = fixture.getCapabilities().sources.front().maximumSize;
    QVERIFY(std::abs(size.width() - 215.9) < 0.4);
    QVERIFY(std::abs(size.height() - 279.4) < 0.4);

    pdf::PDFScanRequest request = SaneFixture::createRequest();
    request.settings.area = QRectF(25.4, 50.8, 101.6, 127.0);
    fixture.scan(request);
    QCOMPARE(fixture.sane.find("tl-x").word, 300);
    QCOMPARE(fixture.sane.find("tl-y").word, 600);
    QCOMPARE(fixture.sane.find("br-x").word, 1500);
    QCOMPARE(fixture.sane.find("br-y").word, 2100);
}

void SaneScannerTest::sheetSize()
{
    // A feeder with the size of the sheet beside the area, whose default is smaller than its largest one
    SaneFixture fixture;
    fixture.sane.find("br-x").range->max = SANE_FIX(215.9);
    fixture.sane.options.push_back(FakeSane::createLength("page-width", 0.0, 224.0, 215.9));
    fixture.sane.options.push_back(FakeSane::createLength("page-height", 0.0, 860.0, 279.4));
    fixture.sane.onSet = [&](const QByteArray& name) -> SANE_Int
    {
        if (name != "page-width" && name != "page-height")
        {
            return 0;
        }
        const SANE_Word word = fixture.sane.find(name).word;
        for (const char* side : { "tl-", "br-" })
        {
            fixture.sane.find(QByteArray(side) + (name == "page-width" ? "x" : "y")).range->max = word;
        }
        return SANE_INFO_RELOAD_OPTIONS;
    };

    const pdf::PDFScannerCapabilities capabilities = fixture.getCapabilities();
    const QSizeF feederSize = capabilities.findSource(Source::Feeder)->maximumSize;
    QVERIFY(std::abs(feederSize.width() - 224.0) < 0.11);
    QVERIFY(std::abs(feederSize.height() - 860.0) < 0.11);
    QVERIFY(std::abs(capabilities.findSource(Source::Flatbed)->maximumSize.height() - 297.0) < 0.11);

    pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder);
    request.settings.area = QRectF(0.0, 0.0, 210.0, 297.0);
    fixture.scan(request);
    for (const auto& [name, millimeters] : { std::make_pair("page-width", 210.0), std::make_pair("page-height", 297.0), std::make_pair("br-x", 210.0), std::make_pair("br-y", 297.0) })
    {
        QVERIFY2(std::abs(SANE_UNFIX(fixture.sane.find(name).word) - millimeters) < 0.11, name);
    }
}

void SaneScannerTest::settingsOrder()
{
    // Source, mode, resolution, area, and the area begins by its corner: a driver refuses a corner behind the other one
    SaneFixture fixture;
    fixture.sane.find("br-x").word = SANE_FIX(20.0);
    fixture.sane.find("tl-x").word = SANE_FIX(15.0);
    pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder, Mode::Grayscale);
    request.settings.area = QRectF(50.0, 60.0, 100.0, 110.0);
    fixture.sane.onSet = [&](const QByteArray&) -> SANE_Int
    {
        const bool isOrdered = fixture.sane.find("tl-x").word <= fixture.sane.find("br-x").word && fixture.sane.find("tl-y").word <= fixture.sane.find("br-y").word;
        fixture.sane.refusedCount += isOrdered ? 0 : 1;
        return 0;
    };
    fixture.scan(request);
    QCOMPARE(fixture.getSettings(), QStringList({ "set source=Automatic Document Feeder", "set mode=Gray", "set preview=0", "set resolution=300",
                                                  "set tl-x=0.0", "set tl-y=0.0", "set br-x=150.0", "set br-y=170.0", "set tl-x=50.0", "set tl-y=60.0" }));
    QCOMPARE(fixture.sane.refusedCount.load(), 0);
}

void SaneScannerTest::previewAndCrop()
{
    SaneFixture fixture;
    fixture.sane.options.push_back(FakeSane::createBool("swcrop"));
    fixture.sane.options.push_back(FakeSane::createBool("batch-scan"));
    const pdf::PDFScannerCapabilities capabilities = fixture.getCapabilities();
    QVERIFY(capabilities.findSource(Source::Feeder)->hasAutomaticSize);
    QVERIFY(!capabilities.findSource(Source::Flatbed)->hasAutomaticSize);

    pdf::PDFScanRequest request = SaneFixture::createRequest();
    request.isPreview = true;
    fixture.sane.find("batch-scan").word = SANE_FALSE;
    fixture.scan(request);
    QCOMPARE(fixture.sane.find("preview").word, SANE_TRUE);
    QCOMPARE(fixture.sane.find("swcrop").word, SANE_FALSE);
    QCOMPARE(fixture.sane.find("batch-scan").word, SANE_FALSE);

    request = SaneFixture::createRequest(Source::Feeder);
    request.settings.isAutomaticSize = true;
    request.settings.area = QRectF(0.0, 0.0, 10.0, 10.0);
    fixture.scan(request);
    QCOMPARE(fixture.sane.find("preview").word, SANE_FALSE);
    QCOMPARE(fixture.sane.find("swcrop").word, SANE_TRUE);
    QCOMPARE(fixture.sane.find("batch-scan").word, SANE_TRUE);
    QCOMPARE(fixture.sane.find("br-y").word, SANE_FIX(297.0) / SANE_FIX(0.1) * SANE_FIX(0.1));
}

void SaneScannerTest::lostDeviceWhileSetting()
{
    SaneFixture fixture;
    fixture.sane.setStatuses = { { "mode", SANE_STATUS_IO_ERROR } };
    QCOMPARE(fixture.scan(), Kind::NotResponding);
    QCOMPARE(fixture.sane.getCallCount("start"), 0);
    QCOMPARE(fixture.getCapabilities().sources.size(), size_t(0));
    QCOMPARE(fixture.error.kind, Kind::NotResponding);

    // A lamp, which is not ready, is no refused value: the scan would go on with another mode
    fixture.sane.setStatuses = { { "mode", SANE_Status(12) } };
    QCOMPARE(fixture.scan(), Kind::WarmingUp);
    QCOMPARE(fixture.sane.getCallCount("start"), 0);

    // A refused value is not the end: the picture says what it is
    fixture.sane.setStatuses = { { "mode", SANE_STATUS_INVAL }, { "resolution", SANE_STATUS_UNSUPPORTED } };
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().resolutionX, 75.0);
}

// ------------------------------------------------------------------ The picture

void SaneScannerTest::rows_data()
{
    QTest::addColumn<int>("format");
    QTest::addColumn<int>("depth");
    QTest::addColumn<int>("padding");
    QTest::addColumn<int>("chunkSize");
    QTest::addColumn<int>("bytesPerLine");
    QTest::addColumn<int>("channels");

    // 9 pixels: 2 bytes of one bit
    QTest::newRow("black-and-white") << int(SANE_FRAME_GRAY) << 1 << 0 << 0 << 2 << 1;
    QTest::newRow("gray") << int(SANE_FRAME_GRAY) << 8 << 0 << 0 << 9 << 1;
    QTest::newRow("gray-padded-by-bytes") << int(SANE_FRAME_GRAY) << 8 << 3 << 1 << 9 << 1;
    QTest::newRow("gray-16") << int(SANE_FRAME_GRAY) << 16 << 0 << 5 << 18 << 1;
    QTest::newRow("color") << int(SANE_FRAME_RGB) << 8 << 0 << 0 << 27 << 3;
    QTest::newRow("color-padded") << int(SANE_FRAME_RGB) << 8 << 5 << 7 << 27 << 3;
    QTest::newRow("color-16") << int(SANE_FRAME_RGB) << 16 << 0 << 0 << 54 << 3;
}

void SaneScannerTest::rows()
{
    QFETCH(int, format);
    QFETCH(int, depth);
    QFETCH(int, padding);
    QFETCH(int, chunkSize);
    QFETCH(int, bytesPerLine);
    QFETCH(int, channels);

    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_Frame(format), 9, 5, depth, padding);
    frame.chunkSize = chunkSize;
    fixture.sane.frames = { frame };
    QCOMPARE(fixture.scan(), Kind::None);

    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
    const TestPageReceiver::Page& page = fixture.receiver.pages.front();
    QCOMPARE(page.size, QSize(9, 5));
    QCOMPARE(page.bitsPerSample, depth);
    QCOMPARE(page.channels, channels);
    QCOMPARE(page.bytesPerLine, qint64(bytesPerLine));
    QVERIFY(page.isRowsOneBlack);
    QByteArray expected;
    for (int row = 0; row < 5; ++row)
    {
        expected.append(frame.data.mid(row * (bytesPerLine + padding), bytesPerLine));
    }
    QCOMPARE(page.data, expected);
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::unknownHeight()
{
    // -1 = the driver does not know the height: as many rows as came; the begin of one more row is no row
    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 7, 8);
    frame.parameters.lines = -1;
    const QByteArray expected = frame.data;
    frame.data.append("xy");
    fixture.sane.frames = { frame };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().size, QSize(4, 7));
    QCOMPARE(fixture.receiver.pages.front().data, expected);
    QCOMPARE(fixture.receiver.progress, std::vector<int>({ 0, -1 }));

    fixture.sane.frames.front().data = "xy";
    QCOMPARE(fixture.scan(), Kind::InvalidPage);
}

void SaneScannerTest::planes_data()
{
    QTest::addColumn<QList<int>>("order");
    QTest::addColumn<int>("depth");
    QTest::addColumn<int>("height");

    QTest::newRow("rgb") << QList<int>{ 0, 1, 2 } << 8 << 3;
    QTest::newRow("bgr") << QList<int>{ 2, 1, 0 } << 8 << 3;
    QTest::newRow("gbr-16") << QList<int>{ 1, 2, 0 } << 16 << 3;
    QTest::newRow("unknown-height") << QList<int>{ 0, 1, 2 } << 8 << -1;
}

void SaneScannerTest::planes()
{
    // Three passes, one color each: red is 1, green is 2, blue is 3 plus the number of the row times 16
    QFETCH(QList<int>, order);
    QFETCH(int, depth);
    QFETCH(int, height);

    const int sampleSize = depth / 8;
    SaneFixture fixture;
    for (int i = 0; i < 3; ++i)
    {
        FakeSane::Frame frame = FakeSane::createFrame(SANE_Frame(SANE_FRAME_RED + order[i]), 2, 3, depth, 1, i == 2);
        frame.parameters.lines = height;
        frame.data.clear();
        for (int row = 0; row < 3; ++row)
        {
            frame.data += repeat({ order[i] + 1 + row * 16 }, 2 * sampleSize) + 'p';
        }
        fixture.sane.frames.push_back(frame);
    }
    QCOMPARE(fixture.scan(), Kind::None);

    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
    const TestPageReceiver::Page& page = fixture.receiver.pages.front();
    QCOMPARE(page.size, QSize(2, 3));
    QCOMPARE(page.channels, 3);
    QCOMPARE(page.bitsPerSample, depth);
    QCOMPARE(page.bytesPerLine, qint64(6 * sampleSize));
    QByteArray expected;
    for (int row = 0; row < 3; ++row)
    {
        for (int x = 0; x < 2; ++x)
        {
            for (int color = 0; color < 3; ++color)
            {
                expected += repeat({ color + 1 + row * 16 }, sampleSize);
            }
        }
    }
    QCOMPARE(page.data, expected);
}

void SaneScannerTest::wrongPlanes_data()
{
    QTest::addColumn<QList<int>>("formats");
    QTest::addColumn<int>("lastWidth");
    QTest::addColumn<int>("lastFrame");

    QTest::newRow("one-missing") << QList<int>{ SANE_FRAME_RED, SANE_FRAME_GREEN } << 2 << 1;
    QTest::newRow("two-of-one") << QList<int>{ SANE_FRAME_RED, SANE_FRAME_GREEN, SANE_FRAME_GREEN } << 2 << 2;
    QTest::newRow("other-width") << QList<int>{ SANE_FRAME_RED, SANE_FRAME_GREEN, SANE_FRAME_BLUE } << 3 << 2;
    QTest::newRow("gray-inside") << QList<int>{ SANE_FRAME_RED, SANE_FRAME_GRAY } << 2 << 1;
    QTest::newRow("no-paper-inside") << QList<int>{ SANE_FRAME_RED } << 2 << 9;
    QTest::newRow("no-end") << QList<int>(20, SANE_FRAME_GRAY) << 2 << 99;
}

void SaneScannerTest::wrongPlanes()
{
    QFETCH(QList<int>, formats);
    QFETCH(int, lastWidth);
    QFETCH(int, lastFrame);

    SaneFixture fixture;
    for (int i = 0; i < formats.size(); ++i)
    {
        fixture.sane.frames.push_back(FakeSane::createFrame(SANE_Frame(formats[i]), i + 1 == formats.size() ? lastWidth : 2, 3, 8, 0, i == lastFrame));
    }
    QCOMPARE(fixture.scan(), Kind::InvalidPage);
    QVERIFY(fixture.receiver.pages.empty());

    // A driver, which always has one more frame, is not asked for ever
    QVERIFY(fixture.sane.getCallCount("start") <= 8);
}

void SaneScannerTest::unusedFrame()
{
    // Infrared after the colors belongs to the same page; the next page begins after it
    SaneFixture fixture;
    FakeSane::Frame color = FakeSane::createFrame(SANE_FRAME_RGB, 2, 2, 8, 0, SANE_FALSE);
    FakeSane::Frame infrared = FakeSane::createFrame(0x0F, 700, 2, 14);
    fixture.sane.frames = { color, infrared, color, infrared };
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::FeederEmpty);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
    QCOMPARE(fixture.receiver.pages.back().size, QSize(2, 2));
    QCOMPARE(fixture.receiver.pages.back().data, color.data);
}

void SaneScannerTest::wrongParameters_data()
{
    QTest::addColumn<SANE_Parameters>("parameters");
    QTest::addColumn<int>("kind");

    QTest::newRow("format") << FakeSane::createParameters(0x0B, SANE_TRUE, 100, 100, 100, 8) << int(Kind::InvalidPage);
    QTest::newRow("depth") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 200, 100, 100, 12 } << int(Kind::InvalidPage);
    QTest::newRow("negative-depth") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 200, 100, 100, -8 } << int(Kind::InvalidPage);
    QTest::newRow("color-of-one-bit") << SANE_Parameters{ SANE_FRAME_RGB, SANE_TRUE, 300, 100, 100, 1 } << int(Kind::InvalidPage);
    QTest::newRow("plane-of-one-bit") << SANE_Parameters{ SANE_FRAME_RED, SANE_TRUE, 300, 100, 100, 1 } << int(Kind::InvalidPage);
    QTest::newRow("no-width") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 100, 0, 100, 8 } << int(Kind::InvalidPage);
    QTest::newRow("negative-width") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 100, -100, 100, 8 } << int(Kind::InvalidPage);
    QTest::newRow("too-wide") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 65536, 65536, 1, 8 } << int(Kind::PageTooLarge);
    QTest::newRow("too-high") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 1, 1, 65536, 8 } << int(Kind::PageTooLarge);
    QTest::newRow("too-many-pixels") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 60000, 60000, 60000, 8 } << int(Kind::PageTooLarge);
    QTest::newRow("short-line") << SANE_Parameters{ SANE_FRAME_RGB, SANE_TRUE, 299, 100, 100, 8 } << int(Kind::InvalidPage);
    QTest::newRow("short-line-of-bits") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, 12, 100, 100, 1 } << int(Kind::InvalidPage);
    QTest::newRow("negative-line") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, -1, 100, 100, 8 } << int(Kind::InvalidPage);
    QTest::newRow("huge-line") << SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, std::numeric_limits<SANE_Int>::max(), 100, 100, 8 } << int(Kind::InvalidPage);
}

void SaneScannerTest::wrongParameters()
{
    // Refused by the numbers: not one byte of the picture is read
    QFETCH(SANE_Parameters, parameters);
    QFETCH(int, kind);

    SaneFixture fixture;
    int readCount = 0;
    fixture.sane.onRead = [&]() { ++readCount; };
    FakeSane::Frame frame;
    frame.parameters = parameters;
    frame.data = QByteArray(1000, 'x');
    fixture.sane.frames = { frame };
    QCOMPARE(int(fixture.scan()), kind);
    QCOMPARE(readCount, 0);
    QCOMPARE(fixture.sane.getCalls().last(2), QStringList({ "cancel", "close" }));
}

void SaneScannerTest::shorterPicture_data()
{
    QTest::addColumn<bool>("isFeeder");
    QTest::addColumn<int>("rowCount");
    QTest::addColumn<int>("linesAtEnd");
    QTest::addColumn<bool>("isPage");

    // 100 rows told
    QTest::newRow("cut-on-glass") << false << 60 << 100 << false;
    QTest::newRow("height-known-at-end") << false << 60 << 60 << true;
    QTest::newRow("rounded-height") << false << 99 << 100 << true;
    QTest::newRow("short-sheet") << true << 60 << 100 << true;
    QTest::newRow("no-row") << true << 0 << 100 << false;
}

void SaneScannerTest::shorterPicture()
{
    QFETCH(bool, isFeeder);
    QFETCH(int, rowCount);
    QFETCH(int, linesAtEnd);
    QFETCH(bool, isPage);

    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 100, 8);
    frame.data.truncate(4 * rowCount);
    frame.linesAtEnd = linesAtEnd;
    fixture.sane.frames = { frame };
    pdf::PDFScanRequest request = SaneFixture::createRequest(isFeeder ? Source::Feeder : Source::Flatbed);
    request.settings.sheetCount = 1;
    QCOMPARE(fixture.scan(request), isPage ? Kind::None : Kind::InvalidPage);
    QCOMPARE(fixture.receiver.pages.size(), size_t(isPage ? 1 : 0));
    if (isPage)
    {
        QCOMPARE(fixture.receiver.pages.front().size, QSize(4, rowCount));
        QCOMPARE(fixture.receiver.pages.front().data, frame.data);
    }
}

void SaneScannerTest::longerPicture()
{
    // What comes over the told height is dropped
    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 10, 8);
    frame.parameters.lines = 6;
    fixture.sane.frames = { frame };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().size, QSize(4, 6));
    QCOMPARE(fixture.receiver.pages.front().data, frame.data.first(24));
}

void SaneScannerTest::endlessPicture_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("lines");
    QTest::addColumn<int>("readCount");
    QTest::addColumn<int>("kind");

    // Readings of 64 KiB: a page of one pixel in a row ends by its 65535 rows, else by the 1 GiB of a page
    QTest::newRow("unknown-height") << 1 << -1 << 1 << int(Kind::PageTooLarge);
    QTest::newRow("known-height") << 1 << 10 << 16385 << int(Kind::InvalidPage);
}

void SaneScannerTest::endlessPicture()
{
    // A driver, which never says the end; nothing but the rows of the page is kept
    QFETCH(int, width);
    QFETCH(int, lines);
    QFETCH(int, readCount);
    QFETCH(int, kind);

    SaneFixture fixture;
    int count = 0;
    fixture.sane.onRead = [&count]() { ++count; };
    FakeSane::Frame frame;
    frame.parameters = SANE_Parameters{ SANE_FRAME_GRAY, SANE_TRUE, width, width, lines, 8 };
    frame.isEndless = true;
    fixture.sane.frames = { frame };
    QCOMPARE(int(fixture.scan()), kind);
    QVERIFY(fixture.receiver.pages.empty());
    QCOMPARE(count, readCount);
}

void SaneScannerTest::slowDriver()
{
    // "Good" without data is no end of the picture and no message of the scanner
    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8);
    frame.emptyReadCount = 3;
    fixture.sane.frames = { frame };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.pages.front().data, frame.data);
    QCOMPARE(fixture.receiver.progress, std::vector<int>({ 0, 100 }));
}

void SaneScannerTest::progress()
{
    // The part of the data; three passes are one page
    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 10, 10, 8);
    frame.chunkSize = 25;
    fixture.sane.frames = { frame };
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.progress, std::vector<int>({ 0, 25, 50, 75, 100 }));

    fixture.receiver.progress.clear();
    fixture.sane.frames.clear();
    for (int i = 0; i < 3; ++i)
    {
        fixture.sane.frames.push_back(FakeSane::createFrame(SANE_Frame(SANE_FRAME_RED + i), 10, 10, 8, 0, i == 2));
        fixture.sane.frames.back().chunkSize = 50;
    }
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.receiver.progress, std::vector<int>({ 0, 16, 33, -1, 50, 66, -1, 83, 100 }));
}

// ------------------------------------------------------------------ The batch

void SaneScannerTest::feederBatch()
{
    // The next sheet is taken by sane_start without sane_cancel, which would end the batch of the feeder; it comes once
    // at the end. The glass has one page and is not asked for a second one.
    SaneFixture fixture;
    fixture.sane.frames.assign(3, FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8));
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::FeederEmpty);
    QCOMPARE(fixture.receiver.pages.size(), size_t(3));
    QCOMPARE(fixture.sane.getCalls().last(6), QStringList({ "start", "start", "start", "start", "cancel", "close" }));

    fixture.receiver.pages.clear();
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Flatbed)), Kind::None);
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
    QVERIFY(fixture.sane.getCalls().last(4).first().startsWith("set tl-y"));
    QCOMPARE(fixture.sane.getCalls().last(3), QStringList({ "start", "cancel", "close" }));
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::sheetCount()
{
    // A sheet from both sides has two pages
    SaneFixture fixture;
    fixture.sane.frames.assign(9, FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8));
    pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder);
    request.settings.sheetCount = 2;
    QCOMPARE(fixture.scan(request), Kind::None);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
    QCOMPARE(fixture.sane.getCallCount("start"), 2);

    fixture.receiver.pages.clear();
    request.settings.source = Source::FeederBothSides;
    QCOMPARE(fixture.scan(request), Kind::None);
    QCOMPARE(fixture.receiver.pages.size(), size_t(4));
}

void SaneScannerTest::errorKeepsPages()
{
    SaneFixture fixture;
    fixture.sane.frames.assign(3, FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8));
    fixture.sane.frames.back().data.truncate(5);
    fixture.sane.frames.back().endStatus = SANE_STATUS_JAMMED;
    QCOMPARE(fixture.scan(SaneFixture::createRequest(Source::Feeder)), Kind::PaperJam);
    QCOMPARE(fixture.receiver.pages.size(), size_t(2));
    QCOMPARE(fixture.sane.getCalls().last(2), QStringList({ "cancel", "close" }));
}

void SaneScannerTest::refusedPageEndsScan()
{
    SaneFixture fixture;
    fixture.sane.frames.assign(4, FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8));
    fixture.receiver.refusedPage = 2;
    fixture.scan(SaneFixture::createRequest(Source::Feeder));
    QCOMPARE(fixture.sane.getCallCount("start"), 2);
    QCOMPARE(fixture.sane.getCalls().last(2), QStringList({ "cancel", "close" }));
}

// ------------------------------------------------------------------ The stop

void SaneScannerTest::stopBetweenReads()
{
    // The scan thread sees the stop itself: no page, sane_cancel in its own thread
    SaneFixture fixture;
    fixture.sane.frames.assign(3, FakeSane::createFrame(SANE_FRAME_GRAY, 10, 10, 8));
    for (FakeSane::Frame& frame : fixture.sane.frames)
    {
        frame.chunkSize = 10;
    }
    fixture.receiver.onProgress = [&](int percentage) { fixture.receiver.isStopped = fixture.receiver.pages.size() == 1 && percentage >= 50; };
    fixture.scan(SaneFixture::createRequest(Source::Feeder));
    QCOMPARE(fixture.receiver.pages.size(), size_t(1));
    QCOMPARE(fixture.receiver.progress.back(), 50);
    QCOMPARE(fixture.sane.getCalls().last(2), QStringList({ "cancel", "close" }));

    // Nothing runs: nothing is called
    fixture.backend->cancel();
    QCOMPARE(fixture.sane.getCallCount("interrupt"), 0);
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::stopWithoutInterruption()
{
    // The driver answers in time: sane_cancel is not called from another thread, and cancel ends with the scan, not
    // after its time
    FakeSane sane;
    sane.createOffice();
    sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 100, 100, 8) };
    sane.frames.front().chunkSize = 1;
    pdf::PDFSaneScannerBackend backend(FakeSane::createFunctions(), 600000);
    TestPageReceiver receiver;
    std::atomic<bool> isReading = false;
    sane.onRead = [&]()
    {
        // The stop comes while the picture is read
        isReading = true;
        while (!receiver.isStopped)
        {
            QThread::msleep(1);
        }
        QThread::msleep(20);
    };
    QElapsedTimer timer;
    timer.start();
    std::thread canceler([&]()
    {
        while (!isReading)
        {
            QThread::msleep(1);
        }
        receiver.isStopped = true;
        backend.cancel();
    });
    QCOMPARE(backend.scan(SaneFixture::createRequest(), &receiver).kind, Kind::None);
    canceler.join();
    QVERIFY(timer.elapsed() < 300000);
    QCOMPARE(sane.getCallCount("interrupt"), 0);
    QCOMPARE(sane.getCalls().last(2), QStringList({ "cancel", "close" }));
    QCOMPARE(sane.violationCount.load(), 0);
}

void SaneScannerTest::stopBeforeStart()
{
    SaneFixture fixture;
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    fixture.receiver.isStopped = true;
    QCOMPARE(fixture.scan(), Kind::None);
    QCOMPARE(fixture.sane.getCallCount("start"), 0);
    QVERIFY(fixture.receiver.pages.empty());
}

void SaneScannerTest::stopInsideOfDriver_data()
{
    QTest::addColumn<bool>("isInStart");
    QTest::newRow("sane-start") << true;
    QTest::newRow("sane-read") << false;
}

void SaneScannerTest::stopInsideOfDriver()
{
    // The driver does not return: sane_cancel comes from another thread
    QFETCH(bool, isInStart);

    SaneFixture fixture;
    FakeSane::Frame frame = FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8);
    frame.isStartBlocked = isInStart;
    frame.isEndBlocked = !isInStart;
    fixture.sane.frames = { frame };
    std::thread canceler([&]()
    {
        while (fixture.sane.getCallCount(isInStart ? "start" : "blocked") == 0)
        {
            QThread::msleep(1);
        }
        fixture.receiver.isStopped = true;
        fixture.backend->cancel();
    });
    const Kind kind = fixture.scan();
    canceler.join();
    QCOMPARE(kind, Kind::None);
    QVERIFY(fixture.receiver.pages.empty());
    QCOMPARE(fixture.sane.getCalls().last(3), QStringList({ "interrupt", "cancel", "close" }));
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::closeWaitsForInterruption()
{
    // The driver returns at once and sane_cancel later: the device is not closed under it (the fake counts it)
    SaneFixture fixture;
    fixture.sane.cancelTime = 100;
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    fixture.sane.frames.front().endStatus = SANE_STATUS_CANCELLED;
    std::atomic<bool> isInterrupted = false;
    fixture.sane.onRead = [&]()
    {
        while (fixture.sane.getCallCount("interrupt") == 0)
        {
            QThread::msleep(1);
        }
        isInterrupted = true;
    };
    std::thread canceler([&]()
    {
        while (fixture.sane.getCallCount("start") == 0)
        {
            QThread::msleep(1);
        }
        fixture.receiver.isStopped = true;
        fixture.backend->cancel();
    });
    fixture.scan();
    canceler.join();
    QVERIFY(isInterrupted);
    QCOMPARE(fixture.sane.getCalls().last(3), QStringList({ "interrupt", "cancel", "close" }));
    QCOMPARE(fixture.sane.violationCount.load(), 0);
}

void SaneScannerTest::closedConnection()
{
    // A scanner of the network goes away while the driver writes: the signal of it must not end the application
    SaneFixture fixture;
    fixture.sane.frames = { FakeSane::createFrame(SANE_FRAME_GRAY, 4, 2, 8) };
    fixture.sane.frames.front().endStatus = SANE_STATUS_IO_ERROR;
    int writeError = 0;
    fixture.sane.onRead = [&]()
    {
        int ends[2] = { };
        if (::pipe(ends) == 0)
        {
            ::close(ends[0]);
            writeError = ::write(ends[1], "x", 1) < 0 ? errno : 0;
            ::close(ends[1]);
        }
    };
    Kind kind = Kind::None;
    std::thread scanner([&]()
    {
        fixture.backend->initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
        kind = fixture.scan();
        fixture.backend->finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    });
    scanner.join();
    QCOMPARE(writeError, EPIPE);
    QCOMPARE(kind, Kind::NotResponding);
}

// ------------------------------------------------------------------ With the service

void SaneScannerTest::serviceScansFeeder()
{
    FakeSane sane;
    sane.createOffice();
    sane.frames.assign(3, FakeSane::createFrame(SANE_FRAME_RGB, 40, 60, 8));
    {
        pdf::PDFScannerService service(std::make_shared<pdf::PDFSaneScannerBackend>(FakeSane::createFunctions()), nullptr);
        QVERIFY(service.isAvailable());
        QVERIFY(service.refreshDevices());
        QTRY_COMPARE_WITH_TIMEOUT(service.getDevices().size(), size_t(1), 30000);

        const QString deviceId = service.getDevices().front().id;
        service.requestCapabilities(deviceId);
        QTRY_VERIFY_WITH_TIMEOUT(service.getCapabilities(deviceId), 30000);
        QCOMPARE(service.getCapabilities(deviceId)->capabilities.sources.size(), size_t(3));

        QTemporaryDir folder;
        pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder);
        request.temporaryFolder = folder.path();
        const quint64 scanId = service.startScan(request).scanId;
        QVERIFY(scanId != 0);
        QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Finished), 30000);
        QCOMPARE(service.getScan(scanId).error.kind, Kind::None);
        const std::vector<pdf::PDFScannedPage> pages = service.takePages(scanId);
        QCOMPARE(pages.size(), size_t(3));
        QCOMPARE(pages.front().getPixelSize(), QSize(40, 60));
        QCOMPARE(pages.front().getResolutionX(), 300.0);
    }

    // Every call came from the scan thread, and the library was ended
    QCOMPARE(sane.violationCount.load(), 0);
    QCOMPARE(sane.getCalls().first(), QString("init"));
    QCOMPARE(sane.getCalls().last(), QString("exit"));
}

void SaneScannerTest::serviceWaitsForBusyScanner()
{
    // The scanner still moves after the last scan
    FakeSane sane;
    sane.createOffice();
    sane.openStatus = SANE_STATUS_DEVICE_BUSY;
    pdf::PDFScannerServiceLimits limits;
    limits.busyRetryInterval = 5;
    limits.busyRetryTime = 30000;
    pdf::PDFScannerService service(std::make_shared<pdf::PDFSaneScannerBackend>(FakeSane::createFunctions()), limits, nullptr);
    QTemporaryDir folder;
    pdf::PDFScanRequest request = SaneFixture::createRequest();
    request.temporaryFolder = folder.path();
    const quint64 scanId = service.startScan(request).scanId;
    QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Waiting), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(sane.getCallCount(QStringLiteral("open ") + SaneFixture::OFFICE_ID) >= 3, 30000);
    service.stopScan(scanId);
    QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Finished), 30000);
    QVERIFY(service.getScan(scanId).isStopped);
    QCOMPARE(sane.getCallCount("start"), 0);
}

void SaneScannerTest::serviceWaitsForLamp()
{
    // The lamp needs longer than a busy scanner is waited for
    FakeSane sane;
    sane.createOffice();
    sane.frames.assign(20, FakeSane::Frame{ SANE_Status(12) });
    sane.frames.push_back(FakeSane::createFrame(SANE_FRAME_GRAY, 40, 60, 8));
    pdf::PDFScannerServiceLimits limits;
    limits.busyRetryInterval = 5;
    limits.busyRetryTime = 1;
    pdf::PDFScannerService service(std::make_shared<pdf::PDFSaneScannerBackend>(FakeSane::createFunctions()), limits, nullptr);
    QTemporaryDir folder;
    pdf::PDFScanRequest request = SaneFixture::createRequest();
    request.temporaryFolder = folder.path();
    const quint64 scanId = service.startScan(request).scanId;
    QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Waiting), 30000);
    QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Finished), 30000);
    QCOMPARE(service.getScan(scanId).error.kind, Kind::None);
    QCOMPARE(service.takePages(scanId).size(), size_t(1));
    QCOMPARE(sane.getCallCount("start"), 21);
}

void SaneScannerTest::serviceStopsBlockedDriver()
{
    FakeSane sane;
    sane.createOffice();
    sane.frames.assign(2, FakeSane::createFrame(SANE_FRAME_GRAY, 40, 60, 8));
    sane.frames.back().isEndBlocked = true;
    {
        pdf::PDFScannerService service(std::make_shared<pdf::PDFSaneScannerBackend>(FakeSane::createFunctions(), 20), nullptr);
        QTemporaryDir folder;
        pdf::PDFScanRequest request = SaneFixture::createRequest(Source::Feeder);
        request.temporaryFolder = folder.path();
        const quint64 scanId = service.startScan(request).scanId;
        sane.waitForCall("blocked");
        service.stopScan(scanId);
        QTRY_COMPARE_WITH_TIMEOUT(int(service.getScan(scanId).state), int(pdf::PDFScanSnapshot::State::Finished), 30000);
        QCOMPARE(service.takePages(scanId).size(), size_t(1));
        QCOMPARE(service.getScan(scanId).error.kind, Kind::None);
    }
    QCOMPARE(sane.getCallCount("interrupt"), 1);
    QCOMPARE(sane.violationCount.load(), 0);
}

// ------------------------------------------------------------------ The virtual device of the real library

void SaneScannerTest::virtualDevice_data()
{
    // The lines of test.conf (the documentation of the driver, sane-test(5)) and what follows from them
    QTest::addColumn<QByteArray>("configuration");
    QTest::addColumn<int>("source");
    QTest::addColumn<int>("mode");
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("pageCount");

    QTest::newRow("feeder-of-ten-sheets") << QByteArray() << int(Source::Feeder) << int(Mode::Grayscale) << int(Kind::FeederEmpty) << 10;
    QTest::newRow("glass-gray") << QByteArray() << int(Source::Flatbed) << int(Mode::Grayscale) << int(Kind::None) << 1;
    QTest::newRow("glass-color") << QByteArray() << int(Source::Flatbed) << int(Mode::Color) << int(Kind::None) << 1;
    QTest::newRow("glass-one-bit") << QByteArray() << int(Source::Flatbed) << int(Mode::BlackAndWhite) << int(Kind::None) << 1;
    QTest::newRow("three-passes") << QByteArray("three-pass true\nthree-pass-order BRG\n") << int(Source::Flatbed) << int(Mode::Color) << int(Kind::None) << 1;
    QTest::newRow("unknown-height") << QByteArray("hand-scanner true\n") << int(Source::Flatbed) << int(Mode::Grayscale) << int(Kind::None) << 1;
    QTest::newRow("small-reads") << QByteArray("read-limit true\nread-limit-size 100\n") << int(Source::Flatbed) << int(Mode::Color) << int(Kind::None) << 1;
    QTest::newRow("delay") << QByteArray("read-delay true\nread-delay-duration 1000\n") << int(Source::Flatbed) << int(Mode::Grayscale) << int(Kind::None) << 1;
    QTest::newRow("padded-lines") << QByteArray("ppl-loss 7\n") << int(Source::Flatbed) << int(Mode::Color) << int(Kind::None) << 1;

    // The driver cancels its reader thread, which has just started: without PDFSaneScannerHelper::loadUnwinder about one
    // run of a hundred hangs in sane_exit (the lock of the dynamic loader). Repeat these rows after a change there.
    QTest::newRow("jam") << QByteArray("read-status-code SANE_STATUS_JAMMED\n") << int(Source::Feeder) << int(Mode::Grayscale) << int(Kind::PaperJam) << 0;
    QTest::newRow("cover") << QByteArray("read-status-code SANE_STATUS_COVER_OPEN\n") << int(Source::Flatbed) << int(Mode::Grayscale) << int(Kind::CoverOpen) << 0;
    QTest::newRow("io-error") << QByteArray("read-status-code SANE_STATUS_IO_ERROR\n") << int(Source::Flatbed) << int(Mode::Grayscale) << int(Kind::NotResponding) << 0;
}

void SaneScannerTest::virtualDevice()
{
    QFETCH(QByteArray, configuration);
    QFETCH(int, source);
    QFETCH(int, mode);
    QFETCH(int, kind);
    QFETCH(int, pageCount);

    const QByteArray libraryFolder = qgetenv("PDF4QT_TEST_SANE_LIBRARY_DIR");
    if (libraryFolder.isEmpty() || !QFile::exists(QFile::decodeName(libraryFolder) + "/sane/libsane-test.so.1"))
    {
        QSKIP("PDF4QT_TEST_SANE_LIBRARY_DIR does not name a folder with the library of SANE and its driver test");
    }

#ifdef __SANITIZE_ADDRESS__
    // The driver has a reader thread, whose cancel type is asynchronous. After an error it cancels the thread, which has
    // just started: often inside of malloc, so the lock of the allocator of ASan stays locked and the process hangs at
    // its end, and the buffer of the thread is lost. The errors themselves are tested over the library of the test.
    if (kind != int(Kind::None) && kind != int(Kind::FeederEmpty))
    {
        QSKIP("The driver test cancels its reader thread inside of the allocator of ASan");
    }

    // sane_exit unloads the driver with the only pointer to its copy of SANE_CONFIG_DIR, a leak for ASan: it stays loaded
    QLibrary driver(QFile::decodeName(libraryFolder) + "/sane/libsane-test.so.1");
    driver.setLoadHints(QLibrary::PreventUnloadHint);
    QVERIFY(driver.load());
#endif

    // Only the driver "test": the configuration of the system would look for scanners in the network. The library reads
    // the name of the folder once, so all rows have the same one.
    static QTemporaryDir folder;
    const auto write = [](const char* name, const QByteArray& content)
    {
        QFile file(folder.filePath(QString::fromLatin1(name)));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    };
    QVERIFY(write("dll.conf", "test\n"));

    // The options of the other rows have their defaults first: a driver, which stays loaded (ASan), keeps the old values
    const QByteArray defaults = "number_of_devices 1\ntest-picture \"Grid\"\nhand-scanner false\nthree-pass false\nthree-pass-order RGB\n"
                                "read-limit false\nread-delay false\nread-status-code Default\nppl-loss 0\n";
    QVERIFY(write("test.conf", defaults + configuration));
    qputenv("SANE_CONFIG_DIR", QFile::encodeName(folder.path()));
    qputenv("LD_LIBRARY_PATH", libraryFolder + "/sane");

    const std::shared_ptr<const pdf::PDFSaneFunctions> functions = pdf::PDFSaneFunctions::load(QFile::decodeName(libraryFolder) + '/' + pdf::PDFSaneFunctions::LIBRARY_NAME);
    QVERIFY(functions);
    pdf::PDFSaneScannerBackend backend(functions);
    backend.initializeThread(pdf::PDFScannerBackend::ThreadRole::Scan);
    const pdf::PDFScannerBackend::DeviceList list = backend.listDevices();
    QCOMPARE(list.devices.size(), size_t(1));
    QCOMPARE(list.devices.front().id, QString("test:0"));

    const pdf::PDFScannerBackend::CapabilitiesResult result = backend.getCapabilities(list.devices.front().id);
    QCOMPARE(result.error.kind, Kind::None);
    QVERIFY(getSources(result.capabilities) == std::vector<Source>({ Source::Flatbed, Source::Feeder }));
    const pdf::PDFScanSourceCapabilities& glass = result.capabilities.sources.front();
    QVERIFY(glass.modes == std::vector<Mode>({ Mode::Color, Mode::Grayscale, Mode::BlackAndWhite }));
    QVERIFY(glass.resolutions == std::vector<int>({ 75, 100, 150, 200, 300, 400, 600, 1200 }));
    QCOMPARE(glass.maximumSize, QSizeF(200.0, 200.0));

    // 80 x 60 mm at 100 dpi: 315 x 236 pixels; a hand scanner has always 110 mm
    pdf::PDFScanRequest request;
    request.deviceId = list.devices.front().id;
    request.settings.source = Source(source);
    request.settings.mode = Mode(mode);
    request.settings.resolution = 100;
    request.settings.area = QRectF(0.0, 0.0, 80.0, 60.0);
    TestPageReceiver receiver;
    const pdf::PDFScannerError error = backend.scan(request, &receiver);
    QCOMPARE(int(error.kind), kind);
    QCOMPARE(receiver.pages.size(), size_t(pageCount));
    backend.finalizeThread(pdf::PDFScannerBackend::ThreadRole::Scan);

    for (const TestPageReceiver::Page& page : receiver.pages)
    {
        const int width = configuration.contains("hand-scanner") ? 433 : 315;
        const int lostWidth = configuration.contains("ppl-loss") ? 7 : 0;
        QVERIFY(std::abs(page.size.width() - (width - lostWidth)) <= 1);
        QVERIFY(page.size.height() >= 235);
        QCOMPARE(page.data.size(), page.bytesPerLine * page.size.height());
        QCOMPARE(page.resolutionX, 100.0);
        QCOMPARE(page.channels, mode == int(Mode::Color) ? 3 : 1);
        QCOMPARE(page.bitsPerSample, mode == int(Mode::BlackAndWhite) ? 1 : 8);

        // The grid: squares of 10 mm, neighbors differ, black and white only
        const auto isBlack = [&page](double x, double y)
        {
            const qint64 row = qint64(y / 25.4 * 100.0) * page.bytesPerLine;
            const int column = int(x / 25.4 * 100.0);
            if (page.bitsPerSample == 1)
            {
                return ((uchar(page.data[row + column / 8]) >> (7 - column % 8)) & 1) == 1;
            }
            return uchar(page.data[row + column * page.channels]) < 128 && uchar(page.data[row + column * page.channels + page.channels - 1]) < 128;
        };
        QVERIFY(isBlack(5.0, 5.0) != isBlack(15.0, 5.0));
        QVERIFY(isBlack(5.0, 5.0) != isBlack(5.0, 15.0));
        QCOMPARE(isBlack(5.0, 5.0), isBlack(15.0, 15.0));
        QCOMPARE(isBlack(5.0, 5.0), isBlack(65.0, 45.0));
    }
}

QTEST_MAIN(SaneScannerTest)

#include "tst_sanescannertest.moc"
