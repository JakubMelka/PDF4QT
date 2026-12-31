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

#include "pdfdecodedimage.h"
#include "pdfexception.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfimage.h"
#include "pdfoperationcontrol.h"
#include "pdfdbgheap.h"

#include <QMutexLocker>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace pdf
{

/// Help for the samples of the images
class PDFDecodedImageHelper
{
public:
    PDFDecodedImageHelper() = delete;

    /// The kernels work with whole 16 pixels
    static constexpr int KERNEL_COUNT = 16;

    /// Samples behind the last one of a filter, which are read with the weight 0
    static constexpr int FILTER_MARGIN = 2;

    /// Samples in a cell of the first level of an image of 1 bit
    static constexpr float BITONAL_CELL = 64.0f;

    static qint64 getPaddedCount(qint64 count) { return (count + KERNEL_COUNT - 1) / KERNEL_COUNT * KERNEL_COUNT; }

    /// Memory of a row of values in the memory of the kernels
    static qint64 getRowSize(qint64 count, qint64 valueSize = sizeof(float)) { return (count * valueSize + 63) / 64 * 64; }

    /// Number of the samples read for a row with the samples from \p begin to \p end
    static int getReadCount(int begin, int end) { return int(getPaddedCount(qint64(end) - begin + FILTER_MARGIN)); }

    /// A number of a document as a finite one for the kernels
    static double getFiniteNumber(double value) { return std::isfinite(value) ? std::clamp(value, -1.0e6, 1.0e6) : 0.0; }
    static float getFinite(double value) { return float(getFiniteNumber(value)); }

    /// Calls the function for the rows of samples of a row of pixels and for their weights
    template<typename Function>
    static void visitRows(const PDFImageFilter& filter, int row, Function function)
    {
        const int start = filter.start[row];
        const int innerCount = filter.innerCount[row];
        const auto visit = [&function](int sampleRow, float weight)
        {
            if (weight != 0.0f)
            {
                function(sampleRow, weight);
            }
        };
        visit(start, filter.first[row]);
        for (int i = 1; i <= innerCount; ++i)
        {
            visit(start + i, filter.inner[row]);
        }
        visit(start + innerCount + 1, filter.beforeLast[row]);
        visit(start + innerCount + 2, filter.last[row]);
    }

    /// Writes the bits as bytes 0 and 1
    static void expandBits(unsigned char* target, const unsigned char* data, qint64 first, qint64 count)
    {
        // The eight bytes of each value of a byte
        static constexpr std::array<std::array<unsigned char, 8>, 256> TABLE = []()
        {
            std::array<std::array<unsigned char, 8>, 256> table = { };
            for (size_t i = 0; i < table.size(); ++i)
            {
                for (size_t j = 0; j < 8; ++j)
                {
                    table[i][j] = static_cast<unsigned char>((i >> (7 - j)) & 1);
                }
            }
            return table;
        }();

        // Up to the next whole byte, the whole bytes, and the rest
        const unsigned char* source = data + first / 8;
        const size_t offset = size_t(first % 8);
        const unsigned char* end = target + count;
        if (offset != 0)
        {
            const std::ptrdiff_t size = std::min(end - target, std::ptrdiff_t(8 - offset));
            std::memcpy(target, TABLE[*source++].data() + offset, size_t(size));
            target += size;
        }
        for (; end - target >= 8; target += 8)
        {
            std::memcpy(target, TABLE[*source++].data(), 8);
        }
        if (target != end)
        {
            std::memcpy(target, TABLE[*source].data(), size_t(end - target));
        }
    }

    /// Adds the numbers of the bits 1 in each byte. A number in the target must not get over 255.
    static void addBitCounts(unsigned char* target, const unsigned char* source, qint64 count)
    {
        // Eight bytes at once; the numbers of the neighboring bits are added to each other
        qint64 index = 0;
        for (; index + 8 <= count; index += 8)
        {
            quint64 bits = 0;
            quint64 sums = 0;
            std::memcpy(&bits, source + index, 8);
            std::memcpy(&sums, target + index, 8);
            bits -= (bits >> 1) & 0x5555555555555555ull;
            bits = (bits & 0x3333333333333333ull) + ((bits >> 2) & 0x3333333333333333ull);
            sums += (bits + (bits >> 4)) & 0x0F0F0F0F0F0F0F0Full;
            std::memcpy(target + index, &sums, 8);
        }
        for (; index < count; ++index)
        {
            target[index] = static_cast<unsigned char>(target[index] + std::popcount(source[index]));
        }
    }

    /// The first samples of the pixels among the used ones, times the number of the values of a sample
    static const int* getIndices(const PDFImageFilter& filter, int stride, PDFGraphicsKernelMemory& memory)
    {
        int* indices = memory.takeIntegers(PDFGraphicsKernelMemory::Mark(filter.count));
        std::transform(filter.start, filter.start + filter.count, indices, [&filter, stride](int start) { return (start - filter.begin) * stride; });
        return indices;
    }

    /// Reduces the sums of the rows to the pixels
    static void reduceColumns(float* target, const float* sums, int stride, const int* indices, const PDFImageFilter& filter)
    {
        const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
        if (filter.isNearest)
        {
            kernel.gather(target, sums, indices, filter.count);
        }
        else if (filter.maximumInnerCount == 0)
        {
            kernel.mixColumns(target, sums, stride, indices, filter.first, filter.beforeLast, filter.last, filter.count);
        }
        else
        {
            kernel.reduceColumns(target, sums, stride, indices, filter.innerCount, filter.first, filter.inner, filter.beforeLast, filter.last, filter.count);
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFImageAxis
// ---------------------------------------------------------------------------------------------------------------------

PDFImageAxis::Mode PDFImageAxis::getMode(double step, bool isSmooth)
{
    if (std::abs(step) > MINIMUM_REDUCTION)
    {
        return Mode::Mean;
    }
    return isSmooth ? Mode::Smooth : Mode::Nearest;
}

qint64 PDFImageAxis::getMaximumSampleCount(int pixelCount) const
{
    const double count = std::ceil(std::abs(m_step) * pixelCount) + 2.0;
    return qint64(std::min(count, std::ceil(m_extent)));
}

qint64 PDFImageAxis::getFilterMemorySize(int pixelCount)
{
    return 6 * PDFDecodedImageHelper::getRowSize(pixelCount);
}

PDFImageFilter PDFImageAxis::createFilter(int first, int count, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark size = PDFGraphicsKernelMemory::Mark(count);
    PDFImageFilter filter;
    filter.start = memory.takeIntegers(size);
    filter.innerCount = memory.takeIntegers(size);
    filter.first = memory.takeFloats(size);
    filter.inner = memory.takeFloats(size);
    filter.beforeLast = memory.takeFloats(size);
    filter.last = memory.takeFloats(size);
    filter.count = count;
    filter.isNearest = m_mode == Mode::Nearest;
    updateFilter(filter, first);
    return filter;
}

void PDFImageAxis::updateFilter(PDFImageFilter& filter, int first) const
{
    int* start = filter.start;
    int* innerCount = filter.innerCount;
    float* firstWeight = filter.first;
    float* innerWeight = filter.inner;
    float* beforeLastWeight = filter.beforeLast;
    float* lastWeight = filter.last;
    const int count = filter.count;

    const double lastSample = std::ceil(m_extent) - 1.0;
    int begin = std::numeric_limits<int>::max();
    int end = 0;
    int maximumInner = 0;
    for (int i = 0; i < count; ++i)
    {
        const double pixel = double(first) + i;
        const double middle = m_origin + m_step * (pixel + 0.5);
        int usedCount = 1;
        innerCount[i] = 0;
        firstWeight[i] = 1.0f;
        innerWeight[i] = 0.0f;
        beforeLastWeight[i] = 0.0f;
        lastWeight[i] = 0.0f;

        if (m_mode == Mode::Smooth)
        {
            const double position = std::clamp(middle - 0.5, 0.0, lastSample);
            const double sample = std::floor(position);
            start[i] = int(sample);
            firstWeight[i] = float(1.0 - (position - sample));
            beforeLastWeight[i] = float(position - sample);
            usedCount = position > sample ? 2 : 1;
        }
        else
        {
            const double side1 = std::clamp(m_origin + m_step * pixel, 0.0, m_extent);
            const double side2 = std::clamp(m_origin + m_step * (pixel + 1.0), 0.0, m_extent);
            const double left = std::min(side1, side2);
            const double right = std::max(side1, side2);
            constexpr double MINIMUM_LENGTH = 1e-9;
            if (m_mode == Mode::Nearest || right - left < MINIMUM_LENGTH)
            {
                start[i] = int(std::clamp(std::floor(middle + SIDE_TOLERANCE), 0.0, lastSample));
            }
            else
            {
                // The first sample, the whole ones behind it and the rest. All the pixels inside of the image have the same number of the whole
                // ones in the sum: the next one is in beforeLast, it can be whole too.
                const double sample = std::min(std::floor(left), lastSample);
                const double scale = 1.0 / (right - left);
                const int maximumInnerCount = std::max(int(std::ceil(std::abs(m_step))) - 2, 0);
                const int wholeCount = std::max(int(std::floor(right) - sample) - 1, 0);
                const int inner = std::min(maximumInnerCount, wholeCount);
                const double rest = right - (sample + 1.0 + inner);
                start[i] = int(sample);
                innerCount[i] = inner;
                firstWeight[i] = float((std::min(sample + 1.0, right) - left) * scale);
                innerWeight[i] = float(scale);
                beforeLastWeight[i] = float(std::clamp(rest, 0.0, 1.0) * scale);
                lastWeight[i] = float(std::clamp(rest - 1.0, 0.0, 1.0) * scale);
                usedCount = 1 + inner + (rest > 0.0 ? 1 : 0) + (rest > 1.0 ? 1 : 0);
            }
        }
        maximumInner = std::max(maximumInner, innerCount[i]);
        begin = std::min(begin, start[i]);
        end = std::max(end, start[i] + usedCount);
    }

    filter.begin = begin;
    filter.end = end;
    filter.maximumInnerCount = maximumInner;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFDecodedImagePlane
// ---------------------------------------------------------------------------------------------------------------------

qint64 PDFDecodedImagePlane::getDataSize() const
{
    return qint64(m_data.size()) + qint64(m_table.size()) + (m_scaleX * m_scaleY > 1 && m_weights ? m_weights->getDataSize() : 0);
}

qint64 PDFDecodedImagePlane::getColumnsMemorySize(qint64 sampleCount, int pixelCount) const
{
    using Helper = PDFDecodedImageHelper;

    // The indices of the pixels; the filters and the indices for the mask, the last row of the weights for each pixel and for each number
    qint64 size = Helper::getRowSize(pixelCount);
    if (isWeighted())
    {
        const int readCount = int(Helper::getPaddedCount(sampleCount + Helper::FILTER_MARGIN));
        size += PDFImageAxis::getFilterMemorySize(readCount) + PDFImageAxis::getFilterMemorySize(Helper::KERNEL_COUNT) + 2 * Helper::getRowSize(readCount) + Helper::getRowSize(pixelCount) + Helper::getRowSize(qint64(readCount) * getStoredCount());
    }
    return size;
}

qint64 PDFDecodedImagePlane::getRowMemorySize(qint64 sampleCount, int pixelCount) const
{
    using Helper = PDFDecodedImageHelper;

    // The samples as numbers, limited, and as the colors of an Indexed image, the sums; the part of the second color, the values after /Decode
    const qint64 readCount = Helper::getPaddedCount(sampleCount + Helper::FILTER_MARGIN);
    const qint64 stride = getStoredCount();
    const qint64 sampleSize = Helper::getRowSize(readCount * m_sampleCount, sizeof(unsigned short));
    qint64 size = (m_limited.empty() ? 1 : 2) * sampleSize + Helper::getRowSize(readCount * m_componentCount, 1) + Helper::getRowSize(readCount * stride) + 2 * Helper::getRowSize(pixelCount);
    if (isWeighted())
    {
        // The sum of the weights; the samples for the color key, or a row of the mask
        size += Helper::getRowSize(readCount) + sampleSize;
        size += m_weights ? m_weights->getRowMemorySize(createWeightAxis(m_weights->getWidth(), getWidth()).getMaximumSampleCount(int(readCount)), int(readCount)) : 0;
    }
    return size;
}

unsigned int PDFDecodedImagePlane::getPackedSample(const unsigned char* data, qint64 index) const
{
    // The bytes of the sample, at most five
    const qint64 firstBit = index * m_bitsPerSample;
    const qint64 lastBit = firstBit + m_bitsPerSample - 1;
    quint64 value = 0;
    for (qint64 byte = firstBit / 8; byte <= lastBit / 8; ++byte)
    {
        value = (value << 8) | data[byte];
    }
    value >>= 7 - lastBit % 8;
    value &= (quint64(1) << m_bitsPerSample) - 1;
    return static_cast<unsigned int>(m_bitsPerSample > 16 ? value >> (m_bitsPerSample - 16) : value);
}

PDFImageAxis PDFDecodedImagePlane::createWeightAxis(double maskSize, double size)
{
    return PDFImageAxis(0.0, maskSize / size, maskSize, PDFImageAxis::getMode(maskSize / size, false));
}

PDFDecodedImagePlane::Columns PDFDecodedImagePlane::createColumns(const PDFImageAxis& axis, int first, int count, PDFGraphicsKernelMemory& memory) const
{
    Columns columns;
    columns.filter = axis.createFilter(first, count, memory);
    columns.indices = PDFDecodedImageHelper::getIndices(columns.filter, getStoredCount(), memory);
    columns.readCount = PDFDecodedImageHelper::getReadCount(columns.filter.begin, columns.filter.end);
    if (isWeighted())
    {
        const PDFGraphicsKernelMemory::Mark readCount = PDFGraphicsKernelMemory::Mark(columns.readCount);
        if (m_weights)
        {
            // The mean of a finer mask over each used sample of this plane, the nearest sample of a coarser one
            columns.maskFilter = createWeightAxis(m_weights->getWidth(), getWidth()).createFilter(columns.filter.begin, columns.readCount, memory);
            columns.maskIndices = PDFDecodedImageHelper::getIndices(columns.maskFilter, 1, memory);
            columns.maskRows = createWeightAxis(m_weights->getHeight(), getHeight()).createFilter(0, PDFDecodedImageHelper::KERNEL_COUNT, memory);
        }
        columns.weights = memory.takeFloats(readCount);
        columns.weightIndices = PDFDecodedImageHelper::getIndices(columns.filter, 1, memory);
        columns.factors = getStoredCount() == 1 ? columns.weights : memory.takeFloats(readCount * PDFGraphicsKernelMemory::Mark(getStoredCount()));
    }
    return columns;
}

PDFDecodedImagePlane::SampleRow PDFDecodedImagePlane::getSampleRow(int row, int begin, int end, bool isRaw, PDFGraphicsKernelMemory& memory) const
{
    SampleRow result;
    const qint64 rowOffset = row * m_stride;
    const unsigned char* rowData = reinterpret_cast<const unsigned char*>(m_data.constData()) + rowOffset;
    const qint64 first = qint64(begin) * m_sampleCount;
    const qint64 count = (qint64(end) - begin) * m_sampleCount;
    const int readCount = PDFDecodedImageHelper::getReadCount(begin, end);
    const qint64 readSize = qint64(readCount) * m_sampleCount;

    if (m_format != Format::Packed)
    {
        // The samples are used in their place, unless the kernels would read behind the end of the data
        const qint64 sampleSize = m_format == Format::Bytes ? 1 : 2;
        const unsigned char* data = rowData + first * sampleSize;
        if (rowOffset + (first + readSize) * sampleSize > m_data.size())
        {
            unsigned char* copy = memory.takeBytes(PDFGraphicsKernelMemory::Mark(readSize * sampleSize));
            std::memcpy(copy, data, size_t(count * sampleSize));
            std::memset(copy + count * sampleSize, 0, size_t((readSize - count) * sampleSize));
            data = copy;
        }
        result.bytes = m_format == Format::Bytes ? data : nullptr;
        result.shorts = m_format == Format::Bytes ? nullptr : reinterpret_cast<const unsigned short*>(data);
    }
    else if (m_bitsPerSample <= 8)
    {
        unsigned char* samples = memory.takeBytes(PDFGraphicsKernelMemory::Mark(readSize));
        std::fill(samples + count, samples + readSize, static_cast<unsigned char>(0));
        if (m_bitsPerSample == 1)
        {
            PDFDecodedImageHelper::expandBits(samples, rowData, first, count);
        }
        else if (8 % m_bitsPerSample == 0)
        {
            // A sample is inside of one byte
            const int bits = m_bitsPerSample;
            const int mask = (1 << bits) - 1;
            for (qint64 i = 0; i < count; ++i)
            {
                const qint64 bit = (first + i) * bits;
                samples[i] = static_cast<unsigned char>((rowData[bit >> 3] >> (8 - bits - int(bit & 7))) & mask);
            }
        }
        else
        {
            for (qint64 i = 0; i < count; ++i)
            {
                samples[i] = static_cast<unsigned char>(getPackedSample(rowData, first + i));
            }
        }
        result.bytes = samples;
    }
    else
    {
        unsigned short* samples = memory.takeShorts(PDFGraphicsKernelMemory::Mark(readSize));
        const bool isAligned = quintptr(rowData) % sizeof(unsigned short) == 0;
        if (m_bitsPerSample == 16 && isAligned && rowOffset + 2 * (first + readSize) <= m_data.size())
        {
            PDFGraphicsKernelAccess::get().swapBytes(samples, reinterpret_cast<const unsigned short*>(rowData) + first, int(readSize));
        }
        else
        {
            std::fill(samples + count, samples + readSize, static_cast<unsigned short>(0));
            for (qint64 i = 0; i < count; ++i)
            {
                samples[i] = static_cast<unsigned short>(getPackedSample(rowData, first + i));
            }
        }
        result.shorts = samples;
    }

    if (!m_limited.empty() && !isRaw)
    {
        unsigned short* limited = memory.takeShorts(PDFGraphicsKernelMemory::Mark(readSize));
        const size_t valueCount = m_limited.size() / size_t(m_sampleCount);
        for (size_t i = 0; i < size_t(readSize); ++i)
        {
            limited[i] = m_limited[i % size_t(m_sampleCount) * valueCount + (result.bytes ? result.bytes[i] : result.shorts[i])];
        }
        result.bytes = nullptr;
        result.shorts = limited;
    }
    if (!m_table.empty() && !isRaw)
    {
        // The colors of an Indexed image
        const size_t componentCount = size_t(m_componentCount);
        unsigned char* colors = memory.takeBytes(PDFGraphicsKernelMemory::Mark(size_t(readCount) * componentCount));
        for (size_t i = 0; i < size_t(readCount); ++i)
        {
            const size_t sample = result.bytes ? result.bytes[i] : result.shorts[i];
            for (size_t j = 0; j < componentCount; ++j)
            {
                colors[i * componentCount + j] = m_table[sample * componentCount + j];
            }
        }
        result.bytes = colors;
        result.shorts = nullptr;
    }
    return result;
}

void PDFDecodedImagePlane::updateWeights(Columns& columns, int row, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    if (columns.weightRow == row)
    {
        // A row cut by the side of two pixels
        return;
    }

    const int begin = columns.filter.begin;
    const int pixelCount = std::min(columns.readCount, m_columnCount - begin);
    if (m_weights)
    {
        const int block = row / columns.maskRows.count * columns.maskRows.count;
        if (columns.maskFirstRow != block)
        {
            createWeightAxis(m_weights->getHeight(), getHeight()).updateFilter(columns.maskRows, block);
            columns.maskFirstRow = block;
        }

        // More rows are often under the same rows of a coarse mask
        const PDFImageFilter& maskRows = columns.maskRows;
        const int index = row - block;
        const Columns::MaskRow maskRow = { maskRows.start[index], maskRows.innerCount[index], { maskRows.first[index], maskRows.inner[index], maskRows.beforeLast[index], maskRows.last[index] } };
        const bool isSame = columns.weightRow >= 0 && columns.maskRow == maskRow;
        columns.weightRow = row;
        columns.maskRow = maskRow;
        if (isSame)
        {
            return;
        }

        Columns maskColumns;
        maskColumns.filter = columns.maskFilter;
        maskColumns.indices = columns.maskIndices;
        maskColumns.readCount = PDFDecodedImageHelper::getReadCount(columns.maskFilter.begin, columns.maskFilter.end);
        m_weights->getRow(maskColumns, maskRows, index, &columns.weights, nullptr, memory);
    }
    else
    {
        // 8.9.6.4: a pixel is masked, if all its samples are in their ranges
        columns.weightRow = row;
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const SampleRow samples = getSampleRow(row, begin, begin + pixelCount, true, memory);
        const size_t sampleCount = size_t(m_sampleCount);
        for (size_t i = 0; i < size_t(pixelCount); ++i)
        {
            bool isMasked = true;
            for (size_t j = 0; j < sampleCount; ++j)
            {
                const unsigned int sample = samples.bytes ? samples.bytes[i * sampleCount + j] : samples.shorts[i * sampleCount + j];
                isMasked = isMasked && sample >= m_colorKey[2 * j] && sample <= m_colorKey[2 * j + 1];
            }
            columns.weights[i] = isMasked ? 0.0f : 1.0f;
        }
        memory.release(mark);
    }
    std::fill(columns.weights + pixelCount, columns.weights + columns.readCount, 0.0f);

    const float first = columns.weights[0];
    const bool isEqual = (first == 0.0f || first == 1.0f) && std::all_of(columns.weights, columns.weights + (columns.filter.end - begin), [first](float weight) { return weight == first; });
    columns.equalWeight = isEqual ? std::optional<float>(first) : std::nullopt;
    if (!isEqual && columns.factors != columns.weights)
    {
        // A factor for each number of the samples
        std::array<const float*, PDFColor::MAXIMUM_SIZE> sources = { };
        std::fill(sources.begin(), sources.end(), columns.weights);
        kernel.interleave(columns.factors, sources.data(), getStoredCount(), 1.0f, columns.readCount);
    }
}

void PDFDecodedImagePlane::getNearestRow(const Columns& columns, int sampleRow, float* const* targets, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFImageFilter& x = columns.filter;
    const SampleRow samples = getSampleRow(sampleRow, x.begin, x.end, false, memory);
    const int stride = getStoredCount();
    for (int i = 0; i < stride; ++i)
    {
        if (samples.bytes)
        {
            kernel.gatherFromUInt8(targets[i], samples.bytes + i, columns.indices, m_factor, x.count);
        }
        else
        {
            kernel.gatherFromUInt16(targets[i], samples.shorts + i, columns.indices, m_factor, x.count);
        }
    }
}

void PDFDecodedImagePlane::getMeanRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    // The rows are added first, all their numbers at once; behind them is the sum of the weights
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFImageFilter& x = columns.filter;
    const int stride = getStoredCount();
    const int valueCount = columns.readCount * stride;
    float* sums = memory.takeFloats(PDFGraphicsKernelMemory::Mark(valueCount));
    float* weightSums = weights ? memory.takeFloats(PDFGraphicsKernelMemory::Mark(columns.readCount)) : nullptr;
    kernel.fill(sums, 0.0f, valueCount);
    if (weights)
    {
        kernel.fill(weightSums, 0.0f, columns.readCount);
    }
    PDFDecodedImageHelper::visitRows(y, row, [&](int sampleRow, float weight)
    {
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const float factor = weight * m_factor;
        if (weights)
        {
            updateWeights(columns, sampleRow, memory);
            if (columns.equalWeight == 0.0f)
            {
                // It would add only zeros
                return;
            }
            kernel.addScaled(weightSums, columns.weights, weight, columns.readCount);
        }
        const bool isRowWeighted = weights && !columns.equalWeight;
        const SampleRow samples = getSampleRow(sampleRow, x.begin, x.end, false, memory);
        if (samples.bytes)
        {
            isRowWeighted ? kernel.addProductFromUInt8(sums, samples.bytes, columns.factors, factor, valueCount) : kernel.addScaledFromUInt8(sums, samples.bytes, factor, valueCount);
        }
        else
        {
            isRowWeighted ? kernel.addProductFromUInt16(sums, samples.shorts, columns.factors, factor, valueCount) : kernel.addScaledFromUInt16(sums, samples.shorts, factor, valueCount);
        }
        memory.release(mark);
    });

    if (!x.isNearest && x.maximumInnerCount > 0 && (stride == 3 || stride == 4))
    {
        kernel.reducePixels(targets, stride, sums, columns.indices, x.innerCount, x.first, x.inner, x.beforeLast, x.last, x.count);
    }
    else
    {
        for (int i = 0; i < stride; ++i)
        {
            PDFDecodedImageHelper::reduceColumns(targets[i], sums + i, stride, columns.indices, x);
        }
    }
    if (weights)
    {
        PDFDecodedImageHelper::reduceColumns(weights, weightSums, 1, columns.weightIndices, x);
    }
}

void PDFDecodedImagePlane::getStoredRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    float* usedWeights = isWeighted() ? weights : nullptr;
    if (!usedWeights && columns.filter.isNearest && y.isNearest)
    {
        getNearestRow(columns, y.start[row], targets, memory);
    }
    else
    {
        getMeanRow(columns, y, row, targets, usedWeights, memory);
    }
    memory.release(mark);
}

void PDFDecodedImagePlane::getRow(Columns& columns, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    const int count = columns.filter.count;
    if (m_ends.empty())
    {
        getStoredRow(columns, y, row, targets, weights, memory);
    }
    else
    {
        // Between the two colors of an Indexed image of 1 bit, the part of the second one is enough
        float* part = memory.takeFloats(PDFGraphicsKernelMemory::Mark(count));
        getStoredRow(columns, y, row, &part, nullptr, memory);
        const size_t componentCount = size_t(m_componentCount);
        for (size_t i = 0; i < componentCount; ++i)
        {
            kernel.fill(targets[i], m_ends[i], count);
            kernel.addScaled(targets[i], part, m_ends[i + componentCount] - m_ends[i], count);
        }
    }

    if (m_decodeOffset != 0.0f || m_decodeFactor != 1.0f)
    {
        float* decoded = memory.takeFloats(PDFGraphicsKernelMemory::Mark(count));
        kernel.fill(decoded, m_decodeOffset, count);
        kernel.addScaled(decoded, targets[0], m_decodeFactor, count);
        kernel.clamp(targets[0], decoded, 0.0f, 1.0f, count);
    }
    memory.release(mark);
}

void PDFDecodedImagePlane::finishRow(float* const* targets, int targetCount, float* weights, int count, PDFGraphicsKernelMemory& memory)
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    unsigned short* rounded = memory.takeShorts(PDFGraphicsKernelMemory::Mark(count));
    float* color = memory.takeFloats(PDFGraphicsKernelMemory::Mark(count));
    const auto round = [&kernel, rounded, count](float* target, const float* source)
    {
        kernel.convertToUInt16(rounded, source, count);
        kernel.convertFromUInt16(target, rounded, 1.0f / 65535.0f, 0.0f, count);
    };
    for (int i = 0; i < targetCount; ++i)
    {
        if (weights)
        {
            kernel.unpremultiply(color, targets[i], weights, count);
        }
        round(targets[i], weights ? color : targets[i]);
    }
    if (weights)
    {
        round(weights, weights);
    }
    memory.release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFDecodedImage
// ---------------------------------------------------------------------------------------------------------------------

PDFDecodedImage::PDFDecodedImage(const PDFImage& image, qint64 maximumLevelMemory) :
    m_colorSpace(image.getColorSpace()),
    m_renderingIntent(image.getRenderingIntent()),
    m_isInterpolated(image.isInterpolated()),
    m_isMaskInterpolated(image.isSoftMaskInterpolated()),
    m_imageData(image.getImageData()),
    m_maskData(image.getSoftMaskData())
{
    if (!m_imageData.isValid())
    {
        throw PDFException(PDFTranslationContext::tr("Can't decode the image."));
    }

    switch (m_imageData.getMaskingType())
    {
        case PDFImageData::MaskingType::ImageMask:
            m_maskType = MaskType::Stencil;
            m_colorSpace.reset();
            m_maskPart.image = createMask(m_imageData, true);
            return;

        case PDFImageData::MaskingType::ColorKeyMasking:
            m_maskType = MaskType::ColorKey;
            break;

        case PDFImageData::MaskingType::SoftMask:
            m_maskType = image.isExplicitMask() ? MaskType::Explicit : MaskType::Soft;
            m_maskPart.image = createMask(m_maskData, false);
            break;

        case PDFImageData::MaskingType::None:
            break;
    }
    createColors(maximumLevelMemory);
}

PDFDecodedImage::~PDFDecodedImage() = default;

std::shared_ptr<PDFDecodedImagePlane> PDFDecodedImage::createPlane(const PDFImageData& data)
{
    const std::shared_ptr<PDFDecodedImagePlane> plane(new PDFDecodedImagePlane());
    const int bits = int(data.getBitsPerComponent());
    plane->m_width = int(data.getWidth());
    plane->m_height = int(data.getHeight());
    plane->m_columnCount = plane->m_width;
    plane->m_rowCount = plane->m_height;
    plane->m_sampleCount = int(data.getComponents());
    plane->m_componentCount = plane->m_sampleCount;
    plane->m_bitsPerSample = bits;
    plane->m_format = bits == 8 ? PDFDecodedImagePlane::Format::Bytes : PDFDecodedImagePlane::Format::Packed;
    plane->m_factor = float(1.0 / ((1 << std::min(bits, 16)) - 1));
    plane->m_stride = data.getStride();
    plane->m_data = data.getData();
    return plane;
}

std::shared_ptr<PDFDecodedImagePlane> PDFDecodedImage::createMask(const PDFImageData& data, bool isStencil)
{
    if (!data.isValid())
    {
        throw PDFException(PDFTranslationContext::tr("Invalid size of soft mask."));
    }
    if (data.getComponents() != 1)
    {
        throw PDFException(PDFTranslationContext::tr("Soft mask should have only 1 color component (alpha) instead of %1.").arg(data.getComponents()));
    }
    if (isStencil && data.getBitsPerComponent() != 1)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid number bits of image mask (should be 1 bit instead of %1 bits).").arg(data.getBitsPerComponent()));
    }

    // The sample 0 of a stencil mask is painted, unless /Decode is [1 0] (8.9.6.2)
    std::vector<PDFReal> decode = data.getDecode();
    if (decode.empty())
    {
        decode = { 0.0, 1.0 };
    }
    if (decode.size() != 2)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid size of the decode array. Expected %1, actual %2.").arg(2).arg(decode.size()));
    }
    const std::shared_ptr<PDFDecodedImagePlane> plane = createPlane(data);
    limitDecode(*plane, decode, { { 0.0, 1.0 } });
    const float value0 = PDFDecodedImageHelper::getFinite(isStencil ? 1.0 - decode[0] : decode[0]);
    const float value1 = PDFDecodedImageHelper::getFinite(isStencil ? 1.0 - decode[1] : decode[1]);
    plane->m_isBitonal = data.getBitsPerComponent() == 1;
    plane->m_decodeOffset = value0;
    plane->m_decodeFactor = value1 - value0;

    // A mask that masks nothing is common; the image is opaque then
    const bool isOpaqueZero = value0 >= 1.0f;
    if (!isStencil && (isOpaqueZero || value1 >= 1.0f))
    {
        const char opaque = isOpaqueZero ? char(0) : char(-1);
        if (std::all_of(plane->m_data.cbegin(), plane->m_data.cend(), [opaque](char byte) { return byte == opaque; }))
        {
            return nullptr;
        }
    }
    return plane;
}

void PDFDecodedImage::createColors(qint64 maximumLevelMemory)
{
    const size_t componentCount = m_imageData.getComponents();
    const size_t spaceComponentCount = m_colorSpace ? m_colorSpace->getColorComponentCount() : 0;
    if (componentCount != spaceComponentCount)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid colors for color space. Color space has %1 colors. Provided color count is %2.").arg(spaceComponentCount).arg(componentCount));
    }

    std::vector<PDFReal> decode = m_imageData.getDecode();
    if (decode.empty())
    {
        decode = m_colorSpace->getDefaultDecode(m_imageData.getBitsPerComponent());
    }
    if (decode.size() != 2 * componentCount)
    {
        throw PDFException(PDFTranslationContext::tr("Invalid size of the decode array. Expected %1, actual %2.").arg(2 * componentCount).arg(decode.size()));
    }

    const std::shared_ptr<PDFDecodedImagePlane> plane = createPlane(m_imageData);
    m_sampleColorSpace = m_colorSpace;
    if (m_colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Indexed)
    {
        // /Decode gives the index. The color space has all its colors, it is checked when it is loaded. The table has the colors of the samples in bytes, the fractions of the ranges of the base space.
        const PDFIndexedColorSpace* indexedSpace = static_cast<const PDFIndexedColorSpace*>(m_colorSpace.data());
        m_sampleColorSpace = indexedSpace->getBaseColorSpace();
        const size_t baseCount = m_sampleColorSpace->getColorComponentCount();
        const QByteArray& colors = indexedSpace->getColors();
        const size_t valueCount = size_t(1) << std::min(m_imageData.getBitsPerComponent(), 16u);
        plane->m_table.assign(valueCount * baseCount, 0);
        for (size_t i = 0; i < valueCount; ++i)
        {
            const double value = decode[0] + double(i) / double(valueCount - 1) * (decode[1] - decode[0]);
            const size_t index = size_t(std::clamp(qRound(PDFDecodedImageHelper::getFinite(value)), 0, std::max(indexedSpace->getMaxValue(), 0)));
            std::copy_n(colors.cbegin() + qsizetype(index * baseCount), baseCount, plane->m_table.begin() + std::ptrdiff_t(i * baseCount));
        }
        plane->m_componentCount = int(baseCount);
        plane->m_factor = 1.0f / 255.0f;

        decode.clear();
        for (size_t i = 0; i < baseCount; ++i)
        {
            const std::pair<PDFColorComponent, PDFColorComponent> range = m_sampleColorSpace->getColorComponentRange(i);
            decode.push_back(range.first);
            decode.push_back(range.second);
        }
    }
    else
    {
        std::vector<std::pair<PDFReal, PDFReal>> ranges;
        for (size_t i = 0; i < componentCount; ++i)
        {
            ranges.push_back(m_colorSpace->getColorComponentRange(i));
        }
        limitDecode(*plane, decode, ranges);
    }
    std::transform(decode.cbegin(), decode.cend(), std::back_inserter(m_decode), PDFDecodedImageHelper::getFinite);

    if (m_maskType == MaskType::ColorKey)
    {
        const std::vector<PDFInteger>& colorKey = m_imageData.getColorKeyMask();
        if (colorKey.size() != 2 * componentCount)
        {
            throw PDFException(PDFTranslationContext::tr("Invalid number of color components in color key mask. Expected %1, provided %2.").arg(2 * componentCount).arg(colorKey.size()));
        }

        // Only the higher 16 bits of a sample are used. An empty range masks nothing.
        const int shift = std::max(int(m_imageData.getBitsPerComponent()) - 16, 0);
        constexpr PDFInteger MAXIMUM = std::numeric_limits<unsigned int>::max();
        for (size_t i = 0; i < colorKey.size(); i += 2)
        {
            const bool isEmpty = colorKey[i + 1] < 0 || colorKey[i] > colorKey[i + 1];
            plane->m_colorKey.push_back(isEmpty ? 1u : static_cast<unsigned int>(std::clamp(colorKey[i], PDFInteger(0), MAXIMUM) >> shift));
            plane->m_colorKey.push_back(isEmpty ? 0u : static_cast<unsigned int>(std::clamp(colorKey[i + 1], PDFInteger(0), MAXIMUM) >> shift));
        }
    }

    if (m_maskPart.image)
    {
        // A mask with a matte color has the size of the image (Table 143). With another size the matte color is removed too.
        const std::vector<PDFReal>& matte = m_maskData.getMatte();
        m_isMatteInvalid = !matte.empty() && matte.size() != m_sampleColorSpace->getColorComponentCount();
        if (!matte.empty() && !m_isMatteInvalid)
        {
            std::transform(matte.cbegin(), matte.cend(), std::back_inserter(m_matte), PDFDecodedImageHelper::getFinite);
        }
        else
        {
            // The weights of a mask much more detailed than the image are the means of its level. Without the memory for it they are the means of the
            // mask itself, slower.
            const double reductionX = double(m_maskData.getWidth()) / plane->m_width;
            const double reductionY = double(m_maskData.getHeight()) / plane->m_height;
            const bool isLevel = getMaskCost(reductionX, reductionY).memory <= maximumLevelMemory;
            plane->m_weights = getMask(isLevel ? reductionX : 1.0, isLevel ? reductionY : 1.0);
        }
    }

    plane->m_isBitonal = m_imageData.getBitsPerComponent() == 1 && componentCount == 1 && !plane->isWeighted();
    if (plane->m_isBitonal && !plane->m_table.empty())
    {
        // The means are between two colors
        std::transform(plane->m_table.cbegin(), plane->m_table.cend(), std::back_inserter(plane->m_ends), [](unsigned char value) { return float(value) / 255.0f; });
        plane->m_table.clear();
        plane->m_factor = 1.0f;
    }
    m_colorPart.image = plane;
}

