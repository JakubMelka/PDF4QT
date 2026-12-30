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
#include "pdfgraphicskernelmemory.h"
#include "pdfoperationcontrol.h"
#include "pdfrasterdrawlist.h"
#include "pdfrasterimage.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"
#include "rastertestdrawer.h"
#include "rastertestpages.h"

#include <QtTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <vector>

using namespace pdf;
using namespace pdftest;

// Images drawn by the new renderer. Every expected pixel is computed here in double from the samples: the mean over the area of the pixel, the
// sample under its middle, or the interpolation of the samples around it. The page has 200 x 200 units and pixels.

/// Pixels of an image, or of its mask, for a matrix parallel to the axes, by the definition
class RasterImageTestReference
{
public:
    explicit RasterImageTestReference(RasterTestImageReference samples, const QTransform& toDevice, bool isSmooth = false) :
        m_samples(std::move(samples)),
        m_toImage(toDevice.inverted()),
        m_isSmooth(isSmooth)
    {

    }

    /// The values and the mean of the weights. The values are the means times their weights, divided by the mean of the weights.
    std::vector<double> getPixel(int x, int y) const
    {
        // The first row of the image is at the top of the unit square
        const QPointF first = m_toImage.map(QPointF(x, y));
        const QPointF second = m_toImage.map(QPointF(x + 1, y + 1));
        const std::vector<Part> columns = getParts(first.x() * m_samples.width, second.x() * m_samples.width, m_samples.width, m_isSmooth);
        const std::vector<Part> rows = getParts((1.0 - first.y()) * m_samples.height, (1.0 - second.y()) * m_samples.height, m_samples.height, m_isSmooth);
        std::vector<double> result(size_t(m_samples.componentCount) + 1, 0.0);
        for (const Part& row : rows)
        {
            for (const Part& column : columns)
            {
                const std::vector<double> mean = m_samples.getMean(column.begin, column.end, row.begin, row.end);
                for (size_t i = 0; i < result.size(); ++i)
                {
                    result[i] += row.weight * column.weight * mean[i];
                }
            }
        }
        for (size_t i = 0; i + 1 < result.size(); ++i)
        {
            result[i] = result.back() > 0.0 ? result[i] / result.back() : 0.0;
        }
        return result;
    }

private:
    struct Part
    {
        double begin = 0.0;
        double end = 0.0;
        double weight = 1.0;
    };

    /// The samples of a pixel on one axis
    static std::vector<Part> getParts(double first, double second, int count, bool isSmooth)
    {
        const auto getSample = [count](double index, double weight)
        {
            const double sample = std::clamp(std::floor(index), 0.0, count - 1.0);
            return Part{ sample, sample + 1.0, weight };
        };
        const double middle = 0.5 * (first + second);
        const double begin = std::max(std::min(first, second), 0.0);
        const double end = std::min(std::max(first, second), double(count));
        if (std::abs(second - first) > 1.0 + 1e-6 && begin < end)
        {
            return { Part{ begin, end, 1.0 } };
        }
        if (isSmooth && std::abs(second - first) <= 1.0 + 1e-6)
        {
            const double position = middle - 0.5;
            const double fraction = position - std::floor(position);
            return { getSample(position, 1.0 - fraction), getSample(position + 1.0, fraction) };
        }
        return { getSample(middle, 1.0) };
    }

    RasterTestImageReference m_samples;
    QTransform m_toImage;
    bool m_isSmooth;
};

/// A cancellation at a question
class RasterImageTestControl : public PDFOperationControl
{
public:
    explicit RasterImageTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++m_count >= m_canceledQuestion; }

    int getCount() const { return m_count; }

private:
    int m_canceledQuestion;
    mutable int m_count = 0;
};

class RasterImageTest : public QObject
{
    Q_OBJECT

private slots:
    // Positions and reduction
    void pixels_data();
    void pixels();
    void formats_data();
    void formats();
    void labImages();
    void nearlyParallel();
    void turnedNearest_data();
    void turnedNearest();
    void turnedReduction_data();
    void turnedReduction();
    void largeReduction_data();
    void largeReduction();
    void smoothImages_data();
    void smoothImages();

    // The area of the image
    void strips_data();
    void strips();
    void thinStrips_data();
    void thinStrips();
    void thinNeighbors_data();
    void thinNeighbors();
    void joinedStrips();
    void overprintedStrips();
    void manyStrips();
    void transparentStrips_data();
    void transparentStrips();
    void stripsInTriangle();
    void widerStrips();
    void randomStrips_data();
    void randomStrips();
    void canceledStrips();
    void thinImages_data();
    void thinImages();
    void clippedImages();
    void areaOfTurnedImage();

    // Masks
    void masks_data();
    void masks();
    void colorKeys();
    void hiddenColors();
    void precedence_data();
    void precedence();
    void shapeAndOpacity_data();
    void shapeAndOpacity();
    void matteColors_data();
    void matteColors();
    void matteOfLab();
    void matteWithLevels();
    void opacityInData();

    // JPEG 2000
    void jpeg2000Depths_data();
    void jpeg2000Depths();
    void jpeg2000Indexed_data();
    void jpeg2000Indexed();
    void jpeg2000Masks_data();
    void jpeg2000Masks();
    void jpeg2000ColorSpaces();
    void jpeg2000WrongData_data();
    void jpeg2000WrongData();

    // Stencil masks painted by patterns
    void stencilsWithPatterns_data();
    void stencilsWithPatterns();

    // Colors
    void renderingIntent();
    void noColorant();

    // The renderer
    void sameBits();
    void shortcuts();
    void memoryOfSources();
    void budgetOfLevels();
    void workOfSources();
    void sharedImage();
    void canceledCreation();
    void hiddenImages();

    // Hostile documents
    void smallestImages();
    void matrices_data();
    void matrices();
    void changedScenes();

private:
    using Settings = PDFRasterDrawListSettings;
    using SettingsFunction = std::function<void(Settings&)>;
    using Kind = RasterTestImage::Kind;
    using Pixels = std::function<std::vector<double>(int, int)>;

    static constexpr int SIZE = 200;

    /// "q ... cm <image> Do Q" for the matrix from the unit square to the pixels, whose y goes down
    static QByteArray drawImage(const QByteArray& image, const QTransform& toDevice)
    {
        return "q " + RasterTestPage::concat(toDevice * QTransform(1.0, 0.0, 0.0, -1.0, 0.0, SIZE)) + image + " Do Q ";
    }

    /// The matrix of an image in the rectangle of the device, turned by quarters and then mirrored
    static QTransform createMatrix(const QRectF& box, int quarters, bool isMirrored)
    {
        // The image is upright for the row [0, -1] of y
        static const std::array<std::array<double, 4>, 4> TURNS = { { { 1, 0, 0, -1 }, { 0, 1, 1, 0 }, { -1, 0, 0, 1 }, { 0, -1, -1, 0 } } };
        const std::array<double, 4>& turn = TURNS[size_t(quarters)];
        const QTransform unit = QTransform(1, 0, 0, 1, -0.5, -0.5) * QTransform(turn[0], turn[1], turn[2], turn[3], 0, 0) * QTransform(isMirrored ? -1 : 1, 0, 0, 1, 0.5, 0.5);
        return unit * QTransform(box.width(), 0.0, 0.0, box.height(), box.left(), box.top());
    }

    /// The matrix with the middle in the middle of the picture
    static QTransform createTurnedMatrix(double width, double height, double angle, double shear = 0.0)
    {
        QTransform result = QTransform(width, 0.0, shear * height, -height, -0.5 * width - 0.5 * shear * height, 0.5 * height);
        return result * QTransform().rotate(angle) * QTransform::fromTranslate(100.3, 99.6);
    }

    static QRect getRounded(const QRectF& box)
    {
        const QPoint corner(int(std::floor(box.left() + 0.5)), int(std::floor(box.top() + 0.5)));
        return QRect(corner, QPoint(int(std::floor(box.right() + 0.5)) - 1, int(std::floor(box.bottom() + 0.5)) - 1));
    }

    static RasterTestImage draw(RasterTestPage& page, const SettingsFunction& function = SettingsFunction(), Kind kind = Kind::PageGroup, RasterTestDrawOptions options = RasterTestDrawOptions())
    {
        RasterTestTileDrawer drawer(kind);
        drawer.setSettingsFunction(function);
        return drawer.draw(page.build(), 0, options);
    }

    /// Compares all the pixels. The expected values are the components and the alpha, behind them can be other numbers.
    /// \param tolerance Of the colors with the alpha 1; the error of a mean is divided by its weight
    static QString compare(const RasterTestImage& image, const Pixels& expected, double tolerance = 2e-5)
    {
        if (!image.isValid() || !image.errors.isEmpty())
        {
            return "Nothing was drawn: " + image.errors.join("; ");
        }
        const qsizetype alphaIndex = image.channels.size() - 1;
        for (int y = 0; y < image.height; ++y)
        {
            for (int x = 0; x < image.width; ++x)
            {
                const std::vector<double> values = expected(x, y);
                const double alpha = values[size_t(alphaIndex)];
                for (qsizetype i = 0; i <= alphaIndex; ++i)
                {
                    const double value = double(image.getValue(x, y, i));
                    const bool isAlpha = i == alphaIndex;
                    if ((isAlpha || alpha > 0.0) && !(std::abs(value - values[size_t(i)]) <= (isAlpha ? 2e-5 : tolerance + 1e-5 / alpha)))
                    {
                        return QString("The pixel [%1, %2], %3: %4, expected %5, alpha %6").arg(x).arg(y).arg(QString::fromLatin1(image.channels[i])).arg(value, 0, 'g', 7).arg(values[size_t(i)], 0, 'g', 7).arg(alpha);
                    }
                }
            }
        }
        return QString();
    }

    static std::vector<double> getNothing(int componentCount) { return std::vector<double>(size_t(componentCount) + 1, 0.0); }

    static QByteArray getSpace(int componentCount) { return componentCount == 1 ? "/DeviceGray" : componentCount == 3 ? "/DeviceRGB" : "/DeviceCMYK"; }

    /// The alpha of a mask with the samples 0 or 1 and of /SMask
    static RasterTestImageReference createMaskReference(const RasterTestImageData& mask, bool isInverted)
    {
        RasterTestImageReference reference(mask);
        const auto value = reference.value;
        reference.value = [value, isInverted](int x, int y, int component) { return isInverted ? 1.0 - value(x, y, component) : value(x, y, component); };
        return reference;
    }

    /// The weight of a sample of an image: the mean of its finer mask over the sample, or the sample of a coarser mask in its middle
    static std::function<double(int, int)> createWeights(const RasterTestImageReference& mask, int width, int height)
    {
        const auto getSides = [](double step, int index)
        {
            const double sample = std::floor(step * (index + 0.5));
            return step > 1.0 ? std::pair<double, double>(step * index, step * (index + 1)) : std::pair<double, double>(sample, sample + 1.0);
        };
        return [mask, getSides, stepX = double(mask.width) / width, stepY = double(mask.height) / height](int x, int y)
        {
            const auto [left, right] = getSides(stepX, x);
            const auto [top, bottom] = getSides(stepY, y);
            return mask.getMean(left, right, top, bottom).front();
        };
    }

    /// A page with images of all kinds at many places
    static void addAllKinds(RasterTestPage& page);
};

// ---------------------------------------------------------------------------------------------------------------------
//  Positions and reduction
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::pixels_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<int>("quarters");
    QTest::addColumn<bool>("isMirrored");
    const auto add = [](const char* name, QSize size, const QRectF& box)
    {
        for (int i = 0; i < 8; ++i)
        {
            QTest::addRow("%s, %d degrees%s", name, 90 * (i % 4), i < 4 ? "" : ", mirrored") << size << box << i % 4 << (i >= 4);
        }
    };
    add("enlarged", QSize(7, 5), QRectF(13.3, 21.6, 131.2, 77.9));
    add("reduced", QSize(301, 214), QRectF(33.4, 18.2, 87.7, 102.9));
    add("one direction", QSize(290, 9), QRectF(20.7, 40.8, 111.1, 121.3));
    add("same size", QSize(120, 90), QRectF(40.0, 30.0, 120.0, 90.0));
    add("whole multiple", QSize(40, 160), QRectF(10.0, 20.0, 80.0, 40.0));
    add("out of the picture", QSize(260, 240), QRectF(-80.2, -50.7, 340.4, 290.3));
}

void RasterImageTest::pixels()
{
    QFETCH(QSize, size);
    QFETCH(QRectF, box);
    QFETCH(int, quarters);
    QFETCH(bool, isMirrored);
    const RasterTestImageData data = RasterTestImageData::createRandom(size.width(), size.height(), 8, 3, "/DeviceRGB", 5);
    const QTransform matrix = createMatrix(box, quarters, isMirrored);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add(drawImage(page.addImage(data), matrix));

    // The sides are at the nearest pixels, the samples stay at their places
    const RasterImageTestReference reference{ RasterTestImageReference(data), matrix };
    const QRect area = getRounded(box);
    const QString failure = compare(draw(page), [&](int x, int y) { return area.contains(x, y) ? reference.getPixel(x, y) : getNothing(3); });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::formats_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("componentCount");
    QTest::addColumn<bool>("isIndexed");
    QTest::addColumn<bool>("isDecoded");
    for (const int bits : { 1, 2, 4, 8, 16 })
    {
        for (const int componentCount : { 1, 3, 4 })
        {
            for (const bool isDecoded : { false, true })
            {
                QTest::addRow("%d bits, %d components%s", bits, componentCount, isDecoded ? ", Decode" : "") << bits << componentCount << false << isDecoded;
                if (bits <= 8 && componentCount == 3)
                {
                    QTest::addRow("%d bits, Indexed%s", bits, isDecoded ? ", Decode" : "") << bits << 1 << true << isDecoded;
                }
            }
        }
    }
}

