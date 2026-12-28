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

#include "pdfscannedpagecodec.h"
#include "pdfexception.h"
#include "pdfimageconversion.h"
#include "pdfjpegerrormanager.h"
#include "pdfoperationcontrol.h"

#include <QFile>
#include <QRect>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include <zlib.h>

namespace pdf
{

// ------------------------------------------------------------------ PDFScannedPageRow

qsizetype PDFScannedPageRow::getSize(Color color, int width)
{
    return color == Color::BlackAndWhite ? (qsizetype(width) + 7) / 8 : qsizetype(width) * getChannels(color);
}

PDFScannedPage::Color PDFScannedPageRow::getLesser(Color first, Color second)
{
    if (first == Color::BlackAndWhite || second == Color::BlackAndWhite)
    {
        return Color::BlackAndWhite;
    }
    return first == Color::Grayscale || second == Color::Grayscale ? Color::Grayscale : Color::Color;
}

int PDFScannedPageRow::getLightness(int red, int green, int blue)
{
    return (std::max({ red, green, blue }) + std::min({ red, green, blue }) + 1) / 2;
}

void PDFScannedPageRow::convert(Color sourceColor, const uchar* source, Color targetColor, uchar* target, int width, int threshold)
{
    if (sourceColor == targetColor)
    {
        std::memcpy(target, source, size_t(getSize(sourceColor, width)));
        return;
    }

    if (targetColor == Color::Grayscale)
    {
        Q_ASSERT(sourceColor == Color::Color);
        for (int x = 0; x < width; ++x, source += 3)
        {
            target[x] = uchar(qGray(source[0], source[1], source[2]));
        }
        return;
    }

    Q_ASSERT(targetColor == Color::BlackAndWhite);
    std::memset(target, 0, size_t(getSize(targetColor, width)));
    for (int x = 0; x < width; ++x)
    {
        const int lightness = sourceColor == Color::Color ? getLightness(source[3 * x], source[3 * x + 1], source[3 * x + 2]) : source[x];
        if (lightness < threshold)
        {
            target[x >> 3] |= uchar(0x80 >> (x & 7));
        }
    }
}

void PDFScannedPageRow::expand(Color color, const uchar* source, uchar* target, int width)
{
    if (color != Color::BlackAndWhite)
    {
        std::memcpy(target, source, size_t(getSize(color, width)));
        return;
    }
    for (int x = 0; x < width; ++x)
    {
        target[x] = (source[x >> 3] & (0x80 >> (x & 7))) ? 0 : 255;
    }
}

// ------------------------------------------------------------------ PDFScannedPageRowReader

double PDFScannedPageRowReader::getDotsPerInch(qint32 dotsPerMeter)
{
    // The header has whole pixels per meter: 300 dpi are 11811 (299.9994 dpi), 75 dpi are 2953 (75.006 dpi). A value,
    // which a whole number of dpi rounds to, is that number.
    const double dotsPerInch = dotsPerMeter / INCHES_PER_METER;
    const double wholeDotsPerInch = std::round(dotsPerInch);
    return std::round(wholeDotsPerInch * INCHES_PER_METER) == dotsPerMeter || std::floor(wholeDotsPerInch * INCHES_PER_METER) == dotsPerMeter ? wholeDotsPerInch : dotsPerInch;
}

bool PDFScannedPageRowReader::open(PDFScannedRawPage* rawPage, QString* errorMessage)
{
    m_rawPage = rawPage;
    if (rawPage->data.hasFailed())
    {
        *errorMessage = rawPage->data.getErrorMessage();
        return false;
    }
    if (rawPage->data.getSize() == 0)
    {
        *errorMessage = PDFScannedPageCoder::tr("The scanner has sent an empty page.");
        return false;
    }
    return rawPage->format == PDFScannedRawPage::Format::Rows ? openRows(errorMessage) : openBmp(errorMessage);
}

bool PDFScannedPageRowReader::setSize(qint64 width, qint64 height, qint64 offset, qint64 stride, qint64 rowSize, QString* errorMessage)
{
    const bool isTooWide = width > PDFScannedPageCoder::MAXIMUM_SIDE;
    if (width <= 0 || height < 0 || stride < rowSize || (!isTooWide && stride > PDFScannedRawData::MAXIMUM_SIZE))
    {
        *errorMessage = PDFScannedPageCoder::tr("The scanner has sent a page, which cannot be read.");
        return false;
    }

    // The height is not known: as many rows as there are (the padding of the last one may be missing)
    const qint64 available = m_rawPage->data.getSize() - offset;
    m_isHeightKnown = height > 0;
    if (height == 0 && available > 0)
    {
        height = (available + stride - rowSize) / stride;
    }

    // Both sides are checked first: their product and the size of the data then fit into 64 bits. The rows, which are
    // there, are counted by a division, which bears any height of a damaged header.
    if (isTooWide || height > PDFScannedPageCoder::MAXIMUM_SIDE || width * height > PDFScannedPageCoder::MAXIMUM_PIXEL_COUNT)
    {
        m_isTooLarge = height > 0 && available >= rowSize && (available - rowSize) / stride + 1 >= height;
        *errorMessage = PDFScannedPageCoder::tr("The scanned page is too large.");
        return false;
    }
    if (height == 0 || (height - 1) * stride + rowSize > available)
    {
        *errorMessage = PDFScannedPageCoder::tr("The scanner has not sent the whole page.");
        return false;
    }

    m_size = QSize(int(width), int(height));
    m_offset = offset;
    m_stride = stride;
    m_buffer.resize(size_t(rowSize));
    return true;
}

bool PDFScannedPageRowReader::openRows(QString* errorMessage)
{
    const int bits = m_rawPage->bitsPerSample;
    const int channels = m_rawPage->channels;
    if (channels == 1 && bits == 1)
    {
        m_layout = Layout::Bits;
        m_color = PDFScannedPage::Color::BlackAndWhite;
        m_isOneBlack = m_rawPage->isOneBlack;
    }
    else if (channels == 1 && (bits == 8 || bits == 16))
    {
        m_layout = bits == 8 ? Layout::Gray8 : Layout::Gray16;
        m_color = PDFScannedPage::Color::Grayscale;
    }
    else if (channels == 3 && (bits == 8 || bits == 16))
    {
        m_layout = bits == 8 ? Layout::Rgb8 : Layout::Rgb16;
        m_color = PDFScannedPage::Color::Color;
    }
    else
    {
        *errorMessage = PDFScannedPageCoder::tr("The scanner has sent a page, which cannot be read.");
        return false;
    }

    // The width is 32 bits, at most 48 bits a pixel
    const qint64 width = m_rawPage->size.width();
    return setSize(width, std::max(m_rawPage->size.height(), 0), 0, m_rawPage->bytesPerLine, (width * channels * bits + 7) / 8, errorMessage);
}

void PDFScannedPageRowReader::setPalette(const QByteArray& palette, int entrySize, int bitCount)
{
    // An index without its entry is black
    m_palette.fill(qRgb(0, 0, 0));
    const int count = int(palette.size() / entrySize);
    bool isUniform = true;
    bool isGray = true;
    for (int i = 0; i < count; ++i)
    {
        const uchar* entry = reinterpret_cast<const uchar*>(palette.constData()) + qsizetype(i) * entrySize;
        m_palette[size_t(i)] = qRgb(entry[2], entry[1], entry[0]);
        isUniform = isUniform && m_palette[size_t(i)] == m_palette[0];
        isGray = isGray && entry[0] == entry[1] && entry[1] == entry[2];
    }
    if (isUniform)
    {
        // A palette of one color says nothing (a driver has not filled it): the scale from black to white
        const int last = (1 << bitCount) - 1;
        for (int i = 0; i <= last; ++i)
        {
            const int gray = i * 255 / last;
            m_palette[size_t(i)] = qRgb(gray, gray, gray);
        }
        isGray = true;
    }

    m_bitCount = bitCount;
    m_layout = Layout::Palette;
    m_color = isGray ? PDFScannedPage::Color::Grayscale : PDFScannedPage::Color::Color;
    const QRgb black = qRgb(0, 0, 0);
    const QRgb white = qRgb(255, 255, 255);
    if (bitCount == 1 && ((m_palette[0] == black && m_palette[1] == white) || (m_palette[0] == white && m_palette[1] == black)))
    {
        m_layout = Layout::Bits;
        m_color = PDFScannedPage::Color::BlackAndWhite;
        m_isOneBlack = m_palette[1] == black;
    }
}

bool PDFScannedPageRowReader::openBmp(QString* errorMessage)
{
    // BITMAPFILEHEADER (14 bytes), then BITMAPCOREHEADER (12 bytes) or BITMAPINFOHEADER (40 bytes) and its longer
    // versions, then the masks of the colors or the palette
    static constexpr int FILE_HEADER_SIZE = 14;
    static constexpr int CORE_HEADER_SIZE = 12;
    static constexpr int INFO_HEADER_SIZE = 40;
    static constexpr int MAXIMUM_INFO_HEADER_SIZE = 124;
    static constexpr int MASKS_OFFSET = FILE_HEADER_SIZE + INFO_HEADER_SIZE;
    static constexpr int MASKS_SIZE = 12;
    static constexpr quint32 COMPRESSION_NONE = 0;
    static constexpr quint32 COMPRESSION_BIT_FIELDS = 3;

    std::array<uchar, FILE_HEADER_SIZE + MAXIMUM_INFO_HEADER_SIZE> header = { };
    m_rawPage->data.seek(0);
    const qint64 headerSize = m_rawPage->data.read(header.data(), qint64(header.size()));
    const quint32 infoSize = qFromLittleEndian<quint32>(header.data() + FILE_HEADER_SIZE);
    const bool isCore = infoSize == CORE_HEADER_SIZE;
    const QString unreadable = PDFScannedPageCoder::tr("The scanner has sent a page, which cannot be read.");
    if (header[0] != 'B' || header[1] != 'M' || (!isCore && (infoSize < INFO_HEADER_SIZE || infoSize > MAXIMUM_INFO_HEADER_SIZE)) || headerSize < qint64(FILE_HEADER_SIZE + infoSize))
    {
        *errorMessage = unreadable;
        return false;
    }

    qint64 width = 0;
    qint64 height = 0;
    int bitCount = 0;
    quint32 compression = COMPRESSION_NONE;
    quint32 usedColors = 0;
    if (isCore)
    {
        width = qFromLittleEndian<quint16>(header.data() + 18);
        height = qFromLittleEndian<quint16>(header.data() + 20);
        bitCount = qFromLittleEndian<quint16>(header.data() + 24);
    }
    else
    {
        width = qFromLittleEndian<qint32>(header.data() + 18);
        height = qFromLittleEndian<qint32>(header.data() + 22);
        bitCount = qFromLittleEndian<quint16>(header.data() + 28);
        compression = qFromLittleEndian<quint32>(header.data() + 30);
        m_headerResolution = QPointF(getDotsPerInch(qFromLittleEndian<qint32>(header.data() + 38)), getDotsPerInch(qFromLittleEndian<qint32>(header.data() + 42)));
        usedColors = qFromLittleEndian<quint32>(header.data() + 46);
    }

    // A negative height (in 64 bits also the smallest number of 32 bits): the rows come from the top
    m_isBottomUp = height >= 0;
    height = std::abs(height);

    const bool isPalette = bitCount == 1 || bitCount == 4 || bitCount == 8;
    const bool hasMasks = bitCount == 32 && compression == COMPRESSION_BIT_FIELDS;
    if ((!isPalette && bitCount != 24 && bitCount != 32) || (compression != COMPRESSION_NONE && !hasMasks) || width <= 0)
    {
        *errorMessage = unreadable;
        return false;
    }

    const qint64 paletteOffset = FILE_HEADER_SIZE + qint64(infoSize) + (hasMasks && infoSize == INFO_HEADER_SIZE ? MASKS_SIZE : 0);
    const int entrySize = isCore ? 3 : 4;
    qint64 entryCount = 0;
    if (isPalette)
    {
        const qint64 largestCount = qint64(1) << bitCount;
        entryCount = usedColors == 0 || usedColors > largestCount ? largestCount : qint64(usedColors);
    }

    // The position of the rows, 0 = right after the palette; a palette, which reaches into the rows, is shorter
    qint64 offset = qFromLittleEndian<quint32>(header.data() + 10);
    if (offset == 0)
    {
        offset = paletteOffset + entryCount * entrySize;
    }
    if (offset < paletteOffset)
    {
        *errorMessage = unreadable;
        return false;
    }
    entryCount = std::min(entryCount, (offset - paletteOffset) / entrySize);

    // Every row takes a multiple of 4 bytes
    const qint64 stride = (width * bitCount + 31) / 32 * 4;
    if (!setSize(width, height, offset, stride, (width * bitCount + 7) / 8, errorMessage))
    {
        return false;
    }

    if (isPalette)
    {
        // The palette is before the rows, which are in the data (setSize)
        QByteArray palette(qsizetype(entryCount * entrySize), '\0');
        if (!m_rawPage->data.seek(paletteOffset) || m_rawPage->data.read(palette.data(), palette.size()) != palette.size())
        {
            *errorMessage = unreadable;
            return false;
        }
        setPalette(palette, entrySize, bitCount);
        return true;
    }

    m_color = PDFScannedPage::Color::Color;
    m_layout = bitCount == 24 ? Layout::Bgr24 : Layout::Bgrx32;
    m_colorShifts = { 16, 8, 0 };
    if (hasMasks)
    {
        for (size_t i = 0; i < m_colorShifts.size(); ++i)
        {
            const quint32 mask = qFromLittleEndian<quint32>(header.data() + MASKS_OFFSET + 4 * i);
            m_colorShifts[i] = int(qCountTrailingZeroBits(mask));
            if (mask == 0 || mask >> m_colorShifts[i] != 0xFF)
            {
                *errorMessage = unreadable;
                return false;
            }
        }
    }
    return true;
}

bool PDFScannedPageRowReader::readRow(int row, uchar* samples)
{
    const qint64 dataRow = m_isBottomUp ? qint64(m_size.height()) - 1 - row : row;
    if (!m_rawPage->data.seek(m_offset + dataRow * m_stride) || m_rawPage->data.read(m_buffer.data(), qint64(m_buffer.size())) != qint64(m_buffer.size()))
    {
        return false;
    }

    const int width = m_size.width();
    const uchar* source = m_buffer.data();
    switch (m_layout)
    {
        case Layout::Bits:
        {
            const uchar inversion = m_isOneBlack ? 0 : 0xFF;
            for (size_t i = 0; i < m_buffer.size(); ++i)
            {
                samples[i] = uchar(source[i] ^ inversion);
            }
            break;
        }

        case Layout::Palette:
        {
            const int pixelsPerByte = 8 / m_bitCount;
            const int mask = (1 << m_bitCount) - 1;
            for (int x = 0; x < width; ++x)
            {
                const int shift = 8 - m_bitCount * (x % pixelsPerByte + 1);
                const QRgb color = m_palette[size_t((source[x / pixelsPerByte] >> shift) & mask)];
                if (m_color == PDFScannedPage::Color::Grayscale)
                {
                    samples[x] = uchar(qRed(color));
                }
                else
                {
                    samples[3 * x] = uchar(qRed(color));
                    samples[3 * x + 1] = uchar(qGreen(color));
                    samples[3 * x + 2] = uchar(qBlue(color));
                }
            }
            break;
        }

        case Layout::Gray8:
        case Layout::Rgb8:
            std::memcpy(samples, source, m_buffer.size());
            break;

        case Layout::Gray16:
        case Layout::Rgb16:
            for (size_t i = 0; i < m_buffer.size() / 2; ++i)
            {
                // 65535 is 255, the closest value
                quint16 sample = 0;
                std::memcpy(&sample, source + 2 * i, sizeof(sample));
                samples[i] = uchar((quint32(sample) + 128) / 257);
            }
            break;

        case Layout::Bgr24:
            for (int x = 0; x < width; ++x, source += 3, samples += 3)
            {
                samples[0] = source[2];
                samples[1] = source[1];
                samples[2] = source[0];
            }
            break;

        case Layout::Bgrx32:
            for (int x = 0; x < width; ++x, source += 4, samples += 3)
            {
                const quint32 pixel = qFromLittleEndian<quint32>(source);
                samples[0] = uchar(pixel >> m_colorShifts[0]);
                samples[1] = uchar(pixel >> m_colorShifts[1]);
                samples[2] = uchar(pixel >> m_colorShifts[2]);
            }
            break;
    }
    return true;
}

// ------------------------------------------------------------------ PDFScannedPageThreshold

int PDFScannedPageThreshold::calculate(PDFScannedPageRowReader* reader, const PDFOperationControl* control)
{
    const QSize size = reader->getSize();
    const bool isColor = reader->getColor() == PDFScannedPage::Color::Color;
    int step = 1;
    while (qint64(size.width()) * size.height() / (qint64(step) * step) > SAMPLE_PIXEL_COUNT)
    {
        ++step;
    }

    // A gray value is its own lightness
    QImage sample((size.width() + step - 1) / step, (size.height() + step - 1) / step, QImage::Format_Grayscale8);
    std::vector<uchar> row(size_t(PDFScannedPageRow::getSize(reader->getColor(), size.width())));
    for (int y = 0; y < sample.height(); ++y)
    {
        if (PDFOperationControl::isOperationCanceled(control) || !reader->readRow(y * step, row.data()))
        {
            return -1;
        }
        uchar* target = sample.scanLine(y);
        for (int x = 0; x < sample.width(); ++x)
        {
            const uchar* source = row.data() + size_t(x) * size_t(step) * (isColor ? 3 : 1);
            target[x] = isColor ? uchar(PDFScannedPageRow::getLightness(source[0], source[1], source[2])) : *source;
        }
    }

    PDFImageConversion conversion;
    conversion.setImage(std::move(sample));
    conversion.setConversionMethod(PDFImageConversion::ConversionMethod::Automatic);
    conversion.setOperationControl(control);
    return conversion.convert() ? conversion.getThreshold() : -1;
}

// ------------------------------------------------------------------ PDFScannedPageScaler

PDFScannedPageScaler::PDFScannedPageScaler(QSize sourceSize, QSize targetSize, int channels) :
    m_sourceSize(sourceSize),
    m_targetSize(targetSize),
    m_channels(channels),
    m_columns(size_t(sourceSize.width())),
    m_line(size_t(targetSize.width()) * size_t(channels)),
    m_row(m_line.size()),
    m_nextRow(m_line.size()),
    m_image(targetSize, channels == 1 ? QImage::Format_Grayscale8 : QImage::Format_RGB32)
{
    for (int x = 0; x < sourceSize.width(); ++x)
    {
        m_columns[size_t(x)] = getShare(x, sourceSize.width(), targetSize.width());
    }
}

QSize PDFScannedPageScaler::getTargetSize(QSize sourceSize, QSize maximumSize)
{
    if (sourceSize.width() <= maximumSize.width() && sourceSize.height() <= maximumSize.height())
    {
        return sourceSize;
    }
    return sourceSize.scaled(maximumSize, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)).boundedTo(sourceSize);
}

