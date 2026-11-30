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

#include "pdfutils.h"
#include "pdfexception.h"
#include "pdfblpainter.h"

#include <QtGlobal>
#include <QtMath>
#include <QMutex>
#include <QDate>
#include <QLocale>
#include <QLineF>
#include <QPainterPath>
#include <QTransform>

#include <algorithm>
#include <cmath>

#include "pdfdbgheap.h"

#include <jpeglib.h>
#include <ft2build.h>
#include <freetype/freetype.h>
#include <openjpeg.h>
#include <openssl/opensslv.h>
#include <zlib.h>

#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#define SECURITY_WIN32
#include <Windows.h>
#include <security.h>
#if defined(PDF4QT_USE_PRAGMA_LIB)
#pragma comment(lib, "Secur32.lib")
#pragma comment(lib, "Ncrypt.lib")
#endif
#endif

#if defined(Q_OS_MACOS)
#include <sys/types.h>
#include <sys/sysctl.h>
#elif defined(Q_OS_UNIX)
#include <unistd.h>
#endif

#include <limits>

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wregister"
#endif

#ifdef Q_OS_WIN
#pragma warning(push)
#pragma warning(disable:5033)
#endif
#ifndef CMS_NO_REGISTER_KEYWORD
#define CMS_NO_REGISTER_KEYWORD
#endif
#include <lcms2.h>

#ifdef Q_OS_WIN
#pragma warning(pop)
#endif

#ifdef PDF4QT_COMPILER_CLANG
#pragma clang diagnostic pop
#endif

namespace pdf
{

PDFBitReader::PDFBitReader(const QByteArray* stream, Value bitsPerComponent) :
    m_stream(stream),
    m_position(0),
    m_bitsPerComponent(bitsPerComponent),
    m_maximalValue(0),
    m_buffer(0),
    m_bitsInBuffer(0)
{
    if (bitsPerComponent == 0 || bitsPerComponent > 56 ||
        (stream && stream->size() > (std::numeric_limits<int>::max)()))
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit reader size or component length."));
    }
    m_maximalValue = (Value(1) << bitsPerComponent) - 1;
}

PDFBitReader::Value PDFBitReader::read(PDFBitReader::Value bits)
{
    if (bits > 56 || !m_stream)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit count %1.").arg(bits));
    }

    while (m_bitsInBuffer < bits)
    {
        if (m_position < m_stream->size())
        {
            uint8_t currentByte = static_cast<uint8_t>((*m_stream)[m_position++]);
            m_buffer = (m_buffer << 8) | currentByte;
            m_bitsInBuffer += 8;
        }
        else
        {
            throw PDFException(PDFTranslationContext::tr("Not enough data to read %1-bit value.").arg(bits));
        }
    }

    // Now we have enough bits to read the data
    Value value = (m_buffer >> (m_bitsInBuffer - bits)) & ((static_cast<Value>(1) << bits) - static_cast<Value>(1));
    m_bitsInBuffer -= bits;
    return value;
}

PDFBitReader::Value PDFBitReader::look(Value bits) const
{
    if (bits > 56 || !m_stream)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid bit count %1.").arg(bits));
    }
    PDFBitReader temp(*this);

    Value result = 0;
    for (Value i = 0; i < bits; ++i)
    {
        if (!temp.isAtEnd())
        {
            result = (result << 1) | temp.read(1);
        }
        else
        {
            result = (result << 1);
        }
    }

    return result;
}

void PDFBitReader::seek(qint64 position)
{
    if (m_stream && position >= 0 && position <= m_stream->size() && position <= (std::numeric_limits<int>::max)())
    {
        m_position = position;
        m_buffer = 0;
        m_bitsInBuffer = 0;
    }
    else
    {
        throw PDFException(PDFTranslationContext::tr("Can't seek to position %1.").arg(position));
    }
}

void PDFBitReader::skipBytes(Value bytes)
{
    if (!m_stream || bytes > (uint64_t(m_stream->size() - m_position) * 8 + m_bitsInBuffer) / 8)
    {
        throw PDFException(PDFTranslationContext::tr("Can't skip %1 bytes.").arg(bytes));
    }
    // Jakub Melka: if we are lucky, then we just seek to the new position
    if (m_bitsInBuffer == 0)
    {
        if (bytes > uint64_t(m_stream->size() - m_position))
        {
            throw PDFException(PDFTranslationContext::tr("Can't skip %1 bytes.").arg(bytes));
        }
        seek(int64_t(m_position) + int64_t(bytes));
    }
    else
    {
        for (Value i = 0; i < bytes; ++i)
        {
            read(8);
        }
    }
}