PDFDecodedImagePlanePointer PDFDecodedImage::getColors(double reductionX, double reductionY, const PDFOperationControl* operationControl) const
{
    return getPlane(m_colorPart, reductionX, reductionY, operationControl);
}

PDFDecodedImagePlanePointer PDFDecodedImage::getMask(double reductionX, double reductionY, const PDFOperationControl* operationControl) const
{
    return getPlane(m_maskPart, reductionX, reductionY, operationControl);
}

qint64 PDFDecodedImage::getMemorySize() const
{
    // The data of the planes, which are not reduced, are those of the image
    qint64 size = qint64(m_imageData.getData().size()) + qint64(m_maskData.getData().size());
    QMutexLocker lock(&m_mutex);
    for (const Part* part : { &m_colorPart, &m_maskPart })
    {
        size += part->image ? qint64(part->image->m_table.size()) + 2 * qint64(part->image->m_limited.size()) : 0;
        for (const PDFDecodedImagePlanePointer& level : part->levels)
        {
            size += level->getDataSize();
        }
        for (const std::weak_ptr<const PDFDecodedImagePlane>& released : part->released)
        {
            const PDFDecodedImagePlanePointer level = released.lock();
            size += level ? level->getDataSize() : 0;
        }
    }
    return size;
}

PDFDecodedImagePlanePointer PDFDecodedImage::getPlane(Part& part, double reductionX, double reductionY, const PDFOperationControl* operationControl) const
{
    if (!part.image)
    {
        return nullptr;
    }

    QMutexLocker lock(&m_mutex);
    const PDFDecodedImagePlanePointer level = getLevel(part, getScales(part, reductionX, reductionY), operationControl);

    // The oldest of the stretched levels is released, it is created again with the same samples when it is needed. A picture can still use it.
    const auto isStretched = [](const PDFDecodedImagePlanePointer& plane) { return plane->m_scaleX != plane->m_scaleY; };
    while (std::count_if(part.levels.cbegin(), part.levels.cend(), isStretched) > std::ptrdiff_t(MAXIMUM_STRETCHED_LEVELS))
    {
        const auto it = std::find_if(part.levels.begin(), part.levels.end(), isStretched);
        part.released.push_back(*it);
        part.levels.erase(it);
    }
    std::erase_if(part.released, [](const std::weak_ptr<const PDFDecodedImagePlane>& plane) { return plane.expired(); });
    return level;
}

