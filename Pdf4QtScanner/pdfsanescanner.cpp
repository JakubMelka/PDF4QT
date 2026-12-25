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

#include "pdfsanescanner.h"
#include "pdfsanelibrary.h"
#include "pdfthreadannotations.h"

#include <QDeadlineTimer>
#include <QLibrary>
#include <QMutexLocker>
#include <QThread>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <type_traits>

#include <signal.h>

#ifdef __GLIBC__
#include <execinfo.h>
#endif

namespace pdf
{

/// An option of a device: a checked copy of its descriptor, which the driver may change by the next setting
struct PDFSaneOption
{
    int index = 0;
    QByteArray name;
    int type = SANE_TYPE_GROUP;         ///< SANE_Value_Type, or an unknown number
    int unit = SANE_UNIT_NONE;          ///< SANE_Unit, or an unknown number
    int size = 0;                       ///< Bytes of the value
    int capabilities = 0;
    std::optional<SANE_Range> range;
    std::vector<SANE_Word> words;       ///< Allowed values of a number, empty = the range, or no limit
    std::vector<QByteArray> strings;    ///< Allowed values of a text

    bool isActive() const { return SANE_OPTION_IS_ACTIVE(capabilities); }
    bool isSettable() const { return isActive() && SANE_OPTION_IS_SETTABLE(capabilities); }
    bool isReadable() const { return isActive() && (capabilities & SANE_CAP_SOFT_DETECT); }

    double toNumber(SANE_Word word) const { return type == SANE_TYPE_FIXED ? SANE_UNFIX(word) : double(word); }

    /// The value, which the driver allows and which is the nearest one
    SANE_Word toWord(double number) const;

    /// The smallest and the largest allowed number, nothing when the driver does not limit it
    std::optional<std::pair<double, double>> getLimits() const;
};

SANE_Word PDFSaneOption::toWord(double number) const
{
    const double scaled = type == SANE_TYPE_FIXED ? number * double(1 << SANE_FIXED_SCALE_SHIFT) : number;
    qint64 word = std::llround(std::clamp(scaled, double(std::numeric_limits<SANE_Word>::min()), double(std::numeric_limits<SANE_Word>::max())));
    if (!words.empty())
    {
        SANE_Word nearest = words.front();
        for (const SANE_Word allowed : words)
        {
            if (std::abs(allowed - word) < std::abs(nearest - word))
            {
                nearest = allowed;
            }
        }
        return nearest;
    }
    if (range)
    {
        const qint64 minimum = range->min;
        const qint64 maximum = range->max;
        word = std::clamp(word, minimum, maximum);
        if (range->quant > 0)
        {
            const qint64 step = range->quant;
            word = minimum + (word - minimum + step / 2) / step * step;
            word = word > maximum ? word - step : word;
        }
    }
    return SANE_Word(word);
}

std::optional<std::pair<double, double>> PDFSaneOption::getLimits() const
{
    if (!words.empty())
    {
        const auto [minimum, maximum] = std::minmax_element(words.cbegin(), words.cend());
        return std::make_pair(toNumber(*minimum), toNumber(*maximum));
    }
    if (range)
    {
        return std::make_pair(toNumber(range->min), toNumber(range->max));
    }
    return std::nullopt;
}

/// A device opened by one call of the backend and closed at its end, and its options (the scan thread)
class PDFSaneDevice
{
public:
    explicit PDFSaneDevice(const PDFSaneFunctions& functions) : m_functions(functions) { }
    ~PDFSaneDevice();

    PDFSaneDevice(const PDFSaneDevice&) = delete;
    PDFSaneDevice& operator=(const PDFSaneDevice&) = delete;

    PDFScannerError open(const QByteArray& name);

    const PDFSaneFunctions& getFunctions() const { return m_functions; }
    SANE_Handle getHandle() const { return m_handle; }

    /// The option of the name, whose value is of the type and of one of the units; an active one goes first
    std::optional<PDFSaneOption> findNumber(const char* name, std::initializer_list<int> units) const;
    std::optional<PDFSaneOption> findBool(const char* name) const;
    std::optional<PDFSaneOption> findString(const char* name) const;

    std::optional<double> getNumber(const PDFSaneOption& option) const;
    std::optional<bool> getBool(const PDFSaneOption& option) const;
    std::optional<QByteArray> getString(const PDFSaneOption& option) const;

    /// Sets the value; the options may be other ones after it. What the driver has made of the value is read again by
    /// the caller. A refused value is no error of the device, a device which cannot be reached is (getError).
    void setNumber(const PDFSaneOption& option, double value);
    void setBool(const PDFSaneOption& option, bool value);
    void setString(const PDFSaneOption& option, const QByteArray& value);

    /// The device was lost while its options were set
    const PDFScannerError& getError() const { return m_error; }

    std::optional<SANE_Parameters> getParameters() const;

private:
    static constexpr int MAXIMUM_OPTION_COUNT = 10000;
    static constexpr int MAXIMUM_VALUE_COUNT = 10000;
    static constexpr int MAXIMUM_STRING_SIZE = 65536;

    void loadOptions();
    void setValue(const PDFSaneOption& option, void* value);
    std::optional<SANE_Word> getWord(const PDFSaneOption& option) const;

    const PDFSaneFunctions& m_functions;
    SANE_Handle m_handle = nullptr;
    bool m_isOpen = false;
    std::vector<PDFSaneOption> m_options;
    PDFScannerError m_error;
};

/// A source of a device: how the driver is asked for it
struct PDFSaneSource
{
    PDFScanSource source = PDFScanSource::Flatbed;
    QByteArray value;           ///< Value of the option "source", empty = the device has one source
    bool isSwitched = false;    ///< Both sides are an option of the feeder, no value of the option "source"

    bool isFeeder() const { return source == PDFScanSource::Feeder || source == PDFScanSource::FeederBothSides; }
};

/// A mode of a device
struct PDFSaneMode
{
    QByteArray value;           ///< Value of the option "mode", empty = the device has one mode
    bool isOneBit = false;      ///< The mode is black and white by the option "depth"
};

/// The meaning of the options of the drivers
class PDFSaneScannerHelper
{
public:
    PDFSaneScannerHelper() = delete;

    enum class Stage
    {
        Search,
        Open,
        Work
    };

    /// The number in an enumerated field, which a driver has filled. It may be one, which the type does not have (the
    /// formats of the infrared or JPEG frames of some drivers): to read it as the type is an undefined behavior.
    template<typename T>
    static int getNumber(const T& field)
    {
        static_assert(std::is_enum_v<T> && sizeof(T) == sizeof(int));
        int number = 0;
        std::memcpy(&number, &field, sizeof(number));
        return number;
    }

    /// Many drivers read in a thread of their own and end it by pthread_cancel, wherever it stands. The first cancel or
    /// end of a thread makes glibc load its unwinder under the lock of the dynamic loader: a thread canceled in there
    /// leaves the lock locked, and the next dlopen or dlclose of the application (sane_exit too) never returns. So the
    /// unwinder is loaded before the first call of a driver.
    static void loadUnwinder();

    static PDFScannerError getError(int status, Stage stage);

    /// A text of a driver: UTF-8, or ISO Latin 1 as the standard says
    static QString getText(const char* text);

    static PDFScannerDevice createDevice(const SANE_Device& device);

    /// A camera is listed too, it is no scanner
    static bool isCamera(const SANE_Device& device);

    /// The device takes sheets only and has no option to say so
    static bool isSheetFed(const SANE_Device& device);

    /// The source, which a value of the option "source" means; nothing for a source, which Scan to PDF does not use
    static std::optional<PDFScanSource> getSourceKind(const QByteArray& value);

    /// How good a value of the option "mode" is for the mode: 0 = the best one, -1 = it is another mode
    static int getModeRank(const QByteArray& value, PDFScanMode mode);

    /// The sources of the device; \p isFeederExpected = what a device without a choice of the source is
    static std::vector<PDFSaneSource> getSources(const PDFSaneDevice& device, bool isFeederExpected);
    static PDFScannerError selectSource(PDFSaneDevice& device, const PDFSaneSource& source);
    static bool hasBothSidesSwitch(const PDFSaneDevice& device);

    static std::optional<PDFSaneMode> findMode(const PDFSaneDevice& device, PDFScanMode mode);
    static void selectMode(PDFSaneDevice& device, PDFScanMode mode);