void PDFBitReader::alignToBytes()
{
    const Value remainder = m_bitsInBuffer % 8;
    if (remainder > 0)
    {
        read(remainder);

        if (m_bitsInBuffer == 0)
        {
            m_buffer = 0;
        }
    }
}

bool PDFBitReader::isAtEnd() const
{
    return !m_stream || ((m_position >= m_stream->size()) && m_bitsInBuffer == 0);
}

int32_t PDFBitReader::readSignedInt()
{
    const uint32_t value = read(32);
    return *reinterpret_cast<const int32_t*>(&value);
}

int8_t PDFBitReader::readSignedByte()
{
    const uint8_t value = read(8);
    return *reinterpret_cast<const int8_t*>(&value);
}

QByteArray PDFBitReader::readSubstream(int length)
{
    if (!m_stream || length < -1 || (length >= 0 && length > m_stream->size() - m_position))
    {
        throw PDFException(PDFTranslationContext::tr("Invalid substream length %1.").arg(length));
    }

    if (m_bitsInBuffer)
    {
        throw PDFException(PDFTranslationContext::tr("Can't get substream - remaining %1 bits in buffer.").arg(m_bitsInBuffer));
    }

    QByteArray result = m_stream->mid(m_position, length);
    if (length == -1)
    {
        m_position = m_stream->size();
    }
    else
    {
        skipBytes(length);
    }

    return result;
}

PDFBitWriter::PDFBitWriter(Value bitsPerComponent) :
    m_bitsPerComponent(bitsPerComponent),
    m_mask((static_cast<Value>(1) << m_bitsPerComponent) - static_cast<Value>(1)),
    m_buffer(0),
    m_bitsInBuffer(0)
{

}

void PDFBitWriter::write(Value value)
{
    m_buffer = (m_buffer << m_bitsPerComponent) | (value & m_mask);
    m_bitsInBuffer += m_bitsPerComponent;

    flush(false);
}

void PDFBitWriter::flush(bool alignToByteBoundary)
{
    if (m_bitsInBuffer >= 8)
    {
        Value remainder = m_bitsInBuffer % 8;
        Value alignedBuffer = m_buffer >> remainder;
        Value bitsToWrite = m_bitsInBuffer - remainder;
        Value bytesToWrite = bitsToWrite / 8;

        for (Value byteIndex = 0; byteIndex < bytesToWrite; ++byteIndex)
        {
            const Value shift = (bytesToWrite - 1 - byteIndex) * 8;
            m_outputByteArray.push_back(static_cast<char>(static_cast<uint8_t>((alignedBuffer >> shift) & 0xFF)));
        }

        m_bitsInBuffer = remainder;
    }

    if (alignToByteBoundary && m_bitsInBuffer > 0)
    {
        Value missingBits = 8 - m_bitsInBuffer % 8;
        m_buffer = m_buffer << missingBits;
        m_bitsInBuffer += missingBits;
        flush(false);
    }
}