PDFDecodedImage::Scales PDFDecodedImage::getScales(const Part& part, double reductionX, double reductionY)
{
    // Both directions have the same level, unless one of them is reduced much more
    const double smaller = std::min(reductionX, reductionY);
    if (std::max(reductionX, reductionY) < 2.0 * smaller)
    {
        reductionX = smaller;
        reductionY = smaller;
    }

    // The cells of 8 x 8 samples of an image of 1 bit are reduced in both directions
    const bool isBitonal = part.image->m_isBitonal;
    const int firstScale = isBitonal && smaller >= BITONAL_LEVEL_REDUCTION ? BITONAL_STEP : 1;
    const auto getScale = [isBitonal, firstScale](double reduction)
    {
        int scale = firstScale;
        while (reduction / scale >= (isBitonal && scale == 1 ? BITONAL_LEVEL_REDUCTION : LEVEL_REDUCTION) && scale < MAXIMUM_SCALE)
        {
            scale *= LEVEL_STEP;
        }
        return scale;
    };
    return Scales{ getScale(reductionX), getScale(reductionY) };
}

PDFDecodedImage::Scales PDFDecodedImage::getParentScales(const Part& part, const Scales& scales)
{
    // A level is always created from the same one, so it does not depend on what has been drawn before
    // An image of 1 bit has the levels 8, 32, 128, ... in both directions, or 4, 16, 64, ... in one direction.
    const bool isCell = part.image->m_isBitonal && std::countr_zero(static_cast<unsigned int>(scales.x)) % 2 != 0;
    const int firstScale = isCell ? BITONAL_STEP : 1;
    if (scales == Scales{ firstScale, firstScale })
    {
        return Scales();
    }
    return Scales{ std::max(scales.x / LEVEL_STEP, firstScale), std::max(scales.y / LEVEL_STEP, firstScale) };
}