    static std::vector<int> getResolutions(const PDFSaneDevice& device);
    static void selectResolution(PDFSaneDevice& device, int resolution);

    /// The resolution set in the device, 0 = the driver does not tell it
    static QPointF getResolution(const PDFSaneDevice& device);

    /// The area, which the selected source can scan, in millimeters; an empty one, when the driver does not tell it
    static QRectF getWholeArea(const PDFSaneDevice& device);
    static QSizeF getMinimumSize(const PDFSaneDevice& device);

    /// Sets the area in millimeters from the corner of the source, an empty one = everything
    static void selectArea(PDFSaneDevice& device, const QRectF& area, bool isFeeder);

    static PDFScanSourceCapabilities getCapabilities(PDFSaneDevice& device, const PDFSaneSource& source);

    /// Two codes of newer drivers, which the header mentions but does not define
    static constexpr int STATUS_WARMING_UP = 12;
    static constexpr int STATUS_LOCKED = 13;

    static constexpr const char* OPTION_SOURCE = "source";
    static constexpr const char* OPTION_MODE = "mode";
    static constexpr const char* OPTION_DEPTH = "depth";
    static constexpr const char* OPTION_PREVIEW = "preview";
    static constexpr const char* OPTION_CROP = "swcrop";

private:
    static bool containsAny(const QByteArray& text, std::initializer_list<const char*> words);
    static bool selectBothSides(PDFSaneDevice& device, bool isBothSides);
    static std::optional<PDFSaneOption> findLength(const PDFSaneDevice& device, const char* name);

    /// Millimeters of one unit of the option (a length in millimeters or pixels)
    static double getUnitSize(const PDFSaneDevice& device, const PDFSaneOption& option, bool isVertical);
    static void setLength(PDFSaneDevice& device, const char* name, double millimeters, bool isVertical);

    static constexpr double MILLIMETERS_PER_INCH = 25.4;

    /// Resolutions offered of a range, or of a list too long for a menu
    static constexpr std::array<int, 9> USUAL_RESOLUTIONS = { 75, 100, 150, 200, 300, 400, 600, 1200, 2400 };
    static constexpr size_t MAXIMUM_RESOLUTION_COUNT = 24;
    static constexpr int MAXIMUM_RESOLUTION = 4800;
};

/// Reads the pages of a scan
class PDFSanePageReader
{
public:
    explicit PDFSanePageReader(PDFSaneDevice& device, PDFScannedPageReceiver* receiver, bool isFeeder);

    /// Reads the next page of the device into the empty page. None = the page is whole, or the scan is stopped.
    PDFScannerError readPage(PDFScannedRawPage& page);

private:
    static constexpr int MAXIMUM_FRAME_COUNT = 8;
    static constexpr int BUFFER_SIZE = 65536;
    static constexpr qint64 MAXIMUM_LINE_SIZE = 4 * 1024 * 1024;

    enum class Target
    {
        Page,       ///< The frame is the whole picture
        Plane,      ///< One color of the picture
        Nothing     ///< A frame, which Scan to PDF does not use (infrared after the colors)
    };

    /// Checks the parameters of a frame. \returns the reason, why it cannot be read
    static PDFScannerError checkFrame(const SANE_Parameters& parameters);

    /// Starts the next frame; a driver, whose lamp warms up, is asked again on the open device
    SANE_Status startFrame() const;

    PDFScannerError readFrame(PDFScannedRawPage& page, const SANE_Parameters& parameters, Target target, int channel);
    bool storeRow(PDFScannedRawPage& page, int row, Target target, int channel);

    /// A frame with less rows than the driver has told is whole
    bool isFrameWhole(int rowCount, int expectedRowCount) const;

    static PDFScannerError createInvalidPage(const char* reason);

    PDFSaneDevice& m_device;
    PDFScannedPageReceiver* m_receiver;
    const bool m_isFeeder;

    std::vector<char> m_buffer;
    std::vector<char> m_row;            ///< A row as the driver sends it
    std::vector<char> m_pageRow;        ///< A row of the page from more planes
    int m_planeCount = 0;               ///< Planes read into the page
};

// ------------------------------------------------------------------ PDFSaneFunctions

std::shared_ptr<const PDFSaneFunctions> PDFSaneFunctions::load(const QString& libraryName)
{
    QLibrary library(libraryName);
    library.setLoadHints(QLibrary::PreventUnloadHint);
    if (!library.load())
    {
        return nullptr;
    }

    std::shared_ptr<PDFSaneFunctions> functions = std::make_shared<PDFSaneFunctions>();
    functions->init = reinterpret_cast<decltype(init)>(library.resolve("sane_init"));
    functions->exit = reinterpret_cast<decltype(exit)>(library.resolve("sane_exit"));
    functions->getDevices = reinterpret_cast<decltype(getDevices)>(library.resolve("sane_get_devices"));
    functions->open = reinterpret_cast<decltype(open)>(library.resolve("sane_open"));
    functions->close = reinterpret_cast<decltype(close)>(library.resolve("sane_close"));
    functions->getOptionDescriptor = reinterpret_cast<decltype(getOptionDescriptor)>(library.resolve("sane_get_option_descriptor"));
    functions->controlOption = reinterpret_cast<decltype(controlOption)>(library.resolve("sane_control_option"));
    functions->getParameters = reinterpret_cast<decltype(getParameters)>(library.resolve("sane_get_parameters"));
    functions->start = reinterpret_cast<decltype(start)>(library.resolve("sane_start"));
    functions->read = reinterpret_cast<decltype(read)>(library.resolve("sane_read"));
    functions->cancel = reinterpret_cast<decltype(cancel)>(library.resolve("sane_cancel"));

    const bool isComplete = functions->init && functions->exit && functions->getDevices && functions->open && functions->close &&
                            functions->getOptionDescriptor && functions->controlOption && functions->getParameters && functions->start &&
                            functions->read && functions->cancel;
    return isComplete ? functions : nullptr;
}

// ------------------------------------------------------------------ PDFSaneDevice

PDFSaneDevice::~PDFSaneDevice()
{
    if (m_isOpen)
    {
        m_functions.close(m_handle);
    }
}

PDFScannerError PDFSaneDevice::open(const QByteArray& name)
{
    const SANE_Status status = m_functions.open(name.constData(), &m_handle);
    if (status != SANE_STATUS_GOOD)
    {
        return PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Open);
    }
    m_isOpen = true;
    loadOptions();
    return PDFScannerError();
}

void PDFSaneDevice::loadOptions()
{
    m_options.clear();

    // The option 0 is the number of the options
    SANE_Int count = 0;
    if (!m_functions.getOptionDescriptor(m_handle, 0) || m_functions.controlOption(m_handle, 0, SANE_ACTION_GET_VALUE, &count, nullptr) != SANE_STATUS_GOOD)
    {
        return;
    }
    count = std::min(count, MAXIMUM_OPTION_COUNT);
    for (SANE_Int index = 1; index < count; ++index)
    {
        const SANE_Option_Descriptor* descriptor = m_functions.getOptionDescriptor(m_handle, index);
        if (!descriptor || !descriptor->name)
        {
            continue;
        }

        PDFSaneOption option;
        option.index = index;
        option.name = QByteArray(descriptor->name, qsizetype(qstrnlen(descriptor->name, MAXIMUM_STRING_SIZE)));
        option.type = PDFSaneScannerHelper::getNumber(descriptor->type);
        option.unit = PDFSaneScannerHelper::getNumber(descriptor->unit);
        option.size = descriptor->size;
        option.capabilities = descriptor->cap;

        // Vectors of numbers (the tables of gamma), buttons and groups are not used
        const bool isNumber = option.type == SANE_TYPE_INT || option.type == SANE_TYPE_FIXED;
        const bool isWord = isNumber || option.type == SANE_TYPE_BOOL;
        const bool isString = option.type == SANE_TYPE_STRING;
        if ((isWord && option.size != int(sizeof(SANE_Word))) || (isString && (option.size <= 0 || option.size > MAXIMUM_STRING_SIZE)) || (!isWord && !isString))
        {
            continue;
        }

        const int constraintType = PDFSaneScannerHelper::getNumber(descriptor->constraint_type);
        if (isNumber && constraintType == SANE_CONSTRAINT_RANGE && descriptor->constraint.range && descriptor->constraint.range->min <= descriptor->constraint.range->max)
        {
            option.range = *descriptor->constraint.range;
        }
        else if (isNumber && constraintType == SANE_CONSTRAINT_WORD_LIST && descriptor->constraint.word_list)
        {
            const SANE_Word* words = descriptor->constraint.word_list;
            option.words.assign(words + 1, words + 1 + std::clamp(words[0], 0, MAXIMUM_VALUE_COUNT));
        }
        else if (isString && constraintType == SANE_CONSTRAINT_STRING_LIST && descriptor->constraint.string_list)
        {
            const SANE_String_Const* strings = descriptor->constraint.string_list;
            for (int i = 0; i < MAXIMUM_VALUE_COUNT && strings[i]; ++i)
            {
                option.strings.push_back(QByteArray(strings[i], qsizetype(qstrnlen(strings[i], MAXIMUM_STRING_SIZE))));
            }
        }
        m_options.push_back(std::move(option));
    }
}