std::vector<PDFDependentLibraryInfo> PDFDependentLibraryInfo::getLibraryInfo()
{
    std::vector<PDFDependentLibraryInfo> result;

#define INFO_EXPAND_AND_STRINGIFY(x) INFO_TO_STRING(x)
#define INFO_TO_STRING(x) #x

    // Jakub Melka: iterate all used libraries, fill info...

    // Qt
    PDFDependentLibraryInfo qtInfo;
    qtInfo.library = tr("Qt");
    qtInfo.license = tr("LGPLv3");
    qtInfo.version = QT_VERSION_STR;
    qtInfo.url = tr("https://www.qt.io/");
    result.emplace_back(qMove(qtInfo));

    // libjpeg-turbo
    PDFDependentLibraryInfo libjpegInfo;
    libjpegInfo.library = tr("libjpeg-turbo");
    libjpegInfo.license = tr("permissive + ack.");
    libjpegInfo.url = tr("https://libjpeg-turbo.org/");
    libjpegInfo.version = INFO_EXPAND_AND_STRINGIFY(LIBJPEG_TURBO_VERSION);
    result.emplace_back(qMove(libjpegInfo));

    // FreeType
    FT_Library ftLibrary;
    FT_Init_FreeType(&ftLibrary);
    FT_Int ftMajor = 0;
    FT_Int ftMinor = 0;
    FT_Int ftPatch = 0;
    FT_Library_Version(ftLibrary, &ftMajor, &ftMinor, &ftPatch);
    FT_Done_FreeType(ftLibrary);
    PDFDependentLibraryInfo freetypeInfo;
    freetypeInfo.library = tr("FreeType");
    freetypeInfo.license = tr("FTL");
    freetypeInfo.version = tr("%1.%2.%3").arg(ftMajor).arg(ftMinor).arg(ftPatch);
    freetypeInfo.url = tr("https://www.freetype.org/index.html");
    result.emplace_back(qMove(freetypeInfo));

    // OpenJPEG
    PDFDependentLibraryInfo openjpegInfo;
    openjpegInfo.library = tr("OpenJPEG");
    openjpegInfo.license = tr("2-clause MIT license");
    openjpegInfo.version = opj_version();
    openjpegInfo.url = tr("https://www.openjpeg.org/");
    result.emplace_back(qMove(openjpegInfo));

    // OpenSSL
    PDFDependentLibraryInfo opensslInfo;
    opensslInfo.library = tr("OpenSSL");
    opensslInfo.license = tr("Apache 2.0");
    opensslInfo.version = OPENSSL_VERSION_TEXT;
    opensslInfo.url = tr("https://www.openssl.org/");
    result.emplace_back(qMove(opensslInfo));

    // LittleCMS 2.x
    const int lcmsMajor = LCMS_VERSION / 1000;
    const int lcmsMinor = (LCMS_VERSION % 1000) / 10;
    PDFDependentLibraryInfo lcms2Info;
    lcms2Info.library = tr("LittleCMS");
    lcms2Info.license = tr("2-clause MIT license");
    lcms2Info.version = tr("%1.%2").arg(lcmsMajor).arg(lcmsMinor);;
    lcms2Info.url = tr("http://www.littlecms.com/");
    result.emplace_back(qMove(lcms2Info));

    // zlib
    PDFDependentLibraryInfo zlibInfo;
    zlibInfo.library = tr("zlib");
    zlibInfo.license = tr("zlib specific");
    zlibInfo.version = ZLIB_VERSION;
    zlibInfo.url = tr("https://zlib.net/");
    result.emplace_back(qMove(zlibInfo));

    // blend2d
    const uint32_t blend2dVersion = PDFBLPaintDevice::getVersion();
    const int blend2dMajor = (blend2dVersion >> 16) & 0xFF;
    const int blend2dMinor = (blend2dVersion >> 8) & 0xFF;
    const int blend2dPatch = (blend2dVersion) & 0xFF;
    PDFDependentLibraryInfo blend2dInfo;
    blend2dInfo.library = tr("Blend2D");
    blend2dInfo.license = tr("zlib specific");
    blend2dInfo.version = QString("%1.%2.%3").arg(blend2dMajor).arg(blend2dMinor).arg(blend2dPatch);
    blend2dInfo.url = tr("https://blend2d.com/");
    result.emplace_back(qMove(blend2dInfo));

    return result;
}

void PDFClosedIntervalSet::addInterval(PDFInteger low, PDFInteger high)
{
    m_intervals.emplace_back(low, high);
    normalize();
}

void PDFClosedIntervalSet::merge(const PDFClosedIntervalSet& other)
{
    m_intervals.insert(m_intervals.end(), other.m_intervals.cbegin(), other.m_intervals.cend());
    normalize();
}

bool PDFClosedIntervalSet::isCovered(PDFInteger low, PDFInteger high)
{
    PDFClosedIntervalSet temporary;
    temporary.addInterval(low, high);
    return *this == temporary;
}

PDFInteger PDFClosedIntervalSet::getTotalLength() const
{
    return std::accumulate(m_intervals.cbegin(), m_intervals.cend(), 0, [](PDFInteger count, const auto& b) { return count + b.second - b.first + 1; });
}

