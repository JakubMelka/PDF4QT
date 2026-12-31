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

// Tests of Pdf4QtGraphicsKernel (roadmap/transparency-renderer-speed.md, chapters 3, 4, 5.4 and 7). The expected values
// are computed in double from ISO 32000-2, 11.3.5 and 11.3.6, by formulas with conditions as they are written there;
// they share no code with the kernels. Every kernel is one item of the list made by createKernels, and every set of this
// processor runs the whole list.

#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelmemory.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QProcess>
#include <QtTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <vector>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace pdf;

/// Aligned memory with its exact size (an access behind it is found by ASan)
template<typename T>
class TestRow
{
public:
    explicit TestRow(size_t size = 0) :
        m_size(size),
        m_data(static_cast<T*>(::operator new(std::max<size_t>(size, 1) * sizeof(T), std::align_val_t(64))))
    {
        std::fill_n(m_data.get(), m_size, T());
    }

    T* data() const { return m_data.get(); }
    size_t size() const { return m_size; }
    T& operator[](size_t index) const { return m_data.get()[index]; }

private:
    struct Deleter
    {
        void operator()(T* data) const { ::operator delete(data, std::align_val_t(64)); }
    };

    size_t m_size;
    std::unique_ptr<T, Deleter> m_data;
};

/// Written row with 64 bytes before it and behind it, which have to stay
template<typename T>
class TestTarget
{
public:
    explicit TestTarget(size_t size = 0) :
        m_size(size),
        m_row(size + 2 * BORDER)
    {
        clear();
    }

    void clear() const { std::memset(m_row.data(), 0xA5, m_row.size() * sizeof(T)); }

    T* data() const { return m_row.data() + BORDER; }
    T& operator[](size_t index) const { return data()[index]; }

    bool isBorderIntact() const
    {
        const TestTarget<T> reference;
        return std::memcmp(m_row.data(), reference.m_row.data(), BORDER * sizeof(T)) == 0 &&
               std::memcmp(data() + m_size, reference.m_row.data(), BORDER * sizeof(T)) == 0;
    }

    /// The row with its borders
    QByteArrayView getBytes() const { return QByteArrayView(reinterpret_cast<const char*>(m_row.data()), qsizetype(m_row.size() * sizeof(T))); }

private:
    static constexpr size_t BORDER = 64 / sizeof(T);

    size_t m_size;
    TestRow<T> m_row;
};

/// Values from which the inputs are made
enum class TestValues
{
    Steps,      ///< Random multiples of 1 / 64: the rounding of a kernel is not magnified by a small divisor
    Limits,     ///< 0, 0.25, 0.5, 0.75 and 1 in all combinations
    Close       ///< Values close to the limits, too small for a formula to be exact
};

/// Inputs and outputs of a kernel
struct TestData
{
    static constexpr int STRIDE = 3;
    static constexpr int IMAGE_WIDTH = 37;
    static constexpr int IMAGE_HEIGHT = 11;
    static constexpr int TABLE_SIZE = 33;
    static constexpr int MAXIMUM_COMPONENTS = 5;

    TestData(int count, TestValues values, unsigned int seed);

    /// Sets the outputs to their state before a run
    void resetTargets();

    int count;

    // 0 to 1
    std::array<TestRow<float>, 3> source;           ///< Cs
    std::array<TestRow<float>, 3> backdrop;         ///< Pb = ab * Cb
    std::array<TestRow<float>, 4> mask;
    TestRow<float> alpha;                           ///< ab
    std::array<float, 3> constant = { };            ///< Cs of the variants with one color

    // Others
    std::array<TestRow<float>, 2> doubleRow;        ///< 2 * count pixels
    TestRow<unsigned char> bytes;                   ///< STRIDE * count - (STRIDE - 1) values, the last one is read
    TestRow<unsigned short> shorts;
    TestRow<float> image;
    TestRow<int> column;
    TestRow<int> row;
    TestRow<int> index;                             ///< Pixel of the image, its right and lower neighbors exist
    TestRow<int> pixel;                             ///< Pixel of the bytes and shorts, 0 to count - 1
    TestRow<float> table;
    int startSum;                                   ///< Sum before the row, sums[i] = startSum + differences[0] + ... + differences[i]
    TestRow<int> sums;
    TestRow<int> differences;
    int componentCount;                             ///< Components of the interleaved pixels, 1 to MAXIMUM_COMPONENTS by the seed
    TestRow<float> interleaved;                     ///< componentCount * count

    std::array<TestTarget<float>, 3> target;        ///< Starts as the backdrop
    TestTarget<int> targetIntegers;                 ///< Starts as the column
    TestTarget<unsigned char> targetBytes;
    TestTarget<unsigned short> targetShorts;        ///< 4 * count
    TestTarget<unsigned int> targetPixels;
    TestTarget<float> targetInterleaved;            ///< componentCount * count
    std::array<TestTarget<float>, MAXIMUM_COMPONENTS> targetComponents;
    float sum = 0.0f;

    /// Calls the function for every output
    template<typename Function>
    void forEachTarget(Function function) const
    {
        std::for_each(target.begin(), target.end(), function);
        std::for_each(targetComponents.begin(), targetComponents.end(), function);
        function(targetIntegers);
        function(targetBytes);
        function(targetShorts);
        function(targetPixels);
        function(targetInterleaved);
    }

    /// Hash of all outputs with the memory around them
    QByteArray getDigest() const;
    bool isBorderIntact() const;
};

TestData::TestData(int count, TestValues values, unsigned int seed) :
    count(count),
    alpha(count),
    bytes(count ? STRIDE * (count - 1) + 1 : 0),
    shorts(count ? STRIDE * (count - 1) + 1 : 0),
    image(IMAGE_WIDTH * IMAGE_HEIGHT),
    column(count),
    row(count),
    index(count),
    pixel(count),
    table(TABLE_SIZE),
    startSum(0),
    sums(count),
    differences(count),
    componentCount(1 + static_cast<int>(seed % MAXIMUM_COMPONENTS)),
    interleaved(componentCount * count),
    targetIntegers(count),
    targetBytes(count),
    targetShorts(4 * count),
    targetPixels(count),
    targetInterleaved(componentCount * count)
{
    static constexpr float LIMITS[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    static constexpr float CLOSE[] = { 0.0f, 1.0f, 1.0e-30f, 1.0e-7f, 9.0e-7f, 1.1e-6f, 0.24999999f, 0.25000003f, 0.49999997f, 0.50000006f, 0.9999989f, 0.99999994f };

    std::mt19937 generator(seed);
    unsigned int combination = seed;   // Its digits of the base 5 choose the limits
    const auto getValue = [&](int digit) -> float
    {
        switch (values)
        {
            case TestValues::Limits:
            {
                unsigned int value = combination;
                for (int i = 0; i < digit; ++i)
                {
                    value /= 5;
                }
                return LIMITS[value % 5];
            }
            case TestValues::Close:
                return CLOSE[generator() % std::size(CLOSE)];
            default:
                return static_cast<float>(generator() % 65) / 64.0f;
        }
    };

    for (int i = 0; i < 3; ++i)
    {
        source[i] = TestRow<float>(count);
        backdrop[i] = TestRow<float>(count);
        target[i] = TestTarget<float>(count);
    }
    for (TestTarget<float>& current : targetComponents)
    {
        current = TestTarget<float>(count);
    }
    for (TestRow<float>& current : mask)
    {
        current = TestRow<float>(count);
    }
    for (int i = 0; i < 3; ++i)
    {
        constant[i] = getValue(i);
    }

    // All combinations of source[0], ab and backdrop[1] are in 125 pixels, all of one color with ab and two components of
    // the other color in 125 rows of 128 pixels
    static constexpr int SOURCE_DIGITS[] = { 0, 4, 5 };
    static constexpr int BACKDROP_DIGITS[] = { 3, 2, 6 };
    combination = seed * 128;
    for (int i = 0; i < count; ++i, ++combination)
    {
        alpha[i] = getValue(1);
        for (int j = 0; j < 3; ++j)
        {
            source[j][i] = getValue(SOURCE_DIGITS[j]);
            backdrop[j][i] = alpha[i] * getValue(BACKDROP_DIGITS[j]);
        }
        for (int j = 0; j < 4; ++j)
        {
            mask[j][i] = getValue(j);
        }

        column[i] = static_cast<int>(generator() % (IMAGE_WIDTH - 1));
        row[i] = static_cast<int>(generator() % (IMAGE_HEIGHT - 1));
        index[i] = row[i] * IMAGE_WIDTH + column[i];
        pixel[i] = static_cast<int>(generator() % static_cast<unsigned int>(count));
    }

    for (TestRow<float>& current : doubleRow)
    {
        current = TestRow<float>(2 * count);
        for (int i = 0; i < 2 * count; ++i)
        {
            current[i] = getValue(i % 5);
        }
    }
    for (size_t i = 0; i < bytes.size(); ++i)
    {
        bytes[i] = static_cast<unsigned char>(generator());
        shorts[i] = static_cast<unsigned short>(generator());
    }
    // The sums are chosen and the differences are made from them: a coverage a little over its range on both sides, the
    // limits of the noise and of int, any bits
    static constexpr int SUM_LIMITS[] = { 0, 31, 32, 33, 1 << 23, (1 << 24) - 33, (1 << 24) - 32, (1 << 24) - 31, 1 << 24, -1, std::numeric_limits<int>::max(), std::numeric_limits<int>::min() };
    const auto getSum = [&]() -> int
    {
        switch (values)
        {
            case TestValues::Steps:
                return static_cast<int>(generator() % ((1u << 24) + 200u)) - 100;
            case TestValues::Limits:
                return SUM_LIMITS[generator() % std::size(SUM_LIMITS)];
            default:
                return static_cast<int>(generator());
        }
    };
    startSum = getSum();
    unsigned int previousSum = static_cast<unsigned int>(startSum);
    for (int i = 0; i < count; ++i)
    {
        sums[i] = getSum();
        differences[i] = static_cast<int>(static_cast<unsigned int>(sums[i]) - previousSum);
        previousSum = static_cast<unsigned int>(sums[i]);
    }
    for (size_t i = 0; i < interleaved.size(); ++i)
    {
        interleaved[i] = getValue(static_cast<int>(i % 7));
    }
    for (size_t i = 0; i < image.size(); ++i)
    {
        image[i] = static_cast<float>(generator() % 65) / 64.0f;
    }
    for (size_t i = 0; i < table.size(); ++i)
    {
        table[i] = static_cast<float>(generator() % 65) / 64.0f;
    }

    resetTargets();
}

void TestData::resetTargets()
{
    forEachTarget([](const auto& current) { current.clear(); });
    for (int j = 0; j < 3; ++j)
    {
        std::copy_n(backdrop[j].data(), count, target[j].data());
    }
    std::copy_n(column.data(), count, targetIntegers.data());
    sum = 0.0f;
}

QByteArray TestData::getDigest() const
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    forEachTarget([&hash](const auto& current) { hash.addData(current.getBytes()); });
    hash.addData(QByteArrayView(reinterpret_cast<const char*>(&sum), sizeof(sum)));
    return hash.result();
}

bool TestData::isBorderIntact() const
{
    bool isIntact = true;
    forEachTarget([&isIntact](const auto& current) { isIntact = isIntact && current.isBorderIntact(); });
    return isIntact;
}

/// The definitions of ISO 32000-2, 11.3.5, for additive values
class TestSpecification
{
public:
    using Color = std::array<double, 3>;

    static double blend(PDFGraphicsKernelBlendMode mode, double cb, double cs)
    {
        switch (mode)
        {
            case PDFGraphicsKernelBlendMode::Multiply:
                return cb * cs;
            case PDFGraphicsKernelBlendMode::Screen:
                return 1.0 - (1.0 - cb) * (1.0 - cs);
            case PDFGraphicsKernelBlendMode::Overlay:
                return blend(PDFGraphicsKernelBlendMode::HardLight, cs, cb);
            case PDFGraphicsKernelBlendMode::Darken:
                return std::min(cb, cs);
            case PDFGraphicsKernelBlendMode::Lighten:
                return std::max(cb, cs);
            case PDFGraphicsKernelBlendMode::ColorDodge:
                if (cb == 0.0)
                {
                    return 0.0;
                }
                return cb >= 1.0 - cs ? 1.0 : cb / (1.0 - cs);
            case PDFGraphicsKernelBlendMode::ColorBurn:
                if (cb == 1.0)
                {
                    return 1.0;
                }
                return 1.0 - cb >= cs ? 0.0 : 1.0 - (1.0 - cb) / cs;
            case PDFGraphicsKernelBlendMode::HardLight:
                if (cs <= 0.5)
                {
                    return cb * (2.0 * cs);
                }
                return blend(PDFGraphicsKernelBlendMode::Screen, cb, 2.0 * cs - 1.0);
            case PDFGraphicsKernelBlendMode::SoftLight:
            {
                if (cs <= 0.5)
                {
                    return cb - (1.0 - 2.0 * cs) * cb * (1.0 - cb);
                }
                const double d = cb <= 0.25 ? ((16.0 * cb - 12.0) * cb + 4.0) * cb : std::sqrt(cb);
                return cb + (2.0 * cs - 1.0) * (d - cb);
            }
            case PDFGraphicsKernelBlendMode::Difference:
                return std::abs(cb - cs);
            case PDFGraphicsKernelBlendMode::Exclusion:
                return cb + cs - 2.0 * cb * cs;
            default:
                return 0.0;
        }
    }

    static double getLuminosity(const Color& c)
    {
        return 0.3 * c[0] + 0.59 * c[1] + 0.11 * c[2];
    }

    static double getSaturation(const Color& c)
    {
        return *std::max_element(c.begin(), c.end()) - *std::min_element(c.begin(), c.end());
    }

