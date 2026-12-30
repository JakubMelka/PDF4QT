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
#include <QtEndian>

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

    /// Reads 64 bits from the bit \p index, the first one is the highest. The bits behind the end are zero.
    static quint64 getBits(const unsigned char* data, qint64 size, qint64 index)
    {
        const qint64 byte = index / 8;
        const int shift = int(index % 8);
        std::array<unsigned char, 9> rest = { };
        const unsigned char* source = data + byte;
        if (byte + qint64(rest.size()) > size)
        {
            std::copy(data + std::min(byte, size), data + size, rest.begin());
            source = rest.data();
        }
        return (qFromBigEndian<quint64>(source) << shift) | (quint64(source[8]) >> (8 - shift));
    }

    /// Number of the bits 1 of \p count bits
    static int getBitCount(const unsigned char* data, qint64 size, qint64 index, int count)
    {
        int result = 0;
        for (; count >= 64; count -= 64, index += 64)
        {
            result += std::popcount(getBits(data, size, index));
        }
        return count > 0 ? result + std::popcount(getBits(data, size, index) >> (64 - count)) : result;
    }

    /// A number of a document as a finite one for the kernels
    static float getFinite(double value) { return std::isfinite(value) ? float(std::clamp(value, -1.0e6, 1.0e6)) : 0.0f; }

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

    /// The samples of the pixels from the beginning of the used ones
    static const int* getRelativeStarts(const PDFImageFilter& filter, PDFGraphicsKernelMemory& memory)
    {
        int* starts = memory.takeIntegers(PDFGraphicsKernelMemory::Mark(filter.count));
        std::transform(filter.start, filter.start + filter.count, starts, [&filter](int start) { return start - filter.begin; });
        return starts;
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
    int* start = memory.takeIntegers(size);
    int* innerCount = memory.takeIntegers(size);
    float* firstWeight = memory.takeFloats(size);
    float* innerWeight = memory.takeFloats(size);
    float* beforeLastWeight = memory.takeFloats(size);
    float* lastWeight = memory.takeFloats(size);

    const double lastSample = std::ceil(m_extent) - 1.0;
    int begin = std::numeric_limits<int>::max();
    int end = 0;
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
                start[i] = int(std::clamp(std::floor(middle), 0.0, lastSample));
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
        begin = std::min(begin, start[i]);
        end = std::max(end, start[i] + usedCount);
    }

    PDFImageFilter filter;
    filter.start = start;
    filter.innerCount = innerCount;
    filter.first = firstWeight;
    filter.inner = innerWeight;
    filter.beforeLast = beforeLastWeight;
    filter.last = lastWeight;
    filter.count = count;
    filter.begin = begin;
    filter.end = end;
    filter.isNearest = m_mode == Mode::Nearest;
    return filter;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFDecodedImagePlane
// ---------------------------------------------------------------------------------------------------------------------

qint64 PDFDecodedImagePlane::getDataSize() const
{
    return qint64(m_data.size()) + qint64(m_table.size()) + (m_scaleX * m_scaleY > 1 && m_weights ? m_weights->getDataSize() : 0);
}