PDFDecodedImage::LevelCost PDFDecodedImage::getCost(const Part& part, double reductionX, double reductionY) const
{
    LevelCost cost;
    if (!part.image)
    {
        return cost;
    }

    const PDFDecodedImagePlane& image = *part.image;
    const auto getSampleCount = [&image](const Scales& scales) { return ((qint64(image.m_width) + scales.x - 1) / scales.x) * ((qint64(image.m_height) + scales.y - 1) / scales.y); };
    const int valueCount = image.getStoredCount() + (image.isWeighted() ? 1 : 0);
    Scales scales = getScales(part, reductionX, reductionY);
    QMutexLocker lock(&m_mutex);
    while (!(scales == Scales()) && std::none_of(part.levels.cbegin(), part.levels.cend(), [&scales](const PDFDecodedImagePlanePointer& level) { return isLevel(*level, scales); }))
    {
        // The cells of 8 x 8 samples have a byte, 64 samples are counted at once
        const bool isCell = scales == Scales{ BITONAL_STEP, BITONAL_STEP };
        const Scales parent = getParentScales(part, scales);
        cost.memory += getSampleCount(scales) * valueCount * (isCell ? 1 : 2);
        cost.work += isCell ? getSampleCount(scales) : getSampleCount(parent) * valueCount;
        scales = parent;
    }
    return cost;
}