    static Color clipColor(Color c)
    {
        const double l = getLuminosity(c);
        const double n = *std::min_element(c.begin(), c.end());
        const double x = *std::max_element(c.begin(), c.end());
        for (double& value : c)
        {
            // The two conditions exclude each other here, the difference of the components is at most 1
            if (n < 0.0)
            {
                value = l + (value - l) * l / (l - n);
            }
            else if (x > 1.0)
            {
                value = l + (value - l) * (1.0 - l) / (x - l);
            }
        }
        return c;
    }

    static Color setLuminosity(Color c, double luminosity)
    {
        const double difference = luminosity - getLuminosity(c);
        for (double& value : c)
        {
            value += difference;
        }
        return clipColor(c);
    }

    static Color setSaturation(Color c, double saturation)
    {
        // The components sorted: the largest one gets the saturation, the smallest one 0
        std::array<int, 3> order = { 0, 1, 2 };
        std::sort(order.begin(), order.end(), [&](int l, int r) { return c[l] < c[r]; });
        const double minimum = c[order[0]];
        const double middle = c[order[1]];
        const double maximum = c[order[2]];
        c = { 0.0, 0.0, 0.0 };
        if (maximum > minimum)
        {
            c[order[1]] = (middle - minimum) * saturation / (maximum - minimum);
            c[order[2]] = saturation;
        }
        return c;
    }

    static Color blend(PDFGraphicsKernelNonseparableBlendMode mode, const Color& cb, const Color& cs)
    {
        switch (mode)
        {
            case PDFGraphicsKernelNonseparableBlendMode::Hue:
                return setLuminosity(setSaturation(cs, getSaturation(cb)), getLuminosity(cb));
            case PDFGraphicsKernelNonseparableBlendMode::Saturation:
                return setLuminosity(setSaturation(cb, getSaturation(cs)), getLuminosity(cb));
            case PDFGraphicsKernelNonseparableBlendMode::Color:
                return setLuminosity(cs, getLuminosity(cb));
            default:
                return setLuminosity(cb, getLuminosity(cs));
        }
    }

    static double complementIf(bool condition, double value)
    {
        return condition ? 1.0 - value : value;
    }

    /// (1 - ab) * Cs + ab * B(Cb, Cs) for a component of a plane of the given kind
    static double getSourceColor(PDFGraphicsKernelPlane plane, PDFGraphicsKernelBlendMode mode, double pb, double ab, double cs)
    {
        const bool isTint = plane == PDFGraphicsKernelPlane::Tint;
        const double cb = ab > 0.0 ? pb / ab : 0.0;
        const double b = complementIf(isTint, blend(mode, complementIf(isTint, cb), complementIf(isTint, cs)));
        return (1.0 - ab) * cs + ab * b;
    }

    static Color getSourceColor(PDFGraphicsKernelPlane plane, PDFGraphicsKernelNonseparableBlendMode mode, const Color& pb, double ab, const Color& cs)
    {
        const bool isTint = plane == PDFGraphicsKernelPlane::Tint;
        Color additiveBackdrop = { };
        Color additiveSource = { };
        for (int i = 0; i < 3; ++i)
        {
            additiveBackdrop[i] = complementIf(isTint, ab > 0.0 ? pb[i] / ab : 0.0);
            additiveSource[i] = complementIf(isTint, cs[i]);
        }
        Color result = blend(mode, additiveBackdrop, additiveSource);
        for (int i = 0; i < 3; ++i)
        {
            result[i] = (1.0 - ab) * cs[i] + ab * complementIf(isTint, result[i]);
        }
        return result;
    }
};

/// One function of the table
struct TestKernel
{
    using Result = std::array<double, 5>;

    std::string name;
    std::function<void(const PDFGraphicsKernelTable& table, TestData& data)> run;

    /// Values of the pixel i. \p data are the inputs before the run.
    std::function<Result(const TestData& data, int i)> getExpected;

    /// The same values after the run
    std::function<Result(const TestData& data, int i)> getActual;

    double tolerance = 5.0e-7;
};

class GraphicsKernelTest : public QObject
{
    Q_OBJECT

public:
    static std::vector<TestKernel> createKernels();

    /// Writes a hash of the results of each kernel for every set: the outputs of the programs made by two compilers have
    /// to be equal
    static void printDigests();

private slots:
    void everyFunctionIsTested();
    void sameBits_data();
    void sameBits();
    void values_data();
    void values();
    void closeValuesAreFinite_data();
    void closeValuesAreFinite();
    void coverageZero_data();
    void coverageZero();
    void fullBackdrop_data();
    void fullBackdrop();
    void grayStaysGray_data();
    void grayStaysGray();
    void smallDivisors_data();
    void smallDivisors();
    void unions_data();
    void unions();
    void nonseparableBlendExample_data();
    void nonseparableBlendExample();
    void recipes_data();
    void recipes();
    void conversions_data();
    void conversions();
    void notANumber_data();
    void notANumber();
    void runningCoverage_data();
    void runningCoverage();
    void imagePositions_data();
    void imagePositions();
    void sums_data();
    void sums();
    void detection();
    void setsOfProcessor_data();
    void setsOfProcessor();
    void selection_data();
    void selection();
    void environmentVariable_data();
    void environmentVariable();
    void brokenRules_data();
    void brokenRules();
    void memory();
    void benchmark();

private:
    static void addSets();
    static const PDFGraphicsKernelTable* getTestedTable();
    static QProcess* runItself(QObject* parent, const QString& argument, const QString& requestedSet);
    static QString compareValues(const std::vector<TestKernel>& kernels, const PDFGraphicsKernelTable& table, int count, TestValues values, unsigned int seed);
};

