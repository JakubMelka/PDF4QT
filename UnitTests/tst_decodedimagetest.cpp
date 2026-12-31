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
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfimage.h"
#include "pdfoperationcontrol.h"
#include "rastertestpages.h"

#include <QBuffer>
#include <QImage>
#include <QtTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <random>
#include <thread>
#include <vector>

using namespace pdf;
using namespace pdftest;

// The shared decoded image (pdfdecodedimage.h) without any renderer: every expected value is computed here in double from the samples and
// from the definition of the mean over an area. A reference picture made by another renderer does not exist.

/// A cancellation at a question
class DecodedImageTestControl : public PDFOperationControl
{
public:
    explicit DecodedImageTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++m_count >= m_canceledQuestion; }

    int getCount() const { return m_count; }

private:
    int m_canceledQuestion;
    mutable int m_count = 0;
};

class DecodedImageTest : public QObject
{
    Q_OBJECT

private slots:
    // Filters
    void weightsOfFilters();
    void filtersOfParts();
    void modesOfAxes();
    void maximumSampleCounts();

    // Samples
    void depths_data();
    void depths();
    void means_data();
    void means();
    void rowsAtTheEnd();
    void roundedRows();
    void indexedColors();
    void indexedBitonal();
    void decodeOfColors();
    void limitedDecode_data();
    void limitedDecode();

    // Masks
    void colorKeys();
    void colorKeyOfDepths();
    void masksOfImages();
    void stencilMasks();
    void opaqueMasks();
    void weightsOfMasks_data();
    void weightsOfMasks();
    void weightsWithoutLevel();
    void matteColors();
    void interpolatedMasks();

    // Levels
    void usedLevels();
    void levels_data();
    void levels();
    void bitonalLevels();
    void bitsBehindWidth();
    void levelsOfWeightedColors();
    void levelsDoNotDependOnOrder();
    void errorOfLevels();
    void levelsInThreads();
    void canceledLevels();
    void memorySize();
    void stretchedLevels();
    void costOfLevels_data();
    void costOfLevels();
    void memoryOfRows();
    void memoryOfEachStep();

    void invalidImages();

private:
    using Mode = PDFImageAxis::Mode;
    using MaskType = PDFDecodedImage::MaskType;

    /// Decodes the image that was added as an object of the page
    static PDFDecodedImagePointer decode(RasterTestPage& page, const RasterTestImageData& image) { return decodeObject(page, page.addImageObject(image)); }
    static PDFDecodedImagePointer decodeObject(RasterTestPage& page, const QByteArray& reference, qint64 maximumLevelMemory = std::numeric_limits<qint64>::max());
    static PDFDecodedImagePointer decode(const RasterTestImageData& image)
    {
        RasterTestPage page;
        return decode(page, image);
    }

    /// A picture: the values of the components times the weights, the weights behind them
    struct Picture
    {
        std::vector<std::vector<float>> planes;
        int count = 0;

        float getValue(int x, int y, size_t plane) const { return planes[plane][size_t(y) * size_t(count) + size_t(x)]; }
    };

    /// Computes the pixels of an area by the rows
    static Picture getPicture(const PDFDecodedImagePlane& plane, const PDFImageAxis& x, const PDFImageAxis& y, const QRect& area, bool isWeighted, bool isFinished = false);

    /// The sum of the weights for each sample from the beginning
    static std::vector<double> getWeights(const PDFImageFilter& filter, int index);

    static std::vector<int> getScales(const PDFDecodedImagePlane& plane) { return { plane.getScaleX(), plane.getScaleY(), plane.getColumnCount(), plane.getRowCount() }; }
};

PDFDecodedImagePointer DecodedImageTest::decodeObject(RasterTestPage& page, const QByteArray& reference, qint64 maximumLevelMemory)
{
    const PDFInteger number = reference.split(' ').front().toLongLong();
    const PDFDocument document = page.build();
    const PDFObject object = document.getObjectByReference(PDFObjectReference(number, 0));
    const PDFStream* stream = object.getStream();
    const PDFObject& colorSpaceObject = document.getObject(stream->getDictionary()->get("ColorSpace"));
    PDFColorSpacePointer colorSpace;
    if (!colorSpaceObject.isNull())
    {
        colorSpace = PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, colorSpaceObject);
    }
    PDFRenderErrorReporterDummy reporter;
    return std::make_shared<const PDFDecodedImage>(PDFImage::createImage(&document, stream, colorSpace, false, RenderingIntent::Saturation, &reporter), maximumLevelMemory);
}

DecodedImageTest::Picture DecodedImageTest::getPicture(const PDFDecodedImagePlane& plane, const PDFImageAxis& x, const PDFImageAxis& y, const QRect& area, bool isWeighted, bool isFinished)
{
    constexpr int ROWS = 16;
    const int count = (area.width() + 15) / 16 * 16;
    PDFGraphicsKernelMemory memory;
    const size_t planeCount = size_t(plane.getComponentCount()) + 1;
    memory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(count) + PDFImageAxis::getFilterMemorySize(ROWS) + plane.getColumnsMemorySize(x.getMaximumSampleCount(count), count) + plane.getRowMemorySize(x.getMaximumSampleCount(count), count)) +
                    planeCount * PDFGraphicsKernelMemory::Mark(count) * sizeof(float));

    Picture picture;
    picture.count = count;
    picture.planes.assign(planeCount, std::vector<float>());
    std::vector<float*> rows;
    for (size_t i = 0; i < planeCount; ++i)
    {
        rows.push_back(memory.takeFloats(PDFGraphicsKernelMemory::Mark(count)));
    }
    PDFDecodedImagePlane::Columns columns = plane.createColumns(x, area.left(), count, memory);
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    for (int row = 0; row < area.height(); ++row)
    {
        memory.release(mark);
        const PDFImageFilter filterY = y.createFilter(area.top() + row / ROWS * ROWS, ROWS, memory);
        std::fill_n(rows.back(), count, 1.0f);
        plane.getRow(columns, filterY, row % ROWS, rows.data(), isWeighted ? rows.back() : nullptr, memory);
        if (isFinished)
        {
            PDFDecodedImagePlane::finishRow(rows.data(), plane.getComponentCount(), isWeighted ? rows.back() : nullptr, count, memory);
        }
        for (size_t i = 0; i < planeCount; ++i)
        {
            picture.planes[i].insert(picture.planes[i].end(), rows[i], rows[i] + count);
        }
    }
    return picture;
}

std::vector<double> DecodedImageTest::getWeights(const PDFImageFilter& filter, int index)
{
    const int start = filter.start[index];
    const int innerCount = filter.innerCount[index];
    std::vector<double> weights(size_t(start + innerCount + 3), 0.0);
    weights[size_t(start)] += filter.first[index];
    for (int i = 1; i <= innerCount; ++i)
    {
        weights[size_t(start + i)] += filter.inner[index];
    }
    weights[size_t(start + innerCount + 1)] += filter.beforeLast[index];
    weights[size_t(start + innerCount + 2)] += filter.last[index];
    return weights;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Filters
// ---------------------------------------------------------------------------------------------------------------------

void DecodedImageTest::weightsOfFilters()
{
    // The weight of a sample is its part of the pixel inside of the image, for the other modes that of the one or two samples nearest to
    // the middle of the pixel. A pixel out of the image has the nearest sample.
    PDFGraphicsKernelMemory memory;
    memory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(48)));
    std::mt19937 generator(7);
    std::uniform_real_distribution<double> random(0.0, 1.0);
    for (int run = 0; run < 3000; ++run)
    {
        const Mode mode = Mode(run % 3);
        const int sampleCount = 1 + int(generator() % 40);
        // The last sample of a level can be partly inside
        const double extent = run % 5 == 0 && mode == Mode::Mean ? sampleCount - random(generator) * 0.9 : sampleCount;
        const double size = mode != Mode::Mean ? random(generator) : run % 7 == 0 ? double(1 + generator() % 9) : run % 11 == 0 ? random(generator) : 1.0 + random(generator) * 12.0;
        const double step = run % 2 == 0 ? std::max(size, 0.01) : -std::max(size, 0.01);
        const double origin = run % 13 == 0 ? double(int(generator() % 40)) : (random(generator) * 3.0 - 1.0) * sampleCount;
        const int first = int(generator() % 64) - 32;

        memory.release(0);
        const PDFImageFilter filter = PDFImageAxis(origin, step, extent, mode).createFilter(first, 48, memory);
        QCOMPARE(filter.count, 48);
        QCOMPARE(filter.isNearest, mode == Mode::Nearest);
        int begin = std::numeric_limits<int>::max();
        int end = 0;
        for (int i = 0; i < 48; ++i)
        {
            std::vector<double> expected(size_t(sampleCount), 0.0);
            const double middle = origin + step * (first + i + 0.5);
            const double left = std::clamp(std::min(origin + step * (first + i), origin + step * (first + i + 1)), 0.0, extent);
            const double right = std::clamp(std::max(origin + step * (first + i), origin + step * (first + i + 1)), 0.0, extent);
            const int nearest = int(std::clamp(std::floor(middle), 0.0, sampleCount - 1.0));
            if (mode == Mode::Smooth)
            {
                const double position = std::clamp(middle - 0.5, 0.0, sampleCount - 1.0);
                const int sample = int(std::floor(position));
                expected[size_t(sample)] = 1.0 - (position - sample);
                if (sample + 1 < sampleCount)
                {
                    expected[size_t(sample) + 1] = position - sample;
                }
            }
            else if (mode == Mode::Nearest || right - left < 1e-9)
            {
                expected[size_t(nearest)] = 1.0;
            }
            else
            {
                for (int j = 0; j < sampleCount; ++j)
                {
                    expected[size_t(j)] = std::max(std::min(right, j + 1.0) - std::max(left, double(j)), 0.0) / (right - left);
                }
            }

            const std::vector<double> weights = getWeights(filter, i);
            for (size_t j = 0; j < std::max(weights.size(), expected.size()); ++j)
            {
                const double weight = j < weights.size() ? weights[j] : 0.0;
                const double expectedWeight = j < expected.size() ? expected[j] : 0.0;
                QVERIFY2(std::abs(weight - expectedWeight) < 1e-6, qPrintable(QString("run %1, pixel %2, sample %3: %4, expected %5").arg(run).arg(i).arg(j).arg(weight).arg(expectedWeight)));
                if (weight != 0.0)
                {
                    begin = std::min(begin, int(j));
                    end = std::max(end, int(j) + 1);
                }
            }

            // All the pixels inside have the same number of the inner samples, so their loop is regular
            if (mode == Mode::Mean && left > 0.0 && right < extent)
            {
                QCOMPARE(filter.innerCount[i], std::max(int(std::ceil(std::abs(step))) - 2, 0));
            }
        }
        QVERIFY(filter.begin <= begin && filter.end >= end && filter.end <= sampleCount && filter.begin >= begin - 1);
        QVERIFY(filter.end - filter.begin <= PDFImageAxis(origin, step, extent, mode).getMaximumSampleCount(48));
    }
}