std::optional<PDFSaneOption> PDFSaneDevice::findNumber(const char* name, std::initializer_list<int> units) const
{
    std::optional<PDFSaneOption> result;
    for (const PDFSaneOption& option : m_options)
    {
        const bool isNumber = option.type == SANE_TYPE_INT || option.type == SANE_TYPE_FIXED;
        if (isNumber && option.name == name && std::find(units.begin(), units.end(), option.unit) != units.end() && (!result || (!result->isActive() && option.isActive())))
        {
            result = option;
        }
    }
    return result;
}

std::optional<PDFSaneOption> PDFSaneDevice::findBool(const char* name) const
{
    auto it = std::find_if(m_options.cbegin(), m_options.cend(), [name](const PDFSaneOption& option) { return option.type == SANE_TYPE_BOOL && option.name == name; });
    return it != m_options.cend() ? std::make_optional(*it) : std::nullopt;
}

std::optional<PDFSaneOption> PDFSaneDevice::findString(const char* name) const
{
    auto it = std::find_if(m_options.cbegin(), m_options.cend(), [name](const PDFSaneOption& option) { return option.type == SANE_TYPE_STRING && option.name == name; });
    return it != m_options.cend() ? std::make_optional(*it) : std::nullopt;
}

std::optional<SANE_Word> PDFSaneDevice::getWord(const PDFSaneOption& option) const
{
    SANE_Word word = 0;
    if (!option.isReadable() || m_functions.controlOption(m_handle, option.index, SANE_ACTION_GET_VALUE, &word, nullptr) != SANE_STATUS_GOOD)
    {
        return std::nullopt;
    }
    return word;
}

std::optional<double> PDFSaneDevice::getNumber(const PDFSaneOption& option) const
{
    const std::optional<SANE_Word> word = getWord(option);
    return word ? std::make_optional(option.toNumber(*word)) : std::nullopt;
}

std::optional<bool> PDFSaneDevice::getBool(const PDFSaneOption& option) const
{
    const std::optional<SANE_Word> word = getWord(option);
    return word ? std::make_optional(*word != SANE_FALSE) : std::nullopt;
}

std::optional<QByteArray> PDFSaneDevice::getString(const PDFSaneOption& option) const
{
    // One byte more: the driver may forget the end of the text
    std::vector<char> buffer(size_t(option.size) + 1, '\0');
    if (!option.isReadable() || m_functions.controlOption(m_handle, option.index, SANE_ACTION_GET_VALUE, buffer.data(), nullptr) != SANE_STATUS_GOOD)
    {
        return std::nullopt;
    }
    buffer.back() = '\0';
    return QByteArray(buffer.data());
}

void PDFSaneDevice::setValue(const PDFSaneOption& option, void* value)
{
    if (!option.isSettable() || m_error.isError())
    {
        return;
    }

    SANE_Int info = 0;
    const SANE_Status status = m_functions.controlOption(m_handle, option.index, SANE_ACTION_SET_VALUE, value, &info);
    switch (int(status))
    {
        case SANE_STATUS_DEVICE_BUSY:
        case SANE_STATUS_IO_ERROR:
        case SANE_STATUS_ACCESS_DENIED:
        case PDFSaneScannerHelper::STATUS_WARMING_UP:
            m_error = PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Work);
            return;

        default:
            break;
    }
    if (info & SANE_INFO_RELOAD_OPTIONS)
    {
        loadOptions();
    }
}

void PDFSaneDevice::setNumber(const PDFSaneOption& option, double value)
{
    SANE_Word word = option.toWord(value);
    setValue(option, &word);
}

void PDFSaneDevice::setBool(const PDFSaneOption& option, bool value)
{
    SANE_Word word = value ? SANE_TRUE : SANE_FALSE;
    setValue(option, &word);
}

void PDFSaneDevice::setString(const PDFSaneOption& option, const QByteArray& value)
{
    // The driver writes the value, which it has set, into the same memory
    std::vector<char> buffer(size_t(std::max(option.size, int(value.size()) + 1)), '\0');
    std::copy(value.cbegin(), value.cend(), buffer.begin());
    setValue(option, buffer.data());
}

std::optional<SANE_Parameters> PDFSaneDevice::getParameters() const
{
    SANE_Parameters parameters = { };
    return m_functions.getParameters(m_handle, &parameters) == SANE_STATUS_GOOD ? std::make_optional(parameters) : std::nullopt;
}

// ------------------------------------------------------------------ PDFSaneScannerHelper

void PDFSaneScannerHelper::loadUnwinder()
{
#ifdef __GLIBC__
    // The documented way to load it: the first call of backtrace does it, the next ones find it loaded
    std::array<void*, 1> frames = { };
    backtrace(frames.data(), int(frames.size()));
#endif
}

PDFScannerError PDFSaneScannerHelper::getError(int status, Stage stage)
{
    PDFScannerError::Kind kind = PDFScannerError::Kind::Failed;
    switch (status)
    {
        case SANE_STATUS_GOOD:
            return PDFScannerError();

        case SANE_STATUS_DEVICE_BUSY:
            kind = PDFScannerError::Kind::Busy;
            break;

        case STATUS_WARMING_UP:
            kind = PDFScannerError::Kind::WarmingUp;
            break;

        case SANE_STATUS_INVAL:
            // The standard: "invalid" is also a device, which does not exist
            kind = stage == Stage::Open ? PDFScannerError::Kind::DeviceNotFound : PDFScannerError::Kind::Failed;
            break;

        case SANE_STATUS_IO_ERROR:
            kind = stage == Stage::Open ? PDFScannerError::Kind::DeviceNotFound : PDFScannerError::Kind::NotResponding;
            break;

        case SANE_STATUS_JAMMED:
            kind = PDFScannerError::Kind::PaperJam;
            break;

        case SANE_STATUS_NO_DOCS:
            kind = PDFScannerError::Kind::FeederEmpty;
            break;

        case SANE_STATUS_COVER_OPEN:
            kind = PDFScannerError::Kind::CoverOpen;
            break;

        case SANE_STATUS_ACCESS_DENIED:
            kind = PDFScannerError::Kind::AccessDenied;
            break;

        case SANE_STATUS_UNSUPPORTED:
        case SANE_STATUS_CANCELLED:
        case SANE_STATUS_EOF:
        case SANE_STATUS_NO_MEM:
        case STATUS_LOCKED:
        default:
            break;
    }
    return PDFScannerError(kind, QStringLiteral("SANE status %1").arg(status));
}

QString PDFSaneScannerHelper::getText(const char* text)
{
    constexpr size_t MAXIMUM_SIZE = 4096;
    if (!text)
    {
        return QString();
    }
    const QByteArrayView bytes(text, qsizetype(qstrnlen(text, MAXIMUM_SIZE)));
    return bytes.isValidUtf8() ? QString::fromUtf8(bytes) : QString::fromLatin1(bytes);
}

PDFScannerDevice PDFSaneScannerHelper::createDevice(const SANE_Device& device)
{
    PDFScannerDevice result;
    result.id = getText(device.name);
    result.manufacturer = PDFScannerDevice::cleanText(getText(device.vendor));
    result.model = PDFScannerDevice::cleanText(getText(device.model).replace(QLatin1Char('_'), QLatin1Char(' ')));

    // No manufacturers: the protocols of the network, which one driver gives here, and the word of the standard for "none"
    for (const char* word : { "Noname", "Unknown", "eSCL", "WSD" })
    {
        if (result.manufacturer.compare(QLatin1StringView(word), Qt::CaseInsensitive) == 0)
        {
            result.manufacturer.clear();
        }
    }

    const bool isRepeated = result.model.startsWith(result.manufacturer, Qt::CaseInsensitive);
    result.name = isRepeated ? result.model : QStringLiteral("%1 %2").arg(result.manufacturer, result.model).trimmed();
    if (result.name.isEmpty())
    {
        result.name = PDFScannerDevice::cleanText(result.id);
    }
    return result;
}