qint64 PDFDecodedImagePlane::getRowMemorySize(qint64 sampleCount, int pixelCount) const
{
    using Helper = PDFDecodedImageHelper;

    // The samples as numbers and as the colors of an Indexed image, the sums; the starts of the pixels, the part of the second color, the
    // values after /Decode
    const qint64 readCount = Helper::getPaddedCount(sampleCount + Helper::FILTER_MARGIN);
    const qint64 stride = getStoredCount();
    qint64 size = Helper::getRowSize(readCount * m_sampleCount, sizeof(unsigned short)) + Helper::getRowSize(readCount * m_componentCount, 1) + Helper::getRowSize(readCount * stride) + 3 * Helper::getRowSize(pixelCount);
    if (isWeighted())
    {
        // The sums of the weights and a row of the weights and of a component; the samples of the color key, or the mask and its filters
        size += 3 * Helper::getRowSize(readCount) + stride * 64 + Helper::getRowSize(readCount * m_sampleCount, sizeof(unsigned short));
        if (m_weights)
        {
            const PDFImageAxis axis(0.0, m_weights->getWidth() / getWidth(), m_weights->getWidth(), PDFImageAxis::Mode::Mean);
            size += PDFImageAxis::getFilterMemorySize(int(readCount)) + PDFImageAxis::getFilterMemorySize(Helper::KERNEL_COUNT);
            size += m_weights->getRowMemorySize(axis.getMaximumSampleCount(int(readCount)), int(readCount));
        }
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
        if (8 % m_bitsPerSample == 0)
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

void PDFDecodedImagePlane::getWeightRow(float* target, int row, int begin, int count, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    const int pixelCount = std::min(count, m_columnCount - begin);
    if (m_weights)
    {
        // The mean of the mask over the samples of this plane
        const auto createAxis = [](double maskSize, double size) { return PDFImageAxis(0.0, maskSize / size, maskSize, maskSize == size ? PDFImageAxis::Mode::Nearest : PDFImageAxis::Mode::Mean); };
        const PDFImageFilter x = createAxis(m_weights->getWidth(), getWidth()).createFilter(begin, count, memory);
        const PDFImageFilter y = createAxis(m_weights->getHeight(), getHeight()).createFilter(row, PDFDecodedImageHelper::KERNEL_COUNT, memory);
        m_weights->getRow(x, y, 0, &target, nullptr, memory);
    }
    else
    {
        // 8.9.6.4: a pixel is masked, if all its samples are in their ranges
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
            target[i] = isMasked ? 0.0f : 1.0f;
        }
    }
    std::fill(target + pixelCount, target + count, 0.0f);
    memory.release(mark);
}

void PDFDecodedImagePlane::getBitonalRow(const PDFImageFilter& x, const PDFImageFilter& y, int row, float* target) const
{
    using Helper = PDFDecodedImageHelper;

    std::fill_n(target, x.count, 0.0f);
    const unsigned char* data = reinterpret_cast<const unsigned char*>(m_data.constData());
    const qint64 size = m_data.size();
    Helper::visitRows(y, row, [&](int sampleRow, float weight)
    {
        // What is read behind the end of a row has the weight 0
        const qint64 firstBit = sampleRow * m_stride * 8;
        for (int i = 0; i < x.count; ++i)
        {
            const int innerCount = x.innerCount[i];
            const qint64 bit = firstBit + x.start[i];
            const quint64 bits = Helper::getBits(data, size, bit);
            constexpr int MAXIMUM_INNER = 61;
            int inner = 0;
            quint64 rest = 0;       // The samples behind the inner ones, from the highest bit
            if (innerCount <= MAXIMUM_INNER)
            {
                rest = (bits << 1) << innerCount;
                inner = std::popcount((bits << 1) >> 1 >> (63 - innerCount));
            }
            else
            {
                rest = Helper::getBits(data, size, bit + 1 + innerCount);
                inner = Helper::getBitCount(data, size, bit + 1, innerCount);
            }
            const float value = float(int(bits >> 63)) * x.first[i] + float(inner) * x.inner[i] + float(int(rest >> 63)) * x.beforeLast[i] + float(int((rest >> 62) & 1)) * x.last[i];
            target[i] += value * weight;
        }
    });
}

void PDFDecodedImagePlane::getNearestRow(const PDFImageFilter& x, int sampleRow, float* const* targets, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const SampleRow samples = getSampleRow(sampleRow, x.begin, x.end, false, memory);
    const int* starts = PDFDecodedImageHelper::getRelativeStarts(x, memory);
    const int stride = getStoredCount();
    for (int i = 0; i < stride; ++i)
    {
        if (samples.bytes)
        {
            kernel.gatherFromUInt8(targets[i], samples.bytes + i, stride, starts, m_factor, x.count);
        }
        else
        {
            kernel.gatherFromUInt16(targets[i], samples.shorts + i, stride, starts, m_factor, x.count);
        }
    }
}

void PDFDecodedImagePlane::getMeanRow(const PDFImageFilter& x, const PDFImageFilter& y, int row, float* const* targets, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int stride = getStoredCount();
    const int valueCount = PDFDecodedImageHelper::getReadCount(x.begin, x.end) * stride;
    float* sums = memory.takeFloats(PDFGraphicsKernelMemory::Mark(valueCount));
    kernel.fill(sums, 0.0f, valueCount);
    PDFDecodedImageHelper::visitRows(y, row, [&](int sampleRow, float weight)
    {
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        const SampleRow samples = getSampleRow(sampleRow, x.begin, x.end, false, memory);
        if (samples.bytes)
        {
            kernel.addScaledFromUInt8(sums, samples.bytes, weight * m_factor, valueCount);
        }
        else
        {
            kernel.addScaledFromUInt16(sums, samples.shorts, weight * m_factor, valueCount);
        }
        memory.release(mark);
    });

    const int* starts = PDFDecodedImageHelper::getRelativeStarts(x, memory);
    for (int i = 0; i < stride; ++i)
    {
        kernel.reduceColumns(targets[i], sums + i, stride, starts, x.innerCount, x.first, x.inner, x.beforeLast, x.last, x.count);
    }
}

void PDFDecodedImagePlane::getWeightedRow(const PDFImageFilter& x, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int stride = getStoredCount();
    const int readCount = PDFDecodedImageHelper::getReadCount(x.begin, x.end);

    // The sums of the colors times their weights, behind them the sum of the weights
    const int planeCount = stride + 1;
    float* sums = memory.takeFloats(PDFGraphicsKernelMemory::Mark(readCount) * PDFGraphicsKernelMemory::Mark(planeCount));
    float* weightRow = memory.takeFloats(PDFGraphicsKernelMemory::Mark(readCount));
    float* colorRow = memory.takeFloats(PDFGraphicsKernelMemory::Mark(readCount));
    kernel.fill(sums, 0.0f, readCount * planeCount);
    PDFDecodedImageHelper::visitRows(y, row, [&](int sampleRow, float weight)
    {
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        getWeightRow(weightRow, sampleRow, x.begin, readCount, memory);
        kernel.addScaled(sums + qsizetype(stride) * readCount, weightRow, weight, readCount);
        const SampleRow samples = getSampleRow(sampleRow, x.begin, x.end, false, memory);
        for (int i = 0; i < stride; ++i)
        {
            if (samples.bytes)
            {
                kernel.extractFromUInt8(colorRow, samples.bytes + i, stride, m_factor, 0.0f, readCount);
            }
            else
            {
                kernel.extractFromUInt16(colorRow, samples.shorts + i, stride, m_factor, 0.0f, readCount);
            }
            kernel.multiplyBy(colorRow, weightRow, readCount);
            kernel.addScaled(sums + qsizetype(i) * readCount, colorRow, weight, readCount);
        }
        memory.release(mark);
    });

    const int* starts = PDFDecodedImageHelper::getRelativeStarts(x, memory);
    for (int i = 0; i < planeCount; ++i)
    {
        kernel.reduceColumns(i < stride ? targets[i] : weights, sums + qsizetype(i) * readCount, 1, starts, x.innerCount, x.first, x.inner, x.beforeLast, x.last, x.count);
    }
}

void PDFDecodedImagePlane::getStoredRow(const PDFImageFilter& x, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    if (weights && isWeighted())
    {
        getWeightedRow(x, y, row, targets, weights, memory);
    }
    else if (isCounted())
    {
        getBitonalRow(x, y, row, targets[0]);
    }
    else if (x.isNearest && y.isNearest)
    {
        getNearestRow(x, y.start[row], targets, memory);
    }
    else
    {
        getMeanRow(x, y, row, targets, memory);
    }
    memory.release(mark);
}

void PDFDecodedImagePlane::getRow(const PDFImageFilter& x, const PDFImageFilter& y, int row, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    if (m_ends.empty())
    {
        getStoredRow(x, y, row, targets, weights, memory);
    }
    else
    {
        // Between the two colors of an Indexed image of 1 bit, the part of the second one is enough
        float* part = memory.takeFloats(PDFGraphicsKernelMemory::Mark(x.count));
        getStoredRow(x, y, row, &part, nullptr, memory);
        const size_t componentCount = size_t(m_componentCount);
        for (size_t i = 0; i < componentCount; ++i)
        {
            kernel.fill(targets[i], m_ends[i], x.count);
            kernel.addScaled(targets[i], part, m_ends[i + componentCount] - m_ends[i], x.count);
        }
    }

    if (m_decodeOffset != 0.0f || m_decodeFactor != 1.0f)
    {
        float* decoded = memory.takeFloats(PDFGraphicsKernelMemory::Mark(x.count));
        kernel.fill(decoded, m_decodeOffset, x.count);
        kernel.addScaled(decoded, targets[0], m_decodeFactor, x.count);
        kernel.clamp(targets[0], decoded, 0.0f, 1.0f, x.count);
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

PDFDecodedImage::PDFDecodedImage(const PDFImage& image) :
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
    createColors();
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
    if (!isStencil && data.getMaskingType() != PDFImageData::MaskingType::None)
    {
        throw PDFException(PDFTranslationContext::tr("Soft mask can't have masking."));
    }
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
    const float value0 = PDFDecodedImageHelper::getFinite(isStencil ? 1.0 - decode[0] : decode[0]);
    const float value1 = PDFDecodedImageHelper::getFinite(isStencil ? 1.0 - decode[1] : decode[1]);

    const std::shared_ptr<PDFDecodedImagePlane> plane = createPlane(data);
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

void PDFDecodedImage::createColors()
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
        // /Decode gives the index. The table has the colors of the samples in bytes, the fractions of the ranges of the base space.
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
            if ((index + 1) * baseCount <= size_t(colors.size()))
            {
                std::copy_n(colors.cbegin() + qsizetype(index * baseCount), baseCount, plane->m_table.begin() + std::ptrdiff_t(i * baseCount));
            }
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
            // The weights of a mask much more detailed than the image are the means of its level
            plane->m_weights = getMask(double(m_maskData.getWidth()) / plane->m_width, double(m_maskData.getHeight()) / plane->m_height);
        }
    }

    plane->m_isBitonal = m_imageData.getBitsPerComponent() == 1 && componentCount == 1 && !plane->isWeighted();
    if (plane->m_isBitonal && !plane->m_table.empty())
    {
        // The means are between two colors
        std::transform(plane->m_table.cbegin(), plane->m_table.cend(), std::back_inserter(plane->m_ends), [](unsigned char value) { return float(value) / 255.0f; });
        plane->m_table.clear();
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
        size += part->image ? qint64(part->image->m_table.size()) : 0;
        for (const PDFDecodedImagePlanePointer& level : part->levels)
        {
            size += level->getDataSize();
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

    // Both directions have the same level, unless one of them is reduced much more
    const double smaller = std::min(reductionX, reductionY);
    if (std::max(reductionX, reductionY) < 2.0 * smaller)
    {
        reductionX = smaller;
        reductionY = smaller;
    }

    int firstScale = 1;
    if (part.image->m_isBitonal)
    {
        if (smaller < BITONAL_LEVEL_REDUCTION)
        {
            return part.image;
        }
        firstScale = BITONAL_STEP;
    }
    const auto getScale = [firstScale](double reduction)
    {
        int scale = firstScale;
        while (reduction / scale >= LEVEL_REDUCTION && scale < MAXIMUM_SCALE)
        {
            scale *= LEVEL_STEP;
        }
        return scale;
    };

    QMutexLocker lock(&m_mutex);
    return getLevel(part, getScale(reductionX), getScale(reductionY), operationControl);
}

PDFDecodedImagePlanePointer PDFDecodedImage::getLevel(Part& part, int scaleX, int scaleY, const PDFOperationControl* operationControl)
{
    if (scaleX == 1 && scaleY == 1)
    {
        return part.image;
    }
    const auto it = std::find_if(part.levels.cbegin(), part.levels.cend(), [scaleX, scaleY](const PDFDecodedImagePlanePointer& level) { return level->m_scaleX == scaleX && level->m_scaleY == scaleY; });
    if (it != part.levels.cend())
    {
        return *it;
    }

    // A level is always created from the same one, so it does not depend on what has been drawn before
    const int firstScale = part.image->m_isBitonal ? BITONAL_STEP : 1;
    const bool isFirst = scaleX == firstScale && scaleY == firstScale;
    const int parentX = isFirst ? 1 : std::max(scaleX / LEVEL_STEP, firstScale);
    const int parentY = isFirst ? 1 : std::max(scaleY / LEVEL_STEP, firstScale);
    const PDFDecodedImagePlanePointer parent = getLevel(part, parentX, parentY, operationControl);
    const PDFDecodedImagePlanePointer level = parent ? createLevel(*parent, scaleX / parentX, scaleY / parentY, operationControl) : nullptr;
    if (level)
    {
        part.levels.push_back(level);
    }
    return level;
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

PDFDecodedImagePlanePointer PDFDecodedImage::createLevel(const PDFDecodedImagePlane& source, int stepX, int stepY, const PDFOperationControl* operationControl)
{
    using Helper = PDFDecodedImageHelper;

    // The samples of a level are the stored numbers of the source, without its /Decode and its two colors
    const bool isCount = source.isCounted();
    const int valueCount = source.getStoredCount();
    const std::shared_ptr<PDFDecodedImagePlane> level = createLevelPlane(source, stepX, stepY, valueCount, isCount);
    level->m_isBitonal = source.m_isBitonal;
    level->m_componentCount = source.m_componentCount;
    level->m_ends = source.m_ends;
    level->m_decodeOffset = source.m_decodeOffset;
    level->m_decodeFactor = source.m_decodeFactor;
    char* levelData = level->m_data.data();
    const std::shared_ptr<PDFDecodedImagePlane> weights = source.isWeighted() ? createLevelPlane(source, stepX, stepY, 1, false) : nullptr;
    char* weightData = weights ? weights->m_data.data() : nullptr;

    // By strips of columns, whose samples stay in the cache of the processor
    constexpr int STRIP = 512;
    constexpr int CONTROL_PERIOD = 64;
    constexpr int ROWS = Helper::KERNEL_COUNT;
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFImageAxis axisX(0.0, stepX, source.getWidth(), PDFImageAxis::Mode::Mean);
    const PDFImageAxis axisY(0.0, stepY, source.getHeight(), PDFImageAxis::Mode::Mean);
    PDFGraphicsKernelMemory memory;
    memory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(STRIP) + PDFImageAxis::getFilterMemorySize(ROWS) + source.getRowMemorySize(axisX.getMaximumSampleCount(STRIP), STRIP) +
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
        const PDFImageFilter x = axisX.createFilter(column, int(Helper::getPaddedCount(pixelCount)), memory);
        const PDFGraphicsKernelMemory::Mark rowMark = memory.getMark();
        PDFImageFilter y;
        for (int row = 0; row < level->m_rowCount; ++row)
        {
            if (row % ROWS == 0)
            {
                memory.release(rowMark);
                y = axisY.createFilter(row, ROWS, memory);
            }
            if (row % CONTROL_PERIOD == 0 && PDFOperationControl::isOperationCanceled(operationControl))
            {
                return nullptr;
            }

            source.getStoredRow(x, y, row % ROWS, targets.data(), weightRow, memory);
            char* target = levelData + row * level->m_stride;
            if (isCount)
            {
                std::transform(targets[0], targets[0] + pixelCount, target + column, [](float value) { return static_cast<char>(int(value * Helper::BITONAL_CELL + 0.5f)); });
                continue;
            }

            if (weights)
            {
                PDFDecodedImagePlane::finishRow(targets.data(), valueCount, weightRow, x.count, memory);
                kernel.convertToUInt16(shorts, weightRow, x.count);
                std::copy_n(shorts, pixelCount, reinterpret_cast<unsigned short*>(weightData + row * weights->m_stride) + column);
            }
            unsigned short* samples = reinterpret_cast<unsigned short*>(target) + qsizetype(column) * valueCount;
            for (int i = 0; i < valueCount; ++i)
            {
                kernel.convertToUInt16(shorts, targets[size_t(i)], x.count);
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