void DecodedImageTest::filtersOfParts()
{
    // A pixel has the same weights, whatever is the first one of the filter
    PDFGraphicsKernelMemory memory;
    memory.allocate(PDFGraphicsKernelMemory::Mark(2 * PDFImageAxis::getFilterMemorySize(256)));
    for (const Mode mode : { Mode::Nearest, Mode::Smooth, Mode::Mean })
    {
        const PDFImageAxis axis(1000.123, mode == Mode::Mean ? -3.717 : -0.717, 5000.0, mode);
        memory.release(0);
        const PDFImageFilter whole = axis.createFilter(16, 256, memory);
        const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
        for (int first = 0; first < 256; first += 48)
        {
            memory.release(mark);
            const int count = std::min(48, 256 - first);
            const PDFImageFilter part = axis.createFilter(16 + first, count, memory);
            for (int i = 0; i < count; ++i)
            {
                QCOMPARE(part.start[i], whole.start[first + i]);
                QCOMPARE(part.innerCount[i], whole.innerCount[first + i]);
                QVERIFY(part.first[i] == whole.first[first + i] && part.inner[i] == whole.inner[first + i] && part.beforeLast[i] == whole.beforeLast[first + i] && part.last[i] == whole.last[first + i]);
            }
        }
    }
}

void DecodedImageTest::modesOfAxes()
{
    // The mean only for a reduction; a rounding error of the size of a pixel is no reduction
    for (const double sign : { 1.0, -1.0 })
    {
        QCOMPARE(PDFImageAxis::getMode(sign * 0.3, false), Mode::Nearest);
        QCOMPARE(PDFImageAxis::getMode(sign * 0.3, true), Mode::Smooth);
        QCOMPARE(PDFImageAxis::getMode(sign * 1.0, false), Mode::Nearest);
        QCOMPARE(PDFImageAxis::getMode(sign * 1.0000009, true), Mode::Smooth);
        QCOMPARE(PDFImageAxis::getMode(sign * 1.0000011, false), Mode::Mean);
        QCOMPARE(PDFImageAxis::getMode(sign * 9.0, true), Mode::Mean);
    }
}

void DecodedImageTest::maximumSampleCounts()
{
    // A sample can be cut on both sides; there are never more than all of them
    QCOMPARE(PDFImageAxis(0.5, 2.5, 1000.0, Mode::Mean).getMaximumSampleCount(16), qint64(42));
    QCOMPARE(PDFImageAxis(0.5, -2.51, 1000.0, Mode::Mean).getMaximumSampleCount(16), qint64(43));
    QCOMPARE(PDFImageAxis(0.5, 2.5, 30.0, Mode::Mean).getMaximumSampleCount(16), qint64(30));
    QCOMPARE(PDFImageAxis(0.5, 2.5, 29.2, Mode::Mean).getMaximumSampleCount(16), qint64(30));
    QCOMPARE(PDFImageAxis(0.0, 1e300, 1e9, Mode::Mean).getMaximumSampleCount(16), qint64(1000000000));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Samples
// ---------------------------------------------------------------------------------------------------------------------

void DecodedImageTest::depths_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("componentCount");
    for (const int bits : { 1, 2, 3, 4, 7, 8, 11, 12, 16, 24, 31 })
    {
        for (const int componentCount : { 1, 3, 4 })
        {
            QTest::addRow("%d bits, %d components", bits, componentCount) << bits << componentCount;
        }
    }
}

void DecodedImageTest::depths()
{
    // Each sample alone, also the last one of the data
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    const RasterTestImageData image = RasterTestImageData::createRandom(37, 5, bits, componentCount, componentCount == 1 ? "/DeviceGray" : componentCount == 3 ? "/DeviceRGB" : "/DeviceCMYK", unsigned(bits * 10 + componentCount));
    const PDFDecodedImagePointer decoded = decode(image);
    const PDFDecodedImagePlanePointer plane = decoded->getColors(1.0, 1.0);
    QCOMPARE(plane->getColumnCount(), 37);
    QCOMPARE(plane->getRowCount(), 5);
    QCOMPARE(plane->getComponentCount(), componentCount);
    QCOMPARE(plane->isBitonal(), bits == 1 && componentCount == 1);
    QVERIFY(!plane->isWeighted());

    const RasterTestImageReference reference(image);
    const PDFImageAxis x(0.0, 1.0, 37.0, Mode::Nearest);
    const PDFImageAxis y(0.0, 1.0, 5.0, Mode::Nearest);
    const Picture picture = getPicture(*plane, x, y, QRect(0, 0, 37, 5), false);
    for (int row = 0; row < 5; ++row)
    {
        for (int column = 0; column < 37; ++column)
        {
            for (int i = 0; i < componentCount; ++i)
            {
                // Only the higher 16 bits of a deeper sample are used
                const double tolerance = bits > 16 ? 2e-5 : 1e-7;
                QVERIFY2(std::abs(picture.getValue(column, row, size_t(i)) - reference.value(column, row, i)) <= tolerance, qPrintable(QString("[%1, %2], component %3").arg(column).arg(row).arg(i)));
            }
        }
    }
}

void DecodedImageTest::means_data()
{
    depths_data();
}

void DecodedImageTest::means()
{
    // Pixels of any size at any place, also mirrored, partly and whole out of the image
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    const RasterTestImageData image = RasterTestImageData::createRandom(83, 61, bits, componentCount, componentCount == 1 ? "/DeviceGray" : componentCount == 3 ? "/DeviceRGB" : "/DeviceCMYK", unsigned(bits * 10 + componentCount));
    const PDFDecodedImagePointer decoded = decode(image);
    const PDFDecodedImagePlanePointer plane = decoded->getColors(1.0, 1.0);
    const RasterTestImageReference reference(image);
    const double tolerance = bits > 16 ? 2e-5 : 2e-6;
    for (const auto& [originX, stepX, originY, stepY] : std::vector<std::array<double, 4>>{ { 0.0, 2.0, 0.0, 3.0 }, { -4.3, 3.37, 61.5, -1.71 }, { 84.1, -7.9, 3.21, 11.3 }, { 10.0, 70.0, -5.0, 90.0 }, { 0.25, 0.5, 0.0, 2.5 } })
    {
        const PDFImageAxis x(originX, stepX, 83.0, PDFImageAxis::getMode(stepX, false));
        const PDFImageAxis y(originY, stepY, 61.0, PDFImageAxis::getMode(stepY, false));
        const QRect area(0, 0, 48, 20);
        const Picture picture = getPicture(*plane, x, y, area, false);
        for (int row = 0; row < area.height(); ++row)
        {
            for (int column = 0; column < area.width(); ++column)
            {
                const auto getSides = [](double origin, double step, int pixel, double size) -> std::pair<double, double>
                {
                    const double begin = std::clamp(std::min(origin + step * pixel, origin + step * (pixel + 1)), 0.0, size);
                    const double end = std::clamp(std::max(origin + step * pixel, origin + step * (pixel + 1)), 0.0, size);
                    const double sample = std::clamp(std::floor(origin + step * (pixel + 0.5)), 0.0, size - 1.0);
                    return std::abs(step) <= 1.0 || end <= begin ? std::pair<double, double>(sample, sample + 1.0) : std::pair<double, double>(begin, end);
                };
                const auto [left, right] = getSides(originX, stepX, column, 83.0);
                const auto [top, bottom] = getSides(originY, stepY, row, 61.0);
                const std::vector<double> expected = reference.getMean(left, right, top, bottom);
                for (size_t i = 0; i < size_t(componentCount); ++i)
                {
                    QVERIFY2(std::abs(picture.getValue(column, row, i) - expected[i]) < tolerance, qPrintable(QString("steps %1, %2, pixel [%3, %4], component %5: %6, expected %7").arg(stepX).arg(stepY).arg(column).arg(row).arg(i).arg(picture.getValue(column, row, i)).arg(expected[i])));
                }
            }
        }
    }
}

void DecodedImageTest::rowsAtTheEnd()
{
    // The samples at the end of the data for every width, because the kernels read whole 16 of them. The numbers of the inner samples over
    // 61 are those counted in more than one step.
    for (const int bits : { 1, 4, 8, 12, 16 })
    {
        for (int width = 1; width <= 200; width += width < 40 ? 1 : 13)
        {
            const RasterTestImageData image = RasterTestImageData::createRandom(width, 2, bits, 1, "/DeviceGray", unsigned(width));
            const PDFDecodedImagePointer decoded = decode(image);
            const RasterTestImageReference reference(image);
            const PDFImageAxis x(0.3, width * 0.97, width, Mode::Mean);
            const PDFImageAxis y(0.0, 1.0, 2.0, Mode::Nearest);
            const Picture picture = getPicture(*decoded->getColors(1.0, 1.0), x, y, QRect(0, 0, 1, 2), false);
            const double right = std::min(0.3 + width * 0.97, double(width));
            for (int row = 0; row < 2; ++row)
            {
                QVERIFY2(std::abs(picture.getValue(0, row, 0) - reference.getMean(0.3, right, row, row + 1.0).front()) < 2e-6, qPrintable(QString("%1 bits, %2 columns, row %3").arg(bits).arg(width).arg(row)));
            }
        }
    }
}

void DecodedImageTest::roundedRows()
{
    // The mean of equal samples is the same number for every pixel, a multiple of 1 / 65535; the white is exactly 1
    PDFGraphicsKernelMemory memory;
    memory.allocate(4096);
    float* values = memory.takeFloats(16);
    float* weights = memory.takeFloats(16);
    const std::vector<float> samples = { 1.0f, 0.99999988f, 0.0f, 1e-9f, 0.5f, 0.50000001f, 0.2f, 0.20000001f, 1.0f / 3.0f, 0.71f, 1.5f, -0.5f, 1.0f / 65535.0f, 1.4f / 65535.0f, 1.6f / 65535.0f, 0.91f };
    std::copy(samples.cbegin(), samples.cend(), values);
    PDFDecodedImagePlane::finishRow(&values, 1, nullptr, 16, memory);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        const double expected = std::floor(std::clamp(double(samples[i]), 0.0, 1.0) * 65535.0 + 0.5) / 65535.0;
        QVERIFY2(std::abs(values[i] - expected) < 1e-7, qPrintable(QString("%1: %2, expected %3").arg(samples[i], 0, 'g', 12).arg(values[i], 0, 'g', 12).arg(expected, 0, 'g', 12)));
    }
    QVERIFY(values[0] == 1.0f && values[1] == 1.0f && values[2] == 0.0f && values[3] == 0.0f && values[4] == values[5] && values[6] == values[7]);

    // Divided by the weight before the rounding; without a weight it is 0
    for (int i = 0; i < 16; ++i)
    {
        weights[i] = float(i) / 15.0f;
        values[i] = 0.6f * weights[i];
    }
    PDFDecodedImagePlane::finishRow(&values, 1, weights, 16, memory);
    QVERIFY(values[0] == 0.0f && weights[0] == 0.0f && weights[15] == 1.0f);
    for (int i = 1; i < 16; ++i)
    {
        QCOMPARE(values[i], values[1]);
        QVERIFY(std::abs(values[i] - 0.6) < 1e-5 && std::abs(weights[i] - i / 15.0) < 1e-5);
    }
}