bool PDFSaneScannerHelper::isCamera(const SANE_Device& device)
{
    // "v4l:/dev/video0", or "net:host:v4l:/dev/video0" through the network
    const QByteArray name = ':' + QByteArray(device.name).toLower();
    return QByteArray(device.type).toLower().contains("camera") || name.contains(":v4l:");
}

bool PDFSaneScannerHelper::isSheetFed(const SANE_Device& device)
{
    const QByteArray type = QByteArray(device.type).toLower();
    return type.contains("sheet") || type.contains("feed");
}

bool PDFSaneScannerHelper::containsAny(const QByteArray& text, std::initializer_list<const char*> words)
{
    return std::any_of(words.begin(), words.end(), [&text](const char* word) { return text.contains(word); });
}

std::optional<PDFScanSource> PDFSaneScannerHelper::getSourceKind(const QByteArray& value)
{
    const QByteArray text = value.toLower();

    // Films and slides, cards and business cards
    if (containsAny(text, { "transparen", "film", "slide", "negative", "positive", "tpu", "tma", "infrared", "card" }))
    {
        return std::nullopt;
    }

    const bool isBothSides = containsAny(text, { "duplex", "both sides", "two-sided", "double-sided", "2-sided" });
    if (isBothSides || containsAny(text, { "adf", "feeder" }))
    {
        // The user would have to turn the sheets, and the back sides alone are no document
        if (containsAny(text, { "manual" }) || (!isBothSides && containsAny(text, { "back", "rear" })))
        {
            return std::nullopt;
        }
        return isBothSides ? PDFScanSource::FeederBothSides : PDFScanSource::Feeder;
    }

    if (containsAny(text, { "flatbed", "flat bed", "platen", "glass", "document table" }) || text == "fb" || text == "normal" || text == "reflective")
    {
        return PDFScanSource::Flatbed;
    }

    // "Auto" too: SANE does not tell where a page has come from, so a scan of the glass would have no end
    return std::nullopt;
}

int PDFSaneScannerHelper::getModeRank(const QByteArray& value, PDFScanMode mode)
{
    const QByteArray text = value.toLower();
    const bool isColor = containsAny(text, { "color", "colour", "rgb" });
    const bool isGray = containsAny(text, { "gray", "grey" });
    const bool isBlackAndWhite = containsAny(text, { "lineart", "line art", "binary", "monochrome", "black & white", "black and white", "black/white", "b&w" }) || text == "bw" || text == "mono";
    if (containsAny(text, { "halftone", "diffusion", "dither", "infrared" }))
    {
        return -1;
    }

    // More bits than the page of a PDF gets only take time, a fast mode is less exact
    const int rank = (containsAny(text, { "16", "48" }) ? 2 : 0) + (text.contains("fast") ? 1 : 0);
    switch (mode)
    {
        case PDFScanMode::Color:
            return isColor && !isGray && !isBlackAndWhite ? rank : -1;
        case PDFScanMode::Grayscale:
            return isGray && !isColor && !isBlackAndWhite ? rank : -1;
        case PDFScanMode::BlackAndWhite:
            return isBlackAndWhite && !isColor && !isGray ? rank : -1;
    }
    return -1;
}

std::vector<PDFSaneSource> PDFSaneScannerHelper::getSources(const PDFSaneDevice& device, bool isFeederExpected)
{
    std::vector<PDFSaneSource> sources;
    if (const std::optional<PDFSaneOption> option = device.findString(OPTION_SOURCE); option && option->isActive())
    {
        for (const PDFScanSource source : { PDFScanSource::Flatbed, PDFScanSource::Feeder, PDFScanSource::FeederBothSides })
        {
            auto it = std::find_if(option->strings.cbegin(), option->strings.cend(), [source](const QByteArray& value) { return getSourceKind(value) == source; });
            if (it != option->strings.cend())
            {
                sources.push_back(PDFSaneSource{ source, *it, false });
            }
        }
    }
    if (sources.empty())
    {
        sources.push_back(PDFSaneSource{ isFeederExpected ? PDFScanSource::Feeder : PDFScanSource::Flatbed, QByteArray(), false });
    }
    return sources;
}

bool PDFSaneScannerHelper::hasBothSidesSwitch(const PDFSaneDevice& device)
{
    if (const std::optional<PDFSaneOption> option = device.findBool("duplex"); option && option->isSettable())
    {
        return true;
    }
    const std::optional<PDFSaneOption> option = device.findString("adf-mode");
    return option && option->isSettable() && std::any_of(option->strings.cbegin(), option->strings.cend(), [](const QByteArray& value) { return value.toLower().contains("duplex"); });
}

bool PDFSaneScannerHelper::selectBothSides(PDFSaneDevice& device, bool isBothSides)
{
    if (const std::optional<PDFSaneOption> option = device.findBool("duplex"); option && option->isSettable())
    {
        device.setBool(*option, isBothSides);
        return device.getBool(*option).value_or(isBothSides) == isBothSides;
    }
    if (const std::optional<PDFSaneOption> option = device.findString("adf-mode"); option && option->isSettable())
    {
        for (const QByteArray& value : option->strings)
        {
            if (value.toLower().contains("duplex") == isBothSides)
            {
                device.setString(*option, value);
                return device.getString(*option).value_or(value) == value;
            }
        }
    }
    return !isBothSides;
}

PDFScannerError PDFSaneScannerHelper::selectSource(PDFSaneDevice& device, const PDFSaneSource& source)
{
    // The other settings may differ from what was asked, a wrong source would scan another paper
    const PDFScannerError wrongSource(PDFScannerError::Kind::Failed, QStringLiteral("the source cannot be selected"));
    if (!source.value.isEmpty())
    {
        const std::optional<PDFSaneOption> option = device.findString(OPTION_SOURCE);
        if (!option)
        {
            return wrongSource;
        }
        device.setString(*option, source.value);
        if (!device.getError().isError() && device.getString(*option).value_or(source.value) != source.value)
        {
            return wrongSource;
        }
    }
    if ((source.source == PDFScanSource::Feeder || source.isSwitched) && !selectBothSides(device, source.isSwitched) && !device.getError().isError())
    {
        return wrongSource;
    }

    // A driver, which goes from the empty feeder to the glass, promises "no documents" by this option
    if (const std::optional<PDFSaneOption> option = device.findBool("batch-scan"); option && source.isFeeder())
    {
        device.setBool(*option, true);
    }
    return device.getError();
}

std::optional<PDFSaneMode> PDFSaneScannerHelper::findMode(const PDFSaneDevice& device, PDFScanMode mode)
{
    const std::optional<PDFSaneOption> option = device.findString(OPTION_MODE);
    bool isKnown = false;
    if (option && option->isActive())
    {
        const QByteArray* best = nullptr;
        const QByteArray* gray = nullptr;
        int bestRank = 0;
        for (const QByteArray& value : option->strings)
        {
            const int rank = getModeRank(value, mode);
            if (rank >= 0 && (!best || rank < bestRank))
            {
                best = &value;
                bestRank = rank;
            }
            gray = !gray && getModeRank(value, PDFScanMode::Grayscale) == 0 ? &value : gray;
            isKnown = isKnown || getModeRank(value, PDFScanMode::Color) >= 0 || getModeRank(value, PDFScanMode::Grayscale) >= 0 || getModeRank(value, PDFScanMode::BlackAndWhite) >= 0;
        }
        if (best)
        {
            return PDFSaneMode{ *best, false };
        }

        // Black and white as gray of one bit
        const std::optional<PDFSaneOption> depth = device.findNumber(OPTION_DEPTH, { SANE_UNIT_BIT, SANE_UNIT_NONE });
        if (mode == PDFScanMode::BlackAndWhite && gray && depth && std::find(depth->words.cbegin(), depth->words.cend(), depth->type == SANE_TYPE_FIXED ? SANE_FIX(1) : 1) != depth->words.cend())
        {
            return PDFSaneMode{ *gray, true };
        }
    }
    if (isKnown)
    {
        return std::nullopt;
    }

    // One mode without a name: what the next picture would be
    const std::optional<SANE_Parameters> parameters = device.getParameters();
    if (!parameters)
    {
        return std::nullopt;
    }
    PDFScanMode current = PDFScanMode::Color;
    if (getNumber(parameters->format) == SANE_FRAME_GRAY)
    {
        current = parameters->depth == 1 ? PDFScanMode::BlackAndWhite : PDFScanMode::Grayscale;
    }
    return current == mode ? std::make_optional(PDFSaneMode()) : std::nullopt;
}