PDFScannedPageScaler::Share PDFScannedPageScaler::getShare(qint64 index, qint64 sourceLength, qint64 targetLength)
{
    // In the unit 1 / (source length x target length) of the side: a sample takes targetLength, a pixel of the result
    // sourceLength; the result is not larger, so a sample reaches at most into two pixels
    const qint64 start = index * targetLength;
    const qint64 end = start + targetLength;
    Share share;
    share.target = int(start / sourceLength);
    const qint64 boundary = (qint64(share.target) + 1) * sourceLength;
    share.weight = quint32(std::min(end, boundary) - start);
    share.nextWeight = quint32(std::max<qint64>(end - boundary, 0));
    return share;
}

void PDFScannedPageScaler::addToRow(std::vector<quint64>& row, quint32 weight) const
{
    for (size_t i = 0; i < row.size(); ++i)
    {
        row[i] += quint64(m_line[i]) * weight;
    }
}

void PDFScannedPageScaler::addRow(const uchar* samples)
{
    // At most 255 x 65500 in 32 bits
    std::fill(m_line.begin(), m_line.end(), 0);
    for (const Share& share : m_columns)
    {
        quint32* target = m_line.data() + size_t(share.target) * size_t(m_channels);
        for (int i = 0; i < m_channels; ++i, ++samples)
        {
            target[i] += *samples * share.weight;
            if (share.nextWeight > 0)
            {
                target[m_channels + i] += *samples * share.nextWeight;
            }
        }
    }

    const Share share = getShare(m_sourceRow, m_sourceSize.height(), m_targetSize.height());
    addToRow(m_row, share.weight);
    if (share.nextWeight > 0)
    {
        addToRow(m_nextRow, share.nextWeight);
    }

    ++m_sourceRow;
    if (qint64(m_sourceRow) * m_targetSize.height() >= (qint64(m_targetRow) + 1) * m_sourceSize.height())
    {
        finishRow();
    }
}

