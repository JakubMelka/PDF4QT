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

#include "pdfrastersink.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace pdf
{

PDFRasterSink::~PDFRasterSink() = default;

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageSink
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterImageSink::PDFRasterImageSink(const PDFRasterDrawList& drawList, Depth depth, std::optional<PDFRGB> paper) :
    m_depth(depth),
    m_paper(paper),
    m_conversion(drawList.getPageColorSpace(), PDFColorSpacePointer(new PDFDeviceRGBColorSpace()), drawList.getCms(), drawList.getPageIntent()),
    m_image(drawList.getSize(), depth == Depth::Bits8 ? QImage::Format_ARGB32 : QImage::Format_RGBA64)
{
    Q_ASSERT(drawList.getInks().empty());
    if (!m_image.isNull())
    {
        m_bits = m_image.bits();
        m_bytesPerLine = m_image.bytesPerLine();

        // The paper is computed as in the tiles, by its complement, because the tiles with nothing painted are not drawn
        constexpr int COUNT = 16;
        const PDFRGB paperColor = m_paper.value_or(PDFRGB{ 1.0f, 1.0f, 1.0f });
        const std::array<float, 4> values = { 1.0f - (1.0f - paperColor[0]), 1.0f - (1.0f - paperColor[1]), 1.0f - (1.0f - paperColor[2]), m_paper ? 1.0f : 0.0f };
        PDFGraphicsKernelMemory memory;
        memory.allocate((values.size() * sizeof(float) + getPixelSize()) * COUNT);
        std::array<float*, 4> rows = { };
        for (size_t i = 0; i < rows.size(); ++i)
        {
            rows[i] = memory.takeFloats(COUNT);
            PDFGraphicsKernelAccess::get().fill(rows[i], values[i], COUNT);
        }
        const size_t pixelSize = getPixelSize();
        unsigned short* pixels = memory.takeShorts(COUNT * pixelSize / sizeof(unsigned short));
        packPixels(pixels, rows[0], rows[1], rows[2], rows[3], COUNT);
        for (int y = 0; y < m_image.height(); ++y)
        {
            uchar* row = m_bits + y * m_bytesPerLine;
            for (size_t x = 0; x < size_t(m_image.width()); x += COUNT)
            {
                std::memcpy(row + x * pixelSize, pixels, std::min(size_t(COUNT), size_t(m_image.width()) - x) * pixelSize);
            }
        }
    }
}

void PDFRasterImageSink::packPixels(unsigned short* pixels, const float* red, const float* green, const float* blue, const float* alpha, int count) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    if (m_depth == Depth::Bits8)
    {
        kernel.packArgb32(reinterpret_cast<unsigned int*>(pixels), red, green, blue, alpha, count);
    }
    else
    {
        kernel.packRgba64(pixels, red, green, blue, alpha, count);
    }
}

PDFRasterImageSink::~PDFRasterImageSink() = default;

qint64 PDFRasterImageSink::getMemorySize(int tileSize) const
{
    // Three rows of the result, a row of ones, the pixels (two values for 16 bits) and a working row; before it the converted planes and
    // the memory of the conversion, which is larger than the row
    const qint64 rowSize = qint64(tileSize) * qint64(sizeof(float));
    return m_conversion.isIdentity() ? 7 * rowSize : 3 * rowSize * tileSize + 6 * rowSize + m_conversion.getMemorySize(tileSize);
}