void RasterImageTest::formats()
{
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    QFETCH(bool, isIndexed);
    QFETCH(bool, isDecoded);

    // Another /Decode for each component; for the indices it is in the indices
    const int maximum = (1 << bits) - 1;
    std::vector<double> decode;
    for (int i = 0; i < componentCount; ++i)
    {
        const std::vector<double> range = !isDecoded ? std::vector<double>{ 0.0, 1.0 } : i == 0 ? std::vector<double>{ 1.0, 0.0 } : std::vector<double>{ 0.1 * i, 0.9 };
        decode.insert(decode.end(), range.cbegin(), range.cend());
    }
    if (isIndexed)
    {
        decode = isDecoded ? std::vector<double>{ double(maximum), 0.0 } : std::vector<double>{ 0.0, double(maximum) };
    }

    QByteArray space = getSpace(componentCount);
    std::vector<unsigned char> table;
    if (isIndexed)
    {
        for (int i = 0; i <= maximum; ++i)
        {
            table.insert(table.end(), { (unsigned char)(i * 255 / maximum), (unsigned char)((i * 91 + 13) % 256), (unsigned char)((i * 57 + 200) % 256) });
        }
        space = RasterTestPage::createIndexed("/DeviceRGB", table, 3);
    }
    const RasterTestImageData data = RasterTestImageData::createRandom(200, 90, bits, componentCount, space, 17, isDecoded ? "/Decode [" + RasterTestPage::numbers(decode) + "]" : QByteArray());
    RasterTestImageReference samples(data);
    const auto stored = samples.value;
    if (isIndexed)
    {
        samples.componentCount = 3;
        samples.value = [=](int x, int y, int component)
        {
            const int index = int(std::lround(stored(x, y, 0) * maximum));
            return table[size_t(isDecoded ? maximum - index : index) * 3 + size_t(component)] / 255.0;
        };
    }
    else
    {
        samples.value = [=](int x, int y, int component) { return decode[size_t(2 * component)] + stored(x, y, component) * (decode[size_t(2 * component) + 1] - decode[size_t(2 * component)]); };
    }

    // Reduced and enlarged on one page
    const int channelCount = samples.componentCount;
    const QRectF reducedBox(3.4, 5.3, 71.7, 33.1);
    const QRectF enlargedBox(2.0, 60.2, 511.0, 133.0);
    RasterTestPage page;
    page.setGroup("/CS " + getSpace(channelCount));
    const QByteArray image = page.addImage(data);
    page.add(drawImage(image, createMatrix(reducedBox, 0, false)) + drawImage(image, createMatrix(enlargedBox, 0, false)));
    const RasterImageTestReference reduced(samples, createMatrix(reducedBox, 0, false));
    const RasterImageTestReference enlarged(samples, createMatrix(enlargedBox, 0, false));
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        return getRounded(reducedBox).contains(x, y) ? reduced.getPixel(x, y) : getRounded(enlargedBox).contains(x, y) ? enlarged.getPixel(x, y) : getNothing(channelCount);
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::labImages()
{
    // The mean of L*, a* and b* of a pixel is computed here, /Decode limited to /Range for each sample. The color has to be that of a path filled by
    // these numbers.
    const QByteArray space = "[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-60 80 -100 50] >>]";
    const std::array<std::array<double, 2>, 3> ranges = { { { 0.0, 100.0 }, { -60.0, 80.0 }, { -100.0, 50.0 } } };
    for (const QByteArray& entries : { QByteArray(), QByteArray("/Decode [-40 100 20 180 50 -100]") })
    {
        const std::array<std::array<double, 2>, 3> decode = entries.isEmpty() ? ranges : std::array<std::array<double, 2>, 3>{ { { -40.0, 100.0 }, { 20.0, 180.0 }, { 50.0, -100.0 } } };
        const RasterTestImageData data = RasterTestImageData::createRandom(60, 48, 8, 3, space, 19, entries);
        RasterTestImageReference samples(data);
        samples.value = [&, stored = samples.value](int x, int y, int component)
        {
            const std::array<double, 2>& range = decode[size_t(component)];
            return std::clamp(range[0] + stored(x, y, component) * (range[1] - range[0]), ranges[size_t(component)][0], ranges[size_t(component)][1]);
        };
        std::array<RasterTestImage, 2> images;
        for (const bool isImage : { false, true })
        {
            RasterTestPage page;
            page.setGroup("/CS /DeviceRGB");
            if (isImage)
            {
                page.add(drawImage(page.addImage(data), createMatrix(QRectF(0.0, 0.0, 10.0, 8.0), 0, false)));
            }
            else
            {
                page.add(page.addColorSpace(space) + " cs ");
                for (int i = 0; i < 80; ++i)
                {
                    const int x = i % 10;
                    const int y = i / 10;
                    std::vector<double> color = samples.getMean(6 * x, 6 * (x + 1), 6 * y, 6 * (y + 1));
                    color.pop_back();
                    page.add(RasterTestPage::numbers(color) + " sc " + RasterTestPage::rect(QRectF(x, SIZE - 1 - y, 1.0, 1.0)) + "f ");
                }
            }
            images[isImage ? 1 : 0] = draw(page);
        }
        QVERIFY(images[0].isValid() && images[0].errors.isEmpty());
        const QString failure = compare(images[1], [&images](int x, int y) { return std::vector<double>{ images[0].getValue(x, y, 0), images[0].getValue(x, y, 1), images[0].getValue(x, y, 2), images[0].getValue(x, y, 3) }; }, 3e-4);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        QCOMPARE(images[0].getValue(9, 7, 3), 1.0f);
    }
}

void RasterImageTest::nearlyParallel()
{
    // An image turned by less than a thousandth of a pixel is parallel to the axes, its sides are rounded: 20.4 is the side of the pixel 20. A turn that
    // can be seen keeps the exact area.
    for (const bool isColumn : { false, true })
    {
        for (const double shift : { 0.0005, 0.002, -0.002 })
        {
            RasterTestPage page;
            page.setGroup("/CS /DeviceGray");
            const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() });
            page.add(drawImage(image, isColumn ? QTransform(shift, 100.0, 80.0, 0.0, 20.4, 30.0) : QTransform(80.0, 0.0, shift, -100.0, 20.4, 130.0)));
            page.add(drawImage(image, isColumn ? QTransform(0.0, 20.0, 80.0, shift, 100.4, 150.0) : QTransform(80.0, shift, 0.0, -20.0, 100.4, 170.0)));
            const RasterTestImage result = draw(page);
            QVERIFY(result.isValid() && result.errors.isEmpty());
            for (const QPoint& pixel : { QPoint(20, 80), QPoint(100, 160) })
            {
                const double alpha = result.getValue(pixel.x(), pixel.y(), 1);
                QVERIFY2(std::abs(alpha - (shift == 0.0005 ? 1.0 : 0.6)) < 0.003, qPrintable(QString("%1, %2: %3").arg(isColumn).arg(shift).arg(alpha)));
            }
        }
    }
}

void RasterImageTest::turnedNearest_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::newRow("30 degrees") << createTurnedMatrix(120.0, 90.0, 30.0);
    QTest::newRow("200 degrees") << createTurnedMatrix(120.0, 90.0, 200.0);
    QTest::newRow("mirrored") << createTurnedMatrix(-120.0, 90.0, 70.0);
    QTest::newRow("skewed") << createTurnedMatrix(110.0, 80.0, 0.0, 0.4);
    QTest::newRow("nearly parallel") << createTurnedMatrix(150.0, 120.0, 0.01);
}

void RasterImageTest::turnedNearest()
{
    // An enlarged image has the sample under the middle of the pixel, also in the pixels on its sides
    QFETCH(QTransform, matrix);
    const RasterTestImageData data = RasterTestImageData::createRandom(17, 13, 8, 3, "/DeviceRGB", 8);
    const RasterTestImageReference samples(data);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add(drawImage(page.addImage(data), matrix));
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid() && image.errors.isEmpty());

    const QTransform toImage = matrix.inverted();
    int checkedCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const QPointF middle = toImage.map(QPointF(x + 0.5, y + 0.5));
            const double column = middle.x() * samples.width;
            const double row = (1.0 - middle.y()) * samples.height;
            const bool isNearSide = std::abs(column - std::round(column)) < 1e-4 || std::abs(row - std::round(row)) < 1e-4;
            if (image.getValue(x, y, 3) == 0.0f || isNearSide)
            {
                continue;
            }
            for (int i = 0; i < 3; ++i)
            {
                const double expected = samples.value(int(std::clamp(std::floor(column), 0.0, samples.width - 1.0)), int(std::clamp(std::floor(row), 0.0, samples.height - 1.0)), i);
                QVERIFY2(std::abs(image.getValue(x, y, i) - expected) < 2e-5 + 1e-6 / image.getValue(x, y, 3), qPrintable(QString("[%1, %2]: %3, expected %4").arg(x).arg(y).arg(image.getValue(x, y, i)).arg(expected)));
            }
            ++checkedCount;
        }
    }
    QVERIFY2(std::abs(checkedCount - std::abs(matrix.determinant())) < 1000.0, qPrintable(QString::number(checkedCount)));
}

void RasterImageTest::turnedReduction_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QSize>("size");
    const QSize large(400, 300);
    QTest::newRow("30 degrees") << createTurnedMatrix(130.0, 90.0, 30.0) << large;
    QTest::newRow("135 degrees") << createTurnedMatrix(130.0, 90.0, 135.0) << large;
    QTest::newRow("mirrored") << createTurnedMatrix(-130.0, 90.0, 250.0) << large;
    QTest::newRow("skewed") << createTurnedMatrix(110.0, 80.0, 10.0, -0.5) << large;
    QTest::newRow("levels") << createTurnedMatrix(130.0, 90.0, 30.0) << QSize(2100, 1500);
    QTest::newRow("one direction") << createTurnedMatrix(130.0, 90.0, 30.0) << QSize(400, 3);
}

void RasterImageTest::turnedReduction()
{
    // The mean and the interpolation of a linear function are its value in the middle; this shows every shift. The red and the green change with the
    // columns and rows. The blue is a side between 0 and 1: a pixel of the picture is made only from the samples around it.
    QFETCH(QTransform, matrix);
    QFETCH(QSize, size);
    RasterTestImageData data;
    data.width = size.width();
    data.height = size.height();
    data.bitsPerComponent = 16;
    data.colorSpace = "/DeviceRGB";
    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            data.samples.insert(data.samples.end(), { (unsigned int)(std::lround((x + 0.5) / size.width() * 65535.0)), (unsigned int)(std::lround((y + 0.5) / size.height() * 65535.0)), 2 * x < size.width() ? 0u : 65535u });
        }
    }
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add(drawImage(page.addImage(data), matrix));
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid() && image.errors.isEmpty());

    const QTransform toImage = matrix.inverted();
    const double pixelX = std::hypot(toImage.m11(), toImage.m21());
    const double pixelY = std::hypot(toImage.m12(), toImage.m22());
    const bool isRowSampled = size.height() > 3;
    int checkedCount = 0;
    int sideCount = 0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const QPointF middle = toImage.map(QPointF(x + 0.5, y + 0.5));
            if (std::min(middle.x(), 1.0 - middle.x()) < 1.5 * pixelX || std::min(middle.y(), 1.0 - middle.y()) < 1.5 * pixelY)
            {
                continue;
            }
            const double row = 1.0 - middle.y();
            const std::array<double, 2> expected = { middle.x(), isRowSampled ? row : (std::floor(row * 3.0) + 0.5) / 3.0 };
            const bool isNearRow = !isRowSampled && std::abs(row * 3.0 - std::round(row * 3.0)) < 1e-4;
            for (int i = 0; i < (isNearRow ? 1 : 2); ++i)
            {
                // The samples are steps, not a line: a side of a cell inside of a sample changes the mean by at most 1 / 8 of the step over the samples in the
                // cell. A level has an error too, the change in a pixel by 1 / (2 r) for r samples of the level in it.
                const double sampleCount = i == 0 ? size.width() : size.height();
                const double pixelSize = i == 0 ? pixelX : pixelY;
                const double tolerance = size.width() > 1000 ? pixelSize / 4.0 : 2e-5 + 1.0 / (8.0 * sampleCount * sampleCount * pixelSize);
                QVERIFY2(std::abs(image.getValue(x, y, i) - expected[size_t(i)]) < tolerance, qPrintable(QString("[%1, %2], %3: %4, expected %5").arg(x).arg(y).arg(i).arg(image.getValue(x, y, i)).arg(expected[size_t(i)])));
            }
            const double distance = (middle.x() - 0.5) / pixelX;
            if (std::abs(distance) > 2.0)
            {
                QCOMPARE(image.getValue(x, y, 2), distance < 0.0 ? 0.0f : 1.0f);
            }
            else
            {
                ++sideCount;
            }
            ++checkedCount;
        }
    }
    QVERIFY(checkedCount > 5000);
    QVERIFY(sideCount > 100);
}

void RasterImageTest::largeReduction_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<double>("tolerance");
    // A pixel is made from whole samples of the levels, so the mean is exact
    QTest::newRow("8 bits, 16 x 16") << 8 << QSize(16, 16) << 3e-5;
    QTest::newRow("8 bits, 64 x 32") << 8 << QSize(64, 32) << 3e-5;
    QTest::newRow("8 bits, 64 x 2") << 8 << QSize(64, 2) << 3e-5;
    QTest::newRow("1 bit, 32 x 32") << 1 << QSize(32, 32) << 3e-5;
    QTest::newRow("1 bit, 64 x 128") << 1 << QSize(64, 128) << 3e-5;
    QTest::newRow("1 bit, 128 x 1") << 1 << QSize(128, 1) << 3e-5;
}

void RasterImageTest::largeReduction()
{
    QFETCH(int, bits);
    QFETCH(QSize, size);
    QFETCH(double, tolerance);
    const QRectF box(30.0, 40.0, 20.0, 12.0);
    const RasterTestImageData data = RasterTestImageData::createRandom(20 * size.width(), 12 * size.height(), bits, 1, "/DeviceGray", 3);
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addImage(data), createMatrix(box, 0, false)));
    const RasterImageTestReference reference{ RasterTestImageReference(data), createMatrix(box, 0, false) };
    const QString failure = compare(draw(page), [&](int x, int y) { return getRounded(box).contains(x, y) ? reference.getPixel(x, y) : getNothing(1); }, tolerance);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::smoothImages_data()
{
    QTest::addColumn<bool>("isImage");
    QTest::addColumn<bool>("isMask");
    QTest::addColumn<bool>("isSetting");
    QTest::newRow("nothing") << false << false << false;
    QTest::newRow("image") << true << false << false;
    QTest::newRow("mask") << false << true << false;
    QTest::newRow("both") << true << true << false;
    QTest::newRow("setting") << false << false << true;
}