void PDFScannedPageScaler::finishRow()
{
    const quint64 area = quint64(m_sourceSize.width()) * quint64(m_sourceSize.height());
    uchar* line = m_image.scanLine(m_targetRow);
    if (m_channels == 1)
    {
        for (int x = 0; x < m_targetSize.width(); ++x)
        {
            line[x] = uchar((m_row[size_t(x)] + area / 2) / area);
        }
    }
    else
    {
        QRgb* pixels = reinterpret_cast<QRgb*>(line);
        for (int x = 0; x < m_targetSize.width(); ++x)
        {
            const quint64* sums = m_row.data() + 3 * size_t(x);
            pixels[x] = qRgb(int((sums[0] + area / 2) / area), int((sums[1] + area / 2) / area), int((sums[2] + area / 2) / area));
        }
    }
    m_row.swap(m_nextRow);
    std::fill(m_nextRow.begin(), m_nextRow.end(), 0);
    ++m_targetRow;
}

// ------------------------------------------------------------------ PDFScannedPageBlankDetector

PDFScannedPageBlankDetector::PDFScannedPageBlankDetector(QSize size, double resolutionX, double resolutionY) :
    m_scaler(size, getGridSize(size, resolutionX, resolutionY), 1),
    m_row(size_t(size.width()))
{
    static constexpr double MILLIMETERS_PER_INCH = 25.4;
    const QSize gridSize = m_scaler.getImage().size();
    m_cellWidth = size.width() / resolutionX * MILLIMETERS_PER_INCH / gridSize.width();
    m_cellHeight = size.height() / resolutionY * MILLIMETERS_PER_INCH / gridSize.height();
}