void PDFRasterImageSink::addTile(const PDFRasterTile& tile)
{
    if (!m_bits || tile.isEmpty)
    {
        return;
    }

    constexpr int COMPONENTS = 3;
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = *tile.memory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    const size_t rowLength = size_t(tile.rowLength);

    // The group is converted to RGB first, then it is composited with the paper (11.4.7)
    std::array<float*, COMPONENTS> converted = { };
    std::array<float*, COMPONENTS> result = { };
    for (int i = 0; i < COMPONENTS; ++i)
    {
        result[i] = memory.takeFloats(rowLength);
        converted[i] = m_conversion.isIdentity() ? nullptr : memory.takeFloats(rowLength * size_t(tile.rect.height()));
    }
    float* one = memory.takeFloats(rowLength);
    kernel.fill(one, 1.0f, tile.rowLength);
    unsigned short* pixels = memory.takeShorts(rowLength * 4);

    if (!m_conversion.isIdentity())
    {
        m_conversion.convert(tile.colors, tile.alpha, converted.data(), tile.rowLength, tile.rowLength, tile.rect.height(), memory);
    }

    float* row = memory.takeFloats(rowLength);
    for (int y = 0; y < tile.rect.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * tile.rowLength;
        const float* alpha = tile.alpha + offset;
        for (int i = 0; i < COMPONENTS; ++i)
        {
            // The tint times alpha over the tint of the paper, or the tint alone
            const float* color = nullptr;
            if (converted[i])
            {
                kernel.multiply(row, converted[i] + offset, alpha, tile.rowLength);
                color = row;
            }
            else if (tile.colors[i])
            {
                color = tile.colors[i] + offset;
            }
            else
            {
                kernel.fill(row, 0.0f, tile.rowLength);
                color = row;
            }

            if (m_paper)
            {
                kernel.overConstant(result[i], color, alpha, 1.0f - (*m_paper)[size_t(i)], tile.rowLength);
            }
            else
            {
                kernel.unpremultiply(result[i], color, alpha, tile.rowLength);
            }
            kernel.complement(row, result[i], tile.rowLength);
            std::swap(row, result[i]);
        }

        const float* resultAlpha = m_paper ? one : alpha;
        const size_t pixelSize = getPixelSize();
        packPixels(pixels, result[0], result[1], result[2], resultAlpha, tile.rowLength);
        std::memcpy(m_bits + (tile.rect.top() + y) * m_bytesPerLine + size_t(tile.rect.left()) * pixelSize, pixels, size_t(tile.rect.width()) * pixelSize);
    }

    memory.release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterFloatSink
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterFloatSink::PDFRasterFloatSink(const PDFRasterDrawList& drawList) :
    m_size(drawList.getSize()),
    m_componentCount(drawList.isValid() ? drawList.getSpaceComponentCount(0) : 0),
    m_inkCount(drawList.isValid() ? int(drawList.getInks().size()) : 0),
    m_values(drawList.isValid() ? size_t(m_size.width()) * size_t(m_size.height()) * size_t(getChannelCount()) : 0)
{

}

PDFRasterFloatSink::~PDFRasterFloatSink() = default;

qint64 PDFRasterFloatSink::getMemorySize(int tileSize) const
{
    // The color, and its complement in an additive space
    return qint64(tileSize) * qint64(sizeof(float)) * (isAdditive() ? 2 : 1);
}

void PDFRasterFloatSink::addTile(const PDFRasterTile& tile)
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = *tile.memory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    float* color = memory.takeFloats(size_t(tile.rowLength));
    float* complement = isAdditive() ? memory.takeFloats(size_t(tile.rowLength)) : nullptr;
    const size_t channelCount = size_t(getChannelCount());

    for (int y = 0; y < tile.rect.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * tile.rowLength;
        float* target = m_values.data() + (size_t(tile.rect.top() + y) * size_t(m_size.width()) + size_t(tile.rect.left())) * channelCount;
        const int colorCount = m_componentCount + m_inkCount;
        for (int i = 0; i <= colorCount; ++i)
        {
            const float* values = tile.alpha + offset;
            if (i < colorCount)
            {
                const bool isInk = i >= m_componentCount;
                if (const float* plane = tile.colors[isInk ? PDFRasterComponents::getInk(i - m_componentCount) : i])
                {
                    kernel.unpremultiply(color, plane + offset, tile.alpha + offset, tile.rowLength);
                }
                else
                {
                    kernel.fill(color, 0.0f, tile.rowLength);
                }
                values = color;
                if (complement && !isInk)
                {
                    kernel.complement(complement, color, tile.rowLength);
                    values = complement;
                }
            }
            for (int x = 0; x < tile.rect.width(); ++x)
            {
                target[size_t(x) * channelCount + size_t(i)] = values[x];
            }
        }
    }
    memory.release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterInkOutput
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterInkOutput::PDFRasterInkOutput(const PDFRasterDrawList& drawList, PDFColorSpacePointer space) :
    m_space(space),
    m_conversion(drawList.getPageColorSpace(), std::move(space), drawList.getCms(), drawList.getPageIntent()),
    m_inks(drawList.getInks())
{

}

qint64 PDFRasterInkOutput::getMemorySize(int tileSize) const
{
    const qint64 planeSize = qint64(tileSize) * tileSize * qint64(sizeof(float));
    return m_conversion.isIdentity() ? 0 : 2 * getProcessCount() * planeSize + m_conversion.getMemorySize(tileSize);
}

PDFRasterInkOutput::Planes PDFRasterInkOutput::getPlanes(const PDFRasterTile& tile) const
{
    Planes planes = { };
    std::copy_n(tile.colors, planes.size(), planes.begin());
    if (m_conversion.isIdentity())
    {
        return planes;
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = *tile.memory;
    const int height = tile.rect.height();
    const size_t planeSize = size_t(tile.rowLength) * size_t(height);
    std::fill_n(planes.begin(), PDFRasterComponents::MAXIMUM_PROCESS, nullptr);

    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> amounts = { };
    for (int i = 0; i < getProcessCount(); ++i)
    {
        amounts[size_t(i)] = memory.takeFloats(planeSize);
        planes[size_t(i)] = amounts[size_t(i)];
    }

    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> tints = { };
    for (int i = 0; i < getProcessCount(); ++i)
    {
        tints[size_t(i)] = memory.takeFloats(planeSize);
    }
    m_conversion.convert(tile.colors, tile.alpha, tints.data(), tile.rowLength, tile.rowLength, height, memory);
    for (int i = 0; i < getProcessCount(); ++i)
    {
        kernel.multiply(amounts[size_t(i)], tints[size_t(i)], tile.alpha, tile.rowLength * height);
    }
    memory.release(mark);
    return planes;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterInkSink
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterInkSink::PDFRasterInkSink(const PDFRasterDrawList& drawList, PDFColorSpacePointer space) :
    m_output(drawList, std::move(space)),
    m_cms(drawList.getCms()),
    m_intent(drawList.getPageIntent()),
    m_size(drawList.getSize()),
    m_tileSize(drawList.getTileSize()),
    m_columns(drawList.isValid() ? (m_size.width() + m_tileSize - 1) / m_tileSize : 0),
    m_tiles(size_t(drawList.getTileCount()))
{

}

PDFRasterInkSink::~PDFRasterInkSink() = default;

qint64 PDFRasterInkSink::getMemorySize(int tileSize) const
{
    return m_output.getMemorySize(tileSize) + qint64(tileSize) * qint64(sizeof(quint16));
}

QRect PDFRasterInkSink::getTileRect(int tile) const
{
    const QPoint corner(tile % m_columns * m_tileSize, tile / m_columns * m_tileSize);
    return QRect(corner, QSize(m_tileSize, m_tileSize)).intersected(QRect(QPoint(0, 0), m_size));
}

void PDFRasterInkSink::addTile(const PDFRasterTile& tile)
{
    if (tile.isEmpty)
    {
        return;
    }

    const PDFGraphicsKernelMemory::Mark mark = tile.memory->getMark();
    const PDFRasterInkOutput::Planes inks = m_output.getPlanes(tile);
    std::array<const float*, PLANES> planes = { };
    std::copy(inks.cbegin(), inks.cend(), planes.begin());
    planes[ALPHA] = tile.alpha;
    planes[SHAPE] = tile.shape;

    const size_t width = size_t(tile.rect.width());
    unsigned short* row = tile.memory->takeShorts(size_t(tile.rowLength));
    Tile& target = m_tiles[size_t(tile.rect.top() / m_tileSize * m_columns + tile.rect.left() / m_tileSize)];
    for (size_t i = 0; i < planes.size(); ++i)
    {
        std::vector<quint16>& values = target[i];
        for (int y = 0; y < tile.rect.height() && planes[i]; ++y)
        {
            PDFGraphicsKernelAccess::get().convertToUInt16(row, planes[i] + qsizetype(y) * tile.rowLength, tile.rowLength);
            if (values.empty() && std::all_of(row, row + width, [](unsigned short value) { return value == 0; }))
            {
                continue;
            }
            values.resize(width * size_t(tile.rect.height()), 0);
            std::copy_n(row, width, values.begin() + qsizetype(size_t(y) * width));
        }
    }
    tile.memory->release(mark);
}

const quint16* PDFRasterInkSink::getPlane(int tile, int plane) const
{
    const std::vector<quint16>& values = m_tiles[size_t(tile)][size_t(plane)];
    return values.empty() ? nullptr : values.data();
}

double PDFRasterInkSink::getValue(int plane, QPoint pixel) const
{
    if (m_tiles.empty() || !QRect(QPoint(0, 0), m_size).contains(pixel))
    {
        return 0.0;
    }
    const int tile = pixel.y() / m_tileSize * m_columns + pixel.x() / m_tileSize;
    const quint16* values = getPlane(tile, plane);
    const QRect rect = getTileRect(tile);
    return values ? values[qsizetype(pixel.y() - rect.top()) * rect.width() + pixel.x() - rect.left()] / 65535.0 : 0.0;
}

qint64 PDFRasterInkSink::getSizeInBytes() const
{
    qint64 size = qint64(m_tiles.size() * sizeof(Tile));
    for (const Tile& tile : m_tiles)
    {
        for (const std::vector<quint16>& values : tile)
        {
            size += qint64(values.size() * sizeof(quint16));
        }
    }
    return size;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterInkPicture
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterInkPicture::PDFRasterInkPicture(const PDFRasterInkSink& sink, const Settings& settings) :
    m_sink(sink),
    m_activeComponents(settings.activeComponents),
    m_paper(settings.paper),
    m_conversion(sink.getOutput().getSpace(), PDFColorSpacePointer(new PDFDeviceRGBColorSpace()), sink.getCms(), sink.getIntent()),
    m_image(sink.getSize(), QImage::Format_ARGB32)
{
    const auto colors = std::make_shared<PDFRasterGroupColors>();
    colors->spaces.push_back(sink.getOutput().getSpace());
    colors->cms = sink.getCms();

    const std::vector<QByteArray>& names = sink.getOutput().getInks();
    for (size_t i = 0; i < names.size(); ++i)
    {
        const int plane = PDFRasterComponents::getInk(int(i));
        const auto it = std::find_if(settings.inks.cbegin(), settings.inks.cend(), [&names, i](const Ink& ink) { return ink.name == names[i]; });
        if (!(m_activeComponents & PDFRasterComponents::getMask(plane)) || it == settings.inks.cend() || !it->colorSpace || it->component < 0 || size_t(it->component) >= it->colorSpace->getColorComponentCount())
        {
            continue;
        }
        m_inks.push_back(InkConversion{ plane, it->component, PDFRasterObjectColorConversion(it->colorSpace, colors, sink.getIntent()) });
    }

    if (!m_image.isNull())
    {
        m_bits = m_image.bits();
        m_bytesPerLine = m_image.bytesPerLine();
    }
}

void PDFRasterInkPicture::readPlane(float* target, int tile, int plane, int stride, unsigned short* row, float* values) const
{
    const quint16* source = m_sink.getPlane(tile, plane);
    const QSize size = m_sink.getTileRect(tile).size();
    const int rowLength = m_sink.getTileSize();
    std::fill_n(row, size_t(rowLength), static_cast<unsigned short>(0));
    for (int y = 0; y < size.height(); ++y)
    {
        std::copy_n(source + qsizetype(y) * size.width(), size.width(), row);
        float* targetRow = target + qsizetype(y) * rowLength * stride;
        PDFGraphicsKernelAccess::get().convertFromUInt16(stride == 1 ? targetRow : values, row, 1.0f / 65535.0f, 0.0f, rowLength);
        for (int x = 0; x < rowLength && stride != 1; ++x)
        {
            targetRow[qsizetype(x) * stride] = values[x];
        }
    }
}

void PDFRasterInkPicture::drawTile(int tile, PDFGraphicsKernelMemory& memory)
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const QRect rect = m_sink.getTileRect(tile);
    const int rowLength = m_sink.getTileSize();
    const int count = rowLength * rect.height();
    const int processCount = m_sink.getOutput().getProcessCount();

    // The sums and the limited sums, their colors in RGB, the alpha 1; the colors of an ink, its planes and the memory of its conversion
    const qint64 planeSize = qint64(rowLength) * rowLength * qint64(sizeof(float));
    qint64 inkSize = 0;
    for (const InkConversion& ink : m_inks)
    {
        inkSize = std::max(inkSize, (ink.conversion.getSourceCount() + processCount) * planeSize + ink.conversion.getMemorySize(count));
    }
    const qint64 rowSize = 6 * qint64(rowLength) * qint64(sizeof(float));
    memory.allocate(PDFGraphicsKernelMemory::Mark((2 * processCount + 4) * planeSize + rowSize + std::max(inkSize, m_conversion.getMemorySize(rowLength))));

    unsigned short* shorts = memory.takeShorts(size_t(rowLength));
    float* values = memory.takeFloats(size_t(rowLength));
    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> sums = { };
    std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> tints = { };
    for (int i = 0; i < processCount; ++i)
    {
        sums[size_t(i)] = memory.takeFloats(size_t(count));
        tints[size_t(i)] = memory.takeFloats(size_t(count));
        if ((m_activeComponents & PDFRasterComponents::getMask(i)) && m_sink.getPlane(tile, i))
        {
            readPlane(sums[size_t(i)], tile, i, 1, shorts, values);
        }
        else
        {
            kernel.fill(sums[size_t(i)], 0.0f, count);
        }
    }

    for (const InkConversion& ink : m_inks)
    {
        if (!m_sink.getPlane(tile, ink.plane))
        {
            continue;
        }

        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const int stride = ink.conversion.getSourceCount();
        float* colors = memory.takeFloats(size_t(count) * size_t(stride));
        std::fill_n(colors, size_t(count) * size_t(stride), 0.0f);
        readPlane(colors + ink.component, tile, ink.plane, stride, shorts, values);
        std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
        for (int i = 0; i < processCount; ++i)
        {
            planes[size_t(i)] = memory.takeFloats(size_t(count));
        }
        ink.conversion.convert(colors, planes.data(), count, memory);
        for (int i = 0; i < processCount; ++i)
        {
            if (ink.conversion.getComponents() & PDFRasterComponents::getMask(i))
            {
                kernel.addScaled(sums[size_t(i)], planes[size_t(i)], 1.0f, count);
            }
        }
        memory.release(mark);
    }

    for (int i = 0; i < processCount; ++i)
    {
        kernel.clamp(tints[size_t(i)], sums[size_t(i)], 0.0f, 1.0f, count);
    }

    // The tints of RGB, that is the complements of the colors
    float* one = memory.takeFloats(size_t(count));
    kernel.fill(one, 1.0f, count);
    std::array<float*, 3> rgb = { };
    for (float*& plane : rgb)
    {
        plane = memory.takeFloats(size_t(count));
    }
    unsigned int* pixels = reinterpret_cast<unsigned int*>(memory.takeIntegers(size_t(rowLength)));
    std::array<float*, 3> colors = { };
    for (float*& row : colors)
    {
        row = memory.takeFloats(size_t(rowLength));
    }
    m_conversion.convert(tints.data(), one, rgb.data(), rowLength, rowLength, rect.height(), memory);

    for (int y = 0; y < rect.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * rowLength;
        for (size_t i = 0; i < colors.size(); ++i)
        {
            kernel.complement(values, rgb[i] + offset, rowLength);
            kernel.scale(colors[i], values, m_paper[i], rowLength);
        }
        kernel.packArgb32(pixels, colors[0], colors[1], colors[2], one, rowLength);
        std::memcpy(m_bits + (rect.top() + y) * m_bytesPerLine + qsizetype(rect.left()) * qsizetype(sizeof(QRgb)), pixels, size_t(rect.width()) * sizeof(QRgb));
    }
}

void PDFRasterInkPicture::draw()
{
    PDFGraphicsKernelMemory memory;
    for (int tile = 0; tile < m_sink.getTileCount(); ++tile)
    {
        drawTile(tile, memory);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterCoverageSink
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterCoverageSink::PDFRasterCoverageSink(const PDFRasterDrawList& drawList, PDFColorSpacePointer space, const Settings& settings) :
    m_output(drawList, std::move(space)),
    m_page(QPoint(0, 0), drawList.getSize()),
    m_box(settings.box.isValid() ? settings.box.intersected(m_page) : QRect()),
    m_activeComponents(settings.activeComponents & m_output.getComponents())
{
    // The amounts are rounded, each can be greater by a half
    m_coverageLimit = float(std::floor(std::clamp(settings.coverageLimit, 0.0, double(PDFRasterComponents::MAXIMUM)) * 65535.0 + 0.5 * std::popcount(m_activeComponents)));
    m_blackLimit = float(std::round(std::clamp(settings.richBlackLimit, 0.0, 1.0) * 65535.0) - 1.0);

    if (settings.peakSize > 1 && !m_box.isEmpty())
    {
        m_cellSize = settings.peakSize / 2 + settings.peakSize % 2;
        m_cellColumns = (m_box.width() - 1) / m_cellSize + 1;
        m_cells = std::vector<Sum>(size_t(m_cellColumns) * size_t((m_box.height() - 1) / m_cellSize + 1));
    }
}

PDFRasterCoverageSink::~PDFRasterCoverageSink() = default;

qint64 PDFRasterCoverageSink::getMemorySize(int tileSize) const
{
    return m_output.getMemorySize(tileSize) + qint64(ROWS) * tileSize * qint64(sizeof(float));
}

QRect PDFRasterCoverageSink::getPixels(const QRectF& deviceBox)
{
    const auto getPixel = [](double value) { return int(std::ceil(std::clamp(value, -1.0e9, 1.0e9) - 0.5)); };
    return QRect(QPoint(getPixel(deviceBox.left()), getPixel(deviceBox.top())), QPoint(getPixel(deviceBox.right()) - 1, getPixel(deviceBox.bottom()) - 1));
}

void PDFRasterCoverageSink::addCells(const float* totals, int y, int left, int right)
{
    quint64 maximum = 0;
    if (m_cells.empty())
    {
        maximum = quint64(*std::max_element(totals, totals + (right - left)));
    }
    else
    {
        Sum* cells = m_cells.data() + qsizetype((y - m_box.top()) / m_cellSize) * m_cellColumns;
        for (int x = left; x < right; )
        {
            // The rest of a cell, or of the row
            const int column = (x - m_box.left()) / m_cellSize;
            const int end = int(std::min(qint64(right), m_box.left() + qint64(column + 1) * m_cellSize));
            quint64 sum = 0;
            for (; x < end; ++x)
            {
                sum += quint64(totals[x - left]);
            }
            cells[column].fetch_add(sum, std::memory_order_relaxed);
        }
    }

    quint64 current = m_maximum.load(std::memory_order_relaxed);
    while (current < maximum && !m_maximum.compare_exchange_weak(current, maximum, std::memory_order_relaxed))
    {
    }
}

void PDFRasterCoverageSink::addTile(const PDFRasterTile& tile)
{
    if (tile.isEmpty)
    {
        return;
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = *tile.memory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    const PDFRasterInkOutput::Planes planes = m_output.getPlanes(tile);
    const int rowLength = tile.rowLength;
    const auto takeRow = [&memory, rowLength]() { return memory.takeFloats(size_t(rowLength)); };

    // The values are whole numbers, and a sum of a row of at most 256 of them is under 2^24, so it is exact in floats
    unsigned short* shorts = memory.takeShorts(size_t(rowLength));
    float* values = takeRow();
    float* visible = takeRow();
    float* row = takeRow();
    float* limit = takeRow();
    float* pageColumns = takeRow();
    float* boxColumns = takeRow();
    float* totals = takeRow();
    float* rich = takeRow();
    float* black = takeRow();

    // The pixels of the picture and of the box in the columns
    const QRect box = m_box.intersected(tile.rect);
    for (int x = 0; x < rowLength; ++x)
    {
        pageColumns[x] = x < tile.rect.width() ? 1.0f : 0.0f;
        boxColumns[x] = x >= box.left() - tile.rect.left() && x <= box.right() - tile.rect.left() ? 1.0f : 0.0f;
    }

    // Is the value over the limit? 1 or 0, because both are whole numbers.
    const auto isOver = [&](float* target, const float* source, float limitValue)
    {
        kernel.fill(limit, limitValue, rowLength);
        kernel.subtract(row, source, limit, rowLength);
        kernel.clamp(target, row, 0.0f, 1.0f, rowLength);
    };

    constexpr int BLACK = 3;
    constexpr float PRESENT_VALUE = float(int(PRESENT_INK * 65535.0 + 0.5));
    const bool hasBlack = m_output.getProcessCount() == PDFRasterComponents::MAXIMUM_PROCESS;
    std::array<quint64, PDFRasterComponents::MAXIMUM> pageSums = { };
    std::array<quint64, PDFRasterComponents::MAXIMUM> boxSums = { };
    quint64 pixelsOverLimit = 0;
    quint64 richBlackPixels = 0;
    for (int y = 0; y < tile.rect.height(); ++y)
    {
        const int pageRow = tile.rect.top() + y;
        const bool isInBox = pageRow >= box.top() && pageRow <= box.bottom();
        kernel.fill(totals, 0.0f, rowLength);
        kernel.fill(rich, 0.0f, rowLength);
        kernel.fill(black, 0.0f, rowLength);
        for (Mask remaining = m_output.getComponents(); remaining != 0; remaining &= remaining - 1)
        {
            const int i = std::countr_zero(remaining);
            if (!planes[size_t(i)])
            {
                continue;
            }

            kernel.convertToUInt16(shorts, planes[size_t(i)] + qsizetype(y) * rowLength, rowLength);
            kernel.convertFromUInt16(values, shorts, 1.0f, 0.0f, rowLength);
            kernel.multiply(visible, values, pageColumns, rowLength);
            pageSums[size_t(i)] += quint64(kernel.sum(visible, rowLength));
            if (!isInBox)
            {
                continue;
            }

            kernel.multiply(visible, values, boxColumns, rowLength);
            boxSums[size_t(i)] += quint64(kernel.sum(visible, rowLength));
            if (!(m_activeComponents & PDFRasterComponents::getMask(i)))
            {
                continue;
            }
            kernel.addScaled(totals, visible, 1.0f, rowLength);
            if (hasBlack && i == BLACK)
            {
                isOver(black, visible, m_blackLimit);
            }
            else if (hasBlack && i < BLACK)
            {
                isOver(values, visible, PRESENT_VALUE);
                kernel.uniteWith(rich, values, rowLength);
            }
        }

        if (isInBox)
        {
            kernel.multiplyBy(rich, black, rowLength);
            richBlackPixels += quint64(kernel.sum(rich, rowLength));
            isOver(visible, totals, m_coverageLimit);
            pixelsOverLimit += quint64(kernel.sum(visible, rowLength));
            addCells(totals + (box.left() - tile.rect.left()), pageRow, box.left(), box.right() + 1);
        }
    }
    memory.release(mark);

    for (size_t i = 0; i < pageSums.size(); ++i)
    {
        m_pageSums[i].fetch_add(pageSums[i], std::memory_order_relaxed);
        m_boxSums[i].fetch_add(boxSums[i], std::memory_order_relaxed);
    }
    m_pixelsOverLimit.fetch_add(pixelsOverLimit, std::memory_order_relaxed);
    m_richBlackPixels.fetch_add(richBlackPixels, std::memory_order_relaxed);
}

PDFRasterCoverageSink::Result PDFRasterCoverageSink::getResult() const
{
    Result result;
    for (size_t i = 0; i < m_pageSums.size(); ++i)
    {
        result.pageSums[i] = double(m_pageSums[i].load()) / 65535.0;
        result.boxSums[i] = double(m_boxSums[i].load()) / 65535.0;
    }
    result.boxPixels = qint64(m_box.width()) * m_box.height();
    result.pixelsOverLimit = qint64(m_pixelsOverLimit.load());
    result.richBlackPixels = qint64(m_richBlackPixels.load());
    if (m_cells.empty())
    {
        result.peak = double(m_maximum.load()) / 65535.0;
        return result;
    }

    // A square that leaves the box is divided by its full area too: another one, which is completely inside, is less than a cell from it
    const int rows = int(m_cells.size()) / m_cellColumns;
    const auto getCell = [this, rows](int column, int row) { return column < m_cellColumns && row < rows ? m_cells[size_t(row) * size_t(m_cellColumns) + size_t(column)].load() : quint64(0); };
    quint64 highest = 0;
    for (int row = 0; row < rows; ++row)
    {
        for (int column = 0; column < m_cellColumns; ++column)
        {
            highest = std::max(highest, getCell(column, row) + getCell(column + 1, row) + getCell(column, row + 1) + getCell(column + 1, row + 1));
        }
    }
    const qint64 side = 2 * qint64(m_cellSize);
    const double area = double(std::min(side, qint64(m_box.width()))) * double(std::min(side, qint64(m_box.height())));
    result.peak = double(highest) / area / 65535.0;
    return result;
}

}   // namespace pdf