void PDFSaneScannerHelper::selectMode(PDFSaneDevice& device, PDFScanMode mode)
{
    // A scanner without black and white gives gray, the page is made black and white when it is coded; the color of a
    // scanner without gray too
    std::optional<PDFSaneMode> found = findMode(device, mode);
    for (const PDFScanMode nearest : { PDFScanMode::Grayscale, PDFScanMode::Color, PDFScanMode::BlackAndWhite })
    {
        found = found ? found : findMode(device, nearest);
    }
    if (!found || found->value.isEmpty())
    {
        return;
    }

    if (const std::optional<PDFSaneOption> option = device.findString(OPTION_MODE))
    {
        device.setString(*option, found->value);
    }
    if (const std::optional<PDFSaneOption> depth = device.findNumber(OPTION_DEPTH, { SANE_UNIT_BIT, SANE_UNIT_NONE }))
    {
        if (found->isOneBit)
        {
            device.setNumber(*depth, 1);
        }
        else if (getModeRank(found->value, PDFScanMode::BlackAndWhite) < 0)
        {
            // 8 bits, or more when the scanner has no 8
            const bool isEnough = depth->toNumber(depth->toWord(8)) >= 8;
            device.setNumber(*depth, isEnough ? 8 : 16);
        }
    }
}

std::vector<int> PDFSaneScannerHelper::getResolutions(const PDFSaneDevice& device)
{
    std::optional<PDFSaneOption> option = device.findNumber("resolution", { SANE_UNIT_DPI, SANE_UNIT_NONE });
    option = option && option->isActive() ? option : device.findNumber("x-resolution", { SANE_UNIT_DPI, SANE_UNIT_NONE });
    if (!option)
    {
        return { };
    }

    std::vector<int> resolutions;
    if (!option->isSettable())
    {
        const int resolution = qRound(device.getNumber(*option).value_or(0.0));
        return resolution > 0 && resolution <= MAXIMUM_RESOLUTION ? std::vector<int>{ resolution } : resolutions;
    }

    for (const SANE_Word word : option->words)
    {
        const double resolution = option->toNumber(word);
        if (resolution >= 1.0 && resolution <= MAXIMUM_RESOLUTION)
        {
            resolutions.push_back(qRound(resolution));
        }
    }
    std::sort(resolutions.begin(), resolutions.end());
    resolutions.erase(std::unique(resolutions.begin(), resolutions.end()), resolutions.end());
    if (!resolutions.empty() && resolutions.size() <= MAXIMUM_RESOLUTION_COUNT)
    {
        return resolutions;
    }

    resolutions.clear();
    for (const int resolution : USUAL_RESOLUTIONS)
    {
        if (std::abs(option->toNumber(option->toWord(resolution)) - resolution) < 1.0)
        {
            resolutions.push_back(resolution);
        }
    }
    if (resolutions.empty())
    {
        const double nearest = option->toNumber(option->toWord(300));
        if (nearest >= 1.0 && nearest <= MAXIMUM_RESOLUTION)
        {
            resolutions.push_back(qRound(nearest));
        }
    }
    return resolutions;
}

void PDFSaneScannerHelper::selectResolution(PDFSaneDevice& device, int resolution)
{
    for (const char* name : { "resolution", "x-resolution", "y-resolution" })
    {
        if (const std::optional<PDFSaneOption> option = device.findNumber(name, { SANE_UNIT_DPI, SANE_UNIT_NONE }))
        {
            device.setNumber(*option, resolution);
        }
    }
}

QPointF PDFSaneScannerHelper::getResolution(const PDFSaneDevice& device)
{
    std::array<double, 3> values = { };
    const std::array<const char*, 3> names = { "x-resolution", "y-resolution", "resolution" };
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::optional<PDFSaneOption> option = device.findNumber(names[i], { SANE_UNIT_DPI, SANE_UNIT_NONE });
        values[i] = option ? device.getNumber(*option).value_or(0.0) : 0.0;
    }

    // One option is for both directions; some drivers have it for x beside "y-resolution"
    const double x = values[0] > 0.0 ? values[0] : values[2];
    return QPointF(x, values[1] > 0.0 ? values[1] : x);
}

std::optional<PDFSaneOption> PDFSaneScannerHelper::findLength(const PDFSaneDevice& device, const char* name)
{
    std::optional<PDFSaneOption> option = device.findNumber(name, { SANE_UNIT_MM, SANE_UNIT_PIXEL });
    return option && option->isActive() ? option : std::nullopt;
}

double PDFSaneScannerHelper::getUnitSize(const PDFSaneDevice& device, const PDFSaneOption& option, bool isVertical)
{
    if (option.unit != SANE_UNIT_PIXEL)
    {
        return 1.0;
    }
    const QPointF resolution = getResolution(device);
    const double dotsPerInch = isVertical ? resolution.y() : resolution.x();
    return dotsPerInch > 0.0 ? MILLIMETERS_PER_INCH / dotsPerInch : 0.0;
}

void PDFSaneScannerHelper::setLength(PDFSaneDevice& device, const char* name, double millimeters, bool isVertical)
{
    if (const std::optional<PDFSaneOption> option = findLength(device, name))
    {
        const double unitSize = getUnitSize(device, *option, isVertical);
        if (unitSize > 0.0)
        {
            device.setNumber(*option, millimeters / unitSize);
        }
    }
}

QRectF PDFSaneScannerHelper::getWholeArea(const PDFSaneDevice& device)
{
    std::array<double, 4> sides = { };
    const std::array<const char*, 4> names = { "tl-x", "tl-y", "br-x", "br-y" };
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::optional<PDFSaneOption> option = findLength(device, names[i]);
        const std::optional<std::pair<double, double>> limits = option ? option->getLimits() : std::nullopt;
        if (limits)
        {
            const double unitSize = getUnitSize(device, *option, i % 2 == 1);
            sides[i] = (i < 2 ? limits->first : limits->second) * unitSize;
        }
    }

    const QRectF area(QPointF(sides[0], sides[1]), QPointF(sides[2], sides[3]));
    if (area.isValid())
    {
        return area;
    }

    // No options of the area: what the next picture would be
    const std::optional<SANE_Parameters> parameters = device.getParameters();
    const QPointF resolution = getResolution(device);
    if (parameters && parameters->pixels_per_line > 0 && parameters->lines > 0 && resolution.x() > 0.0 && resolution.y() > 0.0)
    {
        return QRectF(0.0, 0.0, parameters->pixels_per_line * MILLIMETERS_PER_INCH / resolution.x(), parameters->lines * MILLIMETERS_PER_INCH / resolution.y());
    }
    return QRectF();
}

QSizeF PDFSaneScannerHelper::getMinimumSize(const PDFSaneDevice& device)
{
    // The sides may touch by their ranges, a picture needs some width
    constexpr double MINIMUM_SIDE = 1.0;

    std::array<double, 2> sides = { MINIMUM_SIDE, MINIMUM_SIDE };
    const std::array<std::pair<const char*, const char*>, 2> names = { std::make_pair("tl-x", "br-x"), std::make_pair("tl-y", "br-y") };
    for (size_t i = 0; i < names.size(); ++i)
    {
        const std::optional<PDFSaneOption> begin = findLength(device, names[i].first);
        const std::optional<PDFSaneOption> end = findLength(device, names[i].second);
        if (begin && end && begin->getLimits() && end->getLimits())
        {
            const double side = (end->getLimits()->first - begin->getLimits()->first) * getUnitSize(device, *end, i == 1);
            sides[i] = std::max(side, MINIMUM_SIDE);
        }
    }
    return QSizeF(sides[0], sides[1]);
}