QSize PDFScannedPageBlankDetector::getGridSize(QSize size, double resolutionX, double resolutionY)
{
    const int width = std::min(qCeil(size.width() / resolutionX * CELL_RESOLUTION), MAXIMUM_GRID_SIDE);
    const int height = std::min(qCeil(size.height() / resolutionY * CELL_RESOLUTION), MAXIMUM_GRID_SIDE);
    return QSize(width, height).boundedTo(size).expandedTo(QSize(1, 1));
}

void PDFScannedPageBlankDetector::addRow(const uchar* samples, PDFScannedPage::Color color)
{
    // The darkest channel: a mark of a highlighter is light for the eye, but dark in one of the channels
    if (color == PDFScannedPage::Color::Color)
    {
        for (uchar& sample : m_row)
        {
            sample = std::min({ samples[0], samples[1], samples[2] });
            samples += 3;
        }
    }
    else
    {
        PDFScannedPageRow::expand(color, samples, m_row.data(), int(m_row.size()));
    }
    m_scaler.addRow(m_row.data());
}

int PDFScannedPageBlankDetector::getPercentile(const QImage& cells, const QRect& rect, int percentage)
{
    std::array<int, 256> histogram = { };
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        const uchar* line = cells.constScanLine(y);
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            ++histogram[line[x]];
        }
    }

    const qint64 limit = qint64(rect.width()) * rect.height() * percentage / 100;
    qint64 count = 0;
    for (int i = 0; i < 256; ++i)
    {
        count += histogram[size_t(i)];
        if (count > limit)
        {
            return i;
        }
    }
    return 255;
}

std::vector<uchar> PDFScannedPageBlankDetector::getDarkCells() const
{
    static constexpr int PAPER_PERCENTILE = 90;
    static constexpr int TILE_PERCENTILE = 75;

    const QImage& cells = m_scaler.getImage();
    const int paper = getPercentile(cells, cells.rect(), PAPER_PERCENTILE);
    if (paper < MINIMUM_PAPER)
    {
        return std::vector<uchar>();
    }

    std::vector<uchar> darkCells(size_t(cells.width()) * size_t(cells.height()), 0);
    const int tileWidth = std::max(qRound(TILE_SIDE / m_cellWidth), 1);
    const int tileHeight = std::max(qRound(TILE_SIDE / m_cellHeight), 1);
    for (int top = 0; top < cells.height(); top += tileHeight)
    {
        for (int left = 0; left < cells.width(); left += tileWidth)
        {
            // The light of a scanner is not even: a tile has its own paper, which cannot be much darker (a gray area)
            const QRect tile = QRect(left, top, tileWidth, tileHeight).intersected(cells.rect());
            const int tilePaper = std::max(getPercentile(cells, tile, TILE_PERCENTILE), paper - MAXIMUM_PAPER_FALL);
            for (int y = tile.top(); y <= tile.bottom(); ++y)
            {
                const uchar* line = cells.constScanLine(y);
                for (int x = tile.left(); x <= tile.right(); ++x)
                {
                    darkCells[size_t(y) * size_t(cells.width()) + size_t(x)] = line[x] < tilePaper - INK_CONTRAST ? 1 : 0;
                }
            }
        }
    }
    return darkCells;
}

PDFScannedPageBlankDetector::Spot PDFScannedPageBlankDetector::takeSpot(std::vector<uchar>& cells, int index) const
{
    const QSize size = m_scaler.getImage().size();
    Spot spot;
    spot.cells = { index };
    cells[size_t(index)] = 0;
    for (size_t i = 0; i < spot.cells.size(); ++i)
    {
        const int x = spot.cells[i] % size.width();
        const int y = spot.cells[i] / size.width();

        spot.rect |= QRect(x, y, 1, 1);
        const double distance = std::min({ (x + 0.5) * m_cellWidth, (size.width() - x - 0.5) * m_cellWidth, (y + 0.5) * m_cellHeight, (size.height() - y - 0.5) * m_cellHeight });
        spot.depth = std::max(spot.depth, distance);

        for (int neighborY = std::max(y - 1, 0); neighborY <= std::min(y + 1, size.height() - 1); ++neighborY)
        {
            for (int neighborX = std::max(x - 1, 0); neighborX <= std::min(x + 1, size.width() - 1); ++neighborX)
            {
                const int neighbor = neighborY * size.width() + neighborX;
                if (cells[size_t(neighbor)])
                {
                    cells[size_t(neighbor)] = 0;
                    spot.cells.push_back(neighbor);
                }
            }
        }
    }
    return spot;
}