void DecodedImageTest::indexedColors()
{
    // The colors of the base space are averaged, not the indices. /Decode gives the index; an index over the table is its last one.
    const std::vector<unsigned char> table = { 255, 0, 0, 0, 102, 204, 51, 204, 51, 10, 20, 30, 0, 0, 255 };
    for (const int bits : { 2, 4, 8, 16 })
    {
        for (const bool isReversed : { false, true })
        {
            RasterTestImageData image = RasterTestImageData::createRandom(31, 17, bits, 1, RasterTestPage::createIndexed("/DeviceRGB", table, 3), 5);
            const unsigned int maximum = (1u << bits) - 1;
            if (isReversed)
            {
                image.entries = "/Decode [4 0]";
            }
            const PDFDecodedImagePointer decoded = decode(image);
            QCOMPARE(decoded->getColorSpace()->getColorSpace(), PDFAbstractColorSpace::ColorSpace::Indexed);
            QCOMPARE(decoded->getSampleColorSpace()->getColorSpace(), PDFAbstractColorSpace::ColorSpace::DeviceRGB);
            QCOMPARE(decoded->getDecode(), (std::vector<float>{ 0, 1, 0, 1, 0, 1 }));

            RasterTestImageReference reference(image);
            reference.componentCount = 3;
            reference.value = [&](int x, int y, int component)
            {
                const unsigned int sample = image.samples[size_t(y) * 31 + size_t(x)];
                const double index = isReversed ? 4.0 - 4.0 * sample / maximum : std::min(double(sample), 4.0);
                return table[size_t(std::floor(index + 0.5)) * 3 + size_t(component)] / 255.0;
            };
            const PDFDecodedImagePlanePointer plane = decoded->getColors(1.0, 1.0);
            QCOMPARE(plane->getComponentCount(), 3);
            QVERIFY(!plane->isBitonal());
            const Picture nearest = getPicture(*plane, PDFImageAxis(0.0, 1.0, 31.0, Mode::Nearest), PDFImageAxis(0.0, 1.0, 17.0, Mode::Nearest), QRect(0, 0, 31, 17), false);
            const Picture mean = getPicture(*plane, PDFImageAxis(0.0, 4.5, 31.0, Mode::Mean), PDFImageAxis(0.0, 3.2, 17.0, Mode::Mean), QRect(0, 0, 6, 5), false);
            for (size_t i = 0; i < 3; ++i)
            {
                for (int y = 0; y < 17; ++y)
                {
                    for (int x = 0; x < 31; ++x)
                    {
                        QVERIFY2(std::abs(nearest.getValue(x, y, i) - reference.value(x, y, int(i))) < 1e-6, qPrintable(QString("%1 bits, [%2, %3]").arg(bits).arg(x).arg(y)));
                    }
                }
                for (int y = 0; y < 5; ++y)
                {
                    for (int x = 0; x < 6; ++x)
                    {
                        QVERIFY(std::abs(mean.getValue(x, y, i) - reference.getMean(4.5 * x, 4.5 * (x + 1), 3.2 * y, 3.2 * (y + 1))[i]) < 2e-6);
                    }
                }
            }
        }
    }

    // The bytes of the table are parts of the ranges of the base space (8.6.6.3)
    const PDFDecodedImagePointer lab = decode(RasterTestImageData::createRandom(2, 1, 8, 1, RasterTestPage::createIndexed("[/Lab << /WhitePoint [0.95 1 1.09] /Range [-100 50 -20 80] >>]", { 0, 0, 0, 255, 255, 255 }, 3), 1));
    QCOMPARE(lab->getDecode(), (std::vector<float>{ 0, 100, -100, 50, -20, 80 }));
}

void DecodedImageTest::indexedBitonal()
{
    // An Indexed image of 1 bit is counted as a black and white one, its colors are between both of the table
    for (const bool isReversed : { false, true })
    {
        const RasterTestImageData image = RasterTestImageData::createRandom(400, 390, 1, 1, RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 51, 0, 102, 204 }, 3), 3, isReversed ? "/Decode [1 0]" : "");
        const PDFDecodedImagePointer decoded = decode(image);
        RasterTestImageReference reference(image);
        reference.componentCount = 3;
        reference.value = [&](int x, int y, int component)
        {
            const std::array<std::array<double, 3>, 2> colors = { { { 1.0, 0.0, 0.2 }, { 0.0, 0.4, 0.8 } } };
            return colors[(image.samples[size_t(y) * 400 + size_t(x)] != 0) != isReversed ? 1 : 0][size_t(component)];
        };
        for (const double reduction : { 1.0, 5.0, 32.0 })
        {
            const PDFDecodedImagePlanePointer plane = decoded->getColors(reduction, reduction);
            QVERIFY(plane->isBitonal() && plane->getComponentCount() == 3);
            QCOMPARE(plane->getScaleX(), reduction < 32.0 ? 1 : 8);
            const Mode mode = PDFImageAxis::getMode(reduction, false);
            const PDFImageAxis x(0.0, reduction / plane->getScaleX(), plane->getWidth(), mode);
            const PDFImageAxis y(0.0, reduction / plane->getScaleY(), plane->getHeight(), mode);
            const Picture picture = getPicture(*plane, x, y, QRect(0, 0, 12, 12), false);
            for (int row = 0; row < 12; ++row)
            {
                for (int column = 0; column < 12; ++column)
                {
                    const std::vector<double> expected = reference.getMean(reduction * column, reduction * (column + 1), reduction * row, reduction * (row + 1));
                    for (size_t i = 0; i < 3; ++i)
                    {
                        QVERIFY(std::abs(picture.getValue(column, row, i) - expected[i]) < 2e-6);
                    }
                }
            }
        }
    }
}

void DecodedImageTest::limitedDecode_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<double>("first");
    QTest::addColumn<double>("last");
    for (const int bits : { 1, 2, 4, 8, 12, 16 })
    {
        QTest::addRow("%d bits, -1 to 1", bits) << bits << -1.0 << 1.0;
        QTest::addRow("%d bits, 2.5 to -0.5", bits) << bits << 2.5 << -0.5;
        QTest::addRow("%d bits, 0.2 to 3", bits) << bits << 0.2 << 3.0;
        QTest::addRow("%d bits, all above", bits) << bits << 1.5 << 3.0;
        QTest::addRow("%d bits, 0 to 0.5", bits) << bits << 0.0 << 0.5;
        QTest::addRow("%d bits, 0 to 0.9", bits) << bits << 0.0 << 0.9;
    }
}

void DecodedImageTest::limitedDecode()
{
    // 8.9.5.2: each number out of the range of its component is changed to the nearest one in it, then the mean is computed; also for a level, for the
    // weights of the colors and for a mask
    QFETCH(int, bits);
    QFETCH(double, first);
    QFETCH(double, last);
    const QByteArray decodeEntry = "/Decode [" + RasterTestPage::numbers({ first, last, 0.0, 1.0, last, first }) + "] ";
    const QByteArray maskDecodeEntry = "/Decode [" + RasterTestPage::numbers({ first, last }) + "]";
    RasterTestPage page;
    const RasterTestImageData mask = RasterTestImageData::createRandom(160, 128, bits, 1, "/DeviceGray", 4, maskDecodeEntry);
    const RasterTestImageData colors = RasterTestImageData::createRandom(160, 128, bits, 3, "/DeviceRGB", 3, decodeEntry);
    RasterTestImageData maskedColors = colors;
    maskedColors.entries += "/SMask " + page.addImageObject(mask);
    const PDFDecodedImagePointer image = decode(colors);
    const PDFDecodedImagePointer maskedImage = decode(page, maskedColors);

    RasterTestImageReference maskReference(mask);
    maskReference.value = [stored = maskReference.value, first, last](int x, int y, int component) { return std::clamp(first + stored(x, y, component) * (last - first), 0.0, 1.0); };
    RasterTestImageReference reference(colors);
    reference.value = [stored = reference.value, first, last](int x, int y, int component)
    {
        const double value = stored(x, y, component);
        return component == 1 ? value : std::clamp(component == 0 ? first + value * (last - first) : last + value * (first - last), 0.0, 1.0);
    };
    RasterTestImageReference maskedReference = reference;
    maskedReference.weight = [&maskReference](int x, int y) { return maskReference.value(x, y, 0); };

    for (const int reduction : { 1, 2, 16 })
    {
        const QRect area(0, 0, 160 / reduction, 128 / reduction);
        const auto getPixels = [&](const PDFDecodedImagePlanePointer& plane, bool isWeighted)
        {
            const Mode mode = reduction == 1 ? Mode::Nearest : Mode::Mean;
            return getPicture(*plane, PDFImageAxis(0.0, double(reduction) / plane->getScaleX(), plane->getWidth(), mode), PDFImageAxis(0.0, double(reduction) / plane->getScaleY(), plane->getHeight(), mode), area, isWeighted);
        };
        const Picture picture = getPixels(image->getColors(reduction, reduction), false);
        const Picture maskedPicture = getPixels(maskedImage->getColors(reduction, reduction), reduction > 1);
        const PDFDecodedImagePlanePointer maskPlane = maskedImage->getMask(reduction, reduction);
        const std::vector<float>& decode = image->getDecode();
        QVERIFY(std::all_of(decode.cbegin(), decode.cend(), [](float value) { return value >= 0.0f && value <= 1.0f; }));
        const auto getDecoded = [&decode](double value, size_t component) { return decode[2 * component] + value * (double(decode[2 * component + 1]) - decode[2 * component]); };
        for (int y = 0; y < area.height(); ++y)
        {
            for (int x = 0; x < area.width(); ++x)
            {
                const std::vector<double> expected = reference.getMean(x * reduction, (x + 1) * reduction, y * reduction, (y + 1) * reduction);
                const std::vector<double> maskedExpected = maskedReference.getMean(x * reduction, (x + 1) * reduction, y * reduction, (y + 1) * reduction);
                for (size_t i = 0; i < 3; ++i)
                {
                    const double value = getDecoded(picture.getValue(x, y, i), i);
                    if (!(std::abs(value - expected[i]) < 2e-5))
                    {
                        QFAIL(qPrintable(QString("%1: [%2, %3], %4: %5, expected %6").arg(reduction).arg(x).arg(y).arg(i).arg(value).arg(expected[i])));
                    }
                    const double weight = maskedPicture.getValue(x, y, 3);
                    if (reduction > 1 && weight > 0.01)
                    {
                        const double maskedValue = getDecoded(maskedPicture.getValue(x, y, i) / weight, i);
                        if (!(std::abs(maskedValue - maskedExpected[i] / maskedExpected[3]) < 2e-5 + 1e-5 / weight))
                        {
                            QFAIL(qPrintable(QString("%1: [%2, %3], %4: %5, expected %6").arg(reduction).arg(x).arg(y).arg(i).arg(maskedValue).arg(maskedExpected[i] / maskedExpected[3])));
                        }
                    }
                }
            }
        }

        // An opaque mask is left out
        const Picture maskPicture = maskPlane ? getPixels(maskPlane, false) : Picture();
        for (int y = 0; y < area.height(); ++y)
        {
            for (int x = 0; x < area.width(); ++x)
            {
                const double value = maskPlane ? maskPicture.getValue(x, y, 0) : 1.0;
                QVERIFY(std::abs(value - maskReference.getMean(x * reduction, (x + 1) * reduction, y * reduction, (y + 1) * reduction).front()) < 2e-5);
            }
        }
    }
}