std::vector<TestKernel> GraphicsKernelTest::createKernels()
{
    using Table = PDFGraphicsKernelTable;
    using Data = TestData;
    using Result = TestKernel::Result;

    std::vector<TestKernel> kernels;
    const auto getFloats = [](const Data& d, int i) -> Result { return { d.target[0][i], d.target[1][i], d.target[2][i], 0.0 }; };
    const auto getIntegers = [](const Data& d, int i) -> Result { return { double(d.targetIntegers[i]), d.target[1][i], d.target[2][i], 0.0 }; };

    // A kernel writing the first row, the other rows have to stay
    const auto add = [&](const char* name, std::function<void(const Table&, Data&)> run, std::function<double(const Data&, int)> getExpected, double tolerance = 5.0e-7)
    {
        kernels.push_back({ name, std::move(run), [getExpected](const Data& d, int i) -> Result { return { getExpected(d, i), d.target[1][i], d.target[2][i], 0.0 }; }, getFloats, tolerance });
    };

    // Rows
    add("fill", [](const Table& t, Data& d) { t.fill(d.target[0].data(), d.constant[0], d.count); },
        [](const Data& d, int) { return double(d.constant[0]); });
    add("scale", [](const Table& t, Data& d) { t.scale(d.target[0].data(), d.source[0].data(), 0.3f, d.count); },
        [](const Data& d, int i) { return 0.3 * d.source[0][i]; });
    add("addScaled", [](const Table& t, Data& d) { t.addScaled(d.target[0].data(), d.source[0].data(), 0.3f, d.count); },
        [](const Data& d, int i) { return d.backdrop[0][i] + 0.3 * d.source[0][i]; });
    add("multiply", [](const Table& t, Data& d) { t.multiply(d.target[0].data(), d.mask[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i) { return double(d.mask[0][i]) * d.mask[1][i]; });
    add("multiplyBy", [](const Table& t, Data& d) { t.multiplyBy(d.target[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i) { return double(d.backdrop[0][i]) * d.mask[1][i]; });
    add("unite", [](const Table& t, Data& d) { t.unite(d.target[0].data(), d.mask[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i) { return 1.0 - (1.0 - d.mask[0][i]) * (1.0 - d.mask[1][i]); });
    add("uniteWith", [](const Table& t, Data& d) { t.uniteWith(d.target[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i) { return 1.0 - (1.0 - d.backdrop[0][i]) * (1.0 - d.mask[1][i]); });
    add("complement", [](const Table& t, Data& d) { t.complement(d.target[0].data(), d.source[0].data(), d.count); },
        [](const Data& d, int i) { return 1.0 - d.source[0][i]; });
    add("subtract", [](const Table& t, Data& d) { t.subtract(d.target[0].data(), d.alpha.data(), d.backdrop[1].data(), d.count); },
        [](const Data& d, int i) { return double(d.alpha[i]) - d.backdrop[1][i]; });
    add("clamp", [](const Table& t, Data& d) { t.clamp(d.target[0].data(), d.source[0].data(), 0.25f, 0.75f, d.count); },
        [](const Data& d, int i) { return std::clamp(double(d.source[0][i]), 0.25, 0.75); });

    add("runningCoverage", [](const Table& t, Data& d) { t.runningCoverage(d.target[0].data(), d.differences.data(), d.startSum, d.count); },
        [](const Data& d, int i) { return std::clamp((double(d.sums[i]) - 32.0) / (16777216.0 - 64.0), 0.0, 1.0); }, 1.0e-7);

    // Compositing
    add("over", [](const Table& t, Data& d) { t.over(d.target[0].data(), d.backdrop[1].data(), d.alpha.data(), d.source[0].data(), d.count); },
        [](const Data& d, int i) { return d.backdrop[1][i] + (1.0 - d.alpha[i]) * d.source[0][i]; });
    add("overConstant", [](const Table& t, Data& d) { t.overConstant(d.target[0].data(), d.backdrop[1].data(), d.alpha.data(), d.constant[0], d.count); },
        [](const Data& d, int i) { return d.backdrop[1][i] + (1.0 - d.alpha[i]) * d.constant[0]; });
    add("accumulate", [](const Table& t, Data& d) { t.accumulate(d.target[0].data(), d.mask[0].data(), d.mask[1].data(), d.source[0].data(), d.count); },
        [](const Data& d, int i) { return (1.0 - d.mask[0][i]) * d.backdrop[0][i] + double(d.mask[1][i]) * d.source[0][i]; });
    add("accumulateConstant", [](const Table& t, Data& d) { t.accumulateConstant(d.target[0].data(), d.mask[0].data(), d.mask[1].data(), d.constant[0], d.count); },
        [](const Data& d, int i) { return (1.0 - d.mask[0][i]) * d.backdrop[0][i] + double(d.mask[1][i]) * d.constant[0]; });
    add("accumulatePremultiplied", [](const Table& t, Data& d) { t.accumulatePremultiplied(d.target[0].data(), d.mask[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i) { return (1.0 - d.mask[0][i]) * d.backdrop[0][i] + d.mask[1][i]; });
    kernels.push_back({ "fillStrokeAlpha", [](const Table& t, Data& d) { t.fillStrokeAlpha(d.target[0].data(), d.target[1].data(), d.mask[0].data(), d.mask[1].data(), d.mask[2].data(), d.count); },
        [](const Data& d, int i) -> Result
        {
            const double weight = (1.0 - d.mask[1][i]) * d.mask[0][i];
            return { weight, weight + d.mask[2][i], d.backdrop[2][i], 0.0 };
        }, getFloats });
    add("mix", [](const Table& t, Data& d) { t.mix(d.target[0].data(), d.mask[0].data(), d.source[0].data(), d.mask[1].data(), d.source[1].data(), d.count); },
        [](const Data& d, int i) { return double(d.mask[0][i]) * d.source[0][i] + double(d.mask[1][i]) * d.source[1][i]; });
    add("mixConstant", [](const Table& t, Data& d) { t.mixConstant(d.target[0].data(), d.mask[0].data(), d.constant[0], d.mask[1].data(), d.constant[1], d.count); },
        [](const Data& d, int i) { return double(d.mask[0][i]) * d.constant[0] + double(d.mask[1][i]) * d.constant[1]; });
    add("unpremultiply", [](const Table& t, Data& d) { t.unpremultiply(d.target[0].data(), d.backdrop[1].data(), d.alpha.data(), d.count); },
        [](const Data& d, int i) { return d.alpha[i] > 0.0f ? double(d.backdrop[1][i]) / d.alpha[i] : 0.0; });

    // Blend modes
    static const char* const PLANE_NAMES[] = { "Additive", "Tint" };
    static const char* const MODE_NAMES[] = { "Multiply", "Screen", "Overlay", "Darken", "Lighten", "ColorDodge", "ColorBurn", "HardLight", "SoftLight", "Difference", "Exclusion" };
    static const char* const NONSEPARABLE_MODES[] = { "Hue", "Saturation", "Color", "Luminosity" };
    for (int plane = 0; plane < int(PDFGraphicsKernelPlane::Count); ++plane)
    {
        for (int mode = 0; mode < int(PDFGraphicsKernelBlendMode::Count); ++mode)
        {
            const auto getExpected = [plane, mode](const Data& d, int i, float cs) -> Result
            {
                return { TestSpecification::getSourceColor(PDFGraphicsKernelPlane(plane), PDFGraphicsKernelBlendMode(mode), d.backdrop[1][i], d.alpha[i], cs), d.target[1][i], d.target[2][i], 0.0 };
            };
            const std::string name = std::string("blend") + PLANE_NAMES[plane] + MODE_NAMES[mode];
            kernels.push_back({ name,
                [plane, mode](const Table& t, Data& d) { t.blend[plane][mode](d.target[0].data(), d.backdrop[1].data(), d.alpha.data(), d.source[0].data(), d.count); },
                [getExpected](const Data& d, int i) { return getExpected(d, i, d.source[0][i]); }, getFloats, 5.0e-6 });
            kernels.push_back({ name + "Constant",
                [plane, mode](const Table& t, Data& d) { t.blendConstant[plane][mode](d.target[0].data(), d.backdrop[1].data(), d.alpha.data(), d.constant[0], d.count); },
                [getExpected](const Data& d, int i) { return getExpected(d, i, d.constant[0]); }, getFloats, 5.0e-6 });
        }
    }
    for (int mode = 0; mode < int(PDFGraphicsKernelNonseparableBlendMode::Count); ++mode)
    {
        // One function is for both kinds of planes: the row is for additive values, the constant for tints and vice versa
        // (both are in nonseparableBlendExample)
        const auto getExpected = [mode](PDFGraphicsKernelPlane plane, const Data& d, int i, const TestSpecification::Color& cs) -> Result
        {
            const TestSpecification::Color result = TestSpecification::getSourceColor(plane, PDFGraphicsKernelNonseparableBlendMode(mode), { d.backdrop[0][i], d.backdrop[1][i], d.backdrop[2][i] }, d.alpha[i], cs);
            return { result[0], result[1], result[2], 0.0 };
        };
        const std::string name = std::string("blend") + NONSEPARABLE_MODES[mode];
        kernels.push_back({ name,
            [mode](const Table& t, Data& d)
            {
                t.blendNonseparable[mode](d.target[0].data(), d.target[1].data(), d.target[2].data(), d.backdrop[0].data(), d.backdrop[1].data(), d.backdrop[2].data(), d.alpha.data(),
                                          d.source[0].data(), d.source[1].data(), d.source[2].data(), d.count);
            },
            [getExpected](const Data& d, int i) { return getExpected(PDFGraphicsKernelPlane::Additive, d, i, { d.source[0][i], d.source[1][i], d.source[2][i] }); }, getFloats, 2.0e-5 });
        kernels.push_back({ name + "Constant",
            [mode](const Table& t, Data& d)
            {
                t.blendNonseparableConstant[mode](d.target[0].data(), d.target[1].data(), d.target[2].data(), d.backdrop[0].data(), d.backdrop[1].data(), d.backdrop[2].data(), d.alpha.data(),
                                                  d.constant[0], d.constant[1], d.constant[2], d.count);
            },
            [getExpected](const Data& d, int i) { return getExpected(PDFGraphicsKernelPlane::Tint, d, i, { d.constant[0], d.constant[1], d.constant[2] }); }, getFloats, 2.0e-5 });
    }

    // Conversions
    add("convertFromUInt8", [](const Table& t, Data& d) { t.convertFromUInt8(d.target[0].data(), d.bytes.data(), 1.0f / 255.0f, 0.0f, d.count); },
        [](const Data& d, int i) { return d.bytes[i] / 255.0; });
    add("convertFromUInt16", [](const Table& t, Data& d) { t.convertFromUInt16(d.target[0].data(), d.shorts.data(), -1.0f / 65535.0f, 1.0f, d.count); },
        [](const Data& d, int i) { return 1.0 - d.shorts[i] / 65535.0; });
    add("extractFromUInt8", [](const Table& t, Data& d) { t.extractFromUInt8(d.target[0].data(), d.bytes.data(), Data::STRIDE, 1.0f / 255.0f, 0.0f, d.count); },
        [](const Data& d, int i) { return d.bytes[i * Data::STRIDE] / 255.0; });
    add("extractFromUInt16", [](const Table& t, Data& d) { t.extractFromUInt16(d.target[0].data(), d.shorts.data(), Data::STRIDE, -1.0f / 65535.0f, 1.0f, d.count); },
        [](const Data& d, int i) { return 1.0 - d.shorts[i * Data::STRIDE] / 65535.0; });

    kernels.push_back({ "interleave", [](const Table& t, Data& d)
        {
            const float* const sources[] = { d.source[0].data(), d.source[1].data(), d.source[2].data(), d.mask[0].data(), d.mask[1].data() };
            t.interleave(d.targetInterleaved.data(), sources, d.componentCount, 100.0f, d.count);
        },
        [](const Data& d, int i) -> Result
        {
            const std::array<float, Data::MAXIMUM_COMPONENTS> values = { d.source[0][i], d.source[1][i], d.source[2][i], d.mask[0][i], d.mask[1][i] };
            Result result = { };
            std::transform(values.begin(), values.begin() + d.componentCount, result.begin(), [](float value) { return 100.0 * value; });
            return result;
        },
        [](const Data& d, int i) -> Result
        {
            Result result = { };
            std::copy_n(d.targetInterleaved.data() + i * d.componentCount, d.componentCount, result.begin());
            return result;
        }, 1.0e-5 });
    kernels.push_back({ "deinterleave", [](const Table& t, Data& d)
        {
            std::array<float*, Data::MAXIMUM_COMPONENTS> targets = { };
            std::transform(d.targetComponents.begin(), d.targetComponents.end(), targets.begin(), [](const TestTarget<float>& target) { return target.data(); });
            t.deinterleave(targets.data(), d.componentCount, d.interleaved.data(), 0.01f, d.count);
        },
        [](const Data& d, int i) -> Result
        {
            Result result = { };
            std::transform(d.interleaved.data() + i * d.componentCount, d.interleaved.data() + (i + 1) * d.componentCount, result.begin(), [](float value) { return 0.01 * value; });
            return result;
        },
        [](const Data& d, int i) -> Result
        {
            Result result = { };
            std::transform(d.targetComponents.begin(), d.targetComponents.begin() + d.componentCount, result.begin(), [i](const TestTarget<float>& target) { return target[i]; });
            return result;
        } });

    const auto toInteger = [](double value, double maximum) { return std::floor(std::clamp(value, 0.0, 1.0) * maximum + 0.5); };
    kernels.push_back({ "convertToUInt8", [](const Table& t, Data& d) { t.convertToUInt8(d.targetBytes.data(), d.source[0].data(), d.count); },
        [toInteger](const Data& d, int i) -> Result { return { toInteger(d.source[0][i], 255.0), 0.0, 0.0, 0.0 }; },
        [](const Data& d, int i) -> Result { return { double(d.targetBytes[i]), 0.0, 0.0, 0.0 }; }, 0.0 });
    kernels.push_back({ "convertToUInt16", [](const Table& t, Data& d) { t.convertToUInt16(d.targetShorts.data(), d.source[0].data(), d.count); },
        [toInteger](const Data& d, int i) -> Result { return { toInteger(d.source[0][i], 65535.0), 0.0, 0.0, 0.0 }; },
        [](const Data& d, int i) -> Result { return { double(d.targetShorts[i]), 0.0, 0.0, 0.0 }; }, 0.0 });
    kernels.push_back({ "packArgb32", [](const Table& t, Data& d) { t.packArgb32(d.targetPixels.data(), d.source[0].data(), d.source[1].data(), d.source[2].data(), d.mask[0].data(), d.count); },
        [toInteger](const Data& d, int i) -> Result { return { toInteger(d.source[0][i], 255.0), toInteger(d.source[1][i], 255.0), toInteger(d.source[2][i], 255.0), toInteger(d.mask[0][i], 255.0) }; },
        [](const Data& d, int i) -> Result
        {
            const unsigned int pixel = d.targetPixels[i];
            return { double((pixel >> 16) & 255), double((pixel >> 8) & 255), double(pixel & 255), double(pixel >> 24) };
        }, 0.0 });
    kernels.push_back({ "packRgba64", [](const Table& t, Data& d) { t.packRgba64(d.targetShorts.data(), d.source[0].data(), d.source[1].data(), d.source[2].data(), d.mask[0].data(), d.count); },
        [toInteger](const Data& d, int i) -> Result { return { toInteger(d.source[0][i], 65535.0), toInteger(d.source[1][i], 65535.0), toInteger(d.source[2][i], 65535.0), toInteger(d.mask[0][i], 65535.0) }; },
        [](const Data& d, int i) -> Result { return { double(d.targetShorts[4 * i]), double(d.targetShorts[4 * i + 1]), double(d.targetShorts[4 * i + 2]), double(d.targetShorts[4 * i + 3]) }; }, 0.0 });

    // Images
    add("reduceHalf", [](const Table& t, Data& d) { t.reduceHalf(d.target[0].data(), d.doubleRow[0].data(), d.doubleRow[1].data(), d.count); },
        [](const Data& d, int i) { return (double(d.doubleRow[0][2 * i]) + d.doubleRow[0][2 * i + 1] + d.doubleRow[1][2 * i] + d.doubleRow[1][2 * i + 1]) / 4.0; });
    kernels.push_back({ "imagePositions", [](const Table& t, Data& d) { t.imagePositions(d.targetIntegers.data(), d.target[0].data(), -3.0 + d.constant[0], 0.3, 5, Data::IMAGE_WIDTH - 1, Data::IMAGE_WIDTH - 2, d.count); },
        [](const Data& d, int i) -> Result
        {
            const double position = std::clamp(-3.0 + d.constant[0] + 0.3 * (5 + i), 0.0, Data::IMAGE_WIDTH - 1.0);
            const double index = std::min(std::floor(position), Data::IMAGE_WIDTH - 2.0);
            return { index, position - index, 0.0, 0.0 };
        },
        [](const Data& d, int i) -> Result { return { double(d.targetIntegers[i]), d.target[0][i], 0.0, 0.0 }; } });
    kernels.push_back({ "addRowOffset", [](const Table& t, Data& d) { t.addRowOffset(d.targetIntegers.data(), d.row.data(), Data::IMAGE_WIDTH, d.count); },
        [](const Data& d, int i) -> Result { return { double(d.index[i]), d.target[1][i], d.target[2][i], 0.0 }; }, getIntegers, 0.0 });
    add("gather", [](const Table& t, Data& d) { t.gather(d.target[0].data(), d.image.data(), d.index.data(), d.count); },
        [](const Data& d, int i) { return double(d.image[d.index[i]]); }, 0.0);
    add("sampleBilinear", [](const Table& t, Data& d) { t.sampleBilinear(d.target[0].data(), d.image.data(), d.index.data(), 1, Data::IMAGE_WIDTH, d.mask[0].data(), d.mask[1].data(), d.count); },
        [](const Data& d, int i)
        {
            const double x = d.mask[0][i];
            const double y = d.mask[1][i];
            const float* pixel = d.image.data() + d.index[i];
            return (1.0 - y) * ((1.0 - x) * pixel[0] + x * pixel[1]) + y * ((1.0 - x) * pixel[Data::IMAGE_WIDTH] + x * pixel[Data::IMAGE_WIDTH + 1]);
        });

    // Rows of samples. For reduceColumns, the rows of the pixels are also the numbers of the inner ones.
    add("addScaledFromUInt8", [](const Table& t, Data& d) { t.addScaledFromUInt8(d.target[0].data(), d.bytes.data(), 1.0f / 1024.0f, d.count); },
        [](const Data& d, int i) { return d.backdrop[0][i] + d.bytes[i] / 1024.0; });
    add("addScaledFromUInt16", [](const Table& t, Data& d) { t.addScaledFromUInt16(d.target[0].data(), d.shorts.data(), 1.0f / 131072.0f, d.count); },
        [](const Data& d, int i) { return d.backdrop[0][i] + d.shorts[i] / 131072.0; });
    add("addProductFromUInt8", [](const Table& t, Data& d) { t.addProductFromUInt8(d.target[0].data(), d.bytes.data(), d.mask[0].data(), 1.0f / 1024.0f, d.count); },
        [](const Data& d, int i) { return d.backdrop[0][i] + d.bytes[i] * double(d.mask[0][i]) / 1024.0; });
    add("addProductFromUInt16", [](const Table& t, Data& d) { t.addProductFromUInt16(d.target[0].data(), d.shorts.data(), d.mask[0].data(), 1.0f / 131072.0f, d.count); },
        [](const Data& d, int i) { return d.backdrop[0][i] + d.shorts[i] * double(d.mask[0][i]) / 131072.0; });
    kernels.push_back({ "swapBytes", [](const Table& t, Data& d) { t.swapBytes(d.targetShorts.data(), d.shorts.data(), d.count); },
        [](const Data& d, int i) -> Result { return { d.shorts[i] % 256 * 256.0 + d.shorts[i] / 256, 0.0, 0.0, 0.0 }; },
        [](const Data& d, int i) -> Result { return { double(d.targetShorts[i]), 0.0, 0.0, 0.0 }; }, 0.0 });
    add("gatherFromUInt8", [](const Table& t, Data& d) { t.gatherFromUInt8(d.target[0].data(), d.bytes.data(), d.pixel.data(), 1.0f / 255.0f, d.count); },
        [](const Data& d, int i) { return d.bytes[d.pixel[i]] / 255.0; });
    add("gatherFromUInt16", [](const Table& t, Data& d) { t.gatherFromUInt16(d.target[0].data(), d.shorts.data(), d.pixel.data(), 1.0f / 65535.0f, d.count); },
        [](const Data& d, int i) { return d.shorts[d.pixel[i]] / 65535.0; });
    add("reduceColumns", [](const Table& t, Data& d)
        {
            t.reduceColumns(d.target[0].data(), d.image.data(), Data::STRIDE, d.index.data(), d.row.data(), d.mask[0].data(), d.mask[1].data(), d.mask[2].data(), d.mask[3].data(), d.count);
        },
        [](const Data& d, int i)
        {
            const auto getPixel = [&d, i](int j) { return double(d.image[d.index[i] + j * Data::STRIDE]); };
            const int innerCount = d.row[i];
            double sum = 0.0;
            for (int j = 1; j <= innerCount; ++j)
            {
                sum += getPixel(j);
            }
            return d.mask[0][i] * getPixel(0) + d.mask[1][i] * sum + d.mask[2][i] * getPixel(innerCount + 1) + d.mask[3][i] * getPixel(innerCount + 2);
        });
    kernels.push_back({ "reducePixels", [](const Table& t, Data& d)
        {
            // Three or four components, the pixels begin in the first row of the image
            std::array<float*, Data::MAXIMUM_COMPONENTS> targets = { };
            std::transform(d.targetComponents.begin(), d.targetComponents.end(), targets.begin(), [](const TestTarget<float>& target) { return target.data(); });
            t.reducePixels(targets.data(), 3 + d.componentCount % 2, d.image.data(), d.column.data(), d.row.data(), d.mask[0].data(), d.mask[1].data(), d.mask[2].data(), d.mask[3].data(), d.count);
        },
        [](const Data& d, int i) -> Result
        {
            Result result = { };
            const int stride = 3 + d.componentCount % 2;
            for (int k = 0; k < stride; ++k)
            {
                const auto getPixel = [&d, i, k, stride](int j) { return double(d.image[d.column[i] + k + j * stride]); };
                double sum = 0.0;
                for (int j = 1; j <= d.row[i]; ++j)
                {
                    sum += getPixel(j);
                }
                result[size_t(k)] = d.mask[0][i] * getPixel(0) + d.mask[1][i] * sum + d.mask[2][i] * getPixel(d.row[i] + 1) + d.mask[3][i] * getPixel(d.row[i] + 2);
            }
            return result;
        },
        [](const Data& d, int i) -> Result
        {
            Result result = { };
            std::transform(d.targetComponents.begin(), d.targetComponents.begin() + 3 + d.componentCount % 2, result.begin(), [i](const TestTarget<float>& target) { return target[i]; });
            return result;
        } });
    add("mixColumns", [](const Table& t, Data& d) { t.mixColumns(d.target[0].data(), d.image.data(), Data::STRIDE, d.index.data(), d.mask[0].data(), d.mask[1].data(), d.mask[2].data(), d.count); },
        [](const Data& d, int i)
        {
            const float* pixel = d.image.data() + d.index[i];
            return double(d.mask[0][i]) * pixel[0] + double(d.mask[1][i]) * pixel[Data::STRIDE] + double(d.mask[2][i]) * pixel[2 * Data::STRIDE];
        });

    // Colors
    static constexpr float COEFFICIENTS[] = { 0.5f, -1.25f, 2.0f, 0.75f, -0.25f, 0.125f };
    add("combine3", [](const Table& t, Data& d) { t.combine3(d.target[0].data(), d.source[0].data(), d.source[1].data(), d.source[2].data(), COEFFICIENTS, d.count); },
        [](const Data& d, int i) { return 0.5 * d.source[0][i] - 1.25 * d.source[1][i] + 2.0 * d.source[2][i] + 0.75; });
    add("combine4", [](const Table& t, Data& d) { t.combine4(d.target[0].data(), d.source[0].data(), d.source[1].data(), d.source[2].data(), d.mask[0].data(), COEFFICIENTS, d.count); },
        [](const Data& d, int i) { return 0.5 * d.source[0][i] - 1.25 * d.source[1][i] + 2.0 * d.source[2][i] + 0.75 * d.mask[0][i] - 0.25; });
    add("combine", [](const Table& t, Data& d)
        {
            const float* const sources[] = { d.source[0].data(), d.source[1].data(), d.source[2].data(), d.mask[0].data(), d.mask[1].data() };
            t.combine(d.target[0].data(), sources, 5, COEFFICIENTS, d.count);
        },
        [](const Data& d, int i) { return 0.5 * d.source[0][i] - 1.25 * d.source[1][i] + 2.0 * d.source[2][i] + 0.75 * d.mask[0][i] - 0.25 * d.mask[1][i] + 0.125; });
    add("interpolate", [](const Table& t, Data& d)
        {
            // The last position is the value before the last one
            TestRow<float> positions(d.source[0].size());
            for (size_t i = 0; i < positions.size(); ++i)
            {
                positions[i] = d.source[0][i] * float(Data::TABLE_SIZE - 2);
            }
            t.interpolate(d.target[0].data(), d.table.data(), positions.data(), d.count);
        },
        [](const Data& d, int i)
        {
            const double position = double(d.source[0][i]) * (Data::TABLE_SIZE - 2);
            const int index = int(position);
            const double fraction = position - index;
            return (1.0 - fraction) * d.table[index] + fraction * d.table[index + 1];
        });

    // Sum: multiples of 1 / 64 are added exactly
    kernels.push_back({ "sum", [](const Table& t, Data& d) { d.sum = t.sum(d.source[0].data(), d.count); },
        [](const Data& d, int) -> Result
        {
            double sum = 0.0;
            for (int i = 0; i < d.count; ++i)
            {
                sum += d.source[0][i];
            }
            return { sum, 0.0, 0.0, 0.0 };
        },
        [](const Data& d, int) -> Result { return { d.sum, 0.0, 0.0, 0.0 }; }, 0.0 });

    return kernels;
}

void GraphicsKernelTest::printDigests()
{
    const std::vector<TestKernel> kernels = createKernels();
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        const PDFGraphicsKernelTable* table = PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set));
        for (size_t i = 0; table && i < kernels.size(); ++i)
        {
            QCryptographicHash hash(QCryptographicHash::Sha1);
            for (const TestValues values : { TestValues::Steps, TestValues::Limits, TestValues::Close })
            {
                for (unsigned int seed = 0; seed < 50; ++seed)
                {
                    TestData data(256, values, seed);
                    kernels[i].run(*table, data);
                    hash.addData(data.getDigest());
                }
            }
            std::printf("%s %s %s\n", PDFGraphicsKernel::getName(table->set), kernels[i].name.c_str(), hash.result().toHex().constData());
        }
    }
}

void GraphicsKernelTest::addSets()
{
    QTest::addColumn<int>("set");
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        if (PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set)))
        {
            QTest::newRow(PDFGraphicsKernel::getName(PDFGraphicsKernelSet(set))) << set;
        }
    }
}

const PDFGraphicsKernelTable* GraphicsKernelTest::getTestedTable()
{
    QFETCH(int, set);
    return PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set));
}

void GraphicsKernelTest::everyFunctionIsTested()
{
    // The table has the set and then only pointers of functions
    const size_t functionCount = (sizeof(PDFGraphicsKernelTable) - offsetof(PDFGraphicsKernelTable, fill)) / sizeof(void (*)());
    QCOMPARE(createKernels().size(), functionCount);
}

void GraphicsKernelTest::sameBits_data()
{
    addSets();
}

void GraphicsKernelTest::sameBits()
{
    const PDFGraphicsKernelTable* table = getTestedTable();
    const PDFGraphicsKernelTable* scalar = PDFGraphicsKernel::getTable(PDFGraphicsKernelSet::Scalar);
    QVERIFY(scalar);
    QCOMPARE(int(scalar->set), int(PDFGraphicsKernelSet::Scalar));

    // The kernels with more steps divide a row into blocks of 64 pixels
    static constexpr int COUNTS[] = { 0, 16, 48, 64, 80, 128, 256 };
    const std::vector<TestKernel> kernels = createKernels();
    for (const TestValues values : { TestValues::Steps, TestValues::Limits, TestValues::Close })
    {
        for (const int count : COUNTS)
        {
            for (unsigned int seed = 0; seed < 25; ++seed)
            {
                TestData actual(count, values, seed);
                TestData expected(count, values, seed);
                const TestData untouched(count, values, seed);
                for (const TestKernel& kernel : kernels)
                {
                    actual.resetTargets();
                    expected.resetTargets();
                    kernel.run(*table, actual);
                    kernel.run(*scalar, expected);

                    const bool isSame = actual.getDigest() == expected.getDigest();
                    const bool isBorderIntact = actual.isBorderIntact();
                    const auto isSameRow = [count](const TestRow<float>& first, const TestRow<float>& second) { return std::memcmp(first.data(), second.data(), size_t(count) * sizeof(float)) == 0; };
                    const bool isInputIntact = std::equal(actual.source.begin(), actual.source.end(), untouched.source.begin(), isSameRow) && std::equal(actual.backdrop.begin(), actual.backdrop.end(), untouched.backdrop.begin(), isSameRow) &&
                                               std::equal(actual.mask.begin(), actual.mask.end(), untouched.mask.begin(), isSameRow) && isSameRow(actual.alpha, untouched.alpha);
                    const QByteArray place = QByteArray::fromStdString(kernel.name) + ", count " + QByteArray::number(count) + ", seed " + QByteArray::number(seed);
                    QVERIFY2(isSame, (place + ": other bits than the scalar set").constData());
                    QVERIFY2(isBorderIntact, (place + ": memory outside of the row was written").constData());
                    QVERIFY2(isInputIntact, (place + ": an input was written").constData());
                }
            }
        }
    }
}

QString GraphicsKernelTest::compareValues(const std::vector<TestKernel>& kernels, const PDFGraphicsKernelTable& table, int count, TestValues values, unsigned int seed)
{
    const TestData inputs(count, values, seed);
    TestData data(count, values, seed);
    for (const TestKernel& kernel : kernels)
    {
        data.resetTargets();
        kernel.run(table, data);
        for (int i = 0; i < count; ++i)
        {
            const TestKernel::Result expected = kernel.getExpected(inputs, i);
            const TestKernel::Result actual = kernel.getActual(data, i);
            for (size_t j = 0; j < expected.size(); ++j)
            {
                if (!(std::abs(expected[j] - actual[j]) <= kernel.tolerance))
                {
                    return QString("%1, seed %2, pixel %3, value %4: expected %5, got %6").arg(QString::fromStdString(kernel.name)).arg(seed).arg(i).arg(j).arg(expected[j], 0, 'g', 10).arg(actual[j], 0, 'g', 10);
                }
            }
        }
    }

    return QString();
}

void GraphicsKernelTest::values_data()
{
    addSets();
}

void GraphicsKernelTest::values()
{
    const PDFGraphicsKernelTable* table = getTestedTable();
    const std::vector<TestKernel> kernels = createKernels();
    for (unsigned int seed = 0; seed < 125; ++seed)
    {
        const QString limits = compareValues(kernels, *table, 128, TestValues::Limits, seed);
        QVERIFY2(limits.isEmpty(), qPrintable(limits));
        const QString steps = compareValues(kernels, *table, 128, TestValues::Steps, seed);
        QVERIFY2(steps.isEmpty(), qPrintable(steps));
    }

    // All pixels of the rows that are not a multiple of the blocks of 64 pixels: the scalar set would have the same error
    for (const int count : { 16, 48, 64, 80 })
    {
        for (unsigned int seed = 0; seed < 10; ++seed)
        {
            const QString steps = compareValues(kernels, *table, count, TestValues::Steps, seed);
            QVERIFY2(steps.isEmpty(), qPrintable("count " + QString::number(count) + ", " + steps));
        }
    }
}

void GraphicsKernelTest::closeValuesAreFinite_data()
{
    addSets();
}

void GraphicsKernelTest::closeValuesAreFinite()
{
    // Values around the limits of the formulas and of the guarded divisors: the result is a color, whatever it is
    const PDFGraphicsKernelTable* table = getTestedTable();
    const std::vector<TestKernel> kernels = createKernels();
    for (unsigned int seed = 0; seed < 100; ++seed)
    {
        TestData data(256, TestValues::Close, seed);
        for (const TestKernel& kernel : kernels)
        {
            const bool isColor = kernel.name.starts_with("blend") || kernel.name == "unpremultiply";
            data.resetTargets();
            kernel.run(*table, data);
            for (int i = 0; i < data.count; ++i)
            {
                for (const double value : kernel.getActual(data, i))
                {
                    const bool isRight = std::isfinite(value) && (!isColor || (value >= -1.0e-6 && value <= 1.0 + 1.0e-6));
                    if (!isRight)
                    {
                        QFAIL(qPrintable(QString("%1, seed %2, pixel %3: %4").arg(QString::fromStdString(kernel.name)).arg(seed).arg(i).arg(value, 0, 'g', 10)));
                    }
                }
            }
        }
    }
}

void GraphicsKernelTest::coverageZero_data()
{
    addSets();
}

void GraphicsKernelTest::coverageZero()
{
    // A span is extended to whole 16 pixels by the coverage 0, so these pixels must keep their bits
    const PDFGraphicsKernelTable* table = getTestedTable();
    for (unsigned int seed = 0; seed < 25; ++seed)
    {
        const TestData original(256, TestValues::Close, seed);
        TestData data(256, TestValues::Close, seed);
        const TestRow<float> zero(256);
        const TestRow<float> other(256);
        table->fill(other.data(), 0.7f, 256);
        float* group = data.target[0].data();

        table->accumulate(group, zero.data(), zero.data(), data.source[0].data(), 256);
        table->accumulateConstant(group, zero.data(), zero.data(), 1.0f, 256);
        table->uniteWith(group, zero.data(), 256);

        // An element with the shape and the alpha 0, painted by a fill and a stroke at once
        const TestRow<float> weight(256);
        const TestRow<float> alpha(256);
        const TestRow<float> color(256);
        table->fillStrokeAlpha(weight.data(), alpha.data(), zero.data(), zero.data(), zero.data(), 256);
        table->mix(color.data(), weight.data(), other.data(), zero.data(), other.data(), 256);
        table->accumulatePremultiplied(group, alpha.data(), color.data(), 256);

        QCOMPARE(std::memcmp(group, original.backdrop[0].data(), 256 * sizeof(float)), 0);
    }
}

void GraphicsKernelTest::fullBackdrop_data()
{
    addSets();
}

void GraphicsKernelTest::fullBackdrop()
{
    // White under ColorBurn stays white and the full ink of a tint is the same case; 0 under ColorDodge and no ink stay as
    // they are. The backdrop is made by nested non-isolated groups, so its color times alpha and its alpha are rounded by
    // different ways. The source is the worst one: it divides by 0.
    const PDFGraphicsKernelTable* table = getTestedTable();
    static constexpr int COUNT = 256;
    static constexpr int BURN = int(PDFGraphicsKernelBlendMode::ColorBurn);
    static constexpr int DODGE = int(PDFGraphicsKernelBlendMode::ColorDodge);
    std::mt19937 generator(1);

    const TestRow<float> white(COUNT);
    table->fill(white.data(), 1.0f, COUNT);
    for (int repetition = 0; repetition < 200; ++repetition)
    {
        // The alphas of the backdrop united in the order of the header and in the other one, and a color converted between
        // color spaces, which is a few units of the last place under or over its alpha
        for (const int kind : { 0, 1, 2 })
        {
            const TestRow<float> backdrop(COUNT);       // P0 of a level, then Pb over it
            const TestRow<float> backdropAlpha(COUNT);
            const int depth = 1 + repetition % 4;
            for (int level = 0; level < depth; ++level)
            {
                const TestRow<float> group(COUNT);
                const TestRow<float> groupAlpha(COUNT);
                for (int element = 0; element <= repetition % 7; ++element)
                {
                    // A white element: the color and the alpha of the group by the kernels for them
                    const TestRow<float> alpha(COUNT);
                    for (int i = 0; i < COUNT; ++i)
                    {
                        alpha[i] = float(generator() >> 8) / 16777216.0f;
                    }
                    table->accumulate(group.data(), alpha.data(), alpha.data(), white.data(), COUNT);
                    table->accumulatePremultiplied(groupAlpha.data(), alpha.data(), alpha.data(), COUNT);
                }

                const TestRow<float> nextBackdrop(COUNT);
                const TestRow<float> nextAlpha(COUNT);
                table->over(nextBackdrop.data(), group.data(), groupAlpha.data(), backdrop.data(), COUNT);
                const float* first = kind == 0 ? backdropAlpha.data() : groupAlpha.data();
                const float* second = kind == 0 ? groupAlpha.data() : backdropAlpha.data();
                table->unite(nextAlpha.data(), first, second, COUNT);
                std::copy_n(nextBackdrop.data(), COUNT, backdrop.data());
                std::copy_n(nextAlpha.data(), COUNT, backdropAlpha.data());
            }

            for (int i = 0; kind == 2 && i < COUNT; ++i)
            {
                backdrop[i] = backdropAlpha[i] * (1.0f + float(int(generator() % 33) - 16) / 8388608.0f);
            }

            // ColorBurn in additive values (cb = 1, cs = 0) and ColorDodge in tints (tb = 1, ts = 0): B is 1, S = ab.
            // The two other functions (cb = 1, ts = 1) take the complement, B is 0 and S = 0.
            const TestTarget<float> result(COUNT);
            for (const bool isConstant : { false, true })
            {
                const TestRow<float> zero(COUNT);
                const auto blend = [&](PDFGraphicsKernelPlane plane, int mode)
                {
                    if (isConstant)
                    {
                        table->blendConstant[int(plane)][mode](result.data(), backdrop.data(), backdropAlpha.data(), 0.0f, COUNT);
                    }
                    else
                    {
                        table->blend[int(plane)][mode](result.data(), backdrop.data(), backdropAlpha.data(), zero.data(), COUNT);
                    }
                };
                for (const auto& [plane, mode] : { std::make_pair(PDFGraphicsKernelPlane::Additive, BURN), std::make_pair(PDFGraphicsKernelPlane::Tint, DODGE) })
                {
                    blend(plane, mode);
                    for (int i = 0; i < COUNT; ++i)
                    {
                        QVERIFY(result[i] == backdropAlpha[i]);
                    }
                }
            }

            // A backdrop, which is 0 up to the rounding: the difference of the two planes above. ColorDodge with the
            // source 1 keeps it 0.
            const TestRow<float> rounding(COUNT);
            table->subtract(rounding.data(), backdropAlpha.data(), backdrop.data(), COUNT);
            table->blendConstant[int(PDFGraphicsKernelPlane::Additive)][DODGE](result.data(), rounding.data(), backdropAlpha.data(), 1.0f, COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                QVERIFY(result[i] == 1.0f - backdropAlpha[i]);
            }
            table->blendConstant[int(PDFGraphicsKernelPlane::Tint)][BURN](result.data(), rounding.data(), backdropAlpha.data(), 1.0f, COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                QVERIFY(result[i] == 1.0f - backdropAlpha[i]);
            }
        }
    }
}

void GraphicsKernelTest::grayStaysGray_data()
{
    addSets();
}

void GraphicsKernelTest::grayStaysGray()
{
    // The three components of a gray are rounded by different ways: a conversion by a matrix, whose rows have the sum 1, and
    // groups painted over a backdrop with random alphas. SetSat of a gray is black (11.3.5.3), so its hue does not appear:
    // Saturation over a gray returns the gray, Hue of a gray gives the luminosity of the backdrop.
    const PDFGraphicsKernelTable* table = getTestedTable();
    static constexpr int COUNT = 256;
    static constexpr int HUE = int(PDFGraphicsKernelNonseparableBlendMode::Hue);
    static constexpr int SATURATION = int(PDFGraphicsKernelNonseparableBlendMode::Saturation);
    static constexpr float MATRIX[3][4] = { { 0.41f, 0.36f, 0.23f, 0.0f }, { 0.21f, 0.72f, 0.07f, 0.0f }, { 0.02f, 0.12f, 0.86f, 0.0f } };
    std::mt19937 generator(3);
    const auto fillRandom = [&](const TestRow<float>& row, float minimum)
    {
        for (int i = 0; i < COUNT; ++i)
        {
            row[i] = minimum + (1.0f - minimum) * float(generator() >> 8) / 16777216.0f;
        }
    };

    for (int repetition = 0; repetition < 100; ++repetition)
    {
        const TestRow<float> gray(COUNT);
        const TestRow<float> alpha(COUNT);
        const TestRow<float> initialAlpha(COUNT);
        const TestRow<float> backdropAlpha(COUNT);
        fillRandom(gray, 0.0f);
        fillRandom(alpha, 0.1f);
        fillRandom(initialAlpha, 0.1f);
        table->unite(backdropAlpha.data(), alpha.data(), initialAlpha.data(), COUNT);

        std::array<TestRow<float>, 3> color = { TestRow<float>(COUNT), TestRow<float>(COUNT), TestRow<float>(COUNT) };
        std::array<TestRow<float>, 3> backdrop = { TestRow<float>(COUNT), TestRow<float>(COUNT), TestRow<float>(COUNT) };
        for (int j = 0; j < 3; ++j)
        {
            const TestRow<float> group(COUNT);
            const TestRow<float> initialBackdrop(COUNT);
            table->combine3(color[j].data(), gray.data(), gray.data(), gray.data(), MATRIX[j], COUNT);
            table->accumulate(group.data(), alpha.data(), alpha.data(), color[j].data(), COUNT);
            table->multiply(initialBackdrop.data(), initialAlpha.data(), color[j].data(), COUNT);
            table->over(backdrop[j].data(), group.data(), alpha.data(), initialBackdrop.data(), COUNT);
        }

        std::array<TestTarget<float>, 3> result = { TestTarget<float>(COUNT), TestTarget<float>(COUNT), TestTarget<float>(COUNT) };
        const auto isExpected = [&](int i, double r, double g, double b)
        {
            return std::abs(result[0][i] - r) < 1.0e-5 && std::abs(result[1][i] - g) < 1.0e-5 && std::abs(result[2][i] - b) < 1.0e-5;
        };

        // A saturated source over the gray
        table->blendNonseparableConstant[SATURATION](result[0].data(), result[1].data(), result[2].data(), backdrop[0].data(), backdrop[1].data(), backdrop[2].data(), backdropAlpha.data(), 1.0f, 0.0f, 0.0f, COUNT);
        for (int i = 0; i < COUNT; ++i)
        {
            const double ab = backdropAlpha[i];
            QVERIFY(isExpected(i, (1.0 - ab) + ab * gray[i], ab * gray[i], ab * gray[i]));
        }

        // The gray as the source over an opaque red
        const TestRow<float> one(COUNT);
        const TestRow<float> zero(COUNT);
        table->fill(one.data(), 1.0f, COUNT);
        table->blendNonseparable[HUE](result[0].data(), result[1].data(), result[2].data(), one.data(), zero.data(), zero.data(), one.data(), color[0].data(), color[1].data(), color[2].data(), COUNT);
        for (int i = 0; i < COUNT; ++i)
        {
            QVERIFY(isExpected(i, 0.3, 0.3, 0.3));
        }
    }

    // A weakly saturated color is not a gray: two steps of 16 bits, one step of 8 bits. Hue takes its hue exactly.
    for (const float saturation : { 2.0f / 65536.0f, 1.0f / 255.0f })
    {
        const TestRow<float> one(16);
        const TestRow<float> zero(16);
        std::array<TestTarget<float>, 3> result = { TestTarget<float>(16), TestTarget<float>(16), TestTarget<float>(16) };
        table->fill(one.data(), 1.0f, 16);
        table->blendNonseparableConstant[HUE](result[0].data(), result[1].data(), result[2].data(), one.data(), zero.data(), zero.data(), one.data(), 0.5f, 0.5f + saturation, 0.5f, 16);
        const TestSpecification::Color expected = TestSpecification::blend(PDFGraphicsKernelNonseparableBlendMode::Hue, { 1.0, 0.0, 0.0 }, { 0.5, 0.5 + saturation, 0.5 });
        for (int j = 0; j < 3; ++j)
        {
            QVERIFY2(std::abs(result[j][15] - expected[j]) < 1.0e-4, qPrintable(QString::number(result[j][15])));
        }
    }
}

void GraphicsKernelTest::smallDivisors_data()
{
    addSets();
}

void GraphicsKernelTest::smallDivisors()
{
    const PDFGraphicsKernelTable* table = getTestedTable();
    const TestRow<float> alpha(16);
    const TestRow<float> backdrop(16);
    const TestTarget<float> result(16);

    // Exact values of 11.3.5.2 for a small source and a backdrop one step of 16 bits from white (ColorBurn) or black
    // (ColorDodge): B = 1 - (1 - cb) / cs and B = cb / (1 - cs)
    table->fill(alpha.data(), 1.0f, 16);
    const float step = 1.0f / 65536.0f;
    for (const float divisor : { 2.0f * step, 4.0f * step, 0.001953125f })
    {
        const double expected = double(step) / divisor;
        table->fill(backdrop.data(), 1.0f - step, 16);
        table->blendConstant[int(PDFGraphicsKernelPlane::Additive)][int(PDFGraphicsKernelBlendMode::ColorBurn)](result.data(), backdrop.data(), alpha.data(), divisor, 16);
        QVERIFY2(std::abs(result[15] - (1.0 - expected)) < 1.0e-6, qPrintable(QString::number(result[15])));
        table->fill(backdrop.data(), step, 16);
        table->blendConstant[int(PDFGraphicsKernelPlane::Additive)][int(PDFGraphicsKernelBlendMode::ColorDodge)](result.data(), backdrop.data(), alpha.data(), 1.0f - divisor, 16);
        QVERIFY2(std::abs(result[15] - expected) < 1.0e-6, qPrintable(QString::number(result[15])));
    }

    // The color of a group with a small alpha: exact from the alpha 0.000001, under it source / 0.000001
    for (const float value : { 1.0e-5f, 2.0e-6f })
    {
        table->fill(alpha.data(), value, 16);
        table->fill(backdrop.data(), 0.5f * value, 16);
        table->unpremultiply(result.data(), backdrop.data(), alpha.data(), 16);
        QVERIFY2(std::abs(result[15] - 0.5) < 1.0e-6, qPrintable(QString::number(result[15])));
    }
    table->fill(alpha.data(), 1.0e-9f, 16);
    table->unpremultiply(result.data(), alpha.data(), alpha.data(), 16);
    QVERIFY2(std::abs(result[15] - 0.001) < 1.0e-9, qPrintable(QString::number(result[15])));

    // A color over its alpha by rounding is limited to 1
    table->fill(alpha.data(), 0.5f, 16);
    table->fill(backdrop.data(), 0.50000006f, 16);
    table->unpremultiply(result.data(), backdrop.data(), alpha.data(), 16);
    QVERIFY(result[15] == 1.0f);
    table->fill(backdrop.data(), -0.1f, 16);
    table->unpremultiply(result.data(), backdrop.data(), alpha.data(), 16);
    QVERIFY(result[15] == 0.0f);
}

void GraphicsKernelTest::unions_data()
{
    addSets();
}

void GraphicsKernelTest::unions()
{
    // The rounding promised by the header: the alphas are computed by the same operations as the colors times alpha, so a
    // plane of the color 1 has the bits of its alpha
    const PDFGraphicsKernelTable* table = getTestedTable();
    std::mt19937 generator(7);
    const TestRow<float> a(256);
    const TestRow<float> a0(256);
    for (int repetition = 0; repetition < 50; ++repetition)
    {
        for (int i = 0; i < 256; ++i)
        {
            a[i] = float(generator() >> 8) / 16777216.0f;
            a0[i] = float(generator() >> 8) / 16777216.0f;
        }

        const TestRow<float> expected(256);
        const TestRow<float> actual(256);
        table->over(expected.data(), a.data(), a.data(), a0.data(), 256);
        table->unite(actual.data(), a0.data(), a.data(), 256);
        QCOMPARE(std::memcmp(actual.data(), expected.data(), 256 * sizeof(float)), 0);

        std::copy_n(a0.data(), 256, expected.data());
        std::copy_n(a0.data(), 256, actual.data());
        table->accumulatePremultiplied(expected.data(), a.data(), a.data(), 256);
        table->uniteWith(actual.data(), a.data(), 256);
        QCOMPARE(std::memcmp(actual.data(), expected.data(), 256 * sizeof(float)), 0);
    }
}

void GraphicsKernelTest::nonseparableBlendExample_data()
{
    addSets();
}

void GraphicsKernelTest::nonseparableBlendExample()
{
    // An opaque backdrop, both kinds of planes; CMYK: C, M, Y are tints and K comes from the backdrop for Hue, Saturation
    // and Color, from the source for Luminosity (11.3.5.3)
    const PDFGraphicsKernelTable* table = getTestedTable();
    using Color = TestSpecification::Color;
    static const std::pair<Color, Color> COLORS[] =
    {
        { { 0.9, 0.3, 0.6 }, { 0.2, 0.8, 0.6 } },   // Three different components in another order
        { { 0.1, 0.1, 0.9 }, { 0.9, 0.9, 0.1 } },   // Two equal components
        { { 0.4, 0.4, 0.4 }, { 1.0, 0.0, 0.0 } },   // Gray backdrop: Saturation returns it
        { { 1.0, 0.0, 0.5 }, { 0.7, 0.7, 0.7 } },   // Gray source: Hue gives a gray
        { { 0.95, 0.9, 1.0 }, { 0.0, 0.0, 1.0 } },  // ClipColor over 1
        { { 0.05, 0.1, 0.0 }, { 1.0, 1.0, 0.0 } },  // ClipColor under 0
    };

    for (const auto& [backdrop, source] : COLORS)
    {
        for (int mode = 0; mode < int(PDFGraphicsKernelNonseparableBlendMode::Count); ++mode)
        {
            const Color expected = TestSpecification::blend(PDFGraphicsKernelNonseparableBlendMode(mode), backdrop, source);
            for (const bool isTint : { false, true })
            {
                std::array<TestRow<float>, 3> pb = { TestRow<float>(16), TestRow<float>(16), TestRow<float>(16) };
                std::array<TestRow<float>, 3> cs = { TestRow<float>(16), TestRow<float>(16), TestRow<float>(16) };
                std::array<TestTarget<float>, 6> s = { TestTarget<float>(16), TestTarget<float>(16), TestTarget<float>(16), TestTarget<float>(16), TestTarget<float>(16), TestTarget<float>(16) };
                const TestRow<float> alpha(16);
                table->fill(alpha.data(), 1.0f, 16);
                std::array<float, 3> constant = { };
                for (int j = 0; j < 3; ++j)
                {
                    constant[j] = float(TestSpecification::complementIf(isTint, source[j]));
                    table->fill(pb[j].data(), float(TestSpecification::complementIf(isTint, backdrop[j])), 16);
                    table->fill(cs[j].data(), constant[j], 16);
                }
                table->blendNonseparable[mode](s[0].data(), s[1].data(), s[2].data(), pb[0].data(), pb[1].data(), pb[2].data(), alpha.data(), cs[0].data(), cs[1].data(), cs[2].data(), 16);
                table->blendNonseparableConstant[mode](s[3].data(), s[4].data(), s[5].data(), pb[0].data(), pb[1].data(), pb[2].data(), alpha.data(), constant[0], constant[1], constant[2], 16);
                for (int j = 0; j < 6; ++j)
                {
                    const double value = TestSpecification::complementIf(isTint, s[j][15]);
                    QVERIFY2(std::abs(value - expected[j % 3]) < 1.0e-6, qPrintable(QString("mode %1, component %2: expected %3, got %4").arg(mode).arg(j).arg(expected[j % 3]).arg(value)));
                }
            }
        }
    }

    // One of the examples computed by hand: Hue of (0.2, 0.8, 0.6) over (0.9, 0.3, 0.6). The saturation of the backdrop is
    // 0.6, as of the source, so SetSat gives (0, 0.6, 0.4) with the luminosity 0.398. The one of the backdrop is 0.513,
    // each component is increased by 0.115.
    const Color hue = TestSpecification::blend(PDFGraphicsKernelNonseparableBlendMode::Hue, COLORS[0].first, COLORS[0].second);
    QVERIFY(std::abs(hue[0] - 0.115) < 1.0e-12 && std::abs(hue[1] - 0.715) < 1.0e-12 && std::abs(hue[2] - 0.515) < 1.0e-12);
}

void GraphicsKernelTest::recipes_data()
{
    addSets();
}

void GraphicsKernelTest::recipes()
{
    // The combinations of kernels described in pdfgraphicskernel.h against the formulas of chapters 3 and 4 of
    // roadmap/transparency-renderer-speed.md, element by element in double
    const PDFGraphicsKernelTable* table = getTestedTable();
    static constexpr int COUNT = 256;
    const auto isClose = [](double actual, double expected) { return std::abs(actual - expected) <= 5.0e-6; };

    for (unsigned int seed = 0; seed < 25; ++seed)
    {
        const TestData d(COUNT, TestValues::Steps, seed);
        const TestRow<float> first(COUNT);
        const TestRow<float> second(COUNT);
        const TestRow<float> third(COUNT);
        const TestRow<float> fourth(COUNT);

        // A path filled (shape f1, opacity q1, color S1) and stroked (f2, q2, S2) at once: a knockout group, in which the
        // stroke replaces the fill by its shape, painted with Normal
        {
            const TestRow<float>& f1 = d.mask[0];
            const TestRow<float>& q1 = d.mask[1];
            const TestRow<float>& f2 = d.mask[2];
            const TestRow<float>& q2 = d.mask[3];
            TestData result(COUNT, TestValues::Steps, seed);
            table->multiply(first.data(), f1.data(), q1.data(), COUNT);
            table->multiply(second.data(), f2.data(), q2.data(), COUNT);
            table->fillStrokeAlpha(third.data(), fourth.data(), first.data(), f2.data(), second.data(), COUNT);
            table->mix(first.data(), third.data(), d.source[0].data(), second.data(), d.source[1].data(), COUNT);
            table->accumulatePremultiplied(result.target[0].data(), fourth.data(), first.data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                double group = 0.0;
                double alpha = 0.0;
                group = (1.0 - f1[i]) * group + double(f1[i]) * q1[i] * d.source[0][i];
                alpha = (1.0 - f1[i]) * alpha + double(f1[i]) * q1[i];
                group = (1.0 - f2[i]) * group + double(f2[i]) * q2[i] * d.source[1][i];
                alpha = (1.0 - f2[i]) * alpha + double(f2[i]) * q2[i];
                QVERIFY(isClose(fourth[i], alpha));
                QVERIFY(isClose(result.target[0][i], (1.0 - alpha) * d.backdrop[0][i] + group));
            }
        }

        // An ink not painted by an overprinted object with the mode Multiply: an implicit non-isolated group, in which the
        // blend function returns the backdrop for the additive source 1 (11.7.4.3), painted with Multiply
        for (const PDFGraphicsKernelPlane plane : { PDFGraphicsKernelPlane::Additive, PDFGraphicsKernelPlane::Tint })
        {
            const bool isTint = plane == PDFGraphicsKernelPlane::Tint;
            const TestRow<float>* source = &d.backdrop[1];
            if (!isTint)
            {
                table->overConstant(first.data(), d.backdrop[1].data(), d.alpha.data(), 1.0f, COUNT);
                source = &first;
            }
            const TestTarget<float> result(COUNT);
            table->blend[int(plane)][int(PDFGraphicsKernelBlendMode::Multiply)](result.data(), d.backdrop[1].data(), d.alpha.data(), source->data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                const double ab = d.alpha[i];
                const double cb = ab > 0.0 ? d.backdrop[1][i] / ab : 0.0;
                const double color = (1.0 - ab) * (isTint ? 0.0 : 1.0) + ab * cb;
                QVERIFY(isClose(result[i], TestSpecification::getSourceColor(plane, PDFGraphicsKernelBlendMode::Multiply, d.backdrop[1][i], ab, color)));
            }
        }

        // K of CMYK for the mode Hue: the blend function returns the backdrop
        {
            const TestTarget<float> result(COUNT);
            table->over(result.data(), d.backdrop[1].data(), d.alpha.data(), d.source[0].data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                const double ab = d.alpha[i];
                const double cb = ab > 0.0 ? d.backdrop[1][i] / ab : 0.0;
                QVERIFY(isClose(result[i], (1.0 - ab) * d.source[0][i] + ab * cb));
            }
        }

        // A group (color times alpha is backdrop[1], its alpha d.alpha) painted by Normal with the mask mask[0], against an
        // element of its color
        {
            TestData result(COUNT, TestValues::Steps, seed);
            table->multiply(first.data(), d.alpha.data(), d.mask[0].data(), COUNT);
            table->accumulate(result.target[0].data(), first.data(), d.mask[0].data(), d.backdrop[1].data(), COUNT);
            table->unpremultiply(second.data(), d.backdrop[1].data(), d.alpha.data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                const double as = double(d.alpha[i]) * d.mask[0][i];
                QVERIFY(isClose(result.target[0][i], (1.0 - as) * d.backdrop[0][i] + as * second[i]));
            }
        }

        // An image with /Matte m (11.6.5.3): the samples are c' = m + alpha * (c - m), the result is c times alpha again and c
        {
            const float matte = d.constant[0];
            const TestRow<float> alphaRow(COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                alphaRow[i] = std::max(d.mask[0][i], 1.0f / 64.0f);
                first[i] = float(matte + double(alphaRow[i]) * (double(d.source[0][i]) - matte));
            }
            table->overConstant(second.data(), first.data(), alphaRow.data(), -matte, COUNT);
            table->unpremultiply(third.data(), second.data(), alphaRow.data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                QVERIFY(isClose(second[i], double(alphaRow[i]) * d.source[0][i]));
                QVERIFY(std::abs(third[i] - d.source[0][i]) <= 2.0e-5);
            }
        }

        // The mean of four pixels weighted by their alpha
        {
            const TestRow<float>& alpha = d.doubleRow[0];
            const TestRow<float>& color = d.doubleRow[1];
            const TestRow<float> premultiplied(2 * COUNT);
            table->multiply(premultiplied.data(), color.data(), alpha.data(), 2 * COUNT);
            table->reduceHalf(first.data(), premultiplied.data(), premultiplied.data(), COUNT);
            table->reduceHalf(second.data(), alpha.data(), alpha.data(), COUNT);
            table->unpremultiply(third.data(), first.data(), second.data(), COUNT);
            for (int i = 0; i < COUNT; ++i)
            {
                const double weight = double(alpha[2 * i]) + alpha[2 * i + 1];
                const double sum = double(alpha[2 * i]) * color[2 * i] + double(alpha[2 * i + 1]) * color[2 * i + 1];
                QVERIFY(isClose(third[i], weight > 0.0 ? sum / weight : 0.0));
            }
        }
    }
}

void GraphicsKernelTest::conversions_data()
{
    addSets();
}

void GraphicsKernelTest::conversions()
{
    const PDFGraphicsKernelTable* table = getTestedTable();

    // Every value of 8 and 16 bits comes back, the largest one is exactly 1
    {
        const TestRow<unsigned char> source(256);
        const TestRow<float> values(256);
        const TestRow<unsigned char> target(256);
        for (int i = 0; i < 256; ++i)
        {
            source[i] = static_cast<unsigned char>(i);
        }
        table->convertFromUInt8(values.data(), source.data(), 1.0f / 255.0f, 0.0f, 256);
        table->convertToUInt8(target.data(), values.data(), 256);
        QCOMPARE(std::memcmp(source.data(), target.data(), 256), 0);
        QVERIFY(values[0] == 0.0f);
        QVERIFY(values[255] == 1.0f);
    }
    {
        const TestRow<unsigned short> source(65536);
        const TestRow<float> values(65536);
        const TestRow<unsigned short> target(65536);
        for (int i = 0; i < 65536; ++i)
        {
            source[i] = static_cast<unsigned short>(i);
        }
        table->convertFromUInt16(values.data(), source.data(), 1.0f / 65535.0f, 0.0f, 65536);
        table->convertToUInt16(target.data(), values.data(), 65536);
        QCOMPARE(std::memcmp(source.data(), target.data(), 65536 * sizeof(unsigned short)), 0);
        QVERIFY(values[65535] == 1.0f);
    }

    // Rounding on both sides of a half, limits: a value over 1 must not start from 0 again
    const TestRow<float> source(256);
    const TestRow<unsigned char> bytes(256);
    const TestRow<unsigned short> shorts(256);
    const TestRow<unsigned int> pixels(256);
    for (int i = 0; i < 255; ++i)
    {
        source[i] = float((i + (i % 2 ? 0.51 : 0.49)) / 255.0);
    }
    table->convertToUInt8(bytes.data(), source.data(), 256);
    table->packArgb32(pixels.data(), source.data(), source.data(), source.data(), source.data(), 256);
    for (int i = 0; i < 255; ++i)
    {
        const unsigned int expected = i + i % 2;
        QCOMPARE(static_cast<unsigned int>(bytes[i]), expected);
        QCOMPARE(pixels[i], expected * 0x01010101u);
    }

    const float infinity = std::numeric_limits<float>::infinity();
    const float limits[] = { -0.1f, -1.0e-9f, 1.0000001f, 1.03f, 300.0f, -infinity, infinity, 1.0e30f };
    const int expectedLimits[] = { 0, 0, 1, 1, 1, 0, 1, 1 };
    for (int i = 0; i < 256; ++i)
    {
        source[i] = limits[i % 8];
    }
    table->convertToUInt8(bytes.data(), source.data(), 256);
    table->convertToUInt16(shorts.data(), source.data(), 256);
    table->packArgb32(pixels.data(), source.data(), source.data(), source.data(), source.data(), 256);
    for (int i = 0; i < 256; ++i)
    {
        QCOMPARE(int(bytes[i]), expectedLimits[i % 8] * 255);
        QCOMPARE(int(shorts[i]), expectedLimits[i % 8] * 65535);
        QCOMPARE(pixels[i], expectedLimits[i % 8] ? 0xFFFFFFFFu : 0u);
    }
}

void GraphicsKernelTest::notANumber_data()
{
    addSets();
}

void GraphicsKernelTest::notANumber()
{
    // The functions that limit their input accept anything and give the lower limit
    const PDFGraphicsKernelTable* table = getTestedTable();
    const TestRow<float> source(64);
    const TestTarget<float> target(64);
    const TestTarget<int> index(64);
    const TestTarget<unsigned char> bytes(64);
    const TestTarget<unsigned short> shorts(64);
    table->fill(source.data(), std::numeric_limits<float>::quiet_NaN(), 64);

    table->convertToUInt8(bytes.data(), source.data(), 64);
    table->convertToUInt16(shorts.data(), source.data(), 64);
    for (int i = 0; i < 64; ++i)
    {
        QCOMPARE(int(bytes[i]), 0);
        QCOMPARE(int(shorts[i]), 0);
    }

    table->clamp(target.data(), source.data(), 0.5f, 1.0f, 64);
    QVERIFY(target[63] == 0.5f);

    table->imagePositions(index.data(), target.data(), std::numeric_limits<double>::quiet_NaN(), 1.0, 0, 9.0, 8, 64);
    QCOMPARE(index[63], 0);
    QVERIFY(target[63] == 0.0f);
}

void GraphicsKernelTest::runningCoverage_data()
{
    addSets();
}

void GraphicsKernelTest::runningCoverage()
{
    const PDFGraphicsKernelTable* table = getTestedTable();
    static constexpr int FULL = 1 << 24;
    static constexpr int COUNT = 256;
    const TestRow<int> differences(COUNT);
    const TestTarget<float> target(COUNT);

    // The limits of the noise are exact, a unit inside of them is not
    const std::pair<int, int> limits[] = { { std::numeric_limits<int>::min(), 0 }, { -1, 0 }, { 0, 0 }, { 31, 0 }, { 32, 0 }, { 33, 2 }, { FULL - 34, 2 },
                                           { FULL - 32, 1 }, { FULL - 31, 1 }, { FULL, 1 }, { FULL + 32, 1 }, { std::numeric_limits<int>::max(), 1 } };
    for (const auto& [sum, expected] : limits)
    {
        table->runningCoverage(target.data(), differences.data(), sum, 16);
        for (int i = 0; i < 16; ++i)
        {
            const bool isRight = expected == 2 ? target[i] > 0.0f && target[i] < 1.0f : target[i] == float(expected);
            QVERIFY2(isRight, qPrintable(QString("sum %1: %2").arg(sum).arg(target[i], 0, 'g', 10)));
        }
    }

    // A rectangle from the pixel 5 to the pixel 200 with a half of a pixel at both ends, over all blocks of the row
    differences[5] = FULL / 2;
    differences[6] = FULL / 2;
    differences[200] = -FULL / 2;
    differences[201] = -FULL / 2;
    table->runningCoverage(target.data(), differences.data(), 0, COUNT);
    for (int i = 0; i < COUNT; ++i)
    {
        const float expected = i == 5 || i == 200 ? 0.5f : i > 5 && i < 200 ? 1.0f : 0.0f;
        QVERIFY2(target[i] == expected, qPrintable(QString("pixel %1: %2").arg(i).arg(target[i])));
    }

    // The sum passes over the limit of int and comes back
    std::fill_n(differences.data(), COUNT, 0);
    differences[1] = std::numeric_limits<int>::max();
    differences[2] = 1;
    differences[3] = std::numeric_limits<int>::min();
    table->runningCoverage(target.data(), differences.data(), FULL, 16);
    QVERIFY(target[0] == 1.0f);
    QVERIFY(target[1] == 0.0f);
    QVERIFY(target[2] == 0.0f);
    QVERIFY(target[3] == 1.0f);
    QVERIFY(target[15] == 1.0f);

    // A row in parts of 16 pixels has the bits of the whole one
    const TestData data(COUNT, TestValues::Steps, 1);
    const TestTarget<float> part(16);
    table->runningCoverage(target.data(), data.differences.data(), data.startSum, COUNT);
    for (int start = 0; start < COUNT; start += 16)
    {
        table->runningCoverage(part.data(), data.differences.data() + start, start ? data.sums[start - 1] : data.startSum, 16);
        QCOMPARE(std::memcmp(part.data(), target.data() + start, 16 * sizeof(float)), 0);
    }
}

void GraphicsKernelTest::imagePositions_data()
{
    addSets();
}

void GraphicsKernelTest::imagePositions()
{
    const PDFGraphicsKernelTable* table = getTestedTable();
    const TestTarget<int> index(64);
    const TestTarget<float> fraction(64);

    // The nearest pixel of a large image far from the beginning: the same results for every division into rows
    static constexpr int SIZE = 2000000000;
    const TestTarget<int> partIndex(16);
    const TestTarget<float> partFraction(16);
    const double start = 1999999000.25;
    const double step = 1.0 / 3.0;
    table->imagePositions(index.data(), fraction.data(), start, step, 1000, SIZE - 1, SIZE - 1, 64);
    for (int part = 0; part < 4; ++part)
    {
        table->imagePositions(partIndex.data(), partFraction.data(), start, step, 1000 + 16 * part, SIZE - 1, SIZE - 1, 16);
        QCOMPARE(std::memcmp(partIndex.data(), index.data() + 16 * part, 16 * sizeof(int)), 0);
        QCOMPARE(std::memcmp(partFraction.data(), fraction.data() + 16 * part, 16 * sizeof(float)), 0);
    }
    for (int i = 0; i < 64; ++i)
    {
        QCOMPARE(index[i], int(std::floor(1999999000.25 + (1000 + i) / 3.0)));
    }

    // A pixel number and an offset of a row over 2^24, which a float cannot hold
    table->imagePositions(index.data(), fraction.data(), 0.0, 1.0, 20000001, SIZE - 1, SIZE - 1, 64);
    QCOMPARE(index[0], 20000001);
    QCOMPARE(index[63], 20000064);
    const TestRow<int> row(16);
    const TestTarget<int> offset(16);
    std::fill_n(row.data(), 16, 9999);
    std::fill_n(offset.data(), 16, 20002);
    table->addRowOffset(offset.data(), row.data(), 200003, 16);
    QCOMPARE(offset[15], 9999 * 200003 + 20002);

    // Both ends of an image of 10 pixels: the nearest pixel and the interpolation
    table->imagePositions(index.data(), fraction.data(), -2.0, 1.0, 0, 9.0, 9, 64);
    QCOMPARE(index[0], 0);
    QCOMPARE(index[3], 1);
    QCOMPARE(index[11], 9);
    QCOMPARE(index[63], 9);
    table->imagePositions(index.data(), fraction.data(), -2.25, 0.5, 0, 9.0, 8, 64);
    QCOMPARE(index[0], 0);
    QVERIFY(fraction[0] == 0.0f);
    QCOMPARE(index[8], 1);
    QVERIFY(fraction[8] == 0.75f);
    QCOMPARE(index[63], 8);
    QVERIFY(fraction[63] == 1.0f);

    // An image of one pixel, steps without a limit
    for (const double value : { 1.0e300, -1.0e300, std::numeric_limits<double>::infinity(), 0.25 })
    {
        table->imagePositions(index.data(), fraction.data(), value, value, 0, 0.0, 0, 64);
        QCOMPARE(index[0], 0);
        QCOMPARE(index[63], 0);
        QVERIFY(fraction[63] == 0.0f);
    }
}

void GraphicsKernelTest::sums_data()
{
    addSets();
}

void GraphicsKernelTest::sums()
{
    // A plane of 256 x 256 pixels added by rows in double. One float for the whole plane would lose more: 1 / 3 is added
    // 65536 times, the error of each addition is up to 2^-10 at the end.
    const PDFGraphicsKernelTable* table = getTestedTable();
    const TestRow<float> source(256);
    table->fill(source.data(), 1.0f / 3.0f, 256);
    double sum = 0.0;
    for (int y = 0; y < 256; ++y)
    {
        sum += table->sum(source.data(), 256);
    }
    QVERIFY(std::abs(sum - 65536.0 * (1.0f / 3.0f)) < 0.01);

    // Every pixel is counted once
    for (int i = 0; i < 256; ++i)
    {
        table->fill(source.data(), 0.0f, 256);
        source[i] = 1.0f;
        QVERIFY(table->sum(source.data(), 256) == 1.0f);
    }
}

void GraphicsKernelTest::detection()
{
    // The sets of this processor by the operating system or by the compiler, which read the processor by their own code. A
    // set that is not found would only make the program slower and nobody would see it.
    const auto isSupported = [](PDFGraphicsKernelSet set) { return PDFGraphicsKernel::getTable(set) != nullptr; };
#if defined(Q_PROCESSOR_X86_64) && defined(Q_OS_WIN)
    // Processors with AVX2 have the other instructions of its set, those with AVX-512 F, on which Windows 10 and newer run
    // as a desktop, too
    QVERIFY(isSupported(PDFGraphicsKernelSet::Sse2));
    QCOMPARE(isSupported(PDFGraphicsKernelSet::Avx2), IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != FALSE);
    QCOMPARE(isSupported(PDFGraphicsKernelSet::Avx512), IsProcessorFeaturePresent(PF_AVX512F_INSTRUCTIONS_AVAILABLE) != FALSE);
#elif defined(Q_PROCESSOR_X86_64)
    __builtin_cpu_init();
    const bool isAvx2 = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi") && __builtin_cpu_supports("bmi2") && __builtin_cpu_supports("popcnt");
    const bool isAvx512 = isAvx2 && __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512cd") && __builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512dq") && __builtin_cpu_supports("avx512vl");
    QVERIFY(isSupported(PDFGraphicsKernelSet::Sse2));
    QCOMPARE(isSupported(PDFGraphicsKernelSet::Avx2), isAvx2);
    QCOMPARE(isSupported(PDFGraphicsKernelSet::Avx512), isAvx512);
#elif defined(Q_PROCESSOR_ARM_64)
    QVERIFY(isSupported(PDFGraphicsKernelSet::Neon));
#else
    QVERIFY(isSupported(PDFGraphicsKernelSet::Default));
#endif

    // A set that the processor does not have is not given, although it is built
    const unsigned int scalar = 1u << int(PDFGraphicsKernelSet::Scalar);
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        const PDFGraphicsKernelTable* table = PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set), scalar);
        QCOMPARE(table != nullptr, set == int(PDFGraphicsKernelSet::Scalar));
    }
    QVERIFY(!PDFGraphicsKernel::getTable(PDFGraphicsKernelSet::Count));

    // A processor that claims all sets gets only those which are built, and there is nothing outside of the enumeration
    for (int set = -1; set <= int(PDFGraphicsKernelSet::Count); ++set)
    {
#if defined(Q_PROCESSOR_X86_64)
        const bool isBuilt = set == int(PDFGraphicsKernelSet::Scalar) || set == int(PDFGraphicsKernelSet::Sse2) || set == int(PDFGraphicsKernelSet::Avx2) || set == int(PDFGraphicsKernelSet::Avx512);
#elif defined(Q_PROCESSOR_ARM_64)
        const bool isBuilt = set == int(PDFGraphicsKernelSet::Scalar) || set == int(PDFGraphicsKernelSet::Neon);
#else
        const bool isBuilt = set == int(PDFGraphicsKernelSet::Scalar) || set == int(PDFGraphicsKernelSet::Default);
#endif
        QCOMPARE(PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set), ~0u) != nullptr, isBuilt);
        QCOMPARE(PDFGraphicsKernel::getName(PDFGraphicsKernelSet(set))[0] != 0, set >= 0 && set < int(PDFGraphicsKernelSet::Count));
    }
}