void RasterImageTest::smoothImages()
{
    // /Interpolate of the image and of its mask belongs to each of them, the setting to both. A reduction is always the mean.
    QFETCH(bool, isImage);
    QFETCH(bool, isMask);
    QFETCH(bool, isSetting);
    const QByteArray interpolate = "/Interpolate true ";
    const QTransform imageMatrix = createMatrix(QRectF(10.3, 12.4, 90.5, 70.8), 0, false);
    const QTransform reducedMatrix = createMatrix(QRectF(120.0, 12.0, 5.5, 3.5), 0, false);
    const QTransform stencilMatrix = createMatrix(QRectF(10.0, 110.0, 80.0, 60.0), 1, false);
    const QTransform turnedMatrix = QTransform(60.0, 20.0, 20.0, -60.0, 110.0, 130.0);
    const RasterTestImageData mask = RasterTestImageData::createRandom(5, 7, 8, 1, "/DeviceGray", 6, isMask ? interpolate : QByteArray());
    const RasterTestImageData stencil = RasterTestImageData::createRandom(6, 4, 1, 1, QByteArray(), 7, (isImage ? interpolate : QByteArray()) + "/ImageMask true");
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    const RasterTestImageData data = RasterTestImageData::createRandom(9, 8, 8, 3, "/DeviceRGB", 5, (isImage ? interpolate : QByteArray()) + "/SMask " + page.addImageObject(mask));
    const RasterTestImageData turned = RasterTestImageData::createRandom(4, 5, 8, 3, "/DeviceRGB", 9, isImage ? interpolate : QByteArray());
    const QByteArray image = page.addImage(data);
    page.add("0.2 0.4 0.6 rg " + drawImage(image, imageMatrix) + drawImage(image, reducedMatrix) + drawImage(page.addImage(stencil), stencilMatrix) + drawImage(page.addImage(turned), turnedMatrix));
    const RasterTestImage result = draw(page, [isSetting](Settings& settings) { settings.smoothImages = isSetting; });

    const RasterTestImageReference maskSamples(mask);
    const auto getImagePixel = [&](const QTransform& matrix, bool isWeighted, int x, int y)
    {
        // The colors of a sample are weighted by the mask, if more of them are used
        RasterTestImageReference samples(data);
        if (isWeighted)
        {
            samples.weight = createWeights(maskSamples, data.width, data.height);
        }
        std::vector<double> pixel = RasterImageTestReference(samples, matrix, isImage || isSetting).getPixel(x, y);
        pixel.back() = RasterImageTestReference(maskSamples, matrix, isMask || isSetting).getPixel(x, y).front();
        return pixel;
    };
    const RasterImageTestReference stencilReference(createMaskReference(stencil, true), stencilMatrix, isImage || isSetting);
    const QString failure = compare(result, [&](int x, int y)
    {
        if (x >= 110 && y > 40)
        {
            // Below
            std::vector<double> pixel;
            for (int i = 0; i < 4; ++i)
            {
                pixel.push_back(result.getValue(x, y, i));
            }
            return pixel;
        }
        if (getRounded(QRectF(10.3, 12.4, 90.5, 70.8)).contains(x, y))
        {
            return getImagePixel(imageMatrix, isImage || isSetting, x, y);
        }
        if (getRounded(QRectF(120.0, 12.0, 5.5, 3.5)).contains(x, y))
        {
            return getImagePixel(reducedMatrix, true, x, y);
        }
        return QRect(10, 110, 80, 60).contains(x, y) ? std::vector<double>{ 0.2, 0.4, 0.6, stencilReference.getPixel(x, y).front() } : getNothing(3);
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // The turned image: the interpolation of the four samples around the middle of the pixel
    const RasterTestImageReference turnedSamples(turned);
    const QTransform toImage = turnedMatrix.inverted();
    for (int y = 60; y < SIZE; ++y)
    {
        for (int x = 105; x < SIZE; ++x)
        {
            const QPointF middle = toImage.map(QPointF(x + 0.5, y + 0.5));
            const double alpha = result.getValue(x, y, 3);
            if (alpha < 0.01)
            {
                continue;
            }
            const double column = middle.x() * 4.0;
            const double row = (1.0 - middle.y()) * 5.0;
            const auto getSample = [&](double sampleX, double sampleY, int i) { return turnedSamples.value(int(std::clamp(std::floor(sampleX), 0.0, 3.0)), int(std::clamp(std::floor(sampleY), 0.0, 4.0)), i); };
            for (int i = 0; i < 3; ++i)
            {
                double expected = getSample(column, row, i);
                if (isImage || isSetting)
                {
                    const double fractionX = column - 0.5 - std::floor(column - 0.5);
                    const double fractionY = row - 0.5 - std::floor(row - 0.5);
                    expected = (1.0 - fractionY) * ((1.0 - fractionX) * getSample(column - 0.5, row - 0.5, i) + fractionX * getSample(column + 0.5, row - 0.5, i)) +
                               fractionY * ((1.0 - fractionX) * getSample(column - 0.5, row + 0.5, i) + fractionX * getSample(column + 0.5, row + 0.5, i));
                }
                else if (std::abs(column - std::round(column)) < 1e-4 || std::abs(row - std::round(row)) < 1e-4)
                {
                    continue;
                }
                QVERIFY2(std::abs(result.getValue(x, y, i) - expected) < 3e-5 + 1e-6 / alpha, qPrintable(QString("[%1, %2]: %3, expected %4").arg(x).arg(y).arg(result.getValue(x, y, i)).arg(expected)));
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The area of the image
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::strips_data()
{
    QTest::addColumn<int>("quarters");
    QTest::addColumn<bool>("isClipped");
    for (int i = 0; i < 4; ++i)
    {
        QTest::addRow("%d degrees", 90 * i) << i << false;
        QTest::addRow("%d degrees, clipped", 90 * i) << i << true;
    }
}

void RasterImageTest::strips()
{
    // Strips of an image with common sides anywhere in a pixel have neither a gap nor an overlap: with ca 0.5 the alpha is 0.5 everywhere, a gap has
    // 0 and an overlap 0.75. So it is also for strips clipped by their own outlines.
    QFETCH(int, quarters);
    QFETCH(bool, isClipped);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    const std::vector<double> sides = { 10.2, 15.5, 20.7, 33.5, 47.4999, 60.1, 60.6, 77.0, 91.3 };
    const bool isTurned = quarters % 2 != 0;
    QByteArray content = page.addState("/ca 0.5") + " gs ";
    std::vector<unsigned int> colors;
    for (size_t i = 0; i + 1 < sides.size(); ++i)
    {
        const QRectF strip(QPointF(20.4, sides[i]), QPointF(150.3, sides[i + 1]));
        const QRectF box = isTurned ? QRectF(strip.top(), strip.left(), strip.height(), strip.width()) : strip;
        colors.push_back((unsigned int)(25 * (i + 1)));
        RasterTestImageData data{ 3, 1, 8, "/DeviceRGB", { colors.back(), 0, 0, colors.back(), 0, 0, colors.back(), 0, 0 }, QByteArray() };
        content += "q " + (isClipped ? RasterTestPage::rect(QRectF(box.left(), SIZE - box.bottom(), box.width(), box.height())) + "W n " : QByteArray());
        content += drawImage(page.addImage(data), createMatrix(box, quarters, false)) + "Q ";
    }
    page.add(content);
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        const int along = isTurned ? y : x;
        const int across = isTurned ? x : y;
        for (size_t i = 0; along >= 20 && along < 150 && i + 1 < sides.size(); ++i)
        {
            if (across >= std::floor(sides[i] + 0.5) && across < std::floor(sides[i + 1] + 0.5))
            {
                return std::vector<double>{ colors[i] / 255.0, 0.0, 0.0, 0.5 };
            }
        }
        return getNothing(3);
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::thinStrips_data()
{
    QTest::addColumn<int>("quarters");
    QTest::addColumn<double>("size");
    QTest::addColumn<bool>("isReversed");
    QTest::addColumn<QByteArray>("type");
    for (int i = 0; i < 4; ++i)
    {
        QTest::addRow("0.37 px, %d degrees", 90 * i) << i << 0.37 << (i >= 2) << QByteArray("image");
    }
    QTest::newRow("0.024 px") << 0 << 0.024 << false << QByteArray("image");
    QTest::newRow("0.9 px") << 0 << 0.9 << true << QByteArray("image");
    QTest::newRow("clipped by the outlines") << 0 << 0.37 << false << QByteArray("clipped");
    QTest::newRow("stencils") << 0 << 0.37 << false << QByteArray("stencil");
    QTest::newRow("stencils side by side") << 1 << 0.37 << true << QByteArray("stencil");
    QTest::newRow("very thin stencils") << 0 << 0.003 << false << QByteArray("stencil");
}

void RasterImageTest::thinStrips()
{
    // A page with ca 0.5 divided into strips thinner than a pixel, painted from any end: a pixel is the mean of what the strips have in it, with one
    // alpha. One by one they would make stripes. The sides are exact. The producer has rounded the matrices to 3 places.
    QFETCH(int, quarters);
    QFETCH(double, size);
    QFETCH(bool, isReversed);
    QFETCH(QByteArray, type);
    const bool isTurned = quarters % 2 != 0;
    const bool isStencil = type == "stencil";
    const int count = int(60.0 / size);
    const double unit = size < 0.01 ? 1e6 : 1000.0;
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    std::array<QByteArray, 2> images;
    for (unsigned int i = 0; i < 2; ++i)
    {
        // Two columns of samples; the second one is not painted in every second stencil
        images[i] = page.addImage(isStencil ? RasterTestImageData{ 2, 1, 1, "", { 0, i }, "/ImageMask true" } : RasterTestImageData{ 2, 1, 8, "/DeviceGray", { 51 + 102 * i, 255 }, QByteArray() });
    }
    page.add(page.addState("/ca 0.5") + " gs 0.4 g ");
    const auto getSide = [size, unit](int index) { return 30.0 + std::round(index * size * unit) / unit; };
    for (int i = 0; i < count; ++i)
    {
        const int index = isReversed ? count - 1 - i : i;
        const QRectF strip(QPointF(20.0, getSide(index)), QPointF(150.0, getSide(index + 1)));
        const QRectF box = isTurned ? QRectF(strip.top(), strip.left(), strip.height(), strip.width()) : strip;
        const QByteArray clip = type == "clipped" ? RasterTestPage::rect(QRectF(box.left(), SIZE - box.bottom(), box.width(), box.height())) + "W n " : QByteArray();
        page.add("q " + clip + drawImage(images[size_t(index % 2)], createMatrix(box, quarters, false)) + "Q ");
    }

    // The part of the strips with the first image in each pixel
    std::vector<double> parts(SIZE, 0.0);
    std::vector<double> sums(SIZE, 0.0);
    for (int i = 0; i < count; ++i)
    {
        for (int pixel = int(std::floor(getSide(i))); pixel < getSide(i + 1); ++pixel)
        {
            const double part = std::min(getSide(i + 1), pixel + 1.0) - std::max(getSide(i), double(pixel));
            sums[size_t(pixel)] += part;
            parts[size_t(pixel)] += i % 2 == 0 ? part : 0.0;
        }
    }
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        const int along = isTurned ? y : x;
        const int across = isTurned ? x : y;
        const double coverage = along >= 20 && along < 150 ? std::min(sums[size_t(across)], 1.0) : 0.0;
        const double part = coverage > 0.0 ? parts[size_t(across)] / sums[size_t(across)] : 0.0;
        // The first column is at the top for 90 degrees and at the bottom for 270 degrees
        const bool isFirst = quarters == 0 || quarters == 1 ? along < 85 : along >= 85;
        return isStencil ? std::vector<double>{ 0.4, 0.5 * coverage * (isFirst ? 1.0 : part) } : std::vector<double>{ isFirst ? 0.2 * part + 0.6 * (1.0 - part) : 1.0, 0.5 * coverage };
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::thinNeighbors_data()
{
    QTest::addColumn<QByteArray>("neighborState");
    QTest::addColumn<QByteArray>("neighborEntries");
    QTest::addColumn<bool>("isBetween");
    QTest::addColumn<QRectF>("neighbor");
    QTest::addColumn<double>("coverage");
    // A black strip from 30 to 30.45 has no middle of a pixel. The picture above it is joined, unless it would be another object: then the strip keeps its
    // exact area, whatever is painted before and after it.
    const QRectF above(20.0, 10.0, 100.0, 20.0);
    const QByteArray none;
    QTest::newRow("alone") << none << none << false << QRectF() << 0.45;
    QTest::newRow("ca 0") << QByteArray("/ca 0") << none << false << above << 0.45;
    QTest::newRow("ca 0.1") << QByteArray("/ca 0.1") << none << false << above << 0.45;
    QTest::newRow("blend mode") << QByteArray("/BM /Multiply") << none << false << above << 0.45;
    QTest::newRow("AIS") << QByteArray("/AIS true") << none << false << above << 0.45;
    QTest::newRow("overprint") << QByteArray("/op true") << none << false << above << 0.45;
    QTest::newRow("soft mask of the state") << QByteArray("MASK") << none << false << above << 0.45;
    QTest::newRow("SMask") << none << QByteArray("SMASK") << false << above << 0.45;
    QTest::newRow("color key") << none << QByteArray("/Mask [255 255]") << false << above << 0.45;
    QTest::newRow("clip") << QByteArray("CLIP") << none << false << above << 0.45;
    QTest::newRow("stencil") << none << QByteArray("/ImageMask true") << false << above << 0.45;
    QTest::newRow("an object between") << none << none << true << above << 0.45;
    QTest::newRow("a gap") << none << none << false << QRectF(20.0, 9.8, 100.0, 20.0) << 0.45;
    QTest::newRow("another width") << none << none << false << QRectF(20.0, 10.0, 90.0, 20.0) << 0.45;
    QTest::newRow("another place") << none << none << false << QRectF(30.0, 10.0, 100.0, 20.0) << 0.45;

    // Joined, all of it is an image from 10 to 30.45. The rounding of its side to 30 would hide the strip, so the side is exact.
    QTest::newRow("joined") << none << none << false << above << 0.45;
}

void RasterImageTest::thinNeighbors()
{
    QFETCH(QByteArray, neighborState);
    QFETCH(QByteArray, neighborEntries);
    QFETCH(bool, isBetween);
    QFETCH(QRectF, neighbor);
    QFETCH(double, coverage);
    for (const bool isFirst : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const bool isStencil = neighborEntries.contains("ImageMask");
        QByteArray entries = neighborEntries;
        if (entries == "SMASK")
        {
            entries = "/SMask " + page.addImageObject(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
        }
        const QByteArray state = neighborState == "MASK" ? page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0 g 0 0 1 1 re f", true, false, "/DeviceGray"))) + " gs " :
                                 neighborState == "CLIP" ? QByteArray("0 180 200 20 re W n ") : neighborState.isEmpty() ? QByteArray() : page.addState(neighborState) + " gs ";
        const QByteArray picture = page.addImage(RasterTestImageData{ 1, 1, isStencil ? 1 : 8, isStencil ? "" : "/DeviceGray", { isStencil ? 0u : 255u }, entries });
        const QByteArray neighborContent = neighbor.isNull() ? QByteArray() : "q 1 g " + state + drawImage(picture, createMatrix(neighbor, 0, false)) + "Q ";
        const QByteArray between = isBetween ? "0 0 1 1 re f " : "";
        const QByteArray strip = drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() }), createMatrix(QRectF(20.0, 30.0, 100.0, 0.45), 0, false));
        page.add(isFirst ? neighborContent + between + strip : strip + between + neighborContent);
        const RasterTestImage image = draw(page);
        QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
        const double alpha = image.getValue(115, 30, 1);
        QVERIFY2(std::abs(alpha - coverage) < 1e-5, qPrintable(QString("%1: %2").arg(isFirst).arg(alpha)));
        QVERIFY(std::abs(image.getValue(115, 30, 0)) < 1e-6f);
    }
}

void RasterImageTest::joinedStrips()
{
    // Nothing is lost in joined images: a line of 0.45 px under a photograph has its part of the pixel; so it is also with a blend mode, the overprint and
    // for two layers of strips, one over the other
    const QRectF above(20.0, 10.0, 100.0, 20.55);
    const QRectF line(20.0, 30.55, 100.0, 0.4);
    const QRectF below(20.0, 30.95, 100.0, 10.0);
    const auto getPixel = [&](const QByteArray& state, int layerCount, bool isReversed)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray white = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() });
        const QByteArray gray = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        page.add("0.5 g 0 0 200 200 re f " + (state.isEmpty() ? QByteArray() : page.addState(state) + " gs "));
        std::vector<QByteArray> strips = { drawImage(white, createMatrix(above, 0, false)), drawImage(gray, createMatrix(line, 0, false)), drawImage(white, createMatrix(below, 0, false)) };
        if (isReversed)
        {
            std::reverse(strips.begin(), strips.end());
        }
        for (int i = 0; i < 3 * layerCount; ++i)
        {
            page.add(strips[size_t(i % 3)]);
        }
        const RasterTestImage image = draw(page);
        return image.errors.isEmpty() ? double(image.getValue(50, 30, 0)) : -1.0;
    };

    // The same at each of the sides: a line of 0.35 px, which has no middle of a pixel, is painted at the side of a photograph by its area. The other
    // sides are rounded.
    const QRectF photograph(19.9, 39.9, 100.2, 60.2);
    const std::array<std::pair<QRectF, QPoint>, 4> lines = { { { QRectF(19.9, 39.55, 100.2, 0.35), QPoint(50, 39) }, { QRectF(19.9, 100.1, 100.2, 0.35), QPoint(50, 100) },
                                                                { QRectF(19.55, 39.9, 0.35, 60.2), QPoint(19, 50) }, { QRectF(120.1, 39.9, 0.35, 60.2), QPoint(120, 50) } } };
    for (const auto& [side, pixel] : lines)
    {
        const bool isRow = side.width() > side.height();
        for (const bool isFirst : { false, true })
        {
            RasterTestPage page;
            page.setGroup("/CS /DeviceGray");
            const QByteArray content = drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() }), createMatrix(photograph, 0, false));
            const QByteArray lineContent = drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() }), createMatrix(side, 0, false));
            page.add(isFirst ? lineContent + content : content + lineContent);
            const RasterTestImage image = draw(page);
            const QRectF area = side.united(photograph).intersected(QRectF(pixel, QSizeF(1.0, 1.0)));
            const double coverage = isRow ? area.height() : area.width();
            QVERIFY2(std::abs(image.getValue(pixel.x(), pixel.y(), 1) - coverage) < 1e-5, qPrintable(QString("%1, %2: %3, expected %4").arg(pixel.x()).arg(pixel.y()).arg(image.getValue(pixel.x(), pixel.y(), 1)).arg(coverage)));
            QVERIFY(std::abs(image.getValue(pixel.x(), pixel.y(), 0) - 0.1 / 0.45) < 1e-5);
            QCOMPARE(image.getValue(60, 60, 1), 1.0f);
        }
    }

    const double mean = 0.55 + 0.4 * 0.2 + 0.05;
    for (const bool isReversed : { false, true })
    {
        const auto isNear = [&](const QByteArray& state, int layerCount, double expected) { return std::abs(getPixel(state, layerCount, isReversed) - expected) < 1e-5; };
        QVERIFY(isNear("", 1, mean));
        QVERIFY(isNear("/BM /Multiply", 1, 0.5 * mean));
        QVERIFY(isNear("/op true", 1, mean));
        QVERIFY(isNear("/ca 0.5", 1, 0.25 + 0.5 * mean));
        QVERIFY(isNear("/ca 0.5", 2, 0.125 + 0.75 * mean));
    }
}

void RasterImageTest::overprintedStrips()
{
    // With the overprint, images with other components are not one object: a gray strip keeps nothing here, a strip of Orange keeps CMYK
    RasterTestPage page;
    page.setGroup("/CS /DeviceCMYK");
    const QByteArray ink = RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 });
    page.add("0.6 0 0 0 k 0 0 200 200 re f " + page.addState("/op true") + " gs ");
    page.add(drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, ink, { 255 }, QByteArray() }), createMatrix(QRectF(20.0, 10.0, 100.0, 20.0), 0, false)));
    page.add(drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() }), createMatrix(QRectF(20.0, 30.0, 100.0, 0.4), 0, false)));
    RasterTestDrawOptions options;
    options.spotInks = { "Orange" };
    const RasterTestImage image = draw(page, SettingsFunction(), Kind::PageGroup, options);
    QVERIFY(image.isValid() && image.errors.isEmpty());

    // The channels are C, M, Y, K, Orange and the alpha
    QVERIFY(std::abs(image.getValue(50, 20, 0) - 0.6f) < 1e-5f && image.getValue(50, 20, 4) == 1.0f);
    QVERIFY(std::abs(image.getValue(50, 30, 0) - 0.36f) < 1e-5f && std::abs(image.getValue(50, 30, 3) - 0.4f) < 1e-5f && image.getValue(50, 30, 4) == 0.0f);
}