void DecodedImageTest::decodeOfColors()
{
    QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 3, "/DeviceRGB", 1))->getDecode(), (std::vector<float>{ 0, 1, 0, 1, 0, 1 }));
    QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 3, "/DeviceRGB", 1, "/Decode [1 0 0.25 0.5 -1 2]"))->getDecode(), (std::vector<float>{ 1, 0, 0.25f, 0.5f, 0, 1 }));

    // Without /Decode the samples are the ranges of the components (Table 88)
    QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 3, "[/Lab << /WhitePoint [0.95 1 1.09] /Range [-100 50 -20 80] >>]", 1))->getDecode(), (std::vector<float>{ 0, 100, -100, 50, -20, 80 }));

    // Each component has its own limits (8.9.5.2), also if one of them is wholly over the other
    for (const auto& [firstA, lastA, firstB, lastB] : { std::array<int, 4>{ -50, 50, -100, 100 }, std::array<int, 4>{ 60, 100, -100, 50 } })
    {
        const QByteArray lab = "[/Lab << /WhitePoint [0.95 1 1.09] /Range [" + RasterTestPage::numbers({ double(firstA), double(lastA), double(firstB), double(lastB) }) + "] >>]";
        const std::vector<float> limits = { 0.0f, 100.0f, float(firstA), float(lastA), float(firstB), float(lastB) };
        QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 3, lab, 1))->getDecode(), limits);
        QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 3, lab, 1, "/Decode [-1 200 -200 200 -200 200]"))->getDecode(), limits);
    }

    // A number out of all limits is finite
    const std::vector<float> decode1 = decode(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/Decode [-1" + QByteArray(300, '0') + " 0]"))->getDecode();
    QVERIFY(std::isfinite(decode1[0]) && decode1[1] == 0.0f);
    QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/Intent /AbsoluteColorimetric"))->getRenderingIntent(), RenderingIntent::AbsoluteColorimetric);
    QCOMPARE(decode(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1))->getRenderingIntent(), RenderingIntent::Saturation);
    QVERIFY(decode(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/Interpolate true"))->isInterpolated());
    QVERIFY(!decode(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1))->isInterpolated());
}

// ---------------------------------------------------------------------------------------------------------------------
//  Masks
// ---------------------------------------------------------------------------------------------------------------------

void DecodedImageTest::colorKeys()
{
    // 8.9.6.4: a pixel is masked, if all its components are in the ranges with their limits, before /Decode. The mean of the others.
    const auto test = [](const QByteArray& key, const std::function<bool(const unsigned int*)>& isMasked)
    {
        const RasterTestImageData image = RasterTestImageData::createRandom(40, 30, 2, 3, "/DeviceRGB", 11, "/Decode [1 0 0 1 0 1] /Mask [" + key + "]");
        const PDFDecodedImagePointer decoded = decode(image);
        QCOMPARE(decoded->getMaskType(), MaskType::ColorKey);
        QVERIFY(!decoded->getMask(1.0, 1.0));
        const PDFDecodedImagePlanePointer plane = decoded->getColors(1.0, 1.0);
        QVERIFY(plane->isWeighted());

        RasterTestImageReference reference(image);
        reference.weight = [&](int x, int y) { return isMasked(image.samples.data() + (y * 40 + x) * 3) ? 0.0 : 1.0; };
        for (const double step : { 1.0, 2.6 })
        {
            const Mode mode = PDFImageAxis::getMode(step, false);
            const Picture picture = getPicture(*plane, PDFImageAxis(0.0, step, 40.0, mode), PDFImageAxis(0.0, step, 30.0, mode), QRect(0, 0, 15, 11), true);
            for (int y = 0; y < 11; ++y)
            {
                for (int x = 0; x < 15; ++x)
                {
                    const std::vector<double> expected = reference.getMean(step * x, step * (x + 1), step * y, step * (y + 1));
                    for (size_t i = 0; i < 4; ++i)
                    {
                        QVERIFY2(std::abs(picture.getValue(x, y, i) - expected[i]) < 2e-6, qPrintable(QString("%1, step %2, pixel [%3, %4], plane %5").arg(QString::fromLatin1(key)).arg(step).arg(x).arg(y).arg(i)));
                    }
                }
            }
        }
    };
    test("0 1 0 3 1 3", [](const unsigned int* samples) { return samples[0] <= 1 && samples[2] >= 1; });
    test("1 1 0 3 0 3", [](const unsigned int* samples) { return samples[0] == 1; });
    test("2 3 1 2 0 3", [](const unsigned int* samples) { return samples[0] >= 2 && samples[1] >= 1 && samples[1] <= 2; });
    test("-5 900 -1 3 0 77", [](const unsigned int*) { return true; });
    test("-5 -1 0 3 0 3", [](const unsigned int*) { return false; });
    test("2 1 0 3 0 3", [](const unsigned int*) { return false; });
}

void DecodedImageTest::colorKeyOfDepths()
{
    // Samples of 8, 12 and 16 bits and the index of an Indexed image, at both limits of the range and behind them
    for (const int bits : { 8, 12, 16 })
    {
        for (const bool isIndexed : { false, true })
        {
            RasterTestImageData image;
            image.width = 5;
            image.height = 1;
            image.bitsPerComponent = bits;
            image.colorSpace = isIndexed ? RasterTestPage::createIndexed("/DeviceRGB", std::vector<unsigned char>(768, 9), 3) : QByteArray("/DeviceGray");
            image.samples = { 99, 100, 150, 200, 201 };
            image.entries = "/Mask [100 200]";
            const PDFDecodedImagePointer decoded = decode(image);
            const Picture picture = getPicture(*decoded->getColors(1.0, 1.0), PDFImageAxis(0.0, 1.0, 5.0, Mode::Nearest), PDFImageAxis(0.0, 1.0, 1.0, Mode::Nearest), QRect(0, 0, 5, 1), true);
            const std::vector<float>& weights = picture.planes.back();
            QCOMPARE(std::vector<float>(weights.cbegin(), weights.cbegin() + 5), (std::vector<float>{ 1, 0, 0, 0, 1 }));
        }
    }

    // Of a sample over 16 bits only the higher ones are used
    RasterTestImageData deep = RasterTestImageData::createRandom(3, 1, 24, 1, "/DeviceGray", 1, "/Mask [2560 5375]");
    deep.samples = { 2559, 2560, 5376 };
    const Picture picture = getPicture(*decode(deep)->getColors(1.0, 1.0), PDFImageAxis(0.0, 1.0, 3.0, Mode::Nearest), PDFImageAxis(0.0, 1.0, 1.0, Mode::Nearest), QRect(0, 0, 3, 1), true);
    QCOMPARE(std::vector<float>(picture.planes.back().cbegin(), picture.planes.back().cbegin() + 3), (std::vector<float>{ 1, 0, 1 }));
}

void DecodedImageTest::masksOfImages()
{
    // The type of the mask, its own resolution and its alpha with /Decode
    RasterTestPage page;
    const RasterTestImageData mask = RasterTestImageData::createRandom(7, 5, 8, 1, "/DeviceGray", 2, "/Decode [0.75 0.25]");
    const QByteArray softMask = page.addImageObject(mask);
    const PDFDecodedImagePointer soft = decode(page, RasterTestImageData::createRandom(3, 3, 8, 1, "/DeviceGray", 1, "/SMask " + softMask + " /Mask [0 255]"));
    QCOMPARE(soft->getMaskType(), MaskType::Soft);
    QVERIFY(!soft->isStencilMask());
    const PDFDecodedImagePlanePointer plane = soft->getMask(1.0, 1.0);
    QCOMPARE(getScales(*plane), (std::vector<int>{ 1, 1, 7, 5 }));
    const RasterTestImageReference reference(mask);
    const Picture picture = getPicture(*plane, PDFImageAxis(0.0, 1.0, 7.0, Mode::Nearest), PDFImageAxis(0.0, 2.5, 5.0, Mode::Mean), QRect(0, 0, 7, 2), false);
    for (int y = 0; y < 2; ++y)
    {
        for (int x = 0; x < 7; ++x)
        {
            QVERIFY(std::abs(picture.getValue(x, y, 0) - (0.75 - 0.5 * reference.getMean(x, x + 1.0, 2.5 * y, 2.5 * (y + 1)).front())) < 1e-6);
        }
    }

    // The values are limited to 0 ... 1
    RasterTestPage limitedPage;
    RasterTestImageData limitedMask = RasterTestImageData::createRandom(3, 1, 8, 1, "/DeviceGray", 1, "/Decode [-1 2]");
    limitedMask.samples = { 0, 127, 255 };
    const PDFDecodedImagePointer limited = decode(limitedPage, RasterTestImageData::createRandom(3, 1, 8, 1, "/DeviceGray", 1, "/SMask " + limitedPage.addImageObject(limitedMask)));
    const Picture limitedPicture = getPicture(*limited->getMask(1.0, 1.0), PDFImageAxis(0.0, 1.0, 3.0, Mode::Nearest), PDFImageAxis(0.0, 1.0, 1.0, Mode::Nearest), QRect(0, 0, 3, 1), false);
    QCOMPARE(limitedPicture.getValue(0, 0, 0), 0.0f);
    QVERIFY(std::abs(limitedPicture.getValue(1, 0, 0) - (-1.0 + 3.0 * 127.0 / 255.0)) < 1e-6);
    QCOMPARE(limitedPicture.getValue(2, 0, 0), 1.0f);

    // An explicit mask: the samples 1 are masked out, with /Decode [1 0] the samples 0
    for (const bool isReversed : { false, true })
    {
        RasterTestPage explicitPage;
        RasterTestImageData stencil = RasterTestImageData::createRandom(2, 1, 1, 1, QByteArray(), 1, isReversed ? "/ImageMask true /Decode [1 0]" : "/ImageMask true");
        stencil.samples = { 0, 1 };
        const PDFDecodedImagePointer image = decode(explicitPage, RasterTestImageData::createRandom(3, 3, 8, 1, "/DeviceGray", 1, "/Mask " + explicitPage.addImageObject(stencil)));
        QCOMPARE(image->getMaskType(), MaskType::Explicit);
        const Picture alpha = getPicture(*image->getMask(1.0, 1.0), PDFImageAxis(0.0, 1.0, 2.0, Mode::Nearest), PDFImageAxis(0.0, 1.0, 1.0, Mode::Nearest), QRect(0, 0, 2, 1), false);
        QCOMPARE(alpha.getValue(0, 0, 0), isReversed ? 0.0f : 1.0f);
        QCOMPARE(alpha.getValue(1, 0, 0), isReversed ? 1.0f : 0.0f);
    }

    const PDFDecodedImagePointer plain = decode(RasterTestImageData::createRandom(3, 3, 8, 1, "/DeviceGray", 1));
    QCOMPARE(plain->getMaskType(), MaskType::None);
    QVERIFY(!plain->getMask(1.0, 1.0));
}

void DecodedImageTest::stencilMasks()
{
    // 8.9.6.2: the sample 0 is painted, with /Decode [1 0] the sample 1
    for (const bool isReversed : { false, true })
    {
        const RasterTestImageData image = RasterTestImageData::createRandom(100, 40, 1, 1, QByteArray(), 9, isReversed ? "/ImageMask true /Decode [1 0]" : "/ImageMask true");
        const PDFDecodedImagePointer decoded = decode(image);
        QCOMPARE(decoded->getMaskType(), MaskType::Stencil);
        QVERIFY(decoded->isStencilMask() && !decoded->getColorSpace() && !decoded->getColors(1.0, 1.0));
        const PDFDecodedImagePlanePointer plane = decoded->getMask(3.0, 3.0);
        QVERIFY(plane && plane->isBitonal() && plane->getComponentCount() == 1);
        const RasterTestImageReference reference(image);
        const Picture picture = getPicture(*plane, PDFImageAxis(0.0, 3.0, 100.0, Mode::Mean), PDFImageAxis(40.0, -3.0, 40.0, Mode::Mean), QRect(0, 0, 33, 13), false);
        for (int y = 0; y < 13; ++y)
        {
            for (int x = 0; x < 33; ++x)
            {
                const double ones = reference.getMean(3.0 * x, 3.0 * (x + 1), 40.0 - 3.0 * (y + 1), 40.0 - 3.0 * y).front();
                QVERIFY(std::abs(picture.getValue(x, y, 0) - (isReversed ? ones : 1.0 - ones)) < 1e-6);
            }
        }
    }

    // It has no color space, also with a wrong one in the dictionary
    QVERIFY(!decode(RasterTestImageData::createRandom(8, 1, 1, 1, "/DeviceGray", 9, "/ImageMask true"))->getColorSpace());

    // A stencil mask that paints everything stays a mask
    RasterTestImageData full = RasterTestImageData::createRandom(8, 1, 1, 1, QByteArray(), 9, "/ImageMask true /Decode [1 0]");
    std::fill(full.samples.begin(), full.samples.end(), 1u);
    QVERIFY(decode(full)->getMask(1.0, 1.0));
}