void GraphicsKernelTest::setsOfProcessor_data()
{
    QTest::addColumn<int>("changedRegister");
    QTest::addColumn<int>("changedBit");
    QTest::addColumn<int>("widestSet");

    // Bits by the manual of the processors, CPUID and XCR0. A processor without any of them must not get the set.
    const int sse2 = int(PDFGraphicsKernelSet::Sse2);
    const int avx2 = int(PDFGraphicsKernelSet::Avx2);
    QTest::newRow("all") << 0 << -1 << int(PDFGraphicsKernelSet::Avx512);
    QTest::newRow("SSE3") << 0 << 0 << sse2;
    QTest::newRow("SSSE3") << 0 << 9 << sse2;
    QTest::newRow("CMPXCHG16B") << 0 << 13 << sse2;
    QTest::newRow("SSE4.1") << 0 << 19 << sse2;
    QTest::newRow("SSE4.2") << 0 << 20 << sse2;
    QTest::newRow("LAHF") << 2 << 0 << sse2;
    QTest::newRow("FMA") << 0 << 12 << sse2;
    QTest::newRow("MOVBE") << 0 << 22 << sse2;
    QTest::newRow("POPCNT") << 0 << 23 << sse2;
    QTest::newRow("OSXSAVE") << 0 << 27 << sse2;
    QTest::newRow("AVX") << 0 << 28 << sse2;
    QTest::newRow("F16C") << 0 << 29 << sse2;
    QTest::newRow("BMI1") << 1 << 3 << sse2;
    QTest::newRow("AVX2") << 1 << 5 << sse2;
    QTest::newRow("BMI2") << 1 << 8 << sse2;
    QTest::newRow("AVX512F") << 1 << 16 << avx2;
    QTest::newRow("AVX512DQ") << 1 << 17 << avx2;
    QTest::newRow("AVX512CD") << 1 << 28 << avx2;
    QTest::newRow("AVX512BW") << 1 << 30 << avx2;
    QTest::newRow("AVX512VL") << 1 << 31 << avx2;
    QTest::newRow("LZCNT") << 2 << 5 << sse2;
    QTest::newRow("system saves XMM") << 3 << 1 << sse2;
    QTest::newRow("system saves YMM") << 3 << 2 << sse2;
    QTest::newRow("system saves masks") << 3 << 5 << avx2;
    QTest::newRow("system saves ZMM0") << 3 << 6 << avx2;
    QTest::newRow("system saves ZMM16") << 3 << 7 << avx2;
}