void RasterImageTest::manyStrips()
{
    // 100,000 strips of 0.0005 px are one element, and the alpha is that of one image
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    QByteArray content = page.addState("/ca 0.5") + " gs ";
    for (int i = 0; i < 100000; ++i)
    {
        content += drawImage(image, createMatrix(QRectF(20.0, 30.0 + 0.0005 * i, 100.0, 0.0005), 0, false));
    }
    page.add(content);
    const PDFDocument document = page.build();
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    QCOMPARE(drawer.createPage(document, 0, RasterTestDrawOptions()).drawList->getElementCount(), 1);
    const QString failure = compare(drawer.draw(document, 0, RasterTestDrawOptions()), [](int x, int y) { return std::vector<double>{ 0.2, QRect(20, 30, 100, 50).contains(x, y) ? 0.5 : 0.0 }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::transparentStrips_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<double>("size");
    QTest::addColumn<double>("gap");
    for (const double size : { 0.3, 0.72, 0.9 })
    {
        for (const char* type : { "SMask", "clip", "key", "tiling", "shading", "intents", "alphas", "soft and plain" })
        {
            QTest::addRow("%s, %.2f px", type, size) << QByteArray(type) << size << 0.0;
        }
    }
    QTest::newRow("gaps") << QByteArray("plain") << 0.4 << 0.04;
    QTest::newRow("large gaps") << QByteArray("plain") << 0.4 << 0.7;
}

void RasterImageTest::transparentStrips()
{
    // A transparent black picture in strips has the same alpha everywhere, however it is made transparent
    QFETCH(QByteArray, type);
    QFETCH(double, size);
    QFETCH(double, gap);
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray mask = page.addImageObject(RasterTestImageData{ 1, 1, 16, "/DeviceGray", { 32768 }, QByteArray() });
    const auto addImage = [&page](const QByteArray& entries) { return page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, entries }); };
    const QByteArray plain = addImage("");
    const QByteArray soft = addImage("/SMask " + mask);
    const QByteArray key = addImage("/Mask [5 9]");
    const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
    const QByteArray half = page.addState("/ca 0.5") + " gs ";
    const QByteArray whole = page.addState("/ca 1") + " gs ";
    QByteArray content = type == "SMask" || type == "alphas" || type == "soft and plain" ? QByteArray() : half;
    if (type == "tiling")
    {
        content += "/Pattern cs " + page.addTilingPattern("0 g 0 0 20 20 re f", QRectF(0, 0, 20, 20), 20.0, 20.0) + " scn ";
    }
    if (type == "shading")
    {
        content += "/Pattern cs " + page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0.0 }, { 0.0 })) + " scn ";
    }
    const int count = int(100.0 / (size + gap));
    for (int i = 0; i < count; ++i)
    {
        const QByteArray strip = drawImage(type == "SMask" || (type == "soft and plain" && i % 2 == 0) ? soft : type == "key" ? key : type == "tiling" || type == "shading" ? stencil : plain,
                                           createMatrix(QRectF(20.0, 30.0 + i * (size + gap), 100.0, size), 0, false));
        const QByteArray prefix = type == "clip" ? QByteArray("25.5 10 80 160 re W n ") : type == "intents" ? QByteArray(i % 2 == 0 ? "/Perceptual ri " : "/Saturation ri ") :
                                  type == "soft and plain" ? (i % 2 == 0 ? whole : half) : type == "alphas" ? page.addState(i % 2 == 0 ? "/ca 0.5" : "/ca 0.500001") + " gs " : QByteArray();
        content += "q " + prefix + strip + "Q ";
    }
    page.add(content);
    const RasterTestImage image = draw(page);
    QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
    const QRectF area = type == "clip" ? QRectF(25.5, 30.0, 80.0, 100.0) : QRectF(20.0, 30.0, 100.0, 100.0);
    for (int y = 0; y < SIZE; ++y)
    {
        double coverage = 0.0;
        for (int i = 0; i < count; ++i)
        {
            const double begin = 30.0 + i * (size + gap);
            coverage += std::max(std::min(begin + size, y + 1.0) - std::max(begin, double(y)), 0.0);
        }
        for (int x = 0; x < SIZE; ++x)
        {
            const double column = std::max(std::min(area.right(), x + 1.0) - std::max(area.left(), double(x)), 0.0);
            QVERIFY2(std::abs(image.getValue(x, y, 1) - 0.5 * coverage * column) < 2e-5, qPrintable(QString("[%1, %2]: %3, expected %4").arg(x).arg(y).arg(image.getValue(x, y, 1)).arg(0.5 * coverage * column)));
        }
    }
}

void RasterImageTest::stripsInTriangle()
{
    // Strips under a clip, which is not a rectangle, give the picture of one image under it: its smooth side is counted once
    std::array<RasterTestImage, 2> images;
    for (const bool isDivided : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        page.add(page.addState("/ca 0.5") + " gs 20 170 m 120 160 l 60 70 l h W n ");
        const int count = isDivided ? 125 : 1;
        for (int i = 0; i < count; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(20.0, 30.0 + 100.0 / count * i, 100.0, 100.0 / count), 0, false)));
        }
        images[isDivided ? 1 : 0] = draw(page);
        QVERIFY(images[isDivided ? 1 : 0].isValid() && images[isDivided ? 1 : 0].errors.isEmpty());
    }
    const QString failure = compare(images[1], [&images](int x, int y) { return std::vector<double>{ images[0].getValue(x, y, 0), images[0].getValue(x, y, 1) }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    QVERIFY(images[0].getValue(60, 60, 1) == 0.5f && images[0].getValue(20, 100, 1) == 0.0f);
}

void RasterImageTest::widerStrips()
{
    // Each strip has its own sides
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    for (int i = 0; i < 200; ++i)
    {
        page.add(drawImage(image, createMatrix(QRectF(20.0, 90.0 + 0.3 * i, 40.0 + 0.04 * i, 0.3), 0, false)));
    }
    const RasterTestImage result = draw(page);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    for (int y = 90; y < 150; ++y)
    {
        double width = 0.0;
        double expected = 0.0;
        for (int i = 0; i < 200; ++i)
        {
            expected += std::max(std::min(90.0 + 0.3 * (i + 1), y + 1.0) - std::max(90.0 + 0.3 * i, double(y)), 0.0) * (40.0 + 0.04 * i);
        }
        for (int x = 0; x < SIZE; ++x)
        {
            width += result.getValue(x, y, 1);
        }
        QVERIFY2(std::abs(width - expected) < 1e-3, qPrintable(QString("%1: %2, expected %3").arg(y).arg(width).arg(expected)));
    }
}

void RasterImageTest::randomStrips_data()
{
    QTest::addColumn<int>("seed");
    QTest::addColumn<bool>("isSeparated");
    for (int i = 0; i < 40; ++i)
    {
        QTest::addRow("run %d", i) << i << false;
    }
    for (int i = 0; i < 20; ++i)
    {
        QTest::addRow("run %d, separated", i) << 1000 + i << true;
    }
}

void RasterImageTest::randomStrips()
{
    // Images beside each other in any order, with any sizes, gaps, masks, opacities and clips, with a strip thinner than a pixel among them. Their
    // areas do not overlap, so the alpha of a pixel is the sum of the parts of the areas times the opacities, and the color times alpha is the sum of the
    // colors multiplied by them.
    //
    // Images that cannot be one object (AIS is not the same here, which has no effect on their picture) are composited one over another: with the opacity
    // a at most, k of them in a pixel can have the alpha smaller by a^2 / 2 (the sum of the products of their parts), but never larger.
    QFETCH(int, seed);
    QFETCH(bool, isSeparated);
    std::mt19937 generator{ unsigned(seed) };
    const auto random = [&generator](double minimum, double maximum) { return std::uniform_real_distribution<double>(minimum, maximum)(generator); };
    for (int run = 0; run < 12; ++run)
    {
        struct Item
        {
            QRectF area;
            double color = 0.0;
            double opacity = 1.0;
        };
        std::vector<Item> items;
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        page.add("0.2 g ");
        const bool isRow = generator() % 2 == 0;
        const bool isReversed = generator() % 2 == 0;
        const bool isStencil = generator() % 3 == 0;
        const int clipType = int(generator() % 4);
        const double thickness = generator() % 2 == 0 ? 0.9 : 4.0;
        const QRectF commonClip(random(20.0, 40.0), random(20.0, 40.0), random(60.0, 120.0), random(60.0, 120.0));
        std::vector<QByteArray> contents;
        const int count = 2 + int(generator() % 60);
        double position = random(10.0, 60.0);
        bool isThin = false;
        for (int i = 0; i < count; ++i)
        {
            const double length = random(0.03, thickness);
            const double begin = random(10.0, 50.0);
            const double end = random(90.0, 190.0);
            const QRectF box = isRow ? QRectF(begin, position, end - begin, length) : QRectF(position, begin, length, end - begin);
            position += length + (generator() % 3 == 0 ? random(0.0, 0.9) : 0.0);
            if (position > 190.0)
            {
                break;
            }

            Item item;
            const unsigned int sample = generator() % 256;
            item.color = isStencil ? 0.2 : sample / 255.0;
            const double alpha = generator() % 2 == 0 ? 0.5 : int(random(0.0, 100.0)) / 100.0;
            item.opacity = alpha;
            RasterTestImageData data{ 1, 1, 8, "/DeviceGray", { sample }, QByteArray() };
            if (isStencil)
            {
                const unsigned int bit = generator() % 4 == 0 ? 1 : 0;
                data = RasterTestImageData{ 1, 1, 1, "", { bit }, "/ImageMask true" };
                item.opacity *= bit == 0 ? 1.0 : 0.0;
            }
            else
            {
                const unsigned int mask = generator() % 256;
                switch (generator() % 5)
                {
                    case 0:
                        data.entries = "/SMask " + page.addImageObject(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { mask }, QByteArray() });
                        item.opacity *= mask / 255.0;
                        break;
                    case 1:
                        data.entries = "/Mask " + page.addImageObject(RasterTestImageData{ 1, 1, 1, "", { mask % 2 }, "/ImageMask true" });
                        item.opacity *= mask % 2 == 0 ? 1.0 : 0.0;
                        break;
                    case 2:
                        data.entries = "/Mask [100 200]";
                        item.opacity *= sample >= 100 && sample <= 200 ? 0.0 : 1.0;
                        break;
                    default:
                        break;
                }
            }

            // No clip, a common one, its own outline, and its own one that cuts a side
            const QRectF ownClip = box.adjusted(isRow ? 7.3 : 0.0, isRow ? 0.0 : 7.3, 0.0, 0.0);
            const QRectF clip = clipType == 1 ? commonClip : clipType == 2 ? box : ownClip;
            item.area = clipType == 0 ? box : box.intersected(clip);
            const std::pair<double, double> sides = isRow ? std::pair<double, double>(item.area.top(), item.area.bottom()) : std::pair<double, double>(item.area.left(), item.area.right());
            isThin = isThin || (!item.area.isEmpty() && std::floor(sides.first + 0.499) >= std::floor(sides.second + 0.501));
            items.push_back(item);
            const QByteArray clipContent = clipType == 0 ? QByteArray() : RasterTestPage::rect(QRectF(clip.left(), SIZE - clip.bottom(), clip.width(), clip.height())) + "W n ";
            const QByteArray state = page.addState("/ca " + RasterTestPage::number(alpha) + (isSeparated && i % 2 == 0 ? " /AIS true" : " /AIS false")) + " gs ";
            contents.push_back("q " + clipContent + state + drawImage(page.addImage(data), createMatrix(box, 0, false)) + "Q ");
        }
        if (!isThin)
        {
            // The sides are rounded then
            continue;
        }
        if (isReversed)
        {
            std::reverse(contents.begin(), contents.end());
        }
        std::for_each(contents.cbegin(), contents.cend(), [&page](const QByteArray& content) { page.add(content); });

        const RasterTestImage image = draw(page);
        QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                double alpha = 0.0;
                double color = 0.0;
                double maximum = 0.0;
                for (const Item& item : items)
                {
                    const QRectF common = item.area.intersected(QRectF(x, y, 1.0, 1.0));
                    if (common.isEmpty())
                    {
                        continue;
                    }
                    const double part = common.width() * common.height() * item.opacity;
                    alpha += part;
                    color += part * item.color;
                    maximum = std::max(maximum, item.opacity);
                }
                const double value = image.getValue(x, y, 1);
                const double valueColor = value * image.getValue(x, y, 0);
                const double tolerance = isSeparated ? 0.5 * maximum * maximum : 0.0;
                if (value > alpha + 3e-5 || value < alpha - tolerance - 3e-5 || std::abs(valueColor - color) > tolerance + 3e-5 || (alpha > 0.01 && value == 0.0))
                {
                    QFAIL(qPrintable(QString("Run %1, [%2, %3]: alpha %4, expected %5, color times alpha %6, expected %7").arg(run).arg(x).arg(y).arg(value).arg(alpha).arg(valueColor).arg(color)));
                }
            }
        }
    }
}

void RasterImageTest::canceledStrips()
{
    // The search of the strips asks for each of them, the creation of their source after each 64 of them. A list canceled at any question is not valid.
    const auto getQuestions = [](int count, int canceledQuestion)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        for (int i = 0; i < count; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(20.0, 30.0 + 0.1 * i, 100.0, 0.1), 0, false)));
        }
        const RasterImageTestControl control(canceledQuestion);
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([&control](Settings& settings) { settings.operationControl = &control; });
        const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
        return std::pair<int, bool>(control.getCount(), list.drawList->isValid());
    };
    constexpr int COUNT = 320;
    const auto [questionCount, isValid] = getQuestions(COUNT, std::numeric_limits<int>::max());
    QVERIFY(isValid);
    QCOMPARE(getQuestions(2 * COUNT, std::numeric_limits<int>::max()).first - questionCount, COUNT + COUNT / 64);
    for (int question = COUNT - 3; question <= questionCount; ++question)
    {
        QVERIFY2(!getQuestions(COUNT, question).second, qPrintable(QString::number(question)));
    }
}

void RasterImageTest::thinImages_data()
{
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<QRectF>("expected");
    // An image thinner than a pixel, without its middle, keeps its area and does not disappear
    QTest::newRow("row in a pixel") << QRectF(20.0, 30.6, 100.0, 0.3) << QRectF(20.0, 30.6, 100.0, 0.3);
    QTest::newRow("row on a side") << QRectF(20.0, 30.9, 100.0, 0.2) << QRectF(20.0, 30.9, 100.0, 0.2);
    QTest::newRow("row with the middle") << QRectF(20.0, 30.4, 100.0, 0.2) << QRectF(20.0, 30.0, 100.0, 1.0);
    QTest::newRow("column") << QRectF(20.7, 30.4, 0.1, 50.3) << QRectF(20.7, 30.0, 0.1, 51.0);
    QTest::newRow("point") << QRectF(20.1, 30.2, 0.3, 0.2) << QRectF(20.1, 30.2, 0.3, 0.2);
}

void RasterImageTest::thinImages()
{
    QFETCH(QRectF, box);
    QFETCH(QRectF, expected);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add(drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceRGB", { 255, 51, 102 }, QByteArray() }), createMatrix(box, 0, false)));
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        const QRectF common = expected.intersected(QRectF(x, y, 1.0, 1.0));
        return std::vector<double>{ 1.0, 0.2, 0.4, std::max(common.width(), 0.0) * std::max(common.height(), 0.0) };
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::clippedImages()
{
    // The sides of a rectangular clip are rounded as those of the image, another clip has its exact area
    const RasterTestImageData data{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() };
    const auto drawClipped = [&data](const QByteArray& clip)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        page.add(clip + " W n " + drawImage(page.addImage(data), createMatrix(QRectF(10.4, 20.3, 100.0, 80.0), 0, false)));
        return draw(page);
    };
    const auto getClip = [](const QRectF& box) { return RasterTestPage::rect(QRectF(box.left(), SIZE - box.bottom(), box.width(), box.height())); };
    const auto compareWithBox = [&](const QRectF& clip, const QRect& expected) { return compare(drawClipped(getClip(clip)), [&](int x, int y) { return std::vector<double>{ 1.0, expected.contains(x, y) ? 1.0 : 0.0 }; }); };
    QCOMPARE(compareWithBox(QRectF(30.4, 40.6, 20.3, 10.2), QRect(30, 41, 21, 10)), QString());
    QCOMPARE(compareWithBox(QRectF(0.0, 0.0, 60.7, 200.0), QRect(10, 20, 51, 80)), QString());
    QCOMPARE(compareWithBox(QRectF(120.0, 0.0, 60.0, 200.0), QRect()), QString());

    // The triangle under the diagonal of the square from [40, 40] to [80, 80]
    const QString failure = compare(drawClipped("40 160 m 40 120 l 80 120 l h"), [](int x, int y)
    {
        const bool isInside = x >= 40 && y < 80 && y >= x;
        return std::vector<double>{ 1.0, !isInside ? 0.0 : x == y ? 0.5 : 1.0 };
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::areaOfTurnedImage()
{
    // The coverage of a turned image: together its exact area, whole inside and nothing outside
    const QTransform matrix = createTurnedMatrix(90.0, 60.0, 25.0);
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() }), matrix));
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid() && image.errors.isEmpty());
    double area = 0.0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double alpha = image.getValue(x, y, 1);
            const QPointF middle = matrix.inverted().map(QPointF(x + 0.5, y + 0.5));
            const double distance = std::min({ middle.x() * 90.0, (1.0 - middle.x()) * 90.0, middle.y() * 60.0, (1.0 - middle.y()) * 60.0 });
            QVERIFY(std::abs(distance) < 0.75 || alpha == (distance > 0.0 ? 1.0 : 0.0));
            area += alpha;
        }
    }
    QVERIFY2(std::abs(area - 5400.0) < 1.0, qPrintable(QString::number(area)));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Masks
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::masks_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<int>("bits");
    QTest::addColumn<QSize>("maskSize");
    QTest::addColumn<bool>("isInverted");
    for (const bool isInverted : { false, true })
    {
        const char* suffix = isInverted ? ", Decode" : "";
        for (const QSize& size : { QSize(120, 90), QSize(299, 211), QSize(23, 17) })
        {
            QTest::addRow("SMask, %d x %d%s", size.width(), size.height(), suffix) << QByteArray("SMask") << 8 << size << isInverted;
            QTest::addRow("Mask, %d x %d%s", size.width(), size.height(), suffix) << QByteArray("Mask") << 1 << size << isInverted;
        }
        QTest::addRow("SMask, 1 bit%s", suffix) << QByteArray("SMask") << 1 << QSize(299, 211) << isInverted;
        QTest::addRow("SMask, 4 bits%s", suffix) << QByteArray("SMask") << 4 << QSize(120, 90) << isInverted;
        QTest::addRow("SMask, 16 bits%s", suffix) << QByteArray("SMask") << 16 << QSize(120, 90) << isInverted;
        QTest::addRow("stencil%s", suffix) << QByteArray("ImageMask") << 1 << QSize(299, 211) << isInverted;
    }
}