QString PDFClosedIntervalSet::toText(bool withoutBrackets) const
{
    QStringList intervals;

    if (withoutBrackets)
    {
        for (const ClosedInterval& interval : m_intervals)
        {
            if (interval.first == interval.second)
            {
                intervals << QString::number(interval.first);
            }
            else
            {
                intervals << QString("%1-%2").arg(interval.first).arg(interval.second);
            }
        }
    }
    else
    {
        for (const ClosedInterval& interval : m_intervals)
        {
            intervals << QString("[%1 - %2]").arg(interval.first).arg(interval.second);
        }
    }

    return intervals.join(", ");
}

std::vector<PDFInteger> PDFClosedIntervalSet::unfold() const
{
    std::vector<PDFInteger> result(getTotalLength(), 0);

    auto it = result.begin();
    for (auto [first, last] : m_intervals)
    {
        PDFInteger rangeSize = last - first + 1;
        std::iota(it, std::next(it, rangeSize), first);
        std::advance(it, rangeSize);
    }
    Q_ASSERT(it == result.end());

    return result;
}

void PDFClosedIntervalSet::translate(PDFInteger offset)
{
    for (auto& interval : m_intervals)
    {
        interval.first += offset;
        interval.second += offset;
    }
}

void PDFClosedIntervalSet::intersect(PDFInteger low, PDFInteger high)
{
    // The intervals are normalized: what stays of each of them is normalized too
    std::vector<ClosedInterval> intervals;
    intervals.reserve(m_intervals.size());
    for (const ClosedInterval& interval : m_intervals)
    {
        const PDFInteger first = qMax(interval.first, low);
        const PDFInteger last = qMin(interval.second, high);
        if (first <= last)
        {
            intervals.emplace_back(first, last);
        }
    }
    m_intervals = std::move(intervals);
}

PDFClosedIntervalSet PDFClosedIntervalSet::parse(PDFInteger first, PDFInteger last, const QString& text, QString* errorMessage)
{
    PDFClosedIntervalSet result;
    *errorMessage = QString();

    QStringList parts = text.split(",", Qt::SkipEmptyParts, Qt::CaseSensitive);
    for (QString part : parts)
    {
        part = part.trimmed();

        int separatorPos = part.indexOf(QChar('-'));
        const bool isRange = separatorPos != -1;

        if (isRange)
        {
            const bool isLowerBoundDefined = part.front() != QChar('-');
            const bool isUpperBoundDefined = part.back() != QChar('-');

            QString lowerString = part.left(separatorPos);
            QString upperString = part.mid(separatorPos + 1);

            bool ok1 = true;
            bool ok2 = true;

            PDFInteger lower = isLowerBoundDefined ? lowerString.toLongLong(&ok1) : first;
            PDFInteger upper = isUpperBoundDefined ? upperString.toLongLong(&ok2) : last;

            if (!ok1)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(lowerString);
                break;
            }

            if (!ok2)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(upperString);
                break;
            }

            if (lower > upper)
            {
                // The text of the component Page selection (tools.md 10.3 point 38, K7.3 of step 7 of phase 2)
                *errorMessage = PDFTranslationContext::tr("The first page (%1) is after the last page (%2).").arg(lower).arg(upper);
                break;
            }

            result.addInterval(lower, upper);
        }
        else
        {
            bool ok = true;
            PDFInteger value = part.toLongLong(&ok);

            if (!ok)
            {
                *errorMessage = PDFTranslationContext::tr("Can't convert '%1' to a number.").arg(part);
                break;
            }

            result.addValue(value);
        }
    }

    if (!errorMessage->isEmpty())
    {
        // Clear the result, error occured
        result = PDFClosedIntervalSet();
    }

    result.normalize();
    return result;
}

void PDFClosedIntervalSet::normalize()
{
    // Algorithm:
    //   1) sort all ranges
    //   2) merge adjacent ones

    std::sort(m_intervals.begin(), m_intervals.end());

    std::vector<ClosedInterval> intervals;
    auto it = m_intervals.cbegin();
    auto itEnd = m_intervals.cend();

    while (it != itEnd)
    {
        ClosedInterval interval = *it++;

        while (it != itEnd && overlapsOrAdjacent(interval, *it))
        {
            interval = std::make_pair(qMin(interval.first, it->first), qMax(interval.second, it->second));
            ++it;
        }

        intervals.push_back(interval);
    }

    m_intervals = qMove(intervals);
}