void GraphicsKernelTest::setsOfProcessor()
{
    QFETCH(int, changedRegister);
    QFETCH(int, changedBit);
    QFETCH(int, widestSet);

    unsigned int registers[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    if (changedBit >= 0)
    {
        registers[changedRegister] &= ~(1u << changedBit);
    }

    const unsigned int sets = PDFGraphicsKernel::getX64Sets({ registers[0], registers[1], registers[2], registers[3] });
    const PDFGraphicsKernelSelection selection = PDFGraphicsKernel::select(sets, nullptr);
    QCOMPARE(int(selection.set), widestSet);
    QVERIFY(sets & (1u << int(PDFGraphicsKernelSet::Sse2)));

    QCOMPARE(PDFGraphicsKernel::getX64Sets({ 0, 0, 0, 0 }), 1u << int(PDFGraphicsKernelSet::Sse2));
}

void GraphicsKernelTest::selection_data()
{
    QTest::addColumn<QByteArray>("request");
    QTest::addColumn<QByteArray>("supported");
    QTest::addColumn<QByteArray>("expectedSet");
    QTest::addColumn<int>("expectedChoice");

    const int widest = int(PDFGraphicsKernelChoice::Widest);
    const int forced = int(PDFGraphicsKernelChoice::Forced);
    const int refused = int(PDFGraphicsKernelChoice::Refused);
    QTest::newRow("widest") << QByteArray() << QByteArray("scalar sse2 avx2 avx512") << QByteArray("avx512") << widest;
    QTest::newRow("without AVX-512") << QByteArray() << QByteArray("sse2 avx2") << QByteArray("avx2") << widest;
    QTest::newRow("old processor") << QByteArray() << QByteArray("scalar sse2") << QByteArray("sse2") << widest;
    QTest::newRow("ARM64") << QByteArray() << QByteArray("scalar neon") << QByteArray("neon") << widest;
    QTest::newRow("other processor") << QByteArray() << QByteArray("scalar default") << QByteArray("default") << widest;
    QTest::newRow("forced lower") << QByteArray("sse2") << QByteArray("sse2 avx2 avx512") << QByteArray("sse2") << forced;
    QTest::newRow("forced widest") << QByteArray("avx512") << QByteArray("sse2 avx2 avx512") << QByteArray("avx512") << forced;
    QTest::newRow("unsupported") << QByteArray("avx512") << QByteArray("sse2 avx2") << QByteArray("avx2") << refused;
    QTest::newRow("unknown") << QByteArray("AVX9") << QByteArray("sse2 avx2") << QByteArray("avx2") << refused;
    QTest::newRow("other architecture") << QByteArray("neon") << QByteArray("sse2 avx2") << QByteArray("avx2") << refused;
}

void GraphicsKernelTest::selection()
{
    QFETCH(QByteArray, request);
    QFETCH(QByteArray, supported);
    QFETCH(QByteArray, expectedSet);
    QFETCH(int, expectedChoice);

    unsigned int sets = 0;
    const QList<QByteArray> names = supported.split(' ');
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        sets |= names.contains(PDFGraphicsKernel::getName(PDFGraphicsKernelSet(set))) ? 1u << set : 0u;
    }

    const PDFGraphicsKernelSelection selection = PDFGraphicsKernel::select(sets, request.isNull() ? nullptr : request.constData());
    QCOMPARE(QByteArray(PDFGraphicsKernel::getName(selection.set)), expectedSet);
    QCOMPARE(int(selection.choice), expectedChoice);

    if (request.isNull())
    {
        // An empty variable is no request
        const PDFGraphicsKernelSelection emptySelection = PDFGraphicsKernel::select(sets, "");
        QCOMPARE(int(emptySelection.set), int(selection.set));
        QCOMPARE(int(emptySelection.choice), expectedChoice);
    }
}