void PDFSaneScannerHelper::selectArea(PDFSaneDevice& device, const QRectF& area, bool isFeeder)
{
    // The size of the sheet: a feeder leads the sheets by their center, so the driver counts the area from the edge of
    // a sheet of this size; its largest one also limits the area
    if (isFeeder)
    {
        const std::array<std::pair<const char*, double>, 2> sides = { std::make_pair("page-width", area.right()), std::make_pair("page-height", area.bottom()) };
        for (size_t i = 0; i < sides.size(); ++i)
        {
            const std::optional<PDFSaneOption> option = findLength(device, sides[i].first);
            const std::optional<std::pair<double, double>> limits = option ? option->getLimits() : std::nullopt;
            if (limits)
            {
                setLength(device, sides[i].first, area.isEmpty() ? limits->second * getUnitSize(device, *option, i == 1) : sides[i].second, i == 1);
            }
        }
    }

    // The corner goes to the begin first: a driver may refuse a corner behind the other one
    const QRectF wholeArea = getWholeArea(device);
    const QRectF target = area.isEmpty() ? wholeArea : area.translated(wholeArea.topLeft());
    if (target.isEmpty())
    {
        return;
    }
    setLength(device, "tl-x", wholeArea.left(), false);
    setLength(device, "tl-y", wholeArea.top(), true);
    setLength(device, "br-x", target.right(), false);
    setLength(device, "br-y", target.bottom(), true);
    setLength(device, "tl-x", target.left(), false);
    setLength(device, "tl-y", target.top(), true);
}

PDFScanSourceCapabilities PDFSaneScannerHelper::getCapabilities(PDFSaneDevice& device, const PDFSaneSource& source)
{
    PDFScanSourceCapabilities capabilities;
    capabilities.source = source.source;
    for (const PDFScanMode mode : { PDFScanMode::Color, PDFScanMode::Grayscale, PDFScanMode::BlackAndWhite })
    {
        if (findMode(device, mode))
        {
            capabilities.modes.push_back(mode);
        }
    }
    if (capabilities.modes.empty())
    {
        return capabilities;
    }

    selectMode(device, capabilities.modes.front());
    capabilities.resolutions = getResolutions(device);
    selectArea(device, QRectF(), source.isFeeder());
    capabilities.maximumSize = getWholeArea(device).size();
    capabilities.minimumSize = getMinimumSize(device).boundedTo(capabilities.maximumSize);
    capabilities.hasPreview = !source.isFeeder();

    // The driver finds the paper in the picture; on the glass it would find the shadow of the lid
    const std::optional<PDFSaneOption> crop = device.findBool(OPTION_CROP);
    capabilities.hasAutomaticSize = source.isFeeder() && crop && crop->isSettable();
    return capabilities;
}

// ------------------------------------------------------------------ PDFSanePageReader

PDFSanePageReader::PDFSanePageReader(PDFSaneDevice& device, PDFScannedPageReceiver* receiver, bool isFeeder) :
    m_device(device),
    m_receiver(receiver),
    m_isFeeder(isFeeder),
    m_buffer(size_t(BUFFER_SIZE))
{

}

PDFScannerError PDFSanePageReader::createInvalidPage(const char* reason)
{
    return PDFScannerError(PDFScannerError::Kind::InvalidPage, QString::fromLatin1(reason));
}

SANE_Status PDFSanePageReader::startFrame() const
{
    SANE_Status status = m_device.getFunctions().start(m_device.getHandle());
    while (int(status) == PDFSaneScannerHelper::STATUS_WARMING_UP && m_receiver->waitForWarmUp())
    {
        status = m_device.getFunctions().start(m_device.getHandle());
    }
    return status;
}

PDFScannerError PDFSanePageReader::checkFrame(const SANE_Parameters& parameters)
{
    constexpr PDFScannerError::Kind INVALID = PDFScannerError::Kind::InvalidPage;
    const qint64 width = parameters.pixels_per_line;
    const qint64 lines = parameters.lines;
    const int format = PDFSaneScannerHelper::getNumber(parameters.format);
    const bool isPlane = format == SANE_FRAME_RED || format == SANE_FRAME_GREEN || format == SANE_FRAME_BLUE;
    const bool isColor = format == SANE_FRAME_RGB;
    if (!isPlane && !isColor && format != SANE_FRAME_GRAY)
    {
        return PDFScannerError(INVALID, QStringLiteral("unknown format %1").arg(format));
    }
    if (parameters.depth != 8 && parameters.depth != 16 && (parameters.depth != 1 || isPlane || isColor))
    {
        return PDFScannerError(INVALID, QStringLiteral("unknown depth %1").arg(parameters.depth));
    }
    if (width <= 0)
    {
        return PDFScannerError(INVALID, QStringLiteral("width %1").arg(width));
    }
    if (width > PDFScannedPageCoder::MAXIMUM_SIDE || lines > PDFScannedPageCoder::MAXIMUM_SIDE || width * lines > PDFScannedPageCoder::MAXIMUM_PIXEL_COUNT)
    {
        // The driver says it before the page is read
        return PDFScannerError(PDFScannerError::Kind::PageTooLarge, QStringLiteral("size %1 x %2").arg(width).arg(lines));
    }
    const qint64 lineSize = (width * parameters.depth * (isColor ? 3 : 1) + 7) / 8;
    if (parameters.bytes_per_line < lineSize || parameters.bytes_per_line > MAXIMUM_LINE_SIZE)
    {
        return PDFScannerError(INVALID, QStringLiteral("%1 bytes in a line").arg(parameters.bytes_per_line));
    }
    return PDFScannerError();
}

PDFScannerError PDFSanePageReader::readPage(PDFScannedRawPage& page)
{
    const PDFSaneFunctions& functions = m_device.getFunctions();
    std::array<bool, 3> channels = { };
    m_planeCount = 0;

    for (int frame = 0; frame < MAXIMUM_FRAME_COUNT; ++frame)
    {
        const SANE_Status status = startFrame();
        if (m_receiver->isCanceled())
        {
            return PDFScannerError();
        }
        if (status != SANE_STATUS_GOOD)
        {
            const PDFScannerError error = PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Work);
            return frame > 0 && error.kind == PDFScannerError::Kind::FeederEmpty ? createInvalidPage("a color is missing") : error;
        }

        SANE_Parameters parameters = { };
        const SANE_Status parametersStatus = functions.getParameters(m_device.getHandle(), &parameters);
        if (parametersStatus != SANE_STATUS_GOOD)
        {
            return PDFSaneScannerHelper::getError(parametersStatus, PDFSaneScannerHelper::Stage::Work);
        }
        m_receiver->setProgress(frame == 0 ? 0 : -1);

        Target target = Target::Nothing;
        int channel = 0;
        const int format = PDFSaneScannerHelper::getNumber(parameters.format);
        const bool isPlane = format == SANE_FRAME_RED || format == SANE_FRAME_GREEN || format == SANE_FRAME_BLUE;
        if (frame == 0 || (m_planeCount > 0 && m_planeCount < 3))
        {
            const PDFScannerError frameError = checkFrame(parameters);
            if (frameError.isError())
            {
                return frameError;
            }
            if (isPlane)
            {
                target = Target::Plane;
                channel = format - SANE_FRAME_RED;
                const bool isSame = m_planeCount == 0 || (parameters.pixels_per_line == page.size.width() && parameters.depth == page.bitsPerSample);
                if (channels[size_t(channel)] || !isSame)
                {
                    return createInvalidPage("the colors do not match");
                }
                channels[size_t(channel)] = true;
            }
            else if (frame == 0)
            {
                target = Target::Page;
            }
            else
            {
                return createInvalidPage("a color is missing");
            }

            if (frame == 0)
            {
                page.format = PDFScannedRawPage::Format::Rows;
                page.size = QSize(parameters.pixels_per_line, 0);
                page.bitsPerSample = parameters.depth;
                page.channels = format == SANE_FRAME_GRAY ? 1 : 3;
                page.bytesPerLine = (qint64(parameters.pixels_per_line) * parameters.depth * page.channels + 7) / 8;
                page.isOneBlack = true;
            }
        }

        const PDFScannerError error = readFrame(page, parameters, target, channel);
        if (error.isError() || m_receiver->isCanceled())
        {
            return error;
        }
        m_planeCount += target == Target::Plane ? 1 : 0;

        if (parameters.last_frame)
        {
            // The planes have the rows of the shortest one
            const bool isStored = page.data.setSize(page.size.height() * page.bytesPerLine);
            if (!isStored)
            {
                return PDFScannerError(PDFScannerError::Kind::StorageFailed, page.data.getErrorMessage());
            }
            return m_planeCount == 0 || m_planeCount == 3 ? PDFScannerError() : createInvalidPage("a color is missing");
        }
    }
    return createInvalidPage("too many frames");
}