bool PDFClosedIntervalSet::overlapsOrAdjacent(ClosedInterval a, ClosedInterval b)
{
    if (a.first > b.first)
    {
        std::swap(a, b);
    }

    // There are 3 cases
    //   a      b
    // |---|  |---|      1)
    //
    //   a    b
    // |---||---|        2)
    //
    //   a   b
    // |---|             3)
    //    |---|
    //
    // We cover cases 2) and 3) with following condition:
    // [a1, a2], [b1, b2]
    // b1 <= a2 + 1, because we can have intervals [1,2], [3,4] - these should be merged

    return b.first <= a.second + 1;
}

QString PDFSysUtils::getUserName()
{
#ifdef Q_OS_WIN
    const EXTENDED_NAME_FORMAT nameFormat = NameDisplay;
    std::vector<WCHAR> buffer;
    ULONG size = 0;
    GetUserNameExW(nameFormat, NULL, &size);
    if (GetLastError() == ERROR_MORE_DATA)
    {
        ++size;
        buffer.resize(size);
        if (GetUserNameExW(nameFormat, buffer.data(), &size))
        {
            return QString::fromWCharArray(buffer.data());
        }
    }
#endif

    QString userName = qgetenv("USER");
    if (userName.isEmpty())
    {
        userName = qgetenv("USERNAME");
    }
    return userName;
}

void PDFSysUtils::prepareSystemLocale()
{
    // A number with a group separator reads the zero digit, the separators and the grouping
    // sizes; a date reads the substitution of digits. The default locale of the process is
    // the system locale, until an application sets another one.
    const QLocale systemLocale = QLocale::system();
    const QString number = systemLocale.toString(1234567);
    const QString date = systemLocale.toString(QDate(2000, 1, 2), QLocale::ShortFormat);
    const QString defaultNumber = QLocale().toString(1234567);
    Q_UNUSED(number);
    Q_UNUSED(date);
    Q_UNUSED(defaultNumber);
}

qint64 PDFSysUtils::getPhysicalMemorySize()
{
#if defined(Q_OS_WIN)
    MEMORYSTATUSEX status = { };
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status))
    {
        return qint64(qMin<DWORDLONG>(status.ullTotalPhys, DWORDLONG((std::numeric_limits<qint64>::max)())));
    }
#elif defined(Q_OS_MACOS)
    uint64_t size = 0;
    size_t length = sizeof(size);
    if (sysctlbyname("hw.memsize", &size, &length, nullptr, 0) == 0)
    {
        return qint64(qMin<uint64_t>(size, uint64_t((std::numeric_limits<qint64>::max)())));
    }
#elif defined(Q_OS_UNIX)
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long pageSize = sysconf(_SC_PAGE_SIZE);
    if (pages > 0 && pageSize > 0 && qint64(pages) <= (std::numeric_limits<qint64>::max)() / qint64(pageSize))
    {
        return qint64(pages) * qint64(pageSize);
    }
#endif
    return 0;
}

struct PDFAuthorSettingsHolder
{
    QMutex mutex;
    PDFAuthorSettings::AuthorNameMode mode = PDFAuthorSettings::AuthorNameMode::Anonymous;
    QString customAuthorName;
};

static PDFAuthorSettingsHolder s_authorSettings;

QString PDFAuthorSettings::getAnonymousAuthorName()
{
    // Intentionally not translated - author name is stored in the document,
    // so it should not depend on the current language of the application.
    return QString("Unknown");
}

QString PDFAuthorSettings::getAuthorName()
{
    QMutexLocker locker(&s_authorSettings.mutex);

    switch (s_authorSettings.mode)
    {
        case AuthorNameMode::SystemUserName:
        {
            QString userName = PDFSysUtils::getUserName();
            if (!userName.isEmpty())
            {
                return userName;
            }
            break;
        }

        case AuthorNameMode::CustomName:
        {
            QString customAuthorName = s_authorSettings.customAuthorName.trimmed();
            if (!customAuthorName.isEmpty())
            {
                return customAuthorName;
            }
            break;
        }

        default:
            break;
    }

    return getAnonymousAuthorName();
}