QProcess* GraphicsKernelTest::runItself(QObject* parent, const QString& argument, const QString& requestedSet)
{
    QProcess* process = new QProcess(parent);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.remove("PDF4QT_GRAPHICS_KERNEL");
    if (!requestedSet.isEmpty())
    {
        environment.insert("PDF4QT_GRAPHICS_KERNEL", requestedSet);
    }
    process->setProcessEnvironment(environment);
    process->start(QCoreApplication::applicationFilePath(), { argument });
    process->waitForFinished(60000);
    return process;
}

void GraphicsKernelTest::environmentVariable_data()
{
    // Every set of this processor by its name, an unknown one
    QTest::addColumn<QString>("request");
    QTest::newRow("none") << QString();
    QTest::newRow("unknown") << QString("unknown");
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        const char* name = PDFGraphicsKernel::getName(PDFGraphicsKernelSet(set));
        QTest::newRow(name) << QString(name);
    }
}

void GraphicsKernelTest::environmentVariable()
{
    // The choice is made once in a process, so each request needs its own one
    QFETCH(QString, request);

    unsigned int sets = 0;
    for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
    {
        const PDFGraphicsKernelTable* table = PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set));
        sets |= table ? 1u << set : 0u;
        QVERIFY(!table || int(table->set) == set);
    }
    const PDFGraphicsKernelSelection expected = PDFGraphicsKernel::select(sets, request.toLatin1().constData());

    QObject parent;
    const QProcess* process = runItself(&parent, "--print-selection", request);
    QCOMPARE(process->exitStatus(), QProcess::NormalExit);
    const QByteArray output = const_cast<QProcess*>(process)->readAllStandardOutput().trimmed();
    QCOMPARE(output, QByteArray(PDFGraphicsKernel::getName(expected.set)) + " " + QByteArray::number(int(expected.choice)));
}