PDFScannerError PDFSanePageReader::readFrame(PDFScannedRawPage& page, const SANE_Parameters& parameters, Target target, int channel)
{
    const PDFSaneFunctions& functions = m_device.getFunctions();
    const bool isUsed = target != Target::Nothing;
    const int expectedRowCount = std::max(parameters.lines, 0);
    const size_t lineSize = isUsed ? size_t(parameters.bytes_per_line) : 0;
    const qint64 frameSize = qint64(lineSize) * expectedRowCount;
    m_row.assign(lineSize, '\0');

    qint64 receivedSize = 0;
    size_t filledSize = 0;
    int rowCount = 0;
    while (!m_receiver->isCanceled())
    {
        SANE_Int length = 0;
        const SANE_Status status = functions.read(m_device.getHandle(), reinterpret_cast<SANE_Byte*>(m_buffer.data()), BUFFER_SIZE, &length);
        if (m_receiver->isCanceled())
        {
            break;
        }
        if (status == SANE_STATUS_EOF)
        {
            if (!isUsed)
            {
                return PDFScannerError();
            }
            if (rowCount == 0 || (rowCount < expectedRowCount && !isFrameWhole(rowCount, expectedRowCount)))
            {
                return PDFScannerError(PDFScannerError::Kind::InvalidPage, QStringLiteral("%1 rows of %2").arg(rowCount).arg(expectedRowCount));
            }
            const bool isFirst = target == Target::Page || m_planeCount == 0;
            page.size.setHeight(isFirst ? rowCount : std::min(rowCount, page.size.height()));
            return PDFScannerError();
        }
        if (status != SANE_STATUS_GOOD)
        {
            // A sheet, whose begin was scanned, is not "no paper": it would be the normal end of the scan
            const PDFScannerError error = PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Work);
            return error.kind == PDFScannerError::Kind::FeederEmpty && receivedSize > 0 ? createInvalidPage("no paper inside of a page") : error;
        }
        if (length < 0 || length > BUFFER_SIZE)
        {
            return createInvalidPage("wrong length of the data");
        }
        if (length == 0)
        {
            // A driver, which should wait for the data, does not
            QThread::msleep(5);
            continue;
        }

        receivedSize += length;
        if (receivedSize > PDFScannedRawData::MAXIMUM_SIZE)
        {
            return createInvalidPage("the data have no end");
        }
        for (size_t position = 0; isUsed && position < size_t(length); )
        {
            const size_t count = std::min(lineSize - filledSize, size_t(length) - position);
            std::memcpy(m_row.data() + filledSize, m_buffer.data() + position, count);
            position += count;
            filledSize += count;
            if (filledSize < lineSize)
            {
                break;
            }
            filledSize = 0;

            // The rows over the told ones are dropped
            if (expectedRowCount == 0 || rowCount < expectedRowCount)
            {
                if (rowCount >= PDFScannedPageCoder::MAXIMUM_SIDE || (rowCount + qint64(1)) * parameters.pixels_per_line > PDFScannedPageCoder::MAXIMUM_PIXEL_COUNT)
                {
                    return PDFScannerError(PDFScannerError::Kind::PageTooLarge, QStringLiteral("the page has no end"));
                }
                if (!storeRow(page, rowCount, target, channel))
                {
                    return PDFScannerError(PDFScannerError::Kind::StorageFailed, page.data.getErrorMessage());
                }
                ++rowCount;
            }
        }

        // SANE tells no percentage, so it is the amount of the data
        int percentage = -1;
        if (frameSize > 0)
        {
            const int planeCount = target == Target::Plane ? 3 : 1;
            percentage = int((m_planeCount * frameSize + std::min(receivedSize, frameSize)) * 100 / (frameSize * planeCount));
        }
        m_receiver->setProgress(percentage);
    }
    return PDFScannerError();
}

bool PDFSanePageReader::storeRow(PDFScannedRawPage& page, int row, Target target, int channel)
{
    if (target == Target::Page)
    {
        return page.data.write(m_row.data(), page.bytesPerLine);
    }

    // The first plane makes the rows, the next ones write their samples into them
    const bool isFirst = m_planeCount == 0;
    const qint64 position = row * page.bytesPerLine;
    if (!isFirst && row >= page.size.height())
    {
        return true;
    }
    m_pageRow.assign(size_t(page.bytesPerLine), '\0');
    if (!isFirst && (!page.data.seek(position) || page.data.read(m_pageRow.data(), page.bytesPerLine) != page.bytesPerLine))
    {
        return false;
    }
    const size_t sampleSize = size_t(page.bitsPerSample / 8);
    for (size_t x = 0; x < size_t(page.size.width()); ++x)
    {
        std::memcpy(m_pageRow.data() + (x * 3 + size_t(channel)) * sampleSize, m_row.data() + x * sampleSize, sampleSize);
    }
    return page.data.seek(position) && page.data.write(m_pageRow.data(), page.bytesPerLine);
}

bool PDFSanePageReader::isFrameWhole(int rowCount, int expectedRowCount) const
{
    // A sheet may be shorter than the area. The driver has ended the picture without an error, a cut transfer has one.
    if (m_isFeeder)
    {
        return true;
    }

    // The driver knows the height only at the end, or it has rounded the height another way than the picture
    constexpr int ROUNDED_ROW_COUNT = 8;
    const std::optional<SANE_Parameters> parameters = m_device.getParameters();
    return (parameters && parameters->lines == rowCount) || expectedRowCount - rowCount <= ROUNDED_ROW_COUNT;
}

// ------------------------------------------------------------------ PDFSaneScannerBackend

PDFSaneScannerBackend::PDFSaneScannerBackend() :
    PDFSaneScannerBackend(Loader([]() { return PDFSaneFunctions::load(QString::fromLatin1(PDFSaneFunctions::LIBRARY_NAME)); }))
{

}

PDFSaneScannerBackend::PDFSaneScannerBackend(Loader loader) :
    m_loader(std::move(loader)),
    m_functions(m_loader()),
    m_stopTime(STOP_TIME)
{

}

PDFSaneScannerBackend::PDFSaneScannerBackend(std::shared_ptr<const PDFSaneFunctions> functions, int stopTime) :
    m_functions(std::move(functions)),
    m_stopTime(stopTime)
{

}

PDFSaneScannerBackend::~PDFSaneScannerBackend() = default;

PDFScannerError PDFSaneScannerBackend::getAvailability() const
{
    return m_functions ? PDFScannerError() : PDFScannerError(PDFScannerError::Kind::LibraryMissing);
}

PDFScannerError PDFSaneScannerBackend::updateAvailability()
{
    if (!m_functions && m_loader)
    {
        m_functions = m_loader();
    }
    return getAvailability();
}

bool PDFSaneScannerBackend::isSearchConcurrent() const
{
    return false;
}

void PDFSaneScannerBackend::initializeThread(ThreadRole role)
{
    // A scanner of the network, which goes away, would end the application by the signal of a closed connection
    sigset_t signalSet;
    sigemptyset(&signalSet);
    sigaddset(&signalSet, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &signalSet, nullptr);

    if (role == ThreadRole::Scan && m_functions)
    {
        initialize();
    }
}

void PDFSaneScannerBackend::finalizeThread(ThreadRole role)
{
    if (role == ThreadRole::Scan)
    {
        finalize();
    }
}

PDFScannerError PDFSaneScannerBackend::initialize()
{
    if (!m_functions)
    {
        return getAvailability();
    }
    if (m_isInitialized)
    {
        return PDFScannerError();
    }

    PDFSaneScannerHelper::loadUnwinder();

    // Nobody answers a question for a password: the driver returns "access denied"
    SANE_Int version = 0;
    const SANE_Status status = m_functions->init(&version, nullptr);
    if (status != SANE_STATUS_GOOD)
    {
        return PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Search);
    }
    if (SANE_VERSION_MAJOR(version) != SANE_CURRENT_MAJOR)
    {
        m_functions->exit();
        return PDFScannerError(PDFScannerError::Kind::LibraryMissing, QStringLiteral("SANE version %1").arg(SANE_VERSION_MAJOR(version)));
    }
    m_isInitialized = true;
    m_isSearched = false;
    return PDFScannerError();
}