std::array<PDFScannedPageBlankDetector::Edge, 4> PDFScannedPageBlankDetector::getEdges() const
{
    const int width = m_scaler.getImage().width();
    const int height = m_scaler.getImage().height();
    return { Edge{ width, 0, 1, width, m_cellWidth, m_cellHeight },
             Edge{ width, (height - 1) * width, 1, -width, m_cellWidth, m_cellHeight },
             Edge{ height, 0, width, 1, m_cellHeight, m_cellWidth },
             Edge{ height, width - 1, width, -1, m_cellHeight, m_cellWidth } };
}

bool PDFScannedPageBlankDetector::isShadow(const std::vector<int>& depths, int begin, int end, const Edge& edge)
{
    // What is not deeper than the gap is nothing readable: the last pixels of a scanner, the remains of cut letters
    const int gap = std::max(qRound(EDGE_GAP / edge.cellDepth), 1);
    if (*std::max_element(depths.cbegin() + begin, depths.cbegin() + end) <= gap)
    {
        return true;
    }

    // The dark corner, which the lid does not cover, or a folded one: it only falls from the corner of the page
    int lowestFromBegin = depths[size_t(begin)];
    int lowestFromEnd = depths[size_t(end - 1)];
    bool isFallingFromBegin = begin <= gap;
    bool isFallingFromEnd = end >= edge.length - gap;
    for (int i = begin; i < end; ++i)
    {
        const int fromBegin = depths[size_t(i)];
        const int fromEnd = depths[size_t(begin + end - 1 - i)];
        isFallingFromBegin = isFallingFromBegin && fromBegin <= lowestFromBegin + 1;
        isFallingFromEnd = isFallingFromEnd && fromEnd <= lowestFromEnd + 1;
        lowestFromBegin = std::min(lowestFromBegin, fromBegin);
        lowestFromEnd = std::min(lowestFromEnd, fromEnd);
    }
    if (isFallingFromBegin || isFallingFromEnd)
    {
        return true;
    }

    // A long stripe or wedge. Letters on a line or cut by the edge are short, or their border jumps up and down.
    if ((end - begin) * edge.cellLength < BORDER_LENGTH)
    {
        return false;
    }
    const int jump = std::max(qRound(SHADOW_JUMP / edge.cellDepth), 1);
    for (int i = begin + 1; i < end; ++i)
    {
        if (std::abs(depths[size_t(i)] - depths[size_t(i - 1)]) > jump)
        {
            return false;
        }
    }
    return true;
}

void PDFScannedPageBlankDetector::clearShadows(const std::vector<uchar>& darkCells, std::vector<uchar>& cells, const Edge& edge, double borderDepth) const
{
    const int cellCount = int(darkCells.size()) / edge.length;
    const int largestDepth = std::min(int(borderDepth / edge.cellDepth), cellCount);
    const int gap = std::max(qRound(EDGE_GAP / edge.cellDepth), 1);
    const int cornerLength = int(borderDepth / edge.cellLength);

    // How far the dark reaches from the edge, 0 = the edge is light
    std::vector<int> depths(size_t(edge.length), 0);
    for (int i = 0; i < edge.length; ++i)
    {
        const int start = edge.origin + i * edge.alongStep;
        int depth = 0;
        while (depth < std::min(gap, cellCount) && !darkCells[size_t(start + depth * edge.depthStep)])
        {
            ++depth;
        }
        const int first = depth;
        while (depth < std::min(largestDepth + 1, cellCount) && darkCells[size_t(start + depth * edge.depthStep)])
        {
            ++depth;
        }
        depths[size_t(i)] = depth > first ? depth : 0;
    }

    // The border of a soft shadow is frayed by the noise of the scanner: the middle one of the neighbors is its depth. The
    // letters are wider.
    const std::vector<int> rawDepths = depths;
    for (int i = NOISE_NEIGHBORS; i + NOISE_NEIGHBORS < edge.length; ++i)
    {
        std::array<int, 2 * NOISE_NEIGHBORS + 1> neighbors = { };
        std::copy_n(rawDepths.cbegin() + i - NOISE_NEIGHBORS, neighbors.size(), neighbors.begin());
        std::nth_element(neighbors.begin(), neighbors.begin() + NOISE_NEIGHBORS, neighbors.end());
        depths[size_t(i)] = neighbors[NOISE_NEIGHBORS];
    }

    for (int begin = 0; begin < edge.length;)
    {
        int end = begin;
        while (end < edge.length && depths[size_t(end)] > 0)
        {
            ++end;
        }
        if (begin == end)
        {
            ++begin;
            continue;
        }

        // Next to a corner the dark may be the shadow of the other edge, which goes on along that one: it is not a part of
        // this shadow. Elsewhere it is a picture, which reaches the edge: what is deeper than a border stays.
        int shadowBegin = begin;
        int shadowEnd = end;
        while (shadowBegin < std::min(end, cornerLength) && depths[size_t(shadowBegin)] > largestDepth)
        {
            ++shadowBegin;
        }
        while (shadowEnd > std::max(shadowBegin, edge.length - cornerLength) && depths[size_t(shadowEnd - 1)] > largestDepth)
        {
            --shadowEnd;
        }
        if (shadowBegin == shadowEnd || isShadow(depths, shadowBegin, shadowEnd, edge))
        {
            // The border of a shadow is soft, its noise goes with it
            for (int i = begin; i < end; ++i)
            {
                const int depth = std::min(depths[size_t(i)] + gap, largestDepth);
                for (int j = 0; j < depth; ++j)
                {
                    cells[size_t(edge.origin + i * edge.alongStep + j * edge.depthStep)] = 0;
                }
            }
        }
        begin = end;
    }
}