void RasterImageTest::masks()
{
    // The alpha is the mean of the mask in its own resolution, the color is the mean of the colors weighted by their alpha
    QFETCH(QByteArray, type);
    QFETCH(int, bits);
    QFETCH(QSize, maskSize);
    QFETCH(bool, isInverted);
    const bool isStencil = type == "ImageMask";
    const bool isSoft = type == "SMask";
    const QByteArray decode = isInverted ? "/Decode [1 0] " : "";
    const RasterTestImageData mask = RasterTestImageData::createRandom(maskSize.width(), maskSize.height(), bits, 1, isSoft ? "/DeviceGray" : "", 21, decode + (isSoft ? "" : "/ImageMask true"));

    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    RasterTestImageData data = mask;
    if (!isStencil)
    {
        data = RasterTestImageData::createRandom(120, 90, 8, 3, "/DeviceRGB", 22, "/" + type + " " + page.addImageObject(mask));
    }
    const QByteArray image = page.addImage(data);
    const QRectF reducedBox(5.2, 6.4, 45.5, 40.3);
    const QRectF enlargedBox(-300.4, 60.2, 480.6, 131.2);
    page.add("0.2 0.4 0.6 rg " + drawImage(image, createMatrix(reducedBox, 1, true)) + drawImage(image, createMatrix(enlargedBox, 0, false)));

    // The sample 0 of a stencil and of /Mask is painted (8.9.6.2); the values of /SMask are the alpha
    const RasterTestImageReference maskSamples = createMaskReference(mask, isSoft == isInverted);
    RasterTestImageReference samples(data);
    const RasterImageTestReference enlarged(samples, createMatrix(enlargedBox, 0, false));
    const RasterImageTestReference enlargedMask(maskSamples, createMatrix(enlargedBox, 0, false));
    if (!isStencil)
    {
        samples.weight = createWeights(maskSamples, data.width, data.height);
    }
    const RasterImageTestReference reduced(samples, createMatrix(reducedBox, 1, true));
    const RasterImageTestReference reducedMask(maskSamples, createMatrix(reducedBox, 1, true));
    const auto getPixel = [isStencil](const RasterImageTestReference& colors, const RasterImageTestReference& alphas, int x, int y)
    {
        std::vector<double> pixel = isStencil ? std::vector<double>{ 0.2, 0.4, 0.6, 0.0 } : colors.getPixel(x, y);
        pixel.back() = alphas.getPixel(x, y).front();
        return pixel;
    };
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        if (getRounded(reducedBox).contains(x, y))
        {
            return getPixel(reduced, reducedMask, x, y);
        }
        return getRounded(enlargedBox).contains(x, y) ? getPixel(enlarged, enlargedMask, x, y) : getNothing(3);
    }, 4e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::colorKeys()
{
    // The alpha of a pixel is the part of its samples out of the ranges, its color the mean of only these samples
    for (const bool isIndexed : { false, true })
    {
        std::vector<unsigned char> table;
        for (int i = 0; i < 256; ++i)
        {
            table.insert(table.end(), { (unsigned char)(i), (unsigned char)(255 - i), (unsigned char)((i * 7) % 256) });
        }
        const RasterTestImageData data = RasterTestImageData::createRandom(140, 100, 8, isIndexed ? 1 : 3, isIndexed ? RasterTestPage::createIndexed("/DeviceRGB", table, 3) : QByteArray("/DeviceRGB"), 31, isIndexed ? "/Mask [0 90]" : "/Mask [0 200 40 255 0 255]");
        RasterTestImageReference samples(data);
        const auto stored = samples.value;
        const auto getStored = [stored](int x, int y, int component) { return int(std::lround(stored(x, y, component) * 255.0)); };
        if (isIndexed)
        {
            samples.componentCount = 3;
            samples.value = [&table, getStored](int x, int y, int component) { return table[size_t(getStored(x, y, 0) * 3 + component)] / 255.0; };
            samples.weight = [getStored](int x, int y) { return getStored(x, y, 0) <= 90 ? 0.0 : 1.0; };
        }
        else
        {
            samples.weight = [getStored](int x, int y) { return getStored(x, y, 0) <= 200 && getStored(x, y, 1) >= 40 ? 0.0 : 1.0; };
        }

        const QRectF reducedBox(5.2, 6.4, 45.5, 40.3);
        const QRectF enlargedBox(-300.4, 60.2, 480.6, 131.2);
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        const QByteArray image = page.addImage(data);
        page.add(drawImage(image, createMatrix(reducedBox, 0, false)) + drawImage(image, createMatrix(enlargedBox, 2, false)));
        const RasterImageTestReference reduced(samples, createMatrix(reducedBox, 0, false));
        const RasterImageTestReference enlarged(samples, createMatrix(enlargedBox, 2, false));
        const QString failure = compare(draw(page), [&](int x, int y)
        {
            return getRounded(reducedBox).contains(x, y) ? reduced.getPixel(x, y) : getRounded(enlargedBox).contains(x, y) ? enlarged.getPixel(x, y) : getNothing(3);
        }, 4e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterImageTest::hiddenColors()
{
    // The colors under the zero alpha are not visible in a reduced picture, also turned and also from a level: white columns that are not painted
    // between the red ones
    for (const int width : { 200, 3200 })
    {
        for (const QByteArray& type : { QByteArray("SMask"), QByteArray("Mask"), QByteArray("key") })
        {
            RasterTestPage page;
            page.setGroup("/CS /DeviceRGB");
            RasterTestImageData mask{ width, 200, type == "SMask" ? 8 : 1, type == "SMask" ? "/DeviceGray" : "", { }, type == "SMask" ? "" : "/ImageMask true" };
            RasterTestImageData data{ width, 200, 8, "/DeviceRGB", { }, QByteArray() };
            for (int i = 0; i < width * 200; ++i)
            {
                const bool isPainted = i % 2 == 0;
                mask.samples.push_back(type == "SMask" ? (isPainted ? 255 : 0) : (isPainted ? 0 : 1));
                data.samples.insert(data.samples.end(), { 255u, isPainted ? 0u : 255u, isPainted ? 0u : 255u });
            }
            data.entries = type == "key" ? QByteArray("/Mask [255 255 255 255 255 255]") : "/" + type + " " + page.addImageObject(mask);
            const QByteArray image = page.addImage(data);
            page.add(drawImage(image, createMatrix(QRectF(10.0, 10.0, 100.0, 40.0), 0, false)) + drawImage(image, QTransform(60.0, 20.0, 20.0, -60.0, 60.0, 140.0)));
            const RasterTestImage result = draw(page);
            QVERIFY2(result.isValid() && result.errors.isEmpty(), qPrintable(result.errors.join("; ")));
            int count = 0;
            for (int y = 0; y < SIZE; ++y)
            {
                for (int x = 0; x < SIZE; ++x)
                {
                    const float alpha = result.getValue(x, y, 3);
                    if (alpha > 0.01f)
                    {
                        QVERIFY2(result.getValue(x, y, 0) > 0.9999f && result.getValue(x, y, 1) < 1e-4f, qPrintable(QString("%1, %2, [%3, %4]: %5").arg(QString::fromLatin1(type)).arg(width).arg(x).arg(y).arg(result.getValue(x, y, 1))));
                        QVERIFY(!QRect(10, 10, 100, 40).contains(x, y) || std::abs(alpha - 0.5f) < 2e-5f);
                        ++count;
                    }
                }
            }
            QVERIFY(count > 7000);
        }
    }
}

void RasterImageTest::precedence_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<bool>("hasStateMask");
    QTest::addColumn<double>("left");
    QTest::addColumn<double>("right");
    // 11.6.4.3: the soft mask of the image (0.8) replaces /Mask, which hides the right half. Any mask of the image replaces the soft mask of the graphics
    // state (0.4), also /Mask. A stencil mask has no mask of its own.
    QTest::newRow("nothing") << QByteArray() << false << 1.0 << 1.0;
    QTest::newRow("state") << QByteArray() << true << 0.4 << 0.4;
    QTest::newRow("explicit") << QByteArray("explicit") << false << 1.0 << 0.0;
    QTest::newRow("explicit, state") << QByteArray("explicit") << true << 1.0 << 0.0;
    QTest::newRow("key") << QByteArray("key") << false << 1.0 << 0.0;
    QTest::newRow("key, state") << QByteArray("key") << true << 1.0 << 0.0;
    QTest::newRow("soft") << QByteArray("soft") << false << 0.8 << 0.8;
    QTest::newRow("soft, state") << QByteArray("soft") << true << 0.8 << 0.8;
    QTest::newRow("soft, explicit") << QByteArray("soft explicit") << false << 0.8 << 0.8;
    QTest::newRow("soft, explicit, state") << QByteArray("soft explicit") << true << 0.8 << 0.8;
    QTest::newRow("soft, key") << QByteArray("soft key") << false << 0.8 << 0.8;
    QTest::newRow("soft, key, state") << QByteArray("soft key") << true << 0.8 << 0.8;
    QTest::newRow("stencil") << QByteArray("stencil") << false << 1.0 << 0.0;
    QTest::newRow("stencil, state") << QByteArray("stencil") << true << 0.4 << 0.0;
}

void RasterImageTest::precedence()
{
    QFETCH(QByteArray, type);
    QFETCH(bool, hasStateMask);
    QFETCH(double, left);
    QFETCH(double, right);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    const RasterTestImageData half{ 2, 1, 1, "", { 0, 1 }, "/ImageMask true" };
    RasterTestImageData data{ 2, 1, 8, "/DeviceRGB", { 255, 0, 0, 255, 51, 0 }, QByteArray() };
    if (type.contains("soft"))
    {
        data.entries += " /SMask " + page.addImageObject(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 204 }, QByteArray() });
    }
    if (type.contains("explicit"))
    {
        data.entries += " /Mask " + page.addImageObject(half);
    }
    if (type.contains("key"))
    {
        data.entries += " /Mask [255 255 51 51 0 0]";
    }
    const bool isStencil = type == "stencil";
    if (hasStateMask)
    {
        page.add(page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0.4 g 0 0 200 200 re f", true, false, "/DeviceGray"))) + " gs ");
    }

    // The blend mode and the alpha constant always stay (11.6.5.2)
    page.add(page.addState("/ca 0.5") + " gs 1 0 0 rg " + drawImage(page.addImage(isStencil ? half : data), createMatrix(QRectF(40.0, 40.0, 100.0, 100.0), 0, false)));
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        const double alpha = !QRect(40, 40, 100, 100).contains(x, y) ? 0.0 : 0.5 * (x < 90 ? left : right);
        return std::vector<double>{ 1.0, x < 90 || isStencil ? 0.0 : 0.2, 0.0, alpha };
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::shapeAndOpacity_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<bool>("isAlphaShape");
    QTest::addColumn<bool>("isShape");
    // Only the soft mask depends on AIS; an explicit mask, a color key and a stencil are always the shape (11.6.4.2)
    for (const bool isAlphaShape : { false, true })
    {
        for (const char* type : { "SMask", "Mask", "key", "stencil" })
        {
            QTest::addRow("%s, AIS %s", type, isAlphaShape ? "true" : "false") << QByteArray(type) << isAlphaShape << (isAlphaShape || QByteArray(type) != "SMask");
        }
    }
}

void RasterImageTest::shapeAndOpacity()
{
    // The image is over a green rectangle in an isolated knockout group. The shape f and the opacity q make the alpha 1 - f + f q and the color
    // ((1 - f) green + f q red) / alpha (11.4.6). The mask is 0.5 in all the pixels: every second column of the samples.
    QFETCH(QByteArray, type);
    QFETCH(bool, isAlphaShape);
    QFETCH(bool, isShape);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    RasterTestImageData mask{ 80, 1, 1, type == "SMask" ? "/DeviceGray" : "", { }, type == "SMask" ? "" : "/ImageMask true" };
    RasterTestImageData data{ 80, 1, 8, "/DeviceRGB", { }, QByteArray() };
    for (unsigned int i = 0; i < 80; ++i)
    {
        mask.samples.push_back(i % 2);
        data.samples.insert(data.samples.end(), { 255u, type == "key" ? 51u * (i % 2) : 0u, 0u });
    }
    data.entries = type == "key" ? QByteArray("/Mask [255 255 51 51 0 0]") : "/" + type + " " + (type == "stencil" ? QByteArray("null") : page.addImageObject(mask));
    const QByteArray image = page.addImage(type == "stencil" ? mask : data);
    const QByteArray state = page.addState(isAlphaShape ? "/AIS true" : "/AIS false");
    page.add(page.addGroup("0 1 0 rg 20 20 160 160 re f " + state + " gs 1 0 0 rg " + drawImage(image, createMatrix(QRectF(60.0, 50.0, 40.0, 100.0), 0, false)), true, true) + " Do");
    const double f = isShape ? 0.5 : 1.0;
    const double q = isShape ? 1.0 : 0.5;
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        if (!QRect(60, 50, 40, 100).contains(x, y))
        {
            return std::vector<double>{ 0.0, 1.0, 0.0, QRect(20, 20, 160, 160).contains(x, y) ? 1.0 : 0.0 };
        }
        const double alpha = 1.0 - f + f * q;
        return std::vector<double>{ f * q / alpha, (1.0 - f) / alpha, 0.0, alpha };
    });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::matteColors_data()
{
    QTest::addColumn<QByteArray>("decode");
    QTest::addColumn<bool>("isInverted");
    QTest::addColumn<QRectF>("box");
    for (const bool isInverted : { false, true })
    {
        const QByteArray decode = isInverted ? "/Decode [1 0 1 0 1 0]" : "";
        QTest::addRow("reduced%s", isInverted ? ", Decode" : "") << decode << isInverted << QRectF(20.2, 30.4, 40.5, 30.3);
        QTest::addRow("enlarged%s", isInverted ? ", Decode" : "") << decode << isInverted << QRectF(10.2, 10.4, 180.5, 150.3);
    }
}