void PDFSaneScannerBackend::finalize()
{
    if (m_isInitialized)
    {
        m_isInitialized = false;
        m_functions->exit();
    }
}

PDFScannerBackend::DeviceList PDFSaneScannerBackend::listDevices()
{
    DeviceList result;
    const SANE_Device** devices = nullptr;
    for (bool isRepeated = false; ; isRepeated = true)
    {
        result.error = initialize();
        if (result.error.isError())
        {
            return result;
        }

        const SANE_Status status = m_functions->getDevices(&devices, SANE_FALSE);
        if (status != SANE_STATUS_GOOD)
        {
            result.error = PDFSaneScannerHelper::getError(status, PDFSaneScannerHelper::Stage::Search);
            return result;
        }

        // Some drivers look for their scanners only when they are initialized: a scanner turned on after the first
        // search would never be found
        const bool isOldSearch = m_isSearched && !isRepeated && (!devices || !devices[0]);
        m_isSearched = true;
        if (!isOldSearch)
        {
            break;
        }
        finalize();
    }

    constexpr int MAXIMUM_DEVICE_COUNT = 256;
    std::map<QString, int> nameCounts;
    m_devices.clear();
    for (int i = 0; i < MAXIMUM_DEVICE_COUNT && devices && devices[i]; ++i)
    {
        const SANE_Device& saneDevice = *devices[i];
        if (!saneDevice.name || !*saneDevice.name || PDFSaneScannerHelper::isCamera(saneDevice))
        {
            continue;
        }

        PDFScannerDevice device = PDFSaneScannerHelper::createDevice(saneDevice);
        if (!m_devices.try_emplace(device.id, DeviceEntry{ QByteArray(saneDevice.name), PDFSaneScannerHelper::isSheetFed(saneDevice) }).second)
        {
            continue;
        }

        // Two scanners of one model, or one scanner found by two drivers
        const int nameCount = ++nameCounts[device.name];
        if (nameCount > 1)
        {
            device.name = QStringLiteral("%1 (%2)").arg(device.name).arg(nameCount);
        }
        result.devices.push_back(std::move(device));
    }
    return result;
}

QByteArray PDFSaneScannerBackend::getDeviceName(const QString& deviceId) const
{
    auto it = m_devices.find(deviceId);
    return it != m_devices.cend() ? it->second.name : deviceId.toUtf8();
}

PDFScannerBackend::CapabilitiesResult PDFSaneScannerBackend::getCapabilities(const QString& deviceId)
{
    CapabilitiesResult result;
    result.error = initialize();
    if (result.error.isError())
    {
        return result;
    }

    PDFSaneDevice device(*m_functions);
    result.error = device.open(getDeviceName(deviceId));
    if (result.error.isError())
    {
        return result;
    }

    auto it = m_devices.find(deviceId);
    std::vector<PDFSaneSource> sources = PDFSaneScannerHelper::getSources(device, it != m_devices.cend() && it->second.isSheetFed);
    const bool hasBothSides = std::any_of(sources.cbegin(), sources.cend(), [](const PDFSaneSource& source) { return source.source == PDFScanSource::FeederBothSides; });
    for (size_t i = 0; i < sources.size(); ++i)
    {
        const PDFSaneSource source = sources[i];
        const PDFScannerError error = PDFSaneScannerHelper::selectSource(device, source);
        if (!error.isError())
        {
            // The switch of the sides may be active only with the feeder
            if (source.source == PDFScanSource::Feeder && !hasBothSides && PDFSaneScannerHelper::hasBothSidesSwitch(device))
            {
                sources.push_back(PDFSaneSource{ PDFScanSource::FeederBothSides, source.value, true });
            }

            // A source, which cannot be used, does not take the other ones with it
            PDFScanSourceCapabilities capabilities = PDFSaneScannerHelper::getCapabilities(device, source);
            if (PDFScannerCapabilities{ { capabilities } }.isValid())
            {
                result.capabilities.sources.push_back(std::move(capabilities));
            }
        }
        if (device.getError().isError())
        {
            return CapabilitiesResult{ {}, device.getError() };
        }
    }
    return result;
}

PDFScannerError PDFSaneScannerBackend::scan(const PDFScanRequest& request, PDFScannedPageReceiver* receiver)
{
    PDFScannerError error = initialize();
    if (error.isError())
    {
        return error;
    }

    PDFSaneDevice device(*m_functions);
    error = device.open(getDeviceName(request.deviceId));
    if (error.isError())
    {
        return error;
    }

    // From now on the driver can be interrupted; a stop, which came before, is seen by scanPages
    {
        QMutexLocker lock(&m_mutex);
        m_scanHandle = device.getHandle();
        ++m_scanNumber;
    }

    error = scanPages(device, request, receiver);

    // Waits for a call of sane_cancel in the cancel thread: the device is closed after it
    {
        QMutexLocker lock(&m_mutex);
        m_scanHandle = nullptr;
        m_condition.wakeAll();
    }

    // The end of the batch: the sheet goes out, the lamp goes back
    m_functions->cancel(device.getHandle());
    return error;
}

PDFScannerError PDFSaneScannerBackend::scanPages(PDFSaneDevice& device, const PDFScanRequest& request, PDFScannedPageReceiver* receiver) const
{
    using Helper = PDFSaneScannerHelper;

    // The source
    const PDFScanSettings& settings = request.settings;
    std::optional<PDFSaneSource> source;
    for (const PDFSaneSource& offered : Helper::getSources(device, settings.source != PDFScanSource::Flatbed))
    {
        if (offered.source == settings.source)
        {
            source = offered;
        }
        else if (settings.source == PDFScanSource::FeederBothSides && offered.source == PDFScanSource::Feeder && !source)
        {
            source = PDFSaneSource{ PDFScanSource::FeederBothSides, offered.value, true };
        }
    }
    if (!source)
    {
        return PDFScannerError(PDFScannerError::Kind::Failed, QStringLiteral("no such source"));
    }
    const PDFScannerError sourceError = Helper::selectSource(device, *source);
    if (sourceError.isError())
    {
        return sourceError;
    }

    // Each setting may change the options after it, so the order matters
    Helper::selectMode(device, settings.mode);
    if (const std::optional<PDFSaneOption> preview = device.findBool(Helper::OPTION_PREVIEW))
    {
        device.setBool(*preview, request.isPreview);
    }
    if (const std::optional<PDFSaneOption> crop = device.findBool(Helper::OPTION_CROP); crop && settings.isAutomaticSize)
    {
        device.setBool(*crop, true);
    }
    Helper::selectResolution(device, settings.resolution);
    Helper::selectArea(device, settings.isAutomaticSize ? QRectF() : settings.area, source->isFeeder());
    if (device.getError().isError())
    {
        return device.getError();
    }
    const QPointF resolution = Helper::getResolution(device);

    // The pages: the glass has one, a feeder ends by "no documents"
    const qint64 sheetSides = source->source == PDFScanSource::FeederBothSides ? 2 : 1;
    const qint64 pageLimit = source->isFeeder() ? settings.sheetCount * sheetSides : 1;
    PDFSanePageReader reader(device, receiver, source->isFeeder());
    for (qint64 pageCount = 0; (pageLimit <= 0 || pageCount < pageLimit) && !receiver->isCanceled(); ++pageCount)
    {
        std::unique_ptr<PDFScannedRawPage> page = receiver->createPage();
        if (resolution.x() > 0.0 && resolution.y() > 0.0)
        {
            page->resolutionX = resolution.x();
            page->resolutionY = resolution.y();
        }

        const PDFScannerError error = reader.readPage(*page);
        if (error.isError())
        {
            return error;
        }
        if (receiver->isCanceled() || !receiver->addPage(std::move(page)))
        {
            break;
        }
    }
    return PDFScannerError();
}

void PDFSaneScannerBackend::cancel()
{
    QMutexLocker lock(&m_mutex);
    const quint64 scanNumber = m_scanNumber;
    const QDeadlineTimer deadline(m_stopTime);
    while (m_scanHandle && m_scanNumber == scanNumber && !deadline.hasExpired())
    {
        PDFThreadAnnotations::wait(m_condition, &m_mutex, deadline);
    }

    // The scan thread is inside of a call of the driver. The lock is held: the device is not closed meanwhile.
    if (m_scanHandle && m_scanNumber == scanNumber)
    {
        m_functions->cancel(m_scanHandle);
    }
}

}   // namespace pdf