PDFDecodedImagePlanePointer PDFDecodedImage::getLevel(Part& part, const Scales& scales, const PDFOperationControl* operationControl)
{
    if (scales == Scales())
    {
        return part.image;
    }
    const auto it = std::find_if(part.levels.begin(), part.levels.end(), [&scales](const PDFDecodedImagePlanePointer& level) { return isLevel(*level, scales); });
    if (it != part.levels.end())
    {
        std::rotate(it, it + 1, part.levels.end());
        return part.levels.back();
    }

    const Scales parentScales = getParentScales(part, scales);
    const PDFDecodedImagePlanePointer parent = getLevel(part, parentScales, operationControl);
    const PDFDecodedImagePlanePointer level = parent ? createLevel(*parent, scales.x / parentScales.x, scales.y / parentScales.y, operationControl) : nullptr;
    if (level)
    {
        part.levels.push_back(level);
    }
    return level;
}

void PDFDecodedImage::limitDecode(PDFDecodedImagePlane& plane, std::vector<PDFReal>& decode, const std::vector<std::pair<PDFReal, PDFReal>>& ranges)
{
    // 8.9.5.2: a number out of the range is changed to the nearest one in the range. The mean of the samples has to be that of the changed ones.
    std::vector<PDFReal> limited;
    for (size_t i = 0; i < decode.size(); ++i)
    {
        limited.push_back(std::clamp(PDFDecodedImageHelper::getFiniteNumber(decode[i]), ranges[i / 2].first, std::max(ranges[i / 2].first, ranges[i / 2].second)));
    }
    if (limited == decode)
    {
        return;
    }

    // An image of 1 bit has only the two numbers
    const size_t valueCount = size_t(1) << std::min(plane.m_bitsPerSample, 16);
    for (size_t i = 0; i < ranges.size() && valueCount > 2; ++i)
    {
        const PDFReal first = PDFDecodedImageHelper::getFiniteNumber(decode[2 * i]);
        const PDFReal length = PDFDecodedImageHelper::getFiniteNumber(decode[2 * i + 1]) - first;
        const PDFReal limitedLength = limited[2 * i + 1] - limited[2 * i];
        for (size_t j = 0; j < valueCount; ++j)
        {
            const PDFReal value = std::clamp(first + PDFReal(j) / PDFReal(valueCount - 1) * length, ranges[i].first, std::max(ranges[i].first, ranges[i].second));
            const PDFReal part = limitedLength != 0.0 ? (value - limited[2 * i]) / limitedLength : 0.0;
            plane.m_limited.push_back(static_cast<unsigned short>(std::lround(std::clamp(part, 0.0, 1.0) * 65535.0)));
        }
    }
    plane.m_factor = valueCount > 2 ? 1.0f / 65535.0f : plane.m_factor;
    decode = std::move(limited);
}