void DecodedImageTest::opaqueMasks()
{
    // A mask that masks nothing is not used, but the image keeps its type (it replaces the mask of the graphic state)
    const auto isMaskUsed = [](unsigned int value, const QByteArray& entries, bool isLastOther = false)
    {
        RasterTestPage page;
        RasterTestImageData mask = RasterTestImageData::createRandom(8, 3, 8, 1, "/DeviceGray", 2, entries);
        std::fill(mask.samples.begin(), mask.samples.end(), value);
        mask.samples.back() = isLastOther ? value ^ 1 : value;
        const PDFDecodedImagePointer image = decode(page, RasterTestImageData::createRandom(8, 3, 8, 1, "/DeviceGray", 1, "/SMask " + page.addImageObject(mask)));
        const bool isUsed = bool(image->getMask(1.0, 1.0));
        return image->getMaskType() == MaskType::Soft && image->getColors(1.0, 1.0)->isWeighted() == isUsed ? int(isUsed) : -1;
    };
    QCOMPARE(isMaskUsed(255, ""), 0);
    QCOMPARE(isMaskUsed(255, "", true), 1);
    QCOMPARE(isMaskUsed(254, ""), 1);
    QCOMPARE(isMaskUsed(0, ""), 1);
    QCOMPARE(isMaskUsed(255, "/Decode [0 0.5]"), 1);
    QCOMPARE(isMaskUsed(255, "/Decode [1 0]"), 1);
    QCOMPARE(isMaskUsed(0, "/Decode [1 0]"), 0);
    QCOMPARE(isMaskUsed(0, "/Decode [0.5 0]"), 1);
    QCOMPARE(isMaskUsed(255, "/Decode [0 0.95]"), 1);
    QCOMPARE(isMaskUsed(0, "/Decode [0.95 0]"), 1);
    QCOMPARE(isMaskUsed(255, "/Decode [0 2]"), 0);
}

void DecodedImageTest::weightsOfMasks_data()
{
    QTest::addColumn<QSize>("maskSize");
    QTest::addColumn<int>("bits");
    QTest::newRow("same size") << QSize(48, 36) << 8;
    QTest::newRow("same size, 1 bit") << QSize(48, 36) << 1;
    QTest::newRow("coarser") << QSize(10, 7) << 8;
    QTest::newRow("finer") << QSize(120, 100) << 8;
    QTest::newRow("finer in one direction") << QSize(100, 9) << 4;
}

void DecodedImageTest::weightsOfMasks()
{
    // The colors are averaged by the weight of their alpha: the mean of the mask over the sample of the color, of a coarser mask its sample in
    // the middle
    QFETCH(QSize, maskSize);
    QFETCH(int, bits);
    RasterTestPage page;
    const RasterTestImageData mask = RasterTestImageData::createRandom(maskSize.width(), maskSize.height(), bits, 1, "/DeviceGray", 4, "/Decode [1 0]");
    const RasterTestImageData image = RasterTestImageData::createRandom(48, 36, 8, 3, "/DeviceRGB", 3, "/SMask " + page.addImageObject(mask));
    const PDFDecodedImagePlanePointer plane = decode(page, image)->getColors(1.0, 1.0);
    QVERIFY(plane->isWeighted());

    const RasterTestImageReference maskReference(mask);
    RasterTestImageReference reference(image);
    const double maskStepX = maskSize.width() / 48.0;
    const double maskStepY = maskSize.height() / 36.0;
    const auto getSides = [](double step, int index)
    {
        const double sample = std::floor(step * (index + 0.5));
        return step > 1.0 ? std::pair<double, double>(step * index, step * (index + 1)) : std::pair<double, double>(sample, sample + 1.0);
    };
    reference.weight = [&](int x, int y)
    {
        const auto [left, right] = getSides(maskStepX, x);
        const auto [top, bottom] = getSides(maskStepY, y);
        return 1.0 - maskReference.getMean(left, right, top, bottom).front();
    };
    const Picture picture = getPicture(*plane, PDFImageAxis(47.0, -3.3, 48.0, Mode::Mean), PDFImageAxis(0.5, 2.9, 36.0, Mode::Mean), QRect(0, 0, 14, 12), true);
    const Picture finished = getPicture(*plane, PDFImageAxis(47.0, -3.3, 48.0, Mode::Mean), PDFImageAxis(0.5, 2.9, 36.0, Mode::Mean), QRect(0, 0, 14, 12), true, true);
    const Picture unweighted = getPicture(*plane, PDFImageAxis(47.0, -3.3, 48.0, Mode::Mean), PDFImageAxis(0.5, 2.9, 36.0, Mode::Mean), QRect(0, 0, 14, 12), false);
    RasterTestImageReference plainReference(image);
    for (int y = 0; y < 12; ++y)
    {
        for (int x = 0; x < 14; ++x)
        {
            const std::array<double, 4> box = { 47.0 - 3.3 * (x + 1), 47.0 - 3.3 * x, 0.5 + 2.9 * y, std::min(0.5 + 2.9 * (y + 1), 36.0) };
            const std::vector<double> expected = reference.getMean(std::max(box[0], 0.0), box[1], box[2], box[3]);
            const std::vector<double> plain = plainReference.getMean(std::max(box[0], 0.0), box[1], box[2], box[3]);
            QVERIFY(std::abs(picture.getValue(x, y, 3) - expected[3]) < 2e-6);
            QVERIFY(std::abs(finished.getValue(x, y, 3) - expected[3]) < 1e-5);
            const bool isVisible = expected[3] > 1e-9;
            for (size_t i = 0; i < 3; ++i)
            {
                QVERIFY(std::abs(picture.getValue(x, y, i) - expected[i]) < 2e-6);
                QVERIFY2(!isVisible || std::abs(finished.getValue(x, y, i) - expected[i] / expected[3]) < 1e-5 + 4e-6 / expected[3], qPrintable(QString("%1, expected %2, weight %3").arg(finished.getValue(x, y, i)).arg(expected[i] / expected[3]).arg(expected[3])));
                QVERIFY(std::abs(unweighted.getValue(x, y, i) - plain[i]) < 2e-6);
            }
        }
    }
}

void DecodedImageTest::weightsWithoutLevel()
{
    // A mask much more detailed than the image is reduced to a level at once. Without the memory for it nothing is created and the weights are the means of
    // the samples of the mask, here the same numbers to 16 bits: a sample of the image has whole samples of the level.
    RasterTestPage page;
    const QByteArray mask = page.addImageObject(RasterTestImageData::createRandom(640, 480, 8, 1, "/DeviceGray", 4));
    const QByteArray reference = page.addImageObject(RasterTestImageData::createRandom(40, 30, 8, 1, "/DeviceGray", 3, "/SMask " + mask));
    const PDFDecodedImagePointer image = decodeObject(page, reference);
    constexpr qint64 SIZE = 640 * 480 + 40 * 30;
    constexpr qint64 LEVEL_SIZE = 160 * 120 * 2;
    QCOMPARE(image->getMemorySize(), SIZE + LEVEL_SIZE);
    QCOMPARE(decodeObject(page, reference, LEVEL_SIZE)->getMemorySize(), SIZE + LEVEL_SIZE);
    const PDFDecodedImagePointer slowImage = decodeObject(page, reference, LEVEL_SIZE - 1);
    QCOMPARE(slowImage->getMemorySize(), SIZE);
    const auto getPixels = [](const PDFDecodedImagePointer& decoded) { return getPicture(*decoded->getColors(2.0, 2.0), PDFImageAxis(0.0, 2.0, 40.0, Mode::Mean), PDFImageAxis(0.0, 2.0, 30.0, Mode::Mean), QRect(0, 0, 20, 15), true); };
    const Picture picture = getPixels(image);
    const Picture slowPicture = getPixels(slowImage);
    for (int y = 0; y < 15; ++y)
    {
        for (int x = 0; x < 20; ++x)
        {
            QVERIFY(std::abs(picture.getValue(x, y, 0) - slowPicture.getValue(x, y, 0)) < 2e-5f && std::abs(picture.getValue(x, y, 1) - slowPicture.getValue(x, y, 1)) < 2e-5f);
        }
    }
}

void DecodedImageTest::matteColors()
{
    // An image blended with a matte color is not weighted: the matte color is removed from the means
    const auto decodeMatte = [](const QByteArray& matte, const QByteArray& colorSpace, int componentCount, unsigned int maskValue)
    {
        RasterTestPage page;
        RasterTestImageData mask = RasterTestImageData::createRandom(4, 4, 8, 1, "/DeviceGray", 1, "/Matte [" + matte + "]");
        std::fill(mask.samples.begin(), mask.samples.end(), maskValue);
        return decode(page, RasterTestImageData::createRandom(4, 4, 8, componentCount, colorSpace, 1, "/SMask " + page.addImageObject(mask)));
    };
    const PDFDecodedImagePointer valid = decodeMatte("1 0.5 0", "/DeviceRGB", 3, 100);
    QCOMPARE(valid->getMatte(), (std::vector<float>{ 1.0f, 0.5f, 0.0f }));
    QVERIFY(!valid->isMatteInvalid() && !valid->getColors(1.0, 1.0)->isWeighted() && valid->getMask(1.0, 1.0));

    const PDFDecodedImagePointer invalid = decodeMatte("1 0.5", "/DeviceRGB", 3, 100);
    QVERIFY(invalid->getMatte().empty() && invalid->isMatteInvalid() && invalid->getColors(1.0, 1.0)->isWeighted());

    // Of the base space of an Indexed image
    const PDFDecodedImagePointer indexed = decodeMatte("1 0.5 0", RasterTestPage::createIndexed("/DeviceRGB", { 1, 2, 3 }, 3), 1, 100);
    QCOMPARE(indexed->getMatte().size(), size_t(3));

    // An opaque mask: nothing is blended
    const PDFDecodedImagePointer opaque = decodeMatte("1 0.5 0", "/DeviceRGB", 3, 255);
    QVERIFY(opaque->getMatte().empty() && !opaque->isMatteInvalid());

    RasterTestPage page;
    const PDFDecodedImagePointer none = decode(page, RasterTestImageData::createRandom(4, 4, 8, 1, "/DeviceGray", 1, "/SMask " + page.addImageObject(RasterTestImageData::createRandom(4, 4, 8, 1, "/DeviceGray", 1))));
    QVERIFY(none->getMatte().empty() && !none->isMatteInvalid() && none->getColors(1.0, 1.0)->isWeighted());
}