void RasterImageTest::matteColors()
{
    // 11.6.5.2: the stored color is m + a (c - m). What is painted is the mean of the colors c weighted by a.
    QFETCH(QByteArray, decode);
    QFETCH(bool, isInverted);
    QFETCH(QRectF, box);
    const std::vector<double> matte = { 0.7, 0.2, 1.0 };
    RasterTestImageData mask = RasterTestImageData::createRandom(130, 80, 8, 1, "/DeviceGray", 41, "/Matte [" + RasterTestPage::numbers(matte) + "]");
    const RasterTestImageData colors = RasterTestImageData::createRandom(130, 80, 8, 3, "/DeviceRGB", 42);
    const RasterTestImageReference maskSamples(mask);
    RasterTestImageReference samples(colors);
    samples.weight = [&maskSamples](int x, int y) { return maskSamples.value(x, y, 0); };
    RasterTestImageData data{ 130, 80, 16, "/DeviceRGB", { }, decode };
    for (int y = 0; y < 80; ++y)
    {
        for (int x = 0; x < 130; ++x)
        {
            for (int i = 0; i < 3; ++i)
            {
                const double stored = matte[size_t(i)] + maskSamples.value(x, y, 0) * (samples.value(x, y, i) - matte[size_t(i)]);
                data.samples.push_back((unsigned int)(std::lround((isInverted ? 1.0 - stored : stored) * 65535.0)));
            }
        }
    }
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    data.entries += " /SMask " + page.addImageObject(mask);
    page.add(drawImage(page.addImage(data), createMatrix(box, 0, false)));
    const RasterImageTestReference reference(samples, createMatrix(box, 0, false));
    const RasterTestImage image = draw(page);
    const QString failure = compare(image, [&](int x, int y) { return getRounded(box).contains(x, y) ? reference.getPixel(x, y) : getNothing(3); }, 3e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::matteOfLab()
{
    // The components of a space have their own ranges: the picture is the same as that of an image stored without the matte color
    const QByteArray space = "[/Lab << /WhitePoint [0.9505 1 1.089] /Range [-60 80 -100 50] >>]";
    const std::array<std::array<double, 2>, 3> ranges = { { { 0.0, 100.0 }, { -60.0, 80.0 }, { -100.0, 50.0 } } };
    const std::array<double, 3> matte = { 50.0, 10.0, -20.0 };
    std::array<RasterTestImage, 2> images;
    for (const bool isMatte : { false, true })
    {
        RasterTestImageData mask{ 40, 30, 8, "/DeviceGray", { }, isMatte ? "/Matte [50 10 -20]" : "" };
        RasterTestImageData data{ 40, 30, 16, space, { }, QByteArray() };
        for (int y = 0; y < 30; ++y)
        {
            for (int x = 0; x < 40; ++x)
            {
                const double alpha = (100 + (x * 5 + y * 3) % 156) / 255.0;
                mask.samples.push_back((unsigned int)(std::lround(alpha * 255.0)));
                const std::array<double, 3> color = { 30.0 + x, -30.0 + 2 * y, 40.0 - 3 * x };
                for (size_t i = 0; i < 3; ++i)
                {
                    const double stored = isMatte ? matte[i] + alpha * (color[i] - matte[i]) : color[i];
                    data.samples.push_back((unsigned int)(std::lround((stored - ranges[i][0]) / (ranges[i][1] - ranges[i][0]) * 65535.0)));
                }
            }
        }
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        data.entries += " /SMask " + page.addImageObject(mask);
        page.add(drawImage(page.addImage(data), createMatrix(QRectF(20.0, 20.0, 160.0, 120.0), 0, false)));
        images[isMatte ? 1 : 0] = draw(page);
    }
    QVERIFY(images[0].isValid() && images[0].errors.isEmpty());
    const QString failure = compare(images[1], [&images](int x, int y)
    {
        return std::vector<double>{ images[0].getValue(x, y, 0), images[0].getValue(x, y, 1), images[0].getValue(x, y, 2), images[0].getValue(x, y, 3) };
    }, 1e-3);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // The colors are not all the same
    QVERIFY(std::abs(images[0].getValue(22, 22, 0) - images[0].getValue(175, 22, 0)) > 0.1f);
}

void RasterImageTest::matteWithLevels()
{
    // The image is drawn from its level 4 x 4 and its mask with 1 bit from the level 32 x 32. The alpha of a sample of the image is the number of the
    // samples 1 in the 4 x 4 samples of the mask over it. What is painted is the mean of the colors before the blending, weighted by the alpha.
    constexpr int WIDTH = 320;
    constexpr int HEIGHT = 240;
    const std::array<double, 3> matte = { 0.7, 0.2, 1.0 };
    const RasterTestImageReference colors(RasterTestImageData::createRandom(WIDTH, HEIGHT, 8, 3, "/DeviceRGB", 43));
    const RasterTestImageData alphas = RasterTestImageData::createRandom(WIDTH, HEIGHT, 4, 1, "/DeviceGray", 44);
    RasterTestImageData mask{ 4 * WIDTH, 4 * HEIGHT, 1, "/DeviceGray", std::vector<unsigned int>(size_t(16 * WIDTH * HEIGHT), 0u), "/Matte [0.7 0.2 1]" };
    RasterTestImageData data{ WIDTH, HEIGHT, 16, "/DeviceRGB", { }, QByteArray() };
    RasterTestImageReference samples = colors;
    samples.weight = [&alphas](int x, int y) { return alphas.samples[size_t(y * WIDTH + x)] / 16.0; };
    for (int y = 0; y < HEIGHT; ++y)
    {
        for (int x = 0; x < WIDTH; ++x)
        {
            const unsigned int count = alphas.samples[size_t(y * WIDTH + x)];
            for (unsigned int i = 0; i < count; ++i)
            {
                mask.samples[size_t((4 * y + int(i / 4)) * 4 * WIDTH + 4 * x + int(i % 4))] = 1u;
            }
            for (int i = 0; i < 3; ++i)
            {
                data.samples.push_back((unsigned int)(std::lround((matte[size_t(i)] + count / 16.0 * (colors.value(x, y, i) - matte[size_t(i)])) * 65535.0)));
            }
        }
    }
    const QRectF box(30.0, 40.0, WIDTH / 16, HEIGHT / 16);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    data.entries = "/SMask " + page.addImageObject(mask);
    page.add(drawImage(page.addImage(data), createMatrix(box, 0, false)));
    const PDFDocument document = page.build();
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
    QCOMPARE(list.scene->images.front()->getColors(16.0, 16.0)->getScaleX(), 4);
    QCOMPARE(list.scene->images.front()->getMask(64.0, 64.0)->getScaleX(), 32);
    const RasterImageTestReference reference(samples, createMatrix(box, 0, false));
    const QString failure = compare(drawer.draw(document, 0, RasterTestDrawOptions()), [&](int x, int y) { return getRounded(box).contains(x, y) ? reference.getPixel(x, y) : getNothing(3); }, 4e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::opacityInData()
{
    // The opacity of JPEG 2000 (0.4) replaces /Mask, which hides the right half, and the soft mask of the graphics state; with SMaskInData 0 the mask is /Mask
    for (const bool isUsed : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        page.add(page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0.6 g 0 0 200 200 re f", true, false, "/DeviceGray"))) + " gs ");
        const QByteArray half = page.addImageObject(RasterTestImageData{ 2, 1, 1, "", { 0, 1 }, "/ImageMask true" });
        page.add(drawImage(page.addJpeg2000Image(40, { 255, 51, 0, 102 }, "/ColorSpace /DeviceRGB /Mask " + half + (isUsed ? " /SMaskInData 1" : " /SMaskInData 0")), createMatrix(QRectF(20.0, 20.0, 100.0, 100.0), 0, false)));
        const QString failure = compare(draw(page), [isUsed](int x, int y)
        {
            return std::vector<double>{ 1.0, 0.2, 0.0, !QRect(20, 20, 100, 100).contains(x, y) ? 0.0 : isUsed ? 0.4 : x < 70 ? 1.0 : 0.0 };
        });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  JPEG 2000
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::jpeg2000Depths_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<int>("componentCount");
    QTest::addColumn<bool>("isSigned");
    for (const int bits : { 1, 2, 3, 4, 5, 7, 8, 9, 10, 12, 16, 18 })
    {
        for (const int componentCount : { 1, 3, 4 })
        {
            QTest::addRow("%d bits, %d components", bits, componentCount) << bits << componentCount << false;
        }
        QTest::addRow("%d bits, signed", bits) << bits << 1 << true;
    }
}

void RasterImageTest::jpeg2000Depths()
{
    // The largest sample of any depth is the end of /Decode, the others are between by their value (7.4.9, 8.9.5.2). The color key is in the samples of
    // the data.
    QFETCH(int, bits);
    QFETCH(int, componentCount);
    QFETCH(bool, isSigned);
    const unsigned int maximum = (1u << bits) - 1;
    const std::vector<double> decode = { 0.9, 0.2, 0.0, 1.0, 0.1, 0.6, 0.5, 1.0 };
    const QRectF left(10.0, 10.0, 80.0, 90.0);
    const QRectF right(100.0, 10.0, 80.0, 90.0);
    RasterTestPage page;
    page.setGroup("/CS " + getSpace(componentCount));
    RasterTestImageData data = RasterTestImageData::createRandom(20, 15, bits, componentCount, getSpace(componentCount), unsigned(bits));
    data.entries = "/Decode [" + RasterTestPage::numbers(std::vector<double>(decode.cbegin(), decode.cbegin() + 2 * componentCount)) + "]";
    RasterTestJpeg2000Options options;
    options.isSigned = isSigned;
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(data, componentCount, options)), createMatrix(left, 0, false)));

    // The samples from 0 to a third are not painted
    const unsigned int limit = maximum / 3;
    data.entries = "/Mask [";
    for (int i = 0; i < componentCount; ++i)
    {
        data.entries += " 0 " + QByteArray::number(i == 0 ? limit : maximum);
    }
    data.entries += "]";
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(data, componentCount, options)), createMatrix(right, 0, false)));

    RasterTestImageReference samples(data);
    const auto stored = samples.value;
    samples.weight = [&](int x, int y) { return std::lround(stored(x, y, 0) * maximum) <= long(limit) ? 0.0 : 1.0; };
    const RasterImageTestReference keyed(samples, createMatrix(right, 0, false));
    samples.weight = nullptr;
    samples.value = [&](int x, int y, int component) { return decode[size_t(2 * component)] + stored(x, y, component) * (decode[size_t(2 * component) + 1] - decode[size_t(2 * component)]); };
    const RasterImageTestReference decoded(samples, createMatrix(left, 0, false));
    const QString failure = compare(draw(page), [&](int x, int y)
    {
        return getRounded(left).contains(x, y) ? decoded.getPixel(x, y) : getRounded(right).contains(x, y) ? keyed.getPixel(x, y) : getNothing(componentCount);
    }, 1e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::jpeg2000Indexed_data()
{
    QTest::addColumn<int>("bits");
    QTest::addColumn<bool>("isDecoded");
    for (const int bits : { 1, 2, 4, 8 })
    {
        QTest::addRow("%d bits", bits) << bits << false;
        QTest::addRow("%d bits, Decode", bits) << bits << true;
    }
}

void RasterImageTest::jpeg2000Indexed()
{
    // The samples are the indices, /Decode maps the largest sample of the data
    QFETCH(int, bits);
    QFETCH(bool, isDecoded);
    const int maximum = (1 << bits) - 1;
    std::vector<unsigned char> table;
    for (int i = 0; i <= maximum; ++i)
    {
        table.insert(table.end(), { (unsigned char)(255 - i), (unsigned char)((i * 91 + 13) % 256), (unsigned char)((i * 57 + 200) % 256) });
    }
    const RasterTestImageData data = RasterTestImageData::createRandom(20, 15, bits, 1, RasterTestPage::createIndexed("/DeviceRGB", table, 3), 5, isDecoded ? "/Decode [" + QByteArray::number(maximum) + " 0]" : QByteArray());
    RasterTestImageReference samples(data);
    const auto stored = samples.value;
    samples.componentCount = 3;
    samples.value = [&](int x, int y, int component)
    {
        const int index = int(std::lround(stored(x, y, 0) * maximum));
        return table[size_t(isDecoded ? maximum - index : index) * 3 + size_t(component)] / 255.0;
    };
    const QRectF box(10.0, 10.0, 80.0, 90.0);
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(data, 1)), createMatrix(box, 0, false)));
    const RasterImageTestReference reference(samples, createMatrix(box, 0, false));
    const QString failure = compare(draw(page), [&](int x, int y) { return getRounded(box).contains(x, y) ? reference.getPixel(x, y) : getNothing(3); });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::jpeg2000Masks_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<int>("bits");
    QTest::addColumn<bool>("isInverted");
    for (const bool isInverted : { false, true })
    {
        const char* suffix = isInverted ? ", Decode" : "";
        QTest::addRow("stencil%s", suffix) << QByteArray("ImageMask") << 1 << isInverted;
        QTest::addRow("Mask%s", suffix) << QByteArray("Mask") << 1 << isInverted;
        QTest::addRow("SMask, 1 bit%s", suffix) << QByteArray("SMask") << 1 << isInverted;
        QTest::addRow("SMask, 12 bits%s", suffix) << QByteArray("SMask") << 12 << isInverted;
    }
    QTest::newRow("opacity, 1 bit") << QByteArray("opacity") << 1 << false;
    QTest::newRow("opacity, 4 bits") << QByteArray("opacity") << 4 << false;
    QTest::newRow("opacity, 12 bits") << QByteArray("opacity") << 12 << false;
}

void RasterImageTest::jpeg2000Masks()
{
    // A mask of 1 bit is allowed in JPEG 2000 (7.4.9), a sample 0 is painted (8.9.6.2)
    QFETCH(QByteArray, type);
    QFETCH(int, bits);
    QFETCH(bool, isInverted);
    const QRectF box(10.0, 10.0, 80.0, 90.0);
    const bool isAlpha = type == "SMask" || type == "opacity";
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    RasterTestImageData mask = RasterTestImageData::createRandom(20, 15, bits, 1, isAlpha ? "/DeviceGray" : "", 7, (isInverted ? QByteArray("/Decode [1 0]") : QByteArray()) + (isAlpha ? "" : " /ImageMask true"));
    const RasterImageTestReference reference(createMaskReference(mask, isAlpha == isInverted), createMatrix(box, 0, false));
    QByteArray image;
    if (type == "ImageMask")
    {
        image = page.addJpeg2000ImageObject(mask, 1);
    }
    else if (type == "opacity")
    {
        RasterTestImageData data = mask;
        data.entries = "/SMaskInData 1";
        data.samples.clear();
        for (const unsigned int sample : mask.samples)
        {
            data.samples.insert(data.samples.end(), { (1u << bits) - 1, sample });
        }
        RasterTestJpeg2000Options options;
        options.hasOpacity = true;
        image = page.addJpeg2000ImageObject(data, 2, options);
    }
    else
    {
        image = page.addImageObject(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, "/" + type + " " + page.addJpeg2000ImageObject(mask, 1) });
    }
    page.add("1 g " + drawImage(page.addResource("XObject", image), createMatrix(box, 0, false)));
    const QString failure = compare(draw(page), [&](int x, int y) { return std::vector<double>{ 1.0, getRounded(box).contains(x, y) ? reference.getPixel(x, y).front() : 0.0 }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::jpeg2000ColorSpaces()
{
    // Without a color space in the dictionary and in the data it is the device space with as many components, /Decode is ignored (7.4.9)
    for (const int componentCount : { 1, 3, 4 })
    {
        RasterTestPage page;
        page.setGroup("/CS " + getSpace(componentCount));
        std::vector<unsigned int> color = { 51, 102, 204, 0 };
        color.resize(size_t(componentCount));
        RasterTestJpeg2000Options options;
        options.isCodestream = true;
        page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(RasterTestImageData{ 1, 1, 8, "", color, "/Decode [1 0 1 0 1 0 1 0]" }, componentCount, options)), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)));
        const QString failure = compare(draw(page), [&color](int, int)
        {
            std::vector<double> expected;
            for (const unsigned int value : color)
            {
                expected.push_back(value / 255.0);
            }
            expected.push_back(1.0);
            return expected;
        });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // There is no device space with two components
    RasterTestPage page;
    RasterTestJpeg2000Options options;
    options.isCodestream = true;
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(RasterTestImageData{ 1, 1, 8, "", { 1, 2 }, QByteArray() }, 2, options)), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)));
    QCOMPARE(draw(page).errors.size(), qsizetype(1));
}

void RasterImageTest::jpeg2000WrongData_data()
{
    // Numbers in the marker SIZ: the size of the image at 8 and 12, of a tile at 24 and 28 (4 bytes), a component has 3 bytes from 42
    using Changes = std::vector<std::pair<int, quint32>>;
    QTest::addColumn<Changes>("numbers");
    QTest::addColumn<int>("position");
    QTest::addColumn<int>("byte");
    QTest::addColumn<QString>("message");
    const auto createSize = [](quint32 width, quint32 height) { return Changes{ { 8, width }, { 12, height }, { 24, width }, { 28, height } }; };
    QTest::newRow("valid") << Changes() << -1 << 0 << QString();
    QTest::newRow("too many pixels") << createSize(65536, 32769) << -1 << 0 << QString("too large");
    QTest::newRow("too many samples") << createSize(40000, 40000) << -1 << 0 << QString("too large");
    QTest::newRow("no width") << createSize(0, 20) << -1 << 0 << QString("JPEG 2000");
    QTest::newRow("another size of a component") << Changes() << 46 << 2 << QString("Incompatible color components");
    QTest::newRow("another depth of a component") << Changes() << 45 << 3 << QString("Incompatible color components");
    QTest::newRow("another sign of a component") << Changes() << 48 << 0x87 << QString("Incompatible color components");
    QTest::newRow("too many bits") << Changes() << 42 << 60 << QString("JPEG 2000");
}

