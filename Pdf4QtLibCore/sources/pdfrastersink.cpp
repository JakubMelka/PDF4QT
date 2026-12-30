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

}   // namespace pdf