PDFAuthorSettings::AuthorNameMode PDFAuthorSettings::getAuthorNameMode()
{
    QMutexLocker locker(&s_authorSettings.mutex);
    return s_authorSettings.mode;
}

QString PDFAuthorSettings::getCustomAuthorName()
{
    QMutexLocker locker(&s_authorSettings.mutex);
    return s_authorSettings.customAuthorName;
}

void PDFAuthorSettings::setAuthorName(AuthorNameMode mode, const QString& customAuthorName)
{
    QMutexLocker locker(&s_authorSettings.mutex);
    s_authorSettings.mode = mode;
    s_authorSettings.customAuthorName = customAuthorName;
}

PDFColorScale::PDFColorScale() :
    m_min(0.0),
    m_max(0.0)
{

}

PDFColorScale::PDFColorScale(PDFReal min, PDFReal max) :
    m_min(min),
    m_max(max)
{
    m_colorScales = {
        Qt::blue,
        Qt::cyan,
        Qt::green,
        Qt::yellow,
        Qt::red
    };
}

QColor PDFColorScale::map(PDFReal value) const
{
    PDFReal correctedValue = qBound(m_min, value, m_max);
    PDFReal intervalValue = interpolate(correctedValue, m_min, m_max, 0.0, PDFReal(m_colorScales.size() - 1));
    PDFReal indexValue = qFloor(intervalValue);
    int index = indexValue;
    PDFReal fractionValue = intervalValue - index;

    if (index == int(m_colorScales.size()) - 1)
    {
        --index;
        fractionValue = 1.0;
    }

    Q_ASSERT(index + 1 < static_cast<int>(m_colorScales.size()));

    const QColor& leftValue = m_colorScales[index];
    const QColor& rightValue = m_colorScales[index + 1];

    qreal r = (1.0 - fractionValue) * leftValue.redF() + fractionValue * rightValue.redF();
    qreal g = (1.0 - fractionValue) * leftValue.greenF() + fractionValue * rightValue.greenF();
    qreal b = (1.0 - fractionValue) * leftValue.blueF() + fractionValue * rightValue.blueF();

    return QColor::fromRgbF(r, g, b);
}

QDataStream& operator<<(QDataStream& stream, long unsigned int i)
{
    stream << quint64(i);
    return stream;
}

QDataStream& operator>>(QDataStream& stream, long unsigned int &i)
{
    quint64 value = 0;
    stream >> value;
    i = value;
    return stream;
}

double PDFGeometryUtils::getIntersectionOverUnion(const QRectF& first, const QRectF& second)
{
    const QRectF intersection = first.intersected(second);
    if (intersection.isEmpty())
    {
        return 0.0;
    }

    const double intersectionArea = intersection.width() * intersection.height();
    const double unionArea = first.width() * first.height() + second.width() * second.height() - intersectionArea;
    return unionArea > 0.0 ? intersectionArea / unionArea : 0.0;
}

QRect PDFGeometryUtils::getPixelRect(const QRectF& rect, QSize size)
{
    const int left = qBound(0, int(std::floor(rect.left())), size.width());
    const int top = qBound(0, int(std::floor(rect.top())), size.height());
    const int right = qBound(0, int(std::ceil(rect.right())), size.width());
    const int bottom = qBound(0, int(std::ceil(rect.bottom())), size.height());
    return QRect(QPoint(left, top), QPoint(right - 1, bottom - 1));
}