std::shared_ptr<PDFDecodedImagePlane> PDFDecodedImage::createLevelPlane(const PDFDecodedImagePlane& source, int stepX, int stepY, int sampleCount, bool isCount)
{
    using Format = PDFDecodedImagePlane::Format;

    const std::shared_ptr<PDFDecodedImagePlane> plane(new PDFDecodedImagePlane());
    plane->m_width = source.m_width;
    plane->m_height = source.m_height;
    plane->m_scaleX = source.m_scaleX * stepX;
    plane->m_scaleY = source.m_scaleY * stepY;
    plane->m_columnCount = int((qint64(source.m_width) + plane->m_scaleX - 1) / plane->m_scaleX);
    plane->m_rowCount = int((qint64(source.m_height) + plane->m_scaleY - 1) / plane->m_scaleY);
    plane->m_sampleCount = sampleCount;
    plane->m_componentCount = sampleCount;
    plane->m_format = isCount ? Format::Bytes : Format::Shorts;
    plane->m_bitsPerSample = isCount ? 8 : 16;
    plane->m_factor = isCount ? 1.0f / PDFDecodedImageHelper::BITONAL_CELL : 1.0f / 65535.0f;
    plane->m_stride = qint64(plane->m_columnCount) * sampleCount * (isCount ? 1 : 2);
    plane->m_data = QByteArray(qsizetype(plane->m_stride * plane->m_rowCount), Qt::Uninitialized);
    return plane;
}