void RasterImageTest::jpeg2000WrongData()
{
    // The limits are checked by the header, before the samples are allocated
    using Changes = std::vector<std::pair<int, quint32>>;
    QFETCH(Changes, numbers);
    QFETCH(int, position);
    QFETCH(int, byte);
    QFETCH(QString, message);
    RasterTestJpeg2000Options options;
    options.isCodestream = true;
    options.changeData = [&](QByteArray& data)
    {
        for (const auto& [offset, number] : numbers)
        {
            for (int i = 0; i < 4; ++i)
            {
                data[offset + i] = char((number >> (24 - 8 * i)) & 0xFF);
            }
        }
        if (position >= 0)
        {
            data[position] = char(byte);
        }
    };
    RasterTestPage page;
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(RasterTestImageData::createRandom(20, 20, 8, 3, "/DeviceRGB", 3), 3, options)), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)));
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid());
    QCOMPARE(image.errors.isEmpty(), message.isEmpty());
    QVERIFY2(image.errors.join("; ").contains(message), qPrintable(image.errors.join("; ")));
    QCOMPARE(image.getValue(100, 100, 3), message.isEmpty() ? 1.0f : 0.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Stencil masks painted by patterns
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::stencilsWithPatterns_data()
{
    QTest::addColumn<QByteArray>("pattern");
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<int>("quarters");
    QTest::newRow("axial shading") << QByteArray("axial") << QByteArray() << 0;
    QTest::newRow("shading with a box") << QByteArray("box") << QByteArray() << 1;
    QTest::newRow("shading of an ink, overprint") << QByteArray("ink") << QByteArray("/op true") << 0;
    QTest::newRow("shading of an ink") << QByteArray("ink") << QByteArray() << 0;
    QTest::newRow("shading, blend mode") << QByteArray("axial") << QByteArray("/BM /Multiply /ca 0.7") << 0;
    QTest::newRow("tiling") << QByteArray("tiling") << QByteArray() << 2;
    QTest::newRow("tiling, alpha") << QByteArray("tiling") << QByteArray("/ca 0.4") << 0;
    QTest::newRow("tiling, overprint") << QByteArray("tiling") << QByteArray("/op true") << 0;
    QTest::newRow("tiling with the backdrop") << QByteArray("multiply") << QByteArray() << 0;
    QTest::newRow("tiling with the overprint in the cell") << QByteArray("overprint") << QByteArray() << 3;
    QTest::newRow("uncolored tiling") << QByteArray("uncolored") << QByteArray() << 0;
}

void RasterImageTest::stencilsWithPatterns()
{
    // The stencil is only the shape s of the object: the picture is (1 - s) B + s A for the backdrop B and the picture A with the rectangle painted by the
    // same pattern. It is true for each pattern, also for a cell with a blend mode, because the backdrop is opaque.
    QFETCH(QByteArray, pattern);
    QFETCH(QByteArray, state);
    QFETCH(int, quarters);
    const QRectF box(30.0, 20.0, 120.0, 140.0);
    const RasterTestImageData mask = RasterTestImageData::createRandom(250, 330, 1, 1, "", 51, "/ImageMask true");
    std::array<RasterTestImage, 3> images;
    for (size_t kind = 0; kind < images.size(); ++kind)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceCMYK");
        const QByteArray ink = page.addColorSpace(RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 }));
        const QByteArray gradient = "/ShadingType 2 /Coords [0 0 200 0] /ColorSpace /DeviceCMYK /Function " + RasterTestPage::createExponentialFunction({ 0.1, 0.9, 0.2, 0.0 }, { 0.8, 0.1, 0.3, 0.2 });
        QByteArray name;
        QByteArray color = "/Pattern cs ";
        if (pattern == "axial")
        {
            name = page.addShadingPattern(gradient);
        }
        else if (pattern == "box")
        {
            name = page.addShadingPattern(gradient + " /BBox [50.5 40.5 120.5 130.5]");
        }
        else if (pattern == "ink")
        {
            name = page.addShadingPattern("/ShadingType 2 /Coords [0 0 200 0] /ColorSpace " + RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 }) + " /Function " + RasterTestPage::createExponentialFunction({ 0.2 }, { 0.9 }));
        }
        else if (pattern == "uncolored")
        {
            name = page.addTilingPattern("1.5 2.5 7 6 re f", QRectF(0, 0, 11, 10), 13.0, 12.0, QTransform(), false);
            color = page.addColorSpace("[/Pattern /DeviceCMYK]") + " cs 0.3 0.1 0.8 0.2 ";
        }
        else
        {
            const QByteArray cellState = pattern == "multiply" ? page.addState("/BM /Multiply") + " gs " : pattern == "overprint" ? page.addState("/op true") + " gs " : QByteArray();
            name = page.addTilingPattern(cellState + ink + " cs 0.6 scn 1 1 8 8 re f 0.5 0.2 0.1 0.3 k 4.5 3.5 9 6 re f", QRectF(0, 0, 15, 12), 17.0, 13.0);
        }

        page.add("0.6 0.3 0.1 0.2 k 0 0 200 200 re f " + ink + " cs 0.3 scn 0 0 90 200 re f ");
        if (kind > 0)
        {
            page.add((state.isEmpty() ? QByteArray() : page.addState(state) + " gs ") + color + name + " scn ");
            page.add(kind == 1 ? RasterTestPage::rect(QRectF(box.left(), SIZE - box.bottom(), box.width(), box.height())) + "f" : drawImage(page.addImage(mask), createMatrix(box, quarters, false)));
        }
        RasterTestDrawOptions options;
        options.spotInks = { "Orange" };
        images[kind] = draw(page, SettingsFunction(), Kind::PageGroup, options);
        QVERIFY2(images[kind].isValid() && images[kind].errors.isEmpty(), qPrintable(images[kind].errors.join("; ")));
    }

    const RasterImageTestReference reference(createMaskReference(mask, true), createMatrix(box, quarters, false));
    double difference = 0.0;
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double shape = getRounded(box).contains(x, y) ? reference.getPixel(x, y).front() : 0.0;
            for (qsizetype i = 0; i < images[0].channels.size(); ++i)
            {
                const double backdrop = images[0].getValue(x, y, i);
                const double painted = images[1].getValue(x, y, i);
                const double expected = (1.0 - shape) * backdrop + shape * painted;
                if (!(std::abs(images[2].getValue(x, y, i) - expected) < 2e-5))
                {
                    QFAIL(qPrintable(QString("[%1, %2], %3: %4, expected %5").arg(x).arg(y).arg(i).arg(images[2].getValue(x, y, i)).arg(expected)));
                }
                difference += std::abs(painted - backdrop);
            }
        }
    }
    QVERIFY(difference > 1000.0);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Colors
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::renderingIntent()
{
    // /Intent of the image is used in place of the intent of the graphics state, an unknown one as RelativeColorimetric (8.6.5.8). The profile shows it
    // by the color of the white.
    const std::array<std::pair<QByteArray, int>, 4> cases = { { { "/Intent /Perceptual", 0 }, { "/Intent /RelativeColorimetric", 1 }, { "/Intent /Strange", 1 }, { QByteArray(), 2 } } };
    for (const auto& [entries, channel] : cases)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        const QByteArray space = page.createIccBased(RasterTestProfiles::createIntentRgb(), 3);
        page.add("/Saturation ri " + drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, space, { 255, 255, 255 }, entries }), createMatrix(QRectF(20.0, 20.0, 100.0, 100.0), 0, false)));
        RasterTestDrawOptions options;
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
        const RasterTestImage image = draw(page, SettingsFunction(), Kind::PageGroup, options);
        QVERIFY(image.isValid() && image.errors.isEmpty());
        for (int i = 0; i < 3; ++i)
        {
            QVERIFY2((image.getValue(50, 50, i) > 0.7f) == (i == channel), qPrintable(QString("%1, %2: %3").arg(QString::fromLatin1(entries)).arg(i).arg(image.getValue(50, 50, i))));
        }
    }
}

void RasterImageTest::noColorant()
{
    // An image with only the colorant /None paints nothing (8.6.6.4), also over another object and in a knockout group
    for (const int count : { 1, 2, 0 })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceCMYK");
        const QByteArray space = count == 0 ? RasterTestPage::createIndexed(RasterTestPage::createSeparation("None", "/DeviceCMYK", { 0, 0, 0, 0 }, { 1, 1, 1, 1 }), std::vector<unsigned char>(256, 200), 1) : count == 1 ? RasterTestPage::createSeparation("None", "/DeviceCMYK", { 0, 0, 0, 0 }, { 1, 1, 1, 1 }) : page.createDeviceN({ "None", "None" }, { { 1, 0, 0, 0 }, { 0, 1, 0, 0 } });
        const RasterTestImageData data{ 1, 1, 8, space, std::vector<unsigned int>(size_t(std::max(count, 1)), 200), QByteArray() };
        page.add(page.addGroup("1 0 0 0 k 20 20 100 100 re f " + drawImage(page.addImage(data), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)), true, true) + " Do");
        const QString failure = compare(draw(page), [](int x, int y) { return std::vector<double>{ 1.0, 0.0, 0.0, 0.0, QRect(20, 80, 100, 100).contains(x, y) ? 1.0 : 0.0 }; });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  The renderer
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::addAllKinds(RasterTestPage& page)
{
    page.setGroup("/CS /DeviceCMYK");
    page.add("0.3 0.1 0.6 0.2 k 0 0 200 200 re f ");
    const RasterTestImageData softMask = RasterTestImageData::createRandom(150, 70, 8, 1, "/DeviceGray", 61);
    const RasterTestImageData matteMask = RasterTestImageData::createRandom(90, 80, 8, 1, "/DeviceGray", 62, "/Matte [0.2 0.4 0.6]");
    const RasterTestImageData explicitMask = RasterTestImageData::createRandom(333, 222, 1, 1, "", 63, "/ImageMask true");
    const QByteArray cells = page.addTilingPattern("0.5 0.2 0.1 0.3 k 1.5 1.5 9 6 re f", QRectF(0, 0, 15, 12), 17.0, 13.0);
    const std::vector<QByteArray> images = { page.addImage(RasterTestImageData::createRandom(90, 80, 8, 3, "/DeviceRGB", 1)),
                                             page.addImage(RasterTestImageData::createRandom(90, 80, 16, 4, "/DeviceCMYK", 2, "/Interpolate true")),
                                             page.addImage(RasterTestImageData::createRandom(1700, 900, 1, 1, "/DeviceGray", 3)),
                                             page.addImage(RasterTestImageData::createRandom(90, 80, 8, 3, "/DeviceRGB", 4, "/SMask " + page.addImageObject(softMask))),
                                             page.addImage(RasterTestImageData::createRandom(90, 80, 8, 3, "/DeviceRGB", 5, "/SMask " + page.addImageObject(matteMask))),
                                             page.addImage(RasterTestImageData::createRandom(90, 80, 8, 3, "/DeviceRGB", 6, "/Mask " + page.addImageObject(explicitMask))),
                                             page.addImage(RasterTestImageData::createRandom(90, 80, 2, 3, "/DeviceRGB", 7, "/Mask [0 1 0 3 0 2]")),
                                             page.addImage(explicitMask) };
    std::mt19937 generator(9);
    std::uniform_real_distribution<double> random(0.0, 1.0);
    for (int i = 0; i < 48; ++i)
    {
        const double size = i % 3 == 0 ? 190.0 : 25.0 + 60.0 * random(generator);
        const QRectF box(random(generator) * 170.0 - 10.0, random(generator) * 170.0 - 10.0, size, size * (0.4 + random(generator)));
        const QTransform turned(box.width(), 13.0 * random(generator), 17.0 * random(generator), -box.height(), box.left(), box.bottom());
        page.add(i % 5 == 0 ? "/Pattern cs " + cells + " scn " : QByteArray("0.7 0.1 0.2 0 k "));
        page.add(page.addState(i % 4 == 0 ? "/ca 0.5 /BM /Multiply" : "/ca 0.9 /BM /Normal") + " gs ");
        page.add(drawImage(images[size_t(i) % images.size()], i % 2 == 0 ? createMatrix(box, i / 2 % 4, i % 3 == 0) : turned));
    }

    // Strips thinner than a pixel, above each other and side by side, from images in more spaces and from stencils
    page.add(page.addState("/ca 0.8 /BM /Normal") + " gs 0.2 0.9 0.4 0 k ");
    for (int i = 0; i < 360; ++i)
    {
        const double begin = 7.3 + 0.7 * (i % 90);
        const QRectF strip = i < 180 ? QRectF(5.3, begin, 140.2, 0.7) : QRectF(begin, 90.4, 0.7, 60.1);
        page.add(drawImage(images[i / 90 % 2 == 0 ? size_t(i % 3) : images.size() - 1], createMatrix(strip, 0, false)));
    }
}

void RasterImageTest::sameBits()
{
    // The same numbers for all the sizes of the tiles and for each part of the page
    RasterTestPage page;
    addAllKinds(page);
    const PDFDocument document = page.build();
    std::vector<float> values;
    for (const int tileSize : { 256, 64, 128 })
    {
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([tileSize](Settings& settings) { settings.tileSize = tileSize; });
        const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
        QVERIFY(list.errors.isEmpty() && list.drawList->isValid());
        for (const QRect& part : { QRect(0, 0, SIZE, SIZE), QRect(37, 51, 90, 101), QRect(130, 3, 1, 190), QRect(0, 131, 200, 1) })
        {
            PDFRasterFloatSink sink(*list.drawList);
            QVERIFY(PDFTileRenderer(*list.drawList, sink).draw(part));
            const std::vector<float>& partValues = sink.getValues();
            if (values.empty())
            {
                values = partValues;
            }
            QCOMPARE(partValues.size(), values.size());
            for (int y = part.top(); y <= part.bottom(); ++y)
            {
                const auto begin = values.cbegin() + (y * SIZE + part.left()) * 5;
                QVERIFY2(std::equal(begin, begin + part.width() * 5, partValues.cbegin() + (y * SIZE + part.left()) * 5), qPrintable(QString("Tiles %1, row %2").arg(tileSize).arg(y)));
            }
        }
    }
}

void RasterImageTest::shortcuts()
{
    // An image that covers the tile hides what is under it only if it is opaque: the picture is the same without the shortcuts
    RasterTestPage page;
    addAllKinds(page);
    const PDFDocument document = page.build();
    const RasterTestImage image = RasterTestTileDrawer(Kind::PageGroup).draw(document, 0, RasterTestDrawOptions());
    const RasterTestImage slowImage = RasterTestTileDrawer(Kind::PageGroup, Settings::NoShortcut).draw(document, 0, RasterTestDrawOptions());
    QVERIFY(image.isValid() && image.errors.isEmpty() && slowImage.isValid());
    for (size_t i = 0; i < image.values.size(); ++i)
    {
        QVERIFY2(std::abs(image.values[i] - slowImage.values[i]) < 1e-5f, qPrintable(QString("%1: %2, %3").arg(i).arg(image.values[i]).arg(slowImage.values[i])));
    }
}

void RasterImageTest::memoryOfSources()
{
    // Each source works with exactly the memory it announced, also with longer rows of the target
    RasterTestPage page;
    addAllKinds(page);
    const PDFDocument document = page.build();
    for (const int tileSize : { 64, 256 })
    {
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([tileSize](Settings& settings) { settings.tileSize = tileSize; });
        const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
        PDFRasterFloatSink sink(*list.drawList);
        const int elementCount = list.drawList->getElementCount();
        int sourceCount = 0;
        for (int index = 0; index < elementCount; ++index)
        {
            const int sourceIndex = list.drawList->getElement(index).fill.source;
            if (sourceIndex < 0)
            {
                continue;
            }
            const PDFRasterSource& source = list.drawList->getSource(sourceIndex);
            if (source.hasAlpha())
            {
                // The memory of a pattern is of its nested list
                continue;
            }
            ++sourceCount;
            QVERIFY(source.getMemorySize(tileSize) <= list.drawList->getMemorySize());
            for (const int rowLength : { tileSize, tileSize + 16 })
            {
                PDFTileRenderer renderer(*list.drawList, sink);
                PDFGraphicsKernelMemory& memory = renderer.getMemory();
                const PDFGraphicsKernelMemory::Mark size = PDFGraphicsKernelMemory::Mark(source.getMemorySize(tileSize));
                if (memory.getSize() < size)
                {
                    memory.allocate(size);
                }
                memory.takeBytes(memory.getSize() - (size + 63) / 64 * 64);
                const PDFGraphicsKernelMemory::Mark mark = memory.getMark();

                PDFGraphicsKernelMemory targets;
                const PDFGraphicsKernelMemory::Mark planeSize = PDFGraphicsKernelMemory::Mark(rowLength) * PDFGraphicsKernelMemory::Mark(tileSize);
                targets.allocate((PDFRasterComponents::MAXIMUM + 2) * planeSize * sizeof(float));
                std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
                std::vector<const float*> planes;
                const auto takePlane = [&]()
                {
                    float* plane = targets.takeFloats(planeSize);
                    std::fill_n(plane, planeSize, -7.0f);
                    planes.push_back(plane);
                    return plane;
                };
                for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
                {
                    colors[size_t(i)] = (source.getComponents() >> i) & 1 ? takePlane() : nullptr;
                }
                PDFRasterSource::Rows rows;
                rows.area = QRect(0, 0, tileSize, tileSize);
                rows.rowLength = rowLength;
                rows.colors = colors.data();
                rows.shape = source.hasShape() ? takePlane() : nullptr;
                rows.opacity = source.hasOpacity() ? takePlane() : nullptr;
                source.getRows(rows, renderer);
                QCOMPARE(memory.getMark(), mark);
                for (const float* plane : planes)
                {
                    for (int y = 0; y < tileSize; ++y)
                    {
                        const float* row = plane + qsizetype(y) * rowLength;
                        QVERIFY(std::all_of(row, row + tileSize, [](float value) { return value >= 0.0f && value <= 1.0001f; }));
                        QVERIFY(std::all_of(row + tileSize, row + rowLength, [](float value) { return value == -7.0f; }));
                    }
                }
            }
        }
        QVERIFY(sourceCount > 20);
    }
}