void GraphicsKernelTest::brokenRules_data()
{
    QTest::addColumn<QString>("rule");
    QTest::addColumn<bool>("isBroken");
    QTest::newRow("nothing broken") << QString("none") << false;
    QTest::newRow("alignment") << QString("alignment") << true;
    QTest::newRow("count") << QString("count") << true;
    QTest::newRow("overlap") << QString("overlap") << true;
    QTest::newRow("overlap behind the first half of a source of reduceHalf") << QString("reduceHalf") << true;
    QTest::newRow("overlap behind the first quarter of the target of packRgba64") << QString("packRgba64") << true;
    QTest::newRow("overlap of a coverage with its differences") << QString("runningCoverage") << true;
    QTest::newRow("overlap in the interleaved pixels") << QString("interleave") << true;
}

void GraphicsKernelTest::brokenRules()
{
#if defined(NDEBUG)
    QSKIP("The rules are checked only by the debug build of the library");
#else
    QFETCH(QString, rule);
    QFETCH(bool, isBroken);

    QObject parent;
    QProcess* process = runItself(&parent, "--break-rule=" + rule, QString());
    QCOMPARE(process->exitStatus() != QProcess::NormalExit || process->exitCode() != 0, isBroken);
    QCOMPARE(process->readAllStandardError().contains("Pdf4QtGraphicsKernel: "), isBroken);
#endif
}