bool PDFScannedPageBlankDetector::isPaperEdge(const Spot& spot, double borderDepth) const
{
    const int width = m_scaler.getImage().width();
    const bool isHorizontal = spot.rect.width() * m_cellWidth >= spot.rect.height() * m_cellHeight;
    const int count = isHorizontal ? spot.rect.width() : spot.rect.height();
    const double cellLength = isHorizontal ? m_cellWidth : m_cellHeight;
    const double cellDepth = isHorizontal ? m_cellHeight : m_cellWidth;
    if (spot.depth > borderDepth || count * cellLength < BORDER_LENGTH || double(spot.cells.size()) / count * cellDepth > PAPER_EDGE_WIDTH)
    {
        return false;
    }

    // The first and the last cell of the line at each place along it
    std::vector<std::pair<int, int>> ranges(size_t(count), std::make_pair(std::numeric_limits<int>::max(), 0));
    for (const int cell : spot.cells)
    {
        const int x = cell % width - spot.rect.left();
        const int y = cell / width - spot.rect.top();
        std::pair<int, int>& range = ranges[size_t(isHorizontal ? x : y)];
        range.first = std::min(range.first, isHorizontal ? y : x);
        range.second = std::max(range.second, isHorizontal ? y : x);
    }

    // The straight line nearest to the middles of the ranges: letters on a line and the stroke of a pen go away from it
    double sumX = 0.0;
    double sumY = 0.0;
    double sumXX = 0.0;
    double sumXY = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double middle = (ranges[size_t(i)].first + ranges[size_t(i)].second) / 2.0;
        sumX += i;
        sumY += middle;
        sumXX += double(i) * i;
        sumXY += i * middle;
    }
    const double divisor = count * sumXX - sumX * sumX;
    const double slope = divisor > 0.0 ? (count * sumXY - sumX * sumY) / divisor : 0.0;
    const double offset = (sumY - slope * sumX) / count;

    // A cell is the rounding of a skewed line, the rest is a half of its width
    const double maximumDistance = 1.0 + 0.5 * PAPER_EDGE_WIDTH / cellDepth;
    for (int i = 0; i < count; ++i)
    {
        const double middle = offset + slope * i;
        if (middle - ranges[size_t(i)].first > maximumDistance || ranges[size_t(i)].second - middle > maximumDistance)
        {
            return false;
        }
    }
    return true;
}

bool PDFScannedPageBlankDetector::isBlank() const
{
    std::vector<uchar> cells = getDarkCells();
    if (cells.empty())
    {
        return false;
    }

    // The border of a small page (a receipt, a card) is narrower
    const QSize size = m_scaler.getImage().size();
    const double borderDepth = std::min(BORDER_DEPTH, 0.1 * std::min(size.width() * m_cellWidth, size.height() * m_cellHeight));
    const std::vector<uchar> darkCells = cells;
    for (const Edge& edge : getEdges())
    {
        clearShadows(darkCells, cells, edge, borderDepth);
    }
    int speckCount = 0;
    for (size_t i = 0; i < cells.size(); ++i)
    {
        if (!cells[i])
        {
            continue;
        }

        const Spot spot = takeSpot(cells, int(i));
        if (isPaperEdge(spot, borderDepth))
        {
            continue;
        }
        if (spot.cells.size() >= size_t(SPECK_CELLS) || ++speckCount > MAXIMUM_SPECKS)
        {
            return false;
        }
    }
    return true;
}

// ------------------------------------------------------------------ PDFScannedPageFileWriter

PDFScannedPageFileWriter::PDFScannedPageFileWriter() = default;
PDFScannedPageFileWriter::~PDFScannedPageFileWriter() = default;

bool PDFScannedPageFileWriter::open(const QString& filePath)
{
    m_file = std::make_unique<QFile>(filePath);
    m_hasFailed = !m_file->open(QIODevice::WriteOnly);
    return !m_hasFailed;
}

void PDFScannedPageFileWriter::write(const void* data, qint64 size)
{
    if (m_hasFailed)
    {
        return;
    }
    m_hasFailed = m_file->write(static_cast<const char*>(data), size) != size;
    m_section.checksum = quint32(crc32_z(m_section.checksum, static_cast<const Bytef*>(data), size_t(size)));
    m_section.size += size;
}

PDFScannedPage::Section PDFScannedPageFileWriter::finishSection()
{
    const PDFScannedPage::Section section = m_section;
    m_section = PDFScannedPage::Section();
    m_section.offset = section.offset + section.size;
    return section;
}

bool PDFScannedPageFileWriter::close()
{
    // The last bytes are written now: a full disk is found here for a small page
    m_hasFailed = m_hasFailed || !m_file->flush();
    m_file->close();
    return !m_hasFailed;
}

QString PDFScannedPageFileWriter::getErrorMessage() const
{
    return PDFScannedPageCoder::tr("The scanned page cannot be stored: %1").arg(m_file ? m_file->errorString() : QString());
}

// ------------------------------------------------------------------ JPEG

/// Calls of libjpeg, its errors as PDFException
class PDFScannedPageJpegHelper
{
public:
    PDFScannedPageJpegHelper() = delete;

    /// Calls libjpeg by the function \sa PDFJpegErrorManager::call
    template<typename Function>
    static void call(PDFJpegErrorManager* errorManager, const Function& function)
    {
        if (!errorManager->call(function))
        {
            throw PDFException(errorManager->getMessage());
        }
    }
};

/// Writes the rows of a color or gray page as a JPEG
class PDFScannedPageJpegWriter : public PDFScannedPageRowWriter
{
public:
    explicit PDFScannedPageJpegWriter(PDFScannedPageFileWriter* file)
    {
        m_destination.file = file;
        m_codec.err = m_errorManager.get();
        PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_create_compress(&m_codec); });
        m_destination.manager.init_destination = &PDFScannedPageJpegWriter::initDestination;
        m_destination.manager.empty_output_buffer = &PDFScannedPageJpegWriter::emptyOutputBuffer;
        m_destination.manager.term_destination = &PDFScannedPageJpegWriter::terminateDestination;
        m_codec.dest = &m_destination.manager;
    }

    virtual ~PDFScannedPageJpegWriter() override
    {
        jpeg_destroy_compress(&m_codec);
    }

    void start(QSize size, PDFScannedPage::Color color, int quality, bool isColorSubsampled, QPointF resolution)
    {
        const bool isColor = color == PDFScannedPage::Color::Color;
        m_codec.image_width = JDIMENSION(size.width());
        m_codec.image_height = JDIMENSION(size.height());
        m_codec.input_components = PDFScannedPageRow::getChannels(color);
        m_codec.in_color_space = isColor ? JCS_RGB : JCS_GRAYSCALE;
        PDFScannedPageJpegHelper::call(&m_errorManager, [this, quality]()
        {
            jpeg_set_defaults(&m_codec);
            jpeg_set_quality(&m_codec, quality, TRUE);
        });
        if (isColor && !isColorSubsampled)
        {
            m_codec.comp_info[0].h_samp_factor = 1;
            m_codec.comp_info[0].v_samp_factor = 1;
        }

        // The tables of Huffman stay the default ones: optimize_coding would keep the coefficients of the whole page in
        // the memory. The density of JFIF is only for other programs, which take the picture out of the PDF.
        m_codec.density_unit = 1;
        m_codec.X_density = UINT16(qRound(resolution.x()));
        m_codec.Y_density = UINT16(qRound(resolution.y()));
        PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_start_compress(&m_codec, TRUE); });
    }

    virtual void writeRow(const uchar* samples) override
    {
        JSAMPROW row = const_cast<JSAMPROW>(samples);
        PDFScannedPageJpegHelper::call(&m_errorManager, [this, &row]() { jpeg_write_scanlines(&m_codec, &row, 1); });
    }

    virtual void finish() override
    {
        PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_finish_compress(&m_codec); });
    }