bool PDFDecodedImage::fillBitCounts(const PDFDecodedImagePlane& source, PDFDecodedImagePlane& level, const PDFOperationControl* operationControl)
{
    using Helper = PDFDecodedImageHelper;

    // A byte of the source is a row of a cell. The bits behind the width are not samples.
    const unsigned char* sourceData = reinterpret_cast<const unsigned char*>(source.m_data.constData());
    unsigned char* levelData = reinterpret_cast<unsigned char*>(level.m_data.data());
    const int restWidth = source.m_width % BITONAL_STEP;
    const unsigned char lastMask = restWidth == 0 ? 0xFF : static_cast<unsigned char>(0xFF00 >> restWidth);
    const int lastColumn = level.m_columnCount - 1;
    for (int row = 0; row < level.m_rowCount; ++row)
    {
        if (row % CONTROL_PERIOD == 0 && PDFOperationControl::isOperationCanceled(operationControl))
        {
            return false;
        }

        unsigned char* target = levelData + row * level.m_stride;
        std::fill_n(target, level.m_columnCount, static_cast<unsigned char>(0));
        const int firstRow = row * BITONAL_STEP;
        const int rowCount = std::min(BITONAL_STEP, source.m_height - firstRow);
        for (int i = 0; i < rowCount; ++i)
        {
            const unsigned char* samples = sourceData + (firstRow + i) * source.m_stride;
            Helper::addBitCounts(target, samples, lastColumn);
            target[lastColumn] = static_cast<unsigned char>(target[lastColumn] + std::popcount(static_cast<unsigned char>(samples[lastColumn] & lastMask)));
        }

        // The number of a cell with less samples is that of a whole one with the same mean
        const auto scaleCell = [](unsigned char& cell, int sampleCount)
        {
            constexpr int CELL = int(Helper::BITONAL_CELL);
            cell = static_cast<unsigned char>((2 * int(cell) * CELL + sampleCount) / (2 * sampleCount));
        };
        for (int i = 0; i < lastColumn && rowCount < BITONAL_STEP; ++i)
        {
            scaleCell(target[i], rowCount * BITONAL_STEP);
        }
        scaleCell(target[lastColumn], rowCount * (restWidth == 0 ? BITONAL_STEP : restWidth));
    }
    return true;
}