void GraphicsKernelTest::memory()
{
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(-5, 4), 0);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(0, 4), 0);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(1, 4), 16);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(16, 4), 16);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(17, 4), 32);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(33, 2), 64);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(65, 1), 128);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(2147483632, 4), 2147483632);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(2147483633, 4), 0);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(std::numeric_limits<int>::max(), 1), 0);
    QCOMPARE(PDFGraphicsKernelMemory::getRowLength(16, 0), 0);

    PDFGraphicsKernelMemory memory;
    QCOMPARE(memory.getSize(), 0ull);
    QVERIFY(!memory.takeFloats(1));

    QVERIFY(memory.allocate(1000));
    QCOMPARE(memory.getSize(), 1024ull);

    // Planes one after another, each aligned: 17 floats have 128 bytes, 3 bytes 64
    float* floats = memory.takeFloats(17);
    unsigned char* bytes = memory.takeBytes(3);
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    unsigned short* shorts = memory.takeShorts(32);
    int* integers = memory.takeIntegers(16);
    QVERIFY(floats && bytes && shorts && integers);
    for (const void* plane : { static_cast<const void*>(floats), static_cast<const void*>(bytes), static_cast<const void*>(shorts), static_cast<const void*>(integers) })
    {
        QCOMPARE(reinterpret_cast<quintptr>(plane) % 64, quintptr(0));
    }
    QCOMPARE(reinterpret_cast<char*>(bytes) - reinterpret_cast<char*>(floats), ptrdiff_t(128));
    QCOMPARE(reinterpret_cast<char*>(shorts) - reinterpret_cast<char*>(bytes), ptrdiff_t(64));
    QCOMPARE(mark, 192ull);
    QCOMPARE(memory.getMark(), 320ull);

    // The rest has 704 bytes: 176 floats fit, 177 not, and a size that overflows neither
    QVERIFY(!memory.takeFloats(177));
    QVERIFY(!memory.takeFloats(std::numeric_limits<unsigned long long>::max()));
    QVERIFY(!memory.takeFloats(std::numeric_limits<unsigned long long>::max() / 4 + 2));
    QCOMPARE(memory.getMark(), 320ull);
    float* rest = memory.takeFloats(176);
    QVERIFY(rest);
    std::fill_n(rest, 176, 1.0f);
    QVERIFY(!memory.takeBytes(1));

    // The buffers of a nested group are released
    memory.release(mark);
    QCOMPARE(static_cast<void*>(memory.takeShorts(32)), static_cast<void*>(shorts));
    // A mark over the present one would give the released planes back
    for (const PDFGraphicsKernelMemory::Mark higherMark : { 257ull, 320ull, 1024ull, 5000ull })
    {
        memory.release(higherMark);
        QCOMPARE(memory.getMark(), 256ull);
    }

    // A smaller size keeps the block, a larger one replaces it, an impossible one is refused
    QVERIFY(memory.allocate(64));
    QCOMPARE(memory.getSize(), 1024ull);
    QCOMPARE(memory.getMark(), 0ull);
    QVERIFY(memory.allocate(1025));
    QCOMPARE(memory.getSize(), 1088ull);
    QVERIFY(!memory.allocate(std::numeric_limits<unsigned long long>::max()));
    QCOMPARE(memory.getSize(), 1088ull);
}

void GraphicsKernelTest::benchmark()
{
    if (!qEnvironmentVariableIsSet("PDF4QT_KERNEL_BENCHMARK"))
    {
        QSKIP("Set PDF4QT_KERNEL_BENCHMARK to measure the kernels");
    }

    // The best of several short measurements, nanoseconds for a pixel of all written rows
    static constexpr int COUNTS[] = { 128, 256 };
    std::vector<const PDFGraphicsKernelTable*> tables;
    std::printf("\n%-32s", "ns per pixel");
    for (const int count : COUNTS)
    {
        for (int set = 0; set < int(PDFGraphicsKernelSet::Count); ++set)
        {
            if (const PDFGraphicsKernelTable* table = PDFGraphicsKernel::getTable(PDFGraphicsKernelSet(set)))
            {
                tables.push_back(table);
                std::printf(" %7s %3d", PDFGraphicsKernel::getName(table->set), count);
            }
        }
    }
    std::printf("\n");

    for (const TestKernel& kernel : createKernels())
    {
        std::printf("%-32s", kernel.name.c_str());
        for (size_t i = 0; i < tables.size(); ++i)
        {
            const int count = COUNTS[i / (tables.size() / std::size(COUNTS))];
            TestData data(count, TestValues::Steps, 1);
            double best = std::numeric_limits<double>::max();
            for (int repetition = 0; repetition < 15; ++repetition)
            {
                static constexpr int CALLS = 2000;
                QElapsedTimer timer;
                timer.start();
                for (int call = 0; call < CALLS; ++call)
                {
                    kernel.run(*tables[i], data);
                }
                best = std::min(best, double(timer.nsecsElapsed()) / CALLS / count);
            }
            std::printf(" %11.3f", best);
        }
        std::printf("\n");
        std::fflush(stdout);
    }
}

int main(int argc, char* argv[])
{
    // The process started by environmentVariable and brokenRules
    if (argc == 2 && std::strcmp(argv[1], "--print-selection") == 0)
    {
        const PDFGraphicsKernelSelection selection = PDFGraphicsKernel::getSelection();
        const bool isChosen = PDFGraphicsKernel::get().set == selection.set;
        std::printf("%s %d\n", isChosen ? PDFGraphicsKernel::getName(selection.set) : "another table", int(selection.choice));
        return 0;
    }

    if (argc == 2 && std::strcmp(argv[1], "--print-digests") == 0)
    {
        GraphicsKernelTest::printDigests();
        return 0;
    }

    if (argc == 2 && std::strncmp(argv[1], "--break-rule=", 13) == 0)
    {
#if defined(_MSC_VER)
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
        const std::string rule = argv[1] + 13;
        const TestRow<float> rows(128);
        PDFGraphicsKernelMemory memory;
        memory.allocate(4096);
        const PDFGraphicsKernelTable& table = PDFGraphicsKernel::get();
        const int count = rule == "count" ? 17 : 32;
        if (rule == "reduceHalf")
        {
            table.reduceHalf(rows.data() + 16, rows.data(), rows.data() + 64, 16);
        }
        else if (rule == "packRgba64")
        {
            // The target has 128 bytes, a source starts in its second half
            unsigned short* target = memory.takeShorts(1024);
            const float* source = reinterpret_cast<const float*>(target + 32);
            table.packRgba64(target, source, rows.data(), rows.data() + 16, rows.data() + 32, 16);
        }
        else if (rule == "runningCoverage")
        {
            int* differences = memory.takeIntegers(64);
            std::fill_n(differences, 64, 0);
            table.runningCoverage(reinterpret_cast<float*>(differences + 16), differences, 0, 32);
        }
        else if (rule == "interleave")
        {
            const float* const sources[] = { rows.data() + 32, rows.data() + 64, rows.data() + 80 };
            table.interleave(rows.data(), sources, 3, 1.0f, 16);
        }
        else
        {
            table.scale(rows.data() + (rule == "alignment" ? 1 : 0), rows.data() + (rule == "overlap" ? 16 : 64), 1.0f, count);
        }
        return 0;
    }

    QCoreApplication application(argc, argv);
    GraphicsKernelTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_graphicskerneltest.moc"