void RasterImageTest::budgetOfLevels()
{
    // When the budget of the page has no memory or no time for the levels, the image is not left out: it is drawn from its samples, so the mean is exact
    const RasterTestImageData mask = RasterTestImageData::createRandom(1000, 800, 1, 1, "/DeviceGray", 73);
    const RasterTestImageData data = RasterTestImageData::createRandom(900, 700, 8, 1, "/DeviceGray", 72);
    const QRectF box(30.0, 40.0, 21.0, 19.0);
    for (int i = 0; i < 3; ++i)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        RasterTestImageData masked = data;
        masked.entries = "/SMask " + page.addImageObject(mask);
        page.add(drawImage(page.addImage(masked), createMatrix(box, 0, false)));
        const PDFDocument document = page.build();
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([i](Settings& settings)
        {
            settings.maximumPreparationMemory = i == 1 ? 0 : settings.maximumPreparationMemory;
            settings.maximumPreparationWork = i == 2 ? 0 : settings.maximumPreparationWork;
        });
        const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
        QVERIFY(list.errors.isEmpty() && list.drawList->isValid());
        const PDFDecodedImage& image = *list.scene->images.front();
        QCOMPARE(image.getMemorySize() == 900 * 700 + 125 * 800, i > 0);
        if (i > 0)
        {
            RasterTestImageReference samples(data);
            const RasterTestImageReference maskSamples(mask);
            samples.weight = createWeights(maskSamples, data.width, data.height);
            const RasterImageTestReference reference(samples, createMatrix(box, 0, false));
            const RasterImageTestReference maskReference(maskSamples, createMatrix(box, 0, false));
            const QString failure = compare(drawer.draw(document, 0, RasterTestDrawOptions()), [&](int x, int y)
            {
                return getRounded(box).contains(x, y) ? std::vector<double>{ reference.getPixel(x, y).front(), maskReference.getPixel(x, y).front() } : getNothing(1);
            }, 3e-5);
            QVERIFY2(failure.isEmpty(), qPrintable(failure));
        }
    }
}

void RasterImageTest::workOfSources()
{
    // The work of a pixel grows with the samples read for it: 8 pixels and a quarter for each number. The work of the pattern under a stencil is added,
    // the limit is only for that one.
    const auto getWorks = [](const RasterTestImageData& data, const QSizeF& size, bool hasPattern, const QRect& bounds)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceRGB");
        RasterTestMeshData mesh;
        mesh.addFlag(0).addPoint(QPointF(0, 0)).addColor({ 0, 0, 0 }).addFlag(0).addPoint(QPointF(200, 0)).addColor({ 1, 0, 0 }).addFlag(0).addPoint(QPointF(0, 200)).addColor({ 0, 1, 0 });
        page.add(hasPattern ? "/Pattern cs " + page.addPatternOfShading(page.addMeshShading("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3)) + " scn " : QByteArray("0 g "));
        page.add(drawImage(page.addImage(data), createMatrix(QRectF(QPointF(0.0, 0.0), size), 0, false)));
        const RasterTestTileDrawer drawer(Kind::PageGroup);
        const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
        const PDFRasterSource& source = list.drawList->getSource(list.drawList->getElement(0).fill.source);
        return std::pair<qint64, qint64>(source.getWork(bounds), source.getLimitedWork(bounds));
    };
    using Works = std::pair<qint64, qint64>;
    const RasterTestImageData colors = RasterTestImageData::createRandom(240, 120, 8, 3, "/DeviceRGB", 3);
    const QRect bounds(0, 0, 30, 20);
    QCOMPARE(getWorks(colors, QSizeF(240.0, 120.0), false, bounds), Works(600 * 8, 0));
    QCOMPARE(getWorks(colors, QSizeF(480.0, 30.0), false, bounds), Works(600 * (8 + 4 * 3 / 4), 0));
    QCOMPARE(getWorks(colors, QSizeF(60.0, 30.0), false, bounds), Works(600 * (8 + 16 * 3 / 4), 0));
    QCOMPARE(getWorks(colors, QSizeF(60.0, 30.0), false, QRect(0, 0, 30, 10)), Works(300 * (8 + 16 * 3 / 4), 0));

    // From the level 4 x 4
    QCOMPARE(getWorks(colors, QSizeF(15.0, 7.5), false, bounds), Works(600 * (8 + 16 * 3 / 4), 0));

    const RasterTestImageData stencil = RasterTestImageData::createRandom(240, 120, 1, 1, "", 3, "/ImageMask true");
    const Works plain = getWorks(stencil, QSizeF(60.0, 30.0), false, bounds);
    const Works painted = getWorks(stencil, QSizeF(60.0, 30.0), true, bounds);
    QCOMPARE(plain, Works(600 * (8 + 16 / 4), 0));
    QVERIFY(painted.second > 0);
    QCOMPARE(painted.first, plain.first + painted.second);

    // Joined strips have the sum of the pixels that they touch: 11, 2 and 9 rows
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    page.add(drawImage(image, createMatrix(QRectF(0.0, 0.0, 30.0, 10.6), 0, false)) + drawImage(image, createMatrix(QRectF(0.0, 10.6, 30.0, 0.6), 0, false)) + drawImage(image, createMatrix(QRectF(0.0, 11.2, 30.0, 8.8), 0, false)));
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
    QCOMPARE(list.drawList->getElementCount(), 1);
    const PDFRasterSource& strips = list.drawList->getSource(list.drawList->getElement(0).fill.source);
    QCOMPARE(strips.getWork(bounds), qint64((11 + 2 + 9) * 30 * 8));
    QCOMPARE(strips.getWork(QRect(0, 11, 30, 5)), qint64((1 + 5) * 30 * 8));
    QCOMPARE(strips.getLimitedWork(bounds), qint64(0));
}

void RasterImageTest::sharedImage()
{
    // One decoded image for all the places in the page, in a cell of a pattern and in a soft mask; a level is created once
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    const QByteArray image = page.addImage(RasterTestImageData::createRandom(800, 800, 8, 1, "/DeviceGray", 71));
    const QByteArray cells = page.addTilingPattern("q 20 0 0 20 0 0 cm " + image + " Do Q", QRectF(0, 0, 20, 20), 20.0, 20.0);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("q 200 0 0 200 0 0 cm " + image + " Do Q", true, false, "/DeviceGray")));
    page.add(drawImage(image, createMatrix(QRectF(0.0, 0.0, 50.0, 50.0), 0, false)) + drawImage(image, createMatrix(QRectF(50.0, 0.0, 70.0, 70.0), 1, false)));
    page.add("/Pattern cs " + cells + " scn 0 0 100 60 re f " + mask + " gs 1 0 0 rg 0 0 200 200 re f");
    const PDFDocument document = page.build();
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
    QVERIFY(list.errors.isEmpty() && list.drawList->isValid());
    QCOMPARE(list.scene->images.size(), size_t(1));

    // The samples, the level reduced 4 x 4 and for the cell of 20 pixels the level reduced 16 x 16, both with 16 bits
    const PDFDecodedImage& decoded = *list.scene->images.front();
    const qint64 expectedSize = 800 * 800 + 200 * 200 * 2 + 50 * 50 * 2;
    QCOMPARE(decoded.getMemorySize(), expectedSize);
    PDFRasterFloatSink sink(*list.drawList);
    QVERIFY(PDFTileRenderer(*list.drawList, sink).draw(QRect(0, 0, SIZE, SIZE)));
    QCOMPARE(decoded.getMemorySize(), expectedSize);
}

void RasterImageTest::canceledCreation()
{
    // The operation canceled at any question gives a list that is not drawn, else the picture is whole
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addImage(RasterTestImageData::createRandom(1600, 1600, 8, 1, "/DeviceGray", 81, "/SMask " + page.addImageObject(RasterTestImageData::createRandom(1600, 1600, 1, 1, "/DeviceGray", 82)))), createMatrix(QRectF(0.0, 0.0, 50.0, 50.0), 0, false)));
    const PDFDocument document = page.build();
    const auto getQuestions = [&document](int canceledQuestion)
    {
        const RasterImageTestControl control(canceledQuestion);
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([&control](Settings& settings) { settings.operationControl = &control; });
        const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, RasterTestDrawOptions());
        return std::pair<int, bool>(control.getCount(), list.drawList->isValid());
    };
    const auto [questionCount, isValid] = getQuestions(std::numeric_limits<int>::max());
    QVERIFY(isValid);
    // Both the levels ask
    QVERIFY(questionCount > 1600 / 4 / 64 + 1600 / 8 / 64);
    for (int i = 1; i <= questionCount; ++i)
    {
        QVERIFY2(!getQuestions(i).second, qPrintable(QString::number(i)));
    }
}

void RasterImageTest::hiddenImages()
{
    // An image in a hidden layer is not decoded by any way of drawing: its broken data are an error only in a visible one
    for (const bool isVisible : { false, true })
    {
        RasterTestPage page;
        const QByteArray image = page.addResource("XObject", page.addStream("/Type /XObject /Subtype /Image /Width 10 /Height 10 /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /DCTDecode", "no image"));
        page.add("/OC " + page.addLayer(isVisible) + " BDC " + drawImage(image, createMatrix(QRectF(0.0, 0.0, 100.0, 100.0), 0, false)) + "EMC");
        const PDFDocument document = page.build();
        RasterTestDrawer::Drawers drawers = RasterTestDrawer::createNormalDrawers();
        drawers.push_back(std::make_unique<RasterTestTileDrawer>(Kind::Paper));
        for (const std::unique_ptr<RasterTestDrawer>& drawer : drawers)
        {
            const RasterTestImage result = drawer->draw(document, 0, RasterTestDrawOptions());
            QVERIFY2(result.isValid() && result.errors.isEmpty() != isVisible, qPrintable(drawer->getName() + ": " + result.errors.join("; ")));
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Hostile documents
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::smallestImages()
{
    // One pixel, one row and one column, reduced, enlarged and turned
    for (const QSize& size : { QSize(1, 1), QSize(900, 1), QSize(1, 900) })
    {
        RasterTestImageData mask{ size.width(), size.height(), 8, "/DeviceGray", std::vector<unsigned int>(900, 153), QByteArray() };
        mask.samples.resize(size_t(size.width() * size.height()));
        RasterTestImageData data = mask;
        std::fill(data.samples.begin(), data.samples.end(), 51u);
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        data.entries = "/Interpolate true /SMask " + page.addImageObject(mask);
        const QByteArray image = page.addImage(data);
        page.add(drawImage(image, createMatrix(QRectF(0.0, 0.0, 50.0, 60.0), 0, false)) + drawImage(image, createMatrix(QRectF(60.0, 0.0, 1.0, 50.0), 1, false)) + drawImage(image, QTransform(60.0, 30.0, 30.0, -60.0, 90.0, 120.0)));
        const RasterTestImage result = draw(page);
        QVERIFY(result.isValid() && result.errors.isEmpty());
        QCOMPARE(result.getValue(120, 100, 1), 0.6f);
        double area = 0.0;
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const float alpha = result.getValue(x, y, 1);
                QVERIFY(alpha == 0.0f || std::abs(result.getValue(x, y, 0) - 0.2f) < 1e-5f);
                area += alpha;
            }
        }
        QVERIFY2(std::abs(area - 0.6 * (3000.0 + 50.0 + 4500.0)) < 1.0, qPrintable(QString::number(area)));
    }
}

void RasterImageTest::matrices_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<bool>("isPainted");
    QTest::newRow("zero") << QTransform(0, 0, 0, 0, 50, 50) << false;
    QTest::newRow("no width") << QTransform(0, 0, 0, -100, 50, 150) << false;
    QTest::newRow("no height") << QTransform(100, 0, 0, 0, 50, 150) << false;
    QTest::newRow("a line") << QTransform(60, 60, 60, 60, 50, 50) << false;
    QTest::newRow("tiny") << QTransform(1e-8, 0, 0, -1e-8, 50.5, 50.5) << false;
    QTest::newRow("huge") << QTransform(1e8, 0, 0, -1e8, -3e7, 6e7) << true;
    QTest::newRow("huge and turned") << QTransform(1e7, 1e7, 1e7, -1e7, -1e7, 100) << true;
    QTest::newRow("extreme") << QTransform(1e30, 0, 0, -1e30, -5e29, 5e29) << true;
    QTest::newRow("far away") << QTransform(100, 0, 0, -100, 1e12, 1e12) << false;
}

void RasterImageTest::matrices()
{
    // An image without an area paints nothing; a sample of a huge one covers the whole picture
    QFETCH(QTransform, matrix);
    QFETCH(bool, isPainted);
    const std::array<QByteArray, 3> entries = { QByteArray(), QByteArray("/Interpolate true"), QByteArray("/Mask [1 1]") };
    for (const QByteArray& entry : entries)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        page.add(drawImage(page.addImage(RasterTestImageData{ 3, 5, 8, "/DeviceGray", std::vector<unsigned int>(15, 51), entry }), matrix));
        const RasterTestImage image = draw(page);
        QVERIFY(image.isValid());
        for (int y = 0; y < SIZE; y += 7)
        {
            for (int x = 0; x < SIZE; x += 7)
            {
                QCOMPARE(image.getValue(x, y, 1), isPainted ? 1.0f : 0.0f);
                QVERIFY(!isPainted || std::abs(image.getValue(x, y, 0) - 0.2f) < 1e-5f);
            }
        }
    }
}

void RasterImageTest::changedScenes()
{
    // What the recorder never creates: a wrong number of the image and matrices without finite numbers
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() }), createMatrix(QRectF(0.0, 0.0, 100.0, 100.0), 0, false)));
    Settings settings;
    RasterTestTileDrawer drawer(Kind::PageGroup);
    drawer.setSettingsFunction([&settings](Settings& used) { settings = used; });
    const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
    QVERIFY(list.errors.isEmpty());
    const PDFRasterContentFactory factory;
    settings.sourceFactory = &factory;

    const auto getResult = [&](const std::function<void(PDFRasterScene&)>& change)
    {
        PDFRasterScene scene = *list.scene;
        change(scene);
        const PDFRasterDrawList drawList(scene, settings);
        PDFRasterFloatSink sink(drawList);
        const bool isDrawn = drawList.isValid() && PDFTileRenderer(drawList, sink).draw(QRect(0, 0, SIZE, SIZE));
        const float alpha = isDrawn ? sink.getValues()[(50 * SIZE + 50) * 2 + 1] : -1.0f;
        return std::pair<bool, float>(!drawList.getErrors().isEmpty(), alpha);
    };
    const auto getItem = [](PDFRasterScene& scene) -> PDFRasterItem&
    {
        return *std::find_if(scene.items.begin(), scene.items.end(), [](const PDFRasterItem& item) { return item.type == PDFRasterItem::Type::Image; });
    };
    const auto check = [](const std::pair<bool, float>& result, bool isError, float alpha) { return result.first == isError && result.second == alpha; };
    QVERIFY(check(getResult([](PDFRasterScene&) { }), false, 1.0f));
    QVERIFY(check(getResult([&](PDFRasterScene& scene) { getItem(scene).image = -1; }), true, 0.0f));
    QVERIFY(check(getResult([&](PDFRasterScene& scene) { getItem(scene).image = 1; }), true, 0.0f));
    for (const double value : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
    {
        for (int i = 0; i < 6; ++i)
        {
            const auto result = getResult([&](PDFRasterScene& scene)
            {
                std::array<double, 6> numbers = { 100, 0, 0, 100, 0, 100 };
                numbers[size_t(i)] = value;
                getItem(scene).matrix = QTransform(numbers[0], numbers[1], numbers[2], numbers[3], numbers[4], numbers[5]);
            });
            QVERIFY(check(result, false, 0.0f));
        }
    }
}

QTEST_GUILESS_MAIN(RasterImageTest)

#include "tst_rasterimagetest.moc"