private:
    /// The destination of libjpeg; its first member is the structure libjpeg knows
    struct Destination
    {
        jpeg_destination_mgr manager = { };
        PDFScannedPageFileWriter* file = nullptr;
        std::array<JOCTET, 65536> buffer = { };
    };

    static void initDestination(j_compress_ptr codec)
    {
        Destination* destination = reinterpret_cast<Destination*>(codec->dest);
        destination->manager.next_output_byte = destination->buffer.data();
        destination->manager.free_in_buffer = destination->buffer.size();
    }

    static boolean emptyOutputBuffer(j_compress_ptr codec)
    {
        // The whole buffer, free_in_buffer is not valid here (libjpeg.txt); a failure is remembered by the file
        Destination* destination = reinterpret_cast<Destination*>(codec->dest);
        destination->file->write(destination->buffer.data(), qint64(destination->buffer.size()));
        initDestination(codec);
        return TRUE;
    }

    static void terminateDestination(j_compress_ptr codec)
    {
        Destination* destination = reinterpret_cast<Destination*>(codec->dest);
        destination->file->write(destination->buffer.data(), qint64(destination->buffer.size() - destination->manager.free_in_buffer));
    }

    jpeg_compress_struct m_codec = { };
    PDFJpegErrorManager m_errorManager;
    Destination m_destination;
};

std::unique_ptr<PDFScannedPageRowWriter> PDFScannedPageRowWriter::createJpeg(PDFScannedPageFileWriter* file, QSize size, PDFScannedPage::Color color, int quality, bool isColorSubsampled, QPointF resolution)
{
    std::unique_ptr<PDFScannedPageJpegWriter> writer = std::make_unique<PDFScannedPageJpegWriter>(file);
    writer->start(size, color, quality, isColorSubsampled, resolution);
    return writer;
}

/// Reads the rows of a JPEG in the memory
class PDFScannedPageJpegDecoder : public PDFScannedPageRowDecoder
{
public:
    PDFScannedPageJpegDecoder()
    {
        m_codec.err = m_errorManager.get();
        PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_create_decompress(&m_codec); });
    }

    virtual ~PDFScannedPageJpegDecoder() override
    {
        jpeg_destroy_decompress(&m_codec);
    }

    void start(const QByteArray* data, QSize size, PDFScannedPage::Color color, QSize minimumSize)
    {
        PDFScannedPageJpegHelper::call(&m_errorManager, [this, data]()
        {
            jpeg_mem_src(&m_codec, reinterpret_cast<const unsigned char*>(data->constData()), static_cast<unsigned long>(data->size()));
            jpeg_read_header(&m_codec, TRUE);
        });
        if (m_codec.image_width != JDIMENSION(size.width()) || m_codec.image_height != JDIMENSION(size.height()) || m_codec.num_components != PDFScannedPageRow::getChannels(color))
        {
            throw PDFException(PDFScannedPage::tr("The size of the picture is not the size of the page."));
        }
        m_codec.out_color_space = color == PDFScannedPage::Color::Color ? JCS_RGB : JCS_GRAYSCALE;

        // A smaller picture is decoded directly from the blocks, the rest is the work of the scaler
        m_codec.scale_num = 1;
        for (unsigned int denominator = 8; denominator >= 1; denominator /= 2)
        {
            m_codec.scale_denom = denominator;
            PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_calc_output_dimensions(&m_codec); });
            if (int(m_codec.output_width) >= minimumSize.width() && int(m_codec.output_height) >= minimumSize.height())
            {
                break;
            }
        }
        PDFScannedPageJpegHelper::call(&m_errorManager, [this]() { jpeg_start_decompress(&m_codec); });
    }

    virtual QSize getSize() const override { return QSize(int(m_codec.output_width), int(m_codec.output_height)); }

    virtual void readRow(uchar* samples) override
    {
        JSAMPROW row = samples;
        JDIMENSION rowCount = 0;
        PDFScannedPageJpegHelper::call(&m_errorManager, [this, &row, &rowCount]() { rowCount = jpeg_read_scanlines(&m_codec, &row, 1); });
        if (rowCount != 1)
        {
            throw PDFException(PDFScannedPage::tr("The picture is not complete."));
        }
    }

private:
    jpeg_decompress_struct m_codec = { };
    PDFJpegErrorManager m_errorManager;
};

std::unique_ptr<PDFScannedPageRowDecoder> PDFScannedPageRowDecoder::createJpeg(const QByteArray* data, QSize size, PDFScannedPage::Color color, QSize minimumSize)
{
    std::unique_ptr<PDFScannedPageJpegDecoder> decoder = std::make_unique<PDFScannedPageJpegDecoder>();
    decoder->start(data, size, color, minimumSize);
    return decoder;
}

// ------------------------------------------------------------------ Flate

/// The predictors of PNG (ISO/IEC 15948, 9.2)
class PDFScannedPagePredictor
{
public:
    PDFScannedPagePredictor() = delete;

    enum Filter
    {
        None,
        Sub,
        Up,
        Average,
        Paeth,
        FilterCount
    };

    /// Predicted value of a byte from the byte to the left, above and above to the left
    static int predict(int filter, int left, int up, int upLeft)
    {
        switch (filter)
        {
            case Sub:
                return left;
            case Up:
                return up;
            case Average:
                return (left + up) / 2;
            case Paeth:
            {
                const int estimate = left + up - upLeft;
                const int distanceLeft = std::abs(estimate - left);
                const int distanceUp = std::abs(estimate - up);
                const int distanceUpLeft = std::abs(estimate - upLeft);
                if (distanceLeft <= distanceUp && distanceLeft <= distanceUpLeft)
                {
                    return left;
                }
                return distanceUp <= distanceUpLeft ? up : upLeft;
            }
            default:
                return 0;
        }
    }

    /// Bytes from a byte to the same sample of the pixel to the left
    static size_t getPixelSize(PDFScannedPage::Color color) { return size_t(PDFScannedPageRow::getChannels(color)); }
};

