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
        m_image.fill(m_paper ? QColor::fromRgbF(qBound(0.0f, (*m_paper)[0], 1.0f), qBound(0.0f, (*m_paper)[1], 1.0f), qBound(0.0f, (*m_paper)[2], 1.0f)) : QColor(Qt::transparent));
        m_bits = m_image.bits();
        m_bytesPerLine = m_image.bytesPerLine();
    }
}

PDFRasterImageSink::~PDFRasterImageSink() = default;

qint64 PDFRasterImageSink::getMemorySize(int tileSize) const
{
    // Three planes of the converted colors, three rows of the result, a row of ones and one of the pixels (two values for 16 bits)
    const qint64 rowSize = qint64(tileSize) * qint64(sizeof(float));
    return PDFRasterColorConversion::getMemorySize(tileSize) + 3 * rowSize * tileSize + 6 * rowSize;
}

void PDFRasterImageSink::addTile(const PDFRasterTile& tile)
{
    if (!m_bits)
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
        const size_t pixelSize = m_depth == Depth::Bits8 ? sizeof(QRgb) : sizeof(QRgba64);
        if (m_depth == Depth::Bits8)
        {
            kernel.packArgb32(reinterpret_cast<unsigned int*>(pixels), result[0], result[1], result[2], resultAlpha, tile.rowLength);
        }
        else
        {
            kernel.packRgba64(pixels, result[0], result[1], result[2], resultAlpha, tile.rowLength);
        }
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
    m_values(drawList.isValid() ? size_t(m_size.width()) * size_t(m_size.height()) * size_t(m_componentCount + 1) : 0)
{

}

PDFRasterFloatSink::~PDFRasterFloatSink() = default;

qint64 PDFRasterFloatSink::getMemorySize(int tileSize) const
{
    return qint64(tileSize) * qint64(sizeof(float)) * 2;
}

void PDFRasterFloatSink::addTile(const PDFRasterTile& tile)
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFGraphicsKernelMemory& memory = *tile.memory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    float* color = memory.takeFloats(size_t(tile.rowLength));
    float* complement = memory.takeFloats(size_t(tile.rowLength));
    const bool isAdditive = m_componentCount != PDFRasterComponents::MAXIMUM_PROCESS;
    const size_t channelCount = size_t(getChannelCount());

    for (int y = 0; y < tile.rect.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * tile.rowLength;
        float* target = m_values.data() + (size_t(tile.rect.top() + y) * size_t(m_size.width()) + size_t(tile.rect.left())) * channelCount;
        for (int i = 0; i <= m_componentCount; ++i)
        {
            const float* values = tile.alpha + offset;
            if (i < m_componentCount)
            {
                if (tile.colors[i])
                {
                    kernel.unpremultiply(color, tile.colors[i] + offset, tile.alpha + offset, tile.rowLength);
                }
                else
                {
                    kernel.fill(color, 0.0f, tile.rowLength);
                }
                values = color;
                if (isAdditive)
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