void DecodedImageTest::interpolatedMasks()
{
    for (const bool isInterpolated : { false, true })
    {
        const QByteArray entries = isInterpolated ? "/Interpolate true" : "";
        RasterTestPage softPage;
        QCOMPARE(decode(softPage, RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/SMask " + softPage.addImageObject(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, entries))))->isMaskInterpolated(), isInterpolated);
        RasterTestPage explicitPage;
        const PDFDecodedImagePointer image = decode(explicitPage, RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/Mask " + explicitPage.addImageObject(RasterTestImageData::createRandom(2, 2, 1, 1, QByteArray(), 1, "/ImageMask true " + entries))));
        QCOMPARE(image->isMaskInterpolated(), isInterpolated);
        QVERIFY(!image->isInterpolated());
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Levels
// ---------------------------------------------------------------------------------------------------------------------

void DecodedImageTest::usedLevels()
{
    // A level is used from LEVEL_REDUCTION samples of it in a pixel, for 1 bit from BITONAL_LEVEL_REDUCTION samples of the image
    const PDFDecodedImagePointer gray = decode(RasterTestImageData::createRandom(1000, 650, 8, 1, "/DeviceGray", 1));
    const double limit = PDFDecodedImage::LEVEL_REDUCTION;
    const auto getScalesFor = [](const PDFDecodedImagePointer& image, double x, double y) { return getScales(*image->getColors(x, y)); };
    QCOMPARE(getScalesFor(gray, 1.0, 1.0), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(gray, limit * 0.999, limit * 0.999), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(gray, limit, limit), (std::vector<int>{ 4, 4, 250, 163 }));
    QCOMPARE(getScalesFor(gray, 4.0 * limit * 0.999, 4.0 * limit * 0.999), (std::vector<int>{ 4, 4, 250, 163 }));
    QCOMPARE(getScalesFor(gray, 4.0 * limit, 4.0 * limit), (std::vector<int>{ 16, 16, 63, 41 }));

    // Both directions by the smaller reduction, unless the other one is at least twice larger
    QCOMPARE(getScalesFor(gray, limit * 0.9, limit * 1.79), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(gray, limit * 1.79, limit * 0.9), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(gray, limit * 0.9, limit * 1.81), (std::vector<int>{ 1, 4, 1000, 163 }));
    QCOMPARE(getScalesFor(gray, limit * 16.0, 1.0), (std::vector<int>{ 64, 1, 16, 650 }));
    const PDFDecodedImagePlanePointer narrow = gray->getColors(limit * 16.0, 1.0);
    QCOMPARE(narrow->getWidth(), 1000.0 / 64.0);
    QCOMPARE(narrow->getHeight(), 650.0);

    // An endless reduction ends at one sample
    QCOMPARE(getScalesFor(gray, 1e300, 1e300), (std::vector<int>{ 1 << 28, 1 << 28, 1, 1 }));

    const PDFDecodedImagePointer bitonal = decode(RasterTestImageData::createRandom(1000, 650, 1, 1, "/DeviceGray", 1));
    const double bitonalLimit = PDFDecodedImage::BITONAL_LEVEL_REDUCTION;
    QCOMPARE(getScalesFor(bitonal, bitonalLimit * 0.999, bitonalLimit * 0.999), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(bitonal, bitonalLimit, bitonalLimit), (std::vector<int>{ 8, 8, 125, 82 }));
    QCOMPARE(getScalesFor(bitonal, 8.0 * limit * 0.999, 8.0 * limit * 0.999), (std::vector<int>{ 8, 8, 125, 82 }));
    QCOMPARE(getScalesFor(bitonal, 8.0 * limit, 8.0 * limit), (std::vector<int>{ 32, 32, 32, 21 }));
    // The numbers of the samples are only for both directions, one direction has the levels of the other images
    QCOMPARE(getScalesFor(bitonal, 1000.0, 1.0), (std::vector<int>{ 256, 1, 4, 650 }));
    QCOMPARE(getScalesFor(bitonal, bitonalLimit, bitonalLimit * 0.4), (std::vector<int>{ 16, 1, 63, 650 }));
    QCOMPARE(getScalesFor(bitonal, bitonalLimit * 0.999, bitonalLimit * 0.4), (std::vector<int>{ 1, 1, 1000, 650 }));
    QCOMPARE(getScalesFor(bitonal, 1000.0, bitonalLimit), (std::vector<int>{ 128, 8, 8, 82 }));

    // The same object for the same level
    QVERIFY(gray->getColors(limit, limit) == gray->getColors(limit * 1.5, limit * 1.5));
    QVERIFY(gray->getColors(1.0, 1.0) == gray->getColors(2.0, 2.0));
}

void DecodedImageTest::levels_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("componentCount");
    for (const int bits : { 2, 8, 16 })
    {
        QTest::addRow("gray, %d bits", bits) << bits << 1;
        QTest::addRow("CMYK, %d bits", bits) << bits << 4;
    }
}

void DecodedImageTest::levels()
{
    // A sample of a level is the mean of the samples of the image under it, rounded to 16 bits for each level. The last ones have less samples.
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    const RasterTestImageData image = RasterTestImageData::createRandom(537, 83, bits, componentCount, componentCount == 1 ? "/DeviceGray" : "/DeviceCMYK", 21);
    const PDFDecodedImagePointer decoded = decode(image);
    const RasterTestImageReference reference(image);
    for (const auto& [scaleX, scaleY] : std::vector<std::pair<int, int>>{ { 4, 4 }, { 16, 16 }, { 4, 1 }, { 1, 16 } })
    {
        const PDFDecodedImagePlanePointer plane = decoded->getColors(scaleX * 2.0 + (scaleX > 1 ? 0.0 : -1.0), scaleY * 2.0 + (scaleY > 1 ? 0.0 : -1.0));
        QCOMPARE(getScales(*plane), (std::vector<int>{ scaleX, scaleY, (537 + scaleX - 1) / scaleX, (83 + scaleY - 1) / scaleY }));
        QCOMPARE(plane->getComponentCount(), componentCount);
        const int columnCount = plane->getColumnCount();
        const int rowCount = plane->getRowCount();
        const Picture picture = getPicture(*plane, PDFImageAxis(0.0, 1.0, plane->getWidth(), Mode::Nearest), PDFImageAxis(0.0, 1.0, plane->getHeight(), Mode::Nearest), QRect(0, 0, columnCount, rowCount), false);
        for (int y = 0; y < rowCount; ++y)
        {
            for (int x = 0; x < columnCount; ++x)
            {
                const std::vector<double> expected = reference.getMean(scaleX * x, std::min(scaleX * (x + 1), 537), scaleY * y, std::min(scaleY * (y + 1), 83));
                for (size_t i = 0; i < size_t(componentCount); ++i)
                {
                    QVERIFY2(std::abs(picture.getValue(x, y, i) - expected[i]) < 2.0 / 65535.0, qPrintable(QString("%1 x %2, sample [%3, %4], component %5: %6, expected %7").arg(scaleX).arg(scaleY).arg(x).arg(y).arg(i).arg(picture.getValue(x, y, i)).arg(expected[i])));
                }
            }
        }
    }
}

void DecodedImageTest::bitonalLevels()
{
    // The first level has the numbers of the samples exactly, the next one is made from them
    const RasterTestImageData image = RasterTestImageData::createRandom(4213, 71, 1, 1, "/DeviceGray", 5);
    const PDFDecodedImagePointer decoded = decode(image);
    const RasterTestImageReference reference(image);
    for (const int scale : { 8, 32 })
    {
        const PDFDecodedImagePlanePointer plane = decoded->getColors(scale == 8 ? 32.0 : 64.0, scale == 8 ? 32.0 : 64.0);
        QCOMPARE(plane->getScaleX(), scale);
        const Picture picture = getPicture(*plane, PDFImageAxis(0.0, 1.0, plane->getWidth(), Mode::Nearest), PDFImageAxis(0.0, 1.0, plane->getHeight(), Mode::Nearest), QRect(0, 0, plane->getColumnCount(), plane->getRowCount()), false);
        for (int y = 0; y < plane->getRowCount(); ++y)
        {
            for (int x = 0; x < plane->getColumnCount(); ++x)
            {
                const bool isWhole = scale * (x + 1) <= 4213 && scale * (y + 1) <= 71;
                const double expected = reference.getMean(scale * x, std::min(scale * (x + 1), 4213), scale * y, std::min(scale * (y + 1), 71)).front();
                const double value = picture.getValue(x, y, 0);
                if (isWhole && scale == 8)
                {
                    QCOMPARE(value, expected);
                }
                QVERIFY(std::abs(value - expected) < (isWhole ? 1.0 / 65535.0 : 1.1 / 128.0));
            }
        }
    }
}

void DecodedImageTest::bitsBehindWidth()
{
    // The bits up to the end of a byte behind the last sample can be anything (8.9.5.2). All the samples are 0 here, those bits are 1.
    constexpr int WIDTH = 1001;
    constexpr int HEIGHT = 70;
    QByteArray data;
    for (int i = 0; i < HEIGHT; ++i)
    {
        data += QByteArray(WIDTH / 8, char(0)) + char(0x7F);
    }
    RasterTestPage page;
    const PDFDecodedImagePointer decoded = decodeObject(page, page.addStream("/Type /XObject /Subtype /Image /Width 1001 /Height 70 /BitsPerComponent 1 /ColorSpace /DeviceGray", data));
    for (const double reduction : { 3.0, 32.0, 64.0 })
    {
        const PDFDecodedImagePlanePointer plane = decoded->getColors(reduction, reduction);
        const int count = int(std::ceil(WIDTH / reduction));
        const Picture picture = getPicture(*plane, PDFImageAxis(0.0, reduction / plane->getScaleX(), plane->getWidth(), Mode::Mean), PDFImageAxis(0.0, reduction / plane->getScaleY(), plane->getHeight(), Mode::Mean), QRect(0, 0, count, int(HEIGHT / reduction) + 1), false);
        QVERIFY(std::all_of(picture.planes.front().cbegin(), picture.planes.front().cend(), [](float value) { return value == 0.0f; }));
    }
}

void DecodedImageTest::levelsOfWeightedColors()
{
    // The colors of a level are the means by the weight of the mask, and the level has the means of the mask as its weights
    RasterTestPage page;
    const RasterTestImageData mask = RasterTestImageData::createRandom(200, 120, 8, 1, "/DeviceGray", 4);
    const RasterTestImageData image = RasterTestImageData::createRandom(200, 120, 8, 3, "/DeviceRGB", 3, "/SMask " + page.addImageObject(mask));
    const PDFDecodedImagePointer decoded = decode(page, image);
    const RasterTestImageReference maskReference(mask);
    RasterTestImageReference reference(image);
    reference.weight = [&](int x, int y) { return maskReference.value(x, y, 0); };
    const PDFDecodedImagePlanePointer plane = decoded->getColors(8.0, 8.0);
    QVERIFY(plane->isWeighted() && plane->getScaleX() == 4);
    const Picture picture = getPicture(*plane, PDFImageAxis(0.0, 2.0, 50.0, Mode::Mean), PDFImageAxis(0.0, 2.0, 30.0, Mode::Mean), QRect(0, 0, 25, 15), true, true);
    const Picture maskPicture = getPicture(*decoded->getMask(8.0, 8.0), PDFImageAxis(0.0, 2.0, 50.0, Mode::Mean), PDFImageAxis(0.0, 2.0, 30.0, Mode::Mean), QRect(0, 0, 25, 15), false);
    for (int y = 0; y < 15; ++y)
    {
        for (int x = 0; x < 25; ++x)
        {
            const std::vector<double> expected = reference.getMean(8.0 * x, 8.0 * (x + 1), 8.0 * y, 8.0 * (y + 1));
            QVERIFY(std::abs(picture.getValue(x, y, 3) - expected[3]) < 2.0 / 65535.0);
            QVERIFY(std::abs(maskPicture.getValue(x, y, 0) - expected[3]) < 2.0 / 65535.0);
            for (size_t i = 0; i < 3; ++i)
            {
                QVERIFY(std::abs(picture.getValue(x, y, i) - expected[i] / expected[3]) < 1e-4);
            }
        }
    }

    // The color key in a level
    const RasterTestImageData keyedImage = RasterTestImageData::createRandom(64, 64, 2, 1, "/DeviceGray", 3, "/Mask [1 2]");
    RasterTestImageReference keyedReference(keyedImage);
    keyedReference.weight = [&](int x, int y) { const unsigned int sample = keyedImage.samples[size_t(y) * 64 + size_t(x)]; return sample == 1 || sample == 2 ? 0.0 : 1.0; };
    const PDFDecodedImagePlanePointer keyed = decode(keyedImage)->getColors(8.0, 8.0);
    QVERIFY(keyed->isWeighted() && keyed->getScaleX() == 4);
    const Picture keyedPicture = getPicture(*keyed, PDFImageAxis(0.0, 2.0, 16.0, Mode::Mean), PDFImageAxis(0.0, 2.0, 16.0, Mode::Mean), QRect(0, 0, 8, 8), true, true);
    for (int y = 0; y < 8; ++y)
    {
        for (int x = 0; x < 8; ++x)
        {
            const std::vector<double> expected = keyedReference.getMean(8.0 * x, 8.0 * (x + 1), 8.0 * y, 8.0 * (y + 1));
            QVERIFY(std::abs(keyedPicture.getValue(x, y, 0) - expected[0] / expected[1]) < 1e-4 && std::abs(keyedPicture.getValue(x, y, 1) - expected[1]) < 1e-4);
        }
    }
}

void DecodedImageTest::levelsDoNotDependOnOrder()
{
    // The level 16 x 16 has the same bits, whether another level was there before or not
    const RasterTestImageData image = RasterTestImageData::createRandom(300, 300, 8, 1, "/DeviceGray", 8);
    const PDFDecodedImagePointer first = decode(image);
    const PDFDecodedImagePointer second = decode(image);
    second->getColors(8.0, 1.0);
    second->getColors(1.0, 8.0);
    second->getColors(32.0, 8.0);
    second->getColors(8.0, 8.0);
    const auto getSamples = [](const PDFDecodedImagePointer& decoded)
    {
        const PDFDecodedImagePlanePointer plane = decoded->getColors(32.0, 32.0);
        return getPicture(*plane, PDFImageAxis(0.0, 1.0, plane->getWidth(), Mode::Nearest), PDFImageAxis(0.0, 1.0, plane->getHeight(), Mode::Nearest), QRect(0, 0, 19, 19), false).planes.front();
    };
    QCOMPARE(getSamples(first), getSamples(second));
}

void DecodedImageTest::errorOfLevels()
{
    // The mean computed from a level: a sample cut by the side of a pixel is divided by its area. With r samples of the level in a pixel the
    // error is at most 1 / (2 r) for each axis (f (1 - f) / r on each of both sides, for the part f of the cut sample).
    for (const int bits : { 1, 8 })
    {
        const RasterTestImageData image = RasterTestImageData::createRandom(1024, 1024, bits, 1, "/DeviceGray", 8);
        const PDFDecodedImagePointer decoded = decode(image);
        const RasterTestImageReference reference(image);
        for (const double reduction : { bits == 1 ? 33.1 : 16.3, 40.1, 70.7 })
        {
            const PDFDecodedImagePlanePointer plane = decoded->getColors(reduction, reduction);
            const int scale = plane->getScaleX();
            QVERIFY(scale > 1);
            const PDFImageAxis axis(3.7 / scale, reduction / scale, plane->getWidth(), Mode::Mean);
            const int size = int(1020.0 / reduction);
            const Picture picture = getPicture(*plane, axis, axis, QRect(0, 0, size, size), false);
            const double tolerance = 2.0 / (2.0 * reduction / scale);
            double sum = 0.0;
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const double difference = picture.getValue(x, y, 0) - reference.getMean(3.7 + reduction * x, 3.7 + reduction * (x + 1), 3.7 + reduction * y, 3.7 + reduction * (y + 1)).front();
                    QVERIFY(std::abs(difference) < tolerance);
                    sum += difference * difference;
                }
            }
            // For noise, the worst of all images, it is much smaller
            QVERIFY2(std::sqrt(sum / (size * size)) < 0.02, qPrintable(QString::number(std::sqrt(sum / (size * size)))));
        }
    }
}

void DecodedImageTest::levelsInThreads()
{
    // More threads need the same levels at once: each level is created once, with the right samples
    const RasterTestImageData image = RasterTestImageData::createRandom(700, 500, 8, 3, "/DeviceRGB", 8);
    const PDFDecodedImagePointer decoded = decode(image);
    std::vector<std::vector<PDFDecodedImagePlanePointer>> planes(8);
    std::vector<std::thread> threads;
    for (std::vector<PDFDecodedImagePlanePointer>& result : planes)
    {
        threads.emplace_back([&decoded, &result]()
        {
            for (const double reduction : { 1.0, 32.0, 8.0, 100.0 })
            {
                result.push_back(decoded->getColors(reduction, reduction));
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    for (const std::vector<PDFDecodedImagePlanePointer>& result : planes)
    {
        QVERIFY(result == planes.front() && result[0] && result[1] && result[2]);
    }
    // 4 x 4 and 16 x 16
    QCOMPARE(decoded->getMemorySize(), qint64(700 * 500 * 3 + 175 * 125 * 3 * 2 + 44 * 32 * 3 * 2));
    const RasterTestImageReference reference(image);
    const Picture picture = getPicture(*planes.back()[1], PDFImageAxis(0.0, 1.0, 43.75, Mode::Nearest), PDFImageAxis(0.0, 1.0, 31.25, Mode::Nearest), QRect(0, 0, 43, 31), false);
    for (int y = 0; y < 31; ++y)
    {
        for (int x = 0; x < 43; ++x)
        {
            const std::vector<double> expected = reference.getMean(16 * x, 16 * (x + 1), 16 * y, 16 * (y + 1));
            QVERIFY(std::abs(picture.getValue(x, y, 0) - expected[0]) < 2.0 / 65535.0 && std::abs(picture.getValue(x, y, 2) - expected[2]) < 2.0 / 65535.0);
        }
    }
}

void DecodedImageTest::canceledLevels()
{
    // A canceled level does not exist, later it can be created
    const PDFDecodedImagePointer decoded = decode(RasterTestImageData::createRandom(700, 2000, 8, 1, "/DeviceGray", 8));
    const DecodedImageTestControl counter(1000000);
    QVERIFY(decode(RasterTestImageData::createRandom(700, 2000, 8, 1, "/DeviceGray", 8))->getColors(32.0, 32.0, &counter));
    // 500 rows of the first level and 125 of the second one
    QCOMPARE(counter.getCount(), 8 + 2);
    for (const int question : { 1, 2, 8, 9, 10 })
    {
        const PDFDecodedImagePointer canceled = decode(RasterTestImageData::createRandom(700, 2000, 8, 1, "/DeviceGray", 8));
        const DecodedImageTestControl control(question);
        QVERIFY(!canceled->getColors(32.0, 32.0, &control));
        QCOMPARE(canceled->getMemorySize(), qint64(700 * 2000) + (question > 8 ? 175 * 500 * 2 : 0));
        QVERIFY(canceled->getColors(1.0, 1.0, &control));
        QVERIFY(canceled->getColors(32.0, 32.0));
    }

    // The counting of the samples of 1 bit asks after 64 rows of the level too: 2000 rows have 250 of them
    const RasterTestImageData bitonal = RasterTestImageData::createRandom(700, 2000, 1, 1, "/DeviceGray", 8);
    const DecodedImageTestControl bitonalCounter(1000000);
    QVERIFY(decode(bitonal)->getColors(32.0, 32.0, &bitonalCounter));
    QCOMPARE(bitonalCounter.getCount(), 4);
    for (const int question : { 1, 4 })
    {
        const DecodedImageTestControl control(question);
        QVERIFY(!decode(bitonal)->getColors(32.0, 32.0, &control));
    }
}

void DecodedImageTest::memorySize()
{
    // The samples of the image are not copied. A level has 16 bits, that of 1 bit a byte for 64 samples.
    RasterTestPage page;
    const RasterTestImageData mask = RasterTestImageData::createRandom(100, 50, 8, 1, "/DeviceGray", 4);
    const PDFDecodedImagePointer masked = decode(page, RasterTestImageData::createRandom(200, 120, 8, 3, "/DeviceRGB", 3, "/SMask " + page.addImageObject(mask)));
    qint64 size = 200 * 120 * 3 + 100 * 50;
    QCOMPARE(masked->getMemorySize(), size);
    masked->getMask(8.0, 8.0);
    size += 25 * 13 * 2;
    QCOMPARE(masked->getMemorySize(), size);
    masked->getColors(8.0, 8.0);
    size += 50 * 30 * (3 + 1) * 2;     // With the weights
    QCOMPARE(masked->getMemorySize(), size);

    const PDFDecodedImagePointer bitonal = decode(RasterTestImageData::createRandom(1001, 80, 1, 1, "/DeviceGray", 3));
    QCOMPARE(bitonal->getMemorySize(), qint64(126 * 80));
    bitonal->getColors(32.0, 32.0);
    QCOMPARE(bitonal->getMemorySize(), qint64(126 * 80 + 126 * 10));

    const PDFDecodedImagePointer stencil = decode(RasterTestImageData::createRandom(1001, 80, 1, 1, QByteArray(), 3, "/ImageMask true"));
    QCOMPARE(stencil->getMemorySize(), qint64(126 * 80));

    const PDFDecodedImagePointer indexed = decode(RasterTestImageData::createRandom(10, 10, 4, 1, RasterTestPage::createIndexed("/DeviceRGB", { 1, 2, 3 }, 3), 3));
    QCOMPARE(indexed->getMemorySize(), qint64(5 * 10 + 16 * 3));

    // An ordinary /Decode needs no table, also with numbers that are not exact in binary
    QCOMPARE(decode(RasterTestImageData::createRandom(10, 10, 8, 3, "/DeviceRGB", 3, "/Decode [0.1 0.9 0.25 0.75 0.3 0.7]"))->getMemorySize(), qint64(300));
    QCOMPARE(decode(RasterTestImageData::createRandom(10, 10, 8, 3, "[/Lab << /WhitePoint [0.95 1 1.09] /Range [-0.1 50 -20 80.3] >>]", 1))->getMemorySize(), qint64(300));

    // The table of the limited /Decode has 16 bits for each sample of each component
    QCOMPARE(decode(RasterTestImageData::createRandom(10, 10, 4, 3, "/DeviceRGB", 3, "/Decode [0 2 0 1 0 1]"))->getMemorySize(), qint64(15 * 10 + 16 * 3 * 2));

    // The data are those of PDFImage
    const PDFDecodedImagePointer plain = decode(RasterTestImageData::createRandom(10, 10, 8, 1, "/DeviceGray", 3));
    const PDFImageData data = plain->getImageData();
    QVERIFY(data.getData().constData() == plain->getImageData().getData().constData());
}

void DecodedImageTest::stretchedLevels()
{
    // Of the levels with different reductions in both directions only the last two are kept: an image drawn with many ratios of its sides would have
    // all of them. A released level counts as long as a picture uses it, and a new one has the same samples.
    const PDFDecodedImagePointer image = decode(RasterTestImageData::createRandom(1000, 640, 8, 1, "/DeviceGray", 6));
    const qint64 imageSize = 1000 * 640;
    const auto getRow = [](const PDFDecodedImagePlane& plane) { return getPicture(plane, PDFImageAxis(0.0, 1.0, plane.getWidth(), Mode::Nearest), PDFImageAxis(0.0, 1.0, plane.getHeight(), Mode::Nearest), QRect(0, 3, plane.getColumnCount(), 1), false).planes.front(); };
    PDFDecodedImagePlanePointer first = image->getColors(64.0, 1.0);
    QCOMPARE(getScales(*first), (std::vector<int>{ 16, 1, 63, 640 }));
    QCOMPARE(image->getMemorySize(), imageSize + (250 + 63) * 640 * 2);
    const std::vector<float> row = getRow(*first);

    // The levels 1 x 4 and 1 x 16 replace the levels 4 x 1 and 16 x 1, one of them is still used
    image->getColors(1.0, 64.0);
    QCOMPARE(image->getMemorySize(), imageSize + 1000 * (160 + 40) * 2 + 63 * 640 * 2);
    first.reset();
    QCOMPARE(image->getMemorySize(), imageSize + 1000 * (160 + 40) * 2);

    // The last used one stays: 1 x 4 is used again, so 1 x 16 is released
    image->getColors(1.0, 8.0);
    image->getColors(8.0, 1.0);
    QCOMPARE(image->getMemorySize(), imageSize + 1000 * 160 * 2 + 250 * 640 * 2);
    QCOMPARE(getRow(*image->getColors(64.0, 1.0)), row);

    // The levels with one reduction are always kept
    const qint64 size = image->getMemorySize();
    image->getColors(8.0, 8.0);
    image->getColors(32.0, 32.0);
    image->getColors(128.0, 128.0);
    QCOMPARE(image->getMemorySize(), size + (250 * 160 + 63 * 40 + 16 * 10) * 2);
}

void DecodedImageTest::costOfLevels_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("componentCount");
    QTest::addColumn<double>("reductionX");
    QTest::addColumn<double>("reductionY");
    QTest::addColumn<qint64>("work");
    // The read samples: of the image, and of each level a next one is made from
    QTest::newRow("no level") << 8 << 1 << 7.9 << 7.9 << qint64(0);
    QTest::newRow("4 x 4") << 8 << 1 << 8.0 << 8.0 << qint64(1000 * 650);
    QTest::newRow("RGB, 16 x 16") << 8 << 3 << 32.0 << 32.0 << qint64((1000 * 650 + 250 * 163) * 3);
    QTest::newRow("16 x 1") << 8 << 1 << 32.0 << 1.0 << qint64(1000 * 650 + 250 * 650);
    QTest::newRow("1 bit") << 1 << 1 << 32.0 << 32.0 << qint64(125 * 82);
    QTest::newRow("1 bit, 32 x 32") << 1 << 1 << 64.0 << 64.0 << qint64(125 * 82 * 2);
}

void DecodedImageTest::costOfLevels()
{
    // The memory of the missing levels is what they add to the size; what is there costs nothing
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    QFETCH(double, reductionX);
    QFETCH(double, reductionY);
    QFETCH(qint64, work);
    const PDFDecodedImagePointer image = decode(RasterTestImageData::createRandom(1000, 650, bits, componentCount, componentCount == 1 ? "/DeviceGray" : "/DeviceRGB", 6));
    const PDFDecodedImage::LevelCost cost = image->getColorsCost(reductionX, reductionY);
    const qint64 size = image->getMemorySize();
    image->getColors(reductionX, reductionY);
    QCOMPARE(cost.memory, image->getMemorySize() - size);
    QCOMPARE(cost.work, work);
    QCOMPARE(image->getColorsCost(reductionX, reductionY).memory, qint64(0));
    QCOMPARE(image->getColorsCost(reductionX, reductionY).work, qint64(0));
    QCOMPARE(image->getMaskCost(reductionX, reductionY).memory, qint64(0));

    // With the weights, and the mask alone
    if (bits == 8)
    {
        RasterTestPage page;
        const PDFDecodedImagePointer masked = decode(page, RasterTestImageData::createRandom(1000, 650, bits, componentCount, componentCount == 1 ? "/DeviceGray" : "/DeviceRGB", 6, "/SMask " + page.addImageObject(RasterTestImageData::createRandom(1000, 650, 8, 1, "/DeviceGray", 7))));
        const qint64 colorCost = masked->getColorsCost(reductionX, reductionY).memory;
        const qint64 maskCost = masked->getMaskCost(reductionX, reductionY).memory;
        QCOMPARE(masked->getColorsCost(reductionX, reductionY).work, work / componentCount * (componentCount + 1));
        const qint64 maskedSize = masked->getMemorySize();
        masked->getColors(reductionX, reductionY);
        QCOMPARE(colorCost, masked->getMemorySize() - maskedSize);
        masked->getMask(reductionX, reductionY);
        QCOMPARE(maskCost, masked->getMemorySize() - maskedSize - colorCost);
    }
}

void DecodedImageTest::memoryOfRows()
{
    // getRowMemorySize is enough for every kind of samples: nothing is allocated over it. The helper getPicture has not a byte more, here are
    // the kinds that the other tests do not have with the largest numbers of samples.
    RasterTestPage page;
    const QByteArray mask = page.addImageObject(RasterTestImageData::createRandom(907, 13, 1, 1, "/DeviceGray", 4));
    const QByteArray indexed = RasterTestPage::createIndexed("/DeviceCMYK", { 1, 2, 3, 4, 5, 6, 7, 8 }, 4);
    const std::vector<PDFDecodedImagePointer> images = { decode(page, RasterTestImageData::createRandom(303, 31, 16, 1, indexed, 3, "/SMask " + mask)), decode(RasterTestImageData::createRandom(303, 31, 12, 1, indexed, 3, "/Mask [1 4]")), decode(RasterTestImageData::createRandom(303, 31, 16, 4, "/DeviceCMYK", 3, "/Mask [1 4 1 9999 1 9999 1 9999]")) };
    for (const PDFDecodedImagePointer& image : images)
    {
        for (const double step : { 1.0, 1.9, 6.0 })
        {
            const Mode mode = PDFImageAxis::getMode(step, false);
            const PDFDecodedImagePlanePointer plane = image->getColors(step, step);
            const Picture picture = getPicture(*plane, PDFImageAxis(0.0, step, 303.0, mode), PDFImageAxis(0.0, step, 31.0, mode), QRect(0, 0, 50, 5), true, true);
            QVERIFY(std::all_of(picture.planes.cbegin(), picture.planes.cend(), [](const std::vector<float>& values) { return std::all_of(values.cbegin(), values.cend(), [](float value) { return value >= 0.0f && value <= 1.0f; }); }));
        }
    }
}

void DecodedImageTest::memoryOfEachStep()
{
    // The columns and a row take at most what each of them told, from a memory of its own, and a row returns everything
    RasterTestPage page;
    const QByteArray mask = page.addImageObject(RasterTestImageData::createRandom(1507, 113, 1, 1, "/DeviceGray", 4));
    const QByteArray indexed = RasterTestPage::createIndexed("/DeviceCMYK", { 1, 2, 3, 4, 5, 6, 7, 8 }, 4);
    const std::vector<PDFDecodedImagePointer> images = { decode(page, RasterTestImageData::createRandom(303, 91, 16, 1, indexed, 3, "/SMask " + mask)),
                                                         decode(page, RasterTestImageData::createRandom(303, 91, 8, 4, "/DeviceCMYK", 3, "/SMask " + mask)),
                                                         decode(RasterTestImageData::createRandom(303, 91, 4, 4, "/DeviceCMYK", 3, "/Mask [1 4 1 9 1 9 1 9] /Decode [0 2 0 1 0 1 -1 1]")),
                                                         decode(RasterTestImageData::createRandom(303, 91, 1, 1, RasterTestPage::createIndexed("/DeviceCMYK", { 1, 2, 3, 4, 5, 6, 7, 8 }, 4), 3)) };
    for (const PDFDecodedImagePointer& image : images)
    {
        for (const double step : { 1.0, 1.9, 6.0, 10.0 })
        {
            constexpr int COUNT = 32;
            constexpr int ROWS = 16;
            const Mode mode = PDFImageAxis::getMode(step, false);
            const PDFDecodedImagePlanePointer plane = image->getColors(step, step);
            const PDFImageAxis x(0.0, step / plane->getScaleX(), plane->getWidth(), mode);
            const PDFImageAxis y(0.0, step / plane->getScaleY(), plane->getHeight(), mode);
            const qint64 sampleCount = x.getMaximumSampleCount(COUNT);
            PDFGraphicsKernelMemory columnMemory;
            PDFGraphicsKernelMemory rowMemory;
            PDFGraphicsKernelMemory otherMemory;
            columnMemory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(COUNT) + plane->getColumnsMemorySize(sampleCount, COUNT)));
            rowMemory.allocate(PDFGraphicsKernelMemory::Mark(plane->getRowMemorySize(sampleCount, COUNT)));
            otherMemory.allocate(PDFGraphicsKernelMemory::Mark(PDFImageAxis::getFilterMemorySize(ROWS)) + 5 * COUNT * sizeof(float));
            std::array<float*, 4> targets = { };
            std::generate(targets.begin(), targets.end(), [&otherMemory]() { return otherMemory.takeFloats(COUNT); });
            float* weights = otherMemory.takeFloats(COUNT);
            PDFDecodedImagePlane::Columns columns = plane->createColumns(x, 0, COUNT, columnMemory);
            const PDFImageFilter filterY = y.createFilter(0, ROWS, otherMemory);
            for (int row = 0; row < 8; ++row)
            {
                plane->getRow(columns, filterY, row, targets.data(), plane->isWeighted() ? weights : nullptr, rowMemory);
                QCOMPARE(rowMemory.getMark(), PDFGraphicsKernelMemory::Mark(0));
                QVERIFY(std::all_of(targets.front(), targets.front() + COUNT, [](float value) { return value >= 0.0f && value <= 1.0f; }));
            }
        }
    }
}

void DecodedImageTest::invalidImages()
{
    // The samples do not agree with the space, wrong /Decode and /Mask, a mask with more components
    RasterTestPage page;
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(RasterTestImageData{ 4, 1, 8, "[/Indexed /DeviceRGB 3 <FF000000FF0055>]", { 0, 1, 2, 3 }, QByteArray() }));
    const QByteArray smallMask = page.addImageObject(RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/Decode [0 1 0 1]"));
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(page, RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/SMask " + smallMask)));
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(RasterTestImageData::createRandom(2, 2, 8, 3, "/DeviceRGB", 1, "/Decode [0 1]")));
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(RasterTestImageData::createRandom(2, 2, 8, 3, "/DeviceRGB", 1, "/Mask [0 1]")));
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(RasterTestImageData::createRandom(2, 2, 1, 1, QByteArray(), 1, "/ImageMask true /Decode [0]")));
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFDecodedImage image{ PDFImage() });

    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    QImage picture(8, 8, QImage::Format_RGB888);
    picture.fill(Qt::red);
    QVERIFY(picture.save(&buffer, "JPG"));
    const QByteArray colorMask = page.addStream("/Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /Filter /DCTDecode", jpeg);
    QVERIFY_THROWS_EXCEPTION(PDFException, decode(page, RasterTestImageData::createRandom(2, 2, 8, 1, "/DeviceGray", 1, "/SMask " + colorMask)));
}

QTEST_GUILESS_MAIN(DecodedImageTest)

#include "tst_decodedimagetest.moc"