/// Writes the rows by Flate, each with the predictor which leaves the smallest differences
class PDFScannedPageFlateWriter : public PDFScannedPageRowWriter
{
public:
    PDFScannedPageFlateWriter(PDFScannedPageFileWriter* file, QSize size, PDFScannedPage::Color color, int level) :
        m_file(file),
        m_pixelSize(PDFScannedPagePredictor::getPixelSize(color)),
        m_previousRow(size_t(PDFScannedPageRow::getSize(color, size.width())), 0),
        m_output(65536)
    {
        for (std::vector<uchar>& candidate : m_candidates)
        {
            candidate.resize(m_previousRow.size() + 1);
        }
        if (deflateInit(&m_stream, level) != Z_OK)
        {
            throw PDFException(PDFScannedPageCoder::tr("The compression cannot be started."));
        }
    }

    virtual ~PDFScannedPageFlateWriter() override
    {
        deflateEnd(&m_stream);
    }

    virtual void writeRow(const uchar* samples) override
    {
        // The heuristic of ISO/IEC 15948, 12.8: the smallest sum of the absolute differences
        int bestFilter = 0;
        quint64 bestSum = std::numeric_limits<quint64>::max();
        for (int filter = 0; filter < PDFScannedPagePredictor::FilterCount; ++filter)
        {
            uchar* candidate = m_candidates[size_t(filter)].data();
            *candidate++ = uchar(filter);
            quint64 sum = 0;
            for (size_t i = 0; i < m_previousRow.size(); ++i)
            {
                const int left = i >= m_pixelSize ? samples[i - m_pixelSize] : 0;
                const int upLeft = i >= m_pixelSize ? m_previousRow[i - m_pixelSize] : 0;
                candidate[i] = uchar(samples[i] - PDFScannedPagePredictor::predict(filter, left, m_previousRow[i], upLeft));
                sum += quint64(candidate[i] < 128 ? candidate[i] : 256 - candidate[i]);
            }
            if (sum < bestSum)
            {
                bestSum = sum;
                bestFilter = filter;
            }
        }

        std::vector<uchar>& best = m_candidates[size_t(bestFilter)];
        m_stream.next_in = best.data();
        m_stream.avail_in = uInt(best.size());
        deflateInput(Z_NO_FLUSH);
        std::memcpy(m_previousRow.data(), samples, m_previousRow.size());
    }

    virtual void finish() override
    {
        deflateInput(Z_FINISH);
    }

private:
    void deflateInput(int flush)
    {
        int result = Z_OK;
        do
        {
            m_stream.next_out = m_output.data();
            m_stream.avail_out = uInt(m_output.size());
            result = deflate(&m_stream, flush);
            m_file->write(m_output.data(), qint64(m_output.size() - m_stream.avail_out));
        }
        while (m_stream.avail_out == 0 || (flush == Z_FINISH && result == Z_OK));

        // Z_BUF_ERROR only says that there was nothing more to do
        if (result == Z_STREAM_ERROR || (flush == Z_FINISH && result != Z_STREAM_END))
        {
            throw PDFException(PDFScannedPageCoder::tr("The compression has failed."));
        }
    }

    PDFScannedPageFileWriter* m_file = nullptr;
    size_t m_pixelSize = 1;
    std::vector<uchar> m_previousRow;
    std::vector<uchar> m_output;
    std::array<std::vector<uchar>, PDFScannedPagePredictor::FilterCount> m_candidates;
    z_stream m_stream = { };
};

std::unique_ptr<PDFScannedPageRowWriter> PDFScannedPageRowWriter::createFlate(PDFScannedPageFileWriter* file, QSize size, PDFScannedPage::Color color, int level)
{
    return std::make_unique<PDFScannedPageFlateWriter>(file, size, color, level);
}

/// Reads the rows of PDFScannedPageFlateWriter
class PDFScannedPageFlateDecoder : public PDFScannedPageRowDecoder
{
public:
    PDFScannedPageFlateDecoder(QFile* file, qint64 dataSize, QSize size, PDFScannedPage::Color color) :
        m_file(file),
        m_remainingSize(dataSize),
        m_size(size),
        m_pixelSize(PDFScannedPagePredictor::getPixelSize(color)),
        m_input(65536),
        m_previousRow(size_t(PDFScannedPageRow::getSize(color, size.width())), 0),
        m_row(m_previousRow.size() + 1)
    {
        if (inflateInit(&m_stream) != Z_OK)
        {
            throw PDFException(PDFScannedPage::tr("The decompression cannot be started."));
        }
    }

    virtual ~PDFScannedPageFlateDecoder() override
    {
        inflateEnd(&m_stream);
    }

    virtual QSize getSize() const override { return m_size; }

    virtual void readRow(uchar* samples) override
    {
        inflateRow();
        const int filter = m_row.front();
        if (filter >= PDFScannedPagePredictor::FilterCount)
        {
            raiseError();
        }
        for (size_t i = 0; i < m_previousRow.size(); ++i)
        {
            const int left = i >= m_pixelSize ? samples[i - m_pixelSize] : 0;
            const int upLeft = i >= m_pixelSize ? m_previousRow[i - m_pixelSize] : 0;
            samples[i] = uchar(m_row[i + 1] + PDFScannedPagePredictor::predict(filter, left, m_previousRow[i], upLeft));
        }
        std::memcpy(m_previousRow.data(), samples, m_previousRow.size());
    }

private:
    [[noreturn]] static void raiseError()
    {
        throw PDFException(PDFScannedPage::tr("The compressed data are damaged."));
    }

    void inflateRow()
    {
        m_stream.next_out = m_row.data();
        m_stream.avail_out = uInt(m_row.size());
        while (m_stream.avail_out > 0)
        {
            if (m_stream.avail_in == 0)
            {
                const qint64 count = m_file->read(reinterpret_cast<char*>(m_input.data()), std::min(m_remainingSize, qint64(m_input.size())));
                if (count <= 0)
                {
                    raiseError();
                }
                m_remainingSize -= count;
                m_stream.next_in = m_input.data();
                m_stream.avail_in = uInt(count);
            }

            const int result = inflate(&m_stream, Z_NO_FLUSH);
            if ((result != Z_OK && result != Z_STREAM_END) || (result == Z_STREAM_END && m_stream.avail_out > 0))
            {
                raiseError();
            }
        }
    }

    QFile* m_file = nullptr;
    qint64 m_remainingSize = 0;
    QSize m_size;
    size_t m_pixelSize = 1;
    std::vector<uchar> m_input;
    std::vector<uchar> m_previousRow;
    std::vector<uchar> m_row;           ///< The byte of the predictor and the differences
    z_stream m_stream = { };
};

std::unique_ptr<PDFScannedPageRowDecoder> PDFScannedPageRowDecoder::createFlate(QFile* file, qint64 dataSize, QSize size, PDFScannedPage::Color color)
{
    return std::make_unique<PDFScannedPageFlateDecoder>(file, dataSize, size, color);
}

}   // namespace pdf