std::vector<QPointF> PDFGeometryUtils::simplifyHandDrawnPolyline(const std::vector<QPointF>& points, double pixelSize)
{
    // Repeated (closer than a half of a pixel) and non finite points are removed,
    // the last point is the last position of the hand
    const bool simplify = std::isfinite(pixelSize) && pixelSize > 0.0;
    const double repeatedDistance = simplify ? pixelSize * 0.5 : 0.0;
    std::vector<QPointF> result;
    result.reserve(points.size());
    for (const QPointF& point : points)
    {
        if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
        {
            continue;
        }

        if (!result.empty() && QLineF(result.back(), point).length() <= repeatedDistance)
        {
            continue;
        }

        result.push_back(point);
    }

    // The stroke ends at the last position (a skipped close point replaces the last one)
    for (auto it = points.crbegin(); it != points.crend(); ++it)
    {
        if (std::isfinite(it->x()) && std::isfinite(it->y()))
        {
            if (result.size() > 1 && result.back() != *it)
            {
                result.back() = *it;
            }
            break;
        }
    }

    if (!simplify || result.size() < 3)
    {
        return result;
    }

    // Low-pass filter along the stroke: each inner point is the weighted average of
    // the polyline within 5 pixels of its length at both sides (the window is
    // symmetric, so it shrinks towards the ends, which stay), moved at most by one
    // pixel - a staircase of whole pixels, the jitter and the directions of short
    // segments of a fast movement are smoothed, a sharp turn of the hand stays
    const size_t count = result.size();
    std::vector<double> lengths(count, 0.0);
    for (size_t i = 1; i < count; ++i)
    {
        lengths[i] = lengths[i - 1] + QLineF(result[i - 1], result[i]).length();
    }

    std::vector<QPointF> smoothed = result;
    const double window = pixelSize * 5.0;
    const double maximumShift = pixelSize;
    constexpr int SAMPLES = 16;
    for (size_t i = 1; i + 1 < count; ++i)
    {
        const double radius = (std::min)({ window, lengths[i], lengths[count - 1] - lengths[i] });
        if (!(radius > 0.0))
        {
            continue;
        }

        // Samples of the polyline at the same distances along the stroke
        const double step = radius / SAMPLES;
        QPointF sum(0.0, 0.0);
        double weights = 0.0;
        size_t segment = i - 1;
        for (int k = -SAMPLES; k <= SAMPLES; ++k)
        {
            const double length = lengths[i] + k * step;
            while (segment > 0 && lengths[segment] > length)
            {
                --segment;
            }
            while (segment + 2 < count && lengths[segment + 1] < length)
            {
                ++segment;
            }

            const double segmentLength = lengths[segment + 1] - lengths[segment];
            const double t = segmentLength > 0.0 ? std::clamp((length - lengths[segment]) / segmentLength, 0.0, 1.0) : 0.0;
            const double weight = 1.0 - std::abs(k) / double(SAMPLES + 1);
            sum += (result[segment] + (result[segment + 1] - result[segment]) * t) * weight;
            weights += weight;
        }

        QPointF shift = sum / weights - result[i];
        const double shiftLength = std::hypot(shift.x(), shift.y());
        if (shiftLength > maximumShift)
        {
            shift *= maximumShift / shiftLength;
        }
        smoothed[i] = result[i] + shift;
    }

    // Ramer-Douglas-Peucker without recursion (a long stroke is not a deep recursion)
    const double tolerance = pixelSize * 0.75;
    std::vector<bool> keep(smoothed.size(), false);
    keep.front() = true;
    keep.back() = true;
    std::vector<std::pair<size_t, size_t>> ranges;
    ranges.emplace_back(0, smoothed.size() - 1);
    while (!ranges.empty())
    {
        const auto [first, last] = ranges.back();
        ranges.pop_back();
        if (last <= first + 1)
        {
            continue;
        }

        const QPointF a = smoothed[first];
        const QPointF ab = smoothed[last] - a;
        const double lengthSquared = QPointF::dotProduct(ab, ab);
        double farthestDistance = -1.0;
        size_t farthest = first;
        for (size_t i = first + 1; i < last; ++i)
        {
            const QPointF ap = smoothed[i] - a;
            double distance = 0.0;
            if (lengthSquared > 0.0)
            {
                const double t = std::clamp(QPointF::dotProduct(ap, ab) / lengthSquared, 0.0, 1.0);
                const QPointF difference = ap - ab * t;
                distance = std::hypot(difference.x(), difference.y());
            }
            else
            {
                // A closed part (a loop back to its start)
                distance = std::hypot(ap.x(), ap.y());
            }

            if (distance > farthestDistance)
            {
                farthestDistance = distance;
                farthest = i;
            }
        }

        if (farthestDistance > tolerance)
        {
            keep[farthest] = true;
            ranges.emplace_back(first, farthest);
            ranges.emplace_back(farthest, last);
        }
    }

    std::vector<QPointF> simplified;
    for (size_t i = 0; i < smoothed.size(); ++i)
    {
        if (keep[i])
        {
            simplified.push_back(smoothed[i]);
        }
    }
    return simplified;
}