PDFDecodedImagePlanePointer PDFDecodedImage::createLevel(const PDFDecodedImagePlane& source, int stepX, int stepY, const PDFOperationControl* operationControl)
{
    using Helper = PDFDecodedImageHelper;

    // The samples of a level are the stored numbers of the source, without its /Decode and its two colors
    const bool isCount = source.m_isBitonal && source.m_format == PDFDecodedImagePlane::Format::Packed && stepX == BITONAL_STEP && stepY == BITONAL_STEP;
    const int valueCount = source.getStoredCount();
    const std::shared_ptr<PDFDecodedImagePlane> level = createLevelPlane(source, stepX, stepY, valueCount, isCount);
    level->m_isBitonal = source.m_isBitonal;
    level->m_componentCount = source.m_componentCount;
    level->m_ends = source.m_ends;
    level->m_decodeOffset = source.m_decodeOffset;
    level->m_decodeFactor = source.m_decodeFactor;
    if (isCount)
    {
        return fillBitCounts(source, *level, operationControl) ? level : nullptr;
    }
    char* levelData = level->m_data.data();
    const std::shared_ptr<PDFDecodedImagePlane> weights = source.isWeighted() ? createLevelPlane(source, stepX, stepY, 1, false) : nullptr;
    char* weightData = weights ? weights->m_data.data() : nullptr;

    // By strips of columns, whose samples stay in the cache of the processor
    constexpr int STRIP = 512;
    constexpr int ROWS = Helper::KERNEL_COUNT;
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFImageAxis axisX(0.0, stepX, source.getWidth(), PDFImageAxis::Mode::Mean);
    const PDFImageAxis axisY(0.0, stepY, source.getHeight(), PDFImageAxis::Mode::Mean);
    PDFGraphicsKernelMemory memory;
    memory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(STRIP) + PDFImageAxis::getFilterMemorySize(ROWS) + source.getColumnsMemorySize(axisX.getMaximumSampleCount(STRIP), STRIP) + source.getRowMemorySize(axisX.getMaximumSampleCount(STRIP), STRIP) +
                                                  (valueCount + 4) * Helper::getRowSize(STRIP)));
    std::vector<float*> targets(size_t(valueCount), nullptr);
    std::generate(targets.begin(), targets.end(), [&memory]() { return memory.takeFloats(STRIP); });
    float* weightRow = memory.takeFloats(STRIP);
    unsigned short* shorts = memory.takeShorts(STRIP);
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    for (int column = 0; column < level->m_columnCount; column += STRIP)
    {
        memory.release(mark);
        const int pixelCount = std::min(STRIP, level->m_columnCount - column);
        PDFDecodedImagePlane::Columns columns = source.createColumns(axisX, column, int(Helper::getPaddedCount(pixelCount)), memory);
        const int count = columns.filter.count;
        PDFImageFilter y = axisY.createFilter(0, ROWS, memory);
        for (int row = 0; row < level->m_rowCount; ++row)
        {
            if (row % ROWS == 0)
            {
                axisY.updateFilter(y, row);
            }
            if (row % CONTROL_PERIOD == 0 && PDFOperationControl::isOperationCanceled(operationControl))
            {
                return nullptr;
            }

            source.getStoredRow(columns, y, row % ROWS, targets.data(), weightRow, memory);
            if (weights)
            {
                PDFDecodedImagePlane::finishRow(targets.data(), valueCount, weightRow, count, memory);
                kernel.convertToUInt16(shorts, weightRow, count);
                std::copy_n(shorts, pixelCount, reinterpret_cast<unsigned short*>(weightData + row * weights->m_stride) + column);
            }
            unsigned short* samples = reinterpret_cast<unsigned short*>(levelData + row * level->m_stride) + qsizetype(column) * valueCount;
            for (int i = 0; i < valueCount; ++i)
            {
                kernel.convertToUInt16(shorts, targets[size_t(i)], count);
                for (int j = 0; j < pixelCount; ++j)
                {
                    samples[qsizetype(j) * valueCount + i] = shorts[j];
                }
            }
        }
    }
    level->m_weights = weights;
    return level;
}

}   // namespace pdf