QPainterPath PDFGeometryUtils::createSmoothCurve(const std::vector<QPointF>& points)
{
    std::vector<QPointF> curvePoints;
    curvePoints.reserve(points.size());
    for (const QPointF& point : points)
    {
        if (std::isfinite(point.x()) && std::isfinite(point.y()) && (curvePoints.empty() || curvePoints.back() != point))
        {
            curvePoints.push_back(point);
        }
    }

    QPainterPath path;
    if (curvePoints.empty())
    {
        return path;
    }

    path.moveTo(curvePoints.front());
    if (curvePoints.size() == 1)
    {
        // A line of a zero length is skipped by QPainterPath - the dot is a tiny line
        path.lineTo(curvePoints.front() + QPointF(1.0e-4, 0.0));
        return path;
    }

    // Lengths of the segments (their square roots are the differences of the knots)
    const size_t count = curvePoints.size();
    std::vector<double> lengths(count - 1, 0.0);
    for (size_t i = 0; i + 1 < count; ++i)
    {
        lengths[i] = QLineF(curvePoints[i], curvePoints[i + 1]).length();
    }

    // A point, where the direction turns by more than 75 degrees, is a corner: a
    // spline through it would bulge out of the turn (a nose beyond the point)
    std::vector<bool> corners(count, false);
    const double cornerCosine = std::cos(qDegreesToRadians(75.0));
    for (size_t i = 1; i + 1 < count; ++i)
    {
        const QPointF incoming = curvePoints[i] - curvePoints[i - 1];
        const QPointF outgoing = curvePoints[i + 1] - curvePoints[i];
        corners[i] = QPointF::dotProduct(incoming, outgoing) < cornerCosine * lengths[i - 1] * lengths[i];
    }

    for (size_t i = 0; i + 1 < count; ++i)
    {
        const QPointF& p1 = curvePoints[i];
        const QPointF& p2 = curvePoints[i + 1];
        const double d2 = lengths[i];
        const double s2 = std::sqrt(d2);

        // Control points of the Bezier segment of the centripetal spline (an end of
        // the curve and a corner have the tangent of their segment)
        QPointF c1 = p1 + (p2 - p1) / 3.0;
        QPointF c2 = p2 - (p2 - p1) / 3.0;
        if (i > 0 && !corners[i])
        {
            const QPointF& p0 = curvePoints[i - 1];
            const double d1 = lengths[i - 1];
            const double s1 = std::sqrt(d1);
            const double denominator = 3.0 * s1 * (s1 + s2);
            if (denominator > 0.0)
            {
                c1 = (p2 * d1 - p0 * d2 + p1 * (2.0 * d1 + 3.0 * s1 * s2 + d2)) / denominator;
            }
        }
        if (i + 2 < count && !corners[i + 1])
        {
            const QPointF& p3 = curvePoints[i + 2];
            const double d3 = lengths[i + 1];
            const double s3 = std::sqrt(d3);
            const double denominator = 3.0 * s3 * (s3 + s2);
            if (denominator > 0.0)
            {
                c2 = (p1 * d3 - p3 * d2 + p2 * (2.0 * d3 + 3.0 * s3 * s2 + d2)) / denominator;
            }
        }
        path.cubicTo(c1, c2, p2);
    }

    return path;
}

bool PDFGeometryUtils::isFiniteAffineMatrix(const QTransform& matrix)
{
    for (const qreal value : { matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() })
    {
        if (!std::isfinite(value))
        {
            return false;
        }
    }
    return true;
}

bool PDFGeometryUtils::isFiniteMatrix(const QTransform& matrix)
{
    return std::isfinite(matrix.m11()) && std::isfinite(matrix.m12()) && std::isfinite(matrix.m13()) &&
           std::isfinite(matrix.m21()) && std::isfinite(matrix.m22()) && std::isfinite(matrix.m23()) &&
           std::isfinite(matrix.m31()) && std::isfinite(matrix.m32()) && std::isfinite(matrix.m33());
}

bool PDFGeometryUtils::isRegularMatrix(const QTransform& matrix)
{
    return isFiniteAffineMatrix(matrix) && matrix.isInvertible();
}

}   // namespace pdf
