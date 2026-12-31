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
#include "pdfparser.h"
#include "pdfrastercolors.h"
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
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <random>
#include <set>
#include <thread>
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
    void joinedColors_data();
    void joinedColors();
    void overprintedStrips();
    void manyStrips();
    void joinedKinds_data();
    void joinedKinds();
    void joinedAreas_data();
    void joinedAreas();
    void transparentStrips_data();
    void transparentStrips();
    void maskedStrips();
    void stripsOverBackdrop();
    void stripsInTriangle();
    void widerStrips();
    void randomStrips_data();
    void randomStrips();
    void opaqueStrips_data();
    void opaqueStrips();
    void randomOpaqueStrips_data();
    void randomOpaqueStrips();
    void opaqueDivision_data();
    void opaqueDivision();
    void photographBesideLine_data();
    void photographBesideLine();
    void stripsWithOthers_data();
    void stripsWithOthers();
    void stripsWithTwoClips();
    void hiddenStrips();
    void stripsWithClippedImages();
    void stripsAtSideOfClip();
    void stripsOnHighPage();
    void thinTiles_data();
    void thinTiles();
    void canceledStrips();
    void thinImages_data();
    void thinImages();
    void tinyImages();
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

    // Conversion by a table
    void valuesOfTable_data();
    void valuesOfTable();
    void tableByThreads();
    void tableOfPicture_data();
    void tableOfPicture();
    void tableOfCells_data();
    void tableOfCells();
    void tableOfNestedCells_data();
    void tableOfNestedCells();

    // JPEG 2000
    void jpeg2000Depths_data();
    void jpeg2000Depths();
    void jpeg2000ColorKeys_data();
    void jpeg2000ColorKeys();
    void jpeg2000Bits();
    void jpeg2000ManyBits();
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
    /// The page has the same bits with the tables of the colors of images and without them, and \p tableCount of them are made
    static void compareTables(RasterTestPage& page, int tableCount);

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

    /// Colors of images of the space in a group, with LittleCMS
    static std::shared_ptr<PDFRasterImageColors> createImageColors(const QByteArray& space, const QByteArray& groupSpace, float offset, float factor);

    /// Tints of all the values i / 65535 without the table, one plane after another
    static std::vector<float> convertAll(const PDFRasterImageColors& colors, float offset, float factor);

    /// Tints of the values given by their numbers, by the table
    static std::vector<float> convertByTable(const PDFRasterImageColors& colors, const std::vector<int>& numbers);

    /// Common area of a rectangle and a triangle
    static double getArea(const QRectF& rectangle, const std::array<QPointF, 3>& triangle);

    /// Rounded sides of an interval; the exact ones, if no middle of a pixel is in it
    static std::pair<double, double> getRoundedSides(double begin, double end);

    /// Part of a pixel between the sides
    static double getPart(const std::pair<double, double>& sides, int pixel);

    /// An image, or a part of it with one color
    struct StripPart
    {
        QRectF area;
        QRectF image;               ///< The whole image
        double color = 0.0;
        double shape = 1.0;
        double opacity = 1.0;
    };

    /// The expected picture of joined images
    struct JoinedStrips
    {
        explicit JoinedStrips(const std::vector<StripPart>& parts, const std::optional<std::array<QPointF, 3>>& clip = std::nullopt);

        /// \returns alpha and color times alpha
        std::pair<double, double> getPixel(int x, int y) const;

        QRectF box;
        std::pair<double, double> columnSides;
        std::pair<double, double> rowSides;
        std::optional<std::array<QPointF, 3>> triangle;
        std::vector<std::vector<StripPart>> rows;   ///< For each row of pixels
    };

    /// A page with images of all kinds at many places
    static void addAllKinds(RasterTestPage& page);

    /// Calls each source of the page for all the tiles. It has exactly the memory it announced. The memory and the planes have no numbers before, so
    /// something not written is found; nothing is written behind the rows and under the last one.
    static QString checkSources(const PDFDocument& document, const RasterTestDrawOptions& options, int tileSize, int minimumSourceCount);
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

double RasterImageTest::getArea(const QRectF& rectangle, const std::array<QPointF, 3>& triangle)
{
    // The rectangle cut by the lines of the sides one after another, then the area of the polygon
    const auto getSide = [](const QPointF& a, const QPointF& b, const QPointF& point) { return (b.x() - a.x()) * (point.y() - a.y()) - (b.y() - a.y()) * (point.x() - a.x()); };
    const double sign = getSide(triangle[0], triangle[1], triangle[2]) > 0.0 ? 1.0 : -1.0;
    std::vector<QPointF> polygon = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() };
    for (size_t i = 0; i < 3; ++i)
    {
        const QPointF& a = triangle[i];
        const QPointF& b = triangle[(i + 1) % 3];
        std::vector<QPointF> cut;
        for (size_t j = 0; j < polygon.size(); ++j)
        {
            const QPointF& point = polygon[j];
            const QPointF& next = polygon[(j + 1) % polygon.size()];
            const double side = sign * getSide(a, b, point);
            const double nextSide = sign * getSide(a, b, next);
            if (side >= 0.0)
            {
                cut.push_back(point);
            }
            if ((side >= 0.0) != (nextSide >= 0.0))
            {
                cut.push_back(point + (next - point) * (side / (side - nextSide)));
            }
        }
        polygon = std::move(cut);
    }
    double area = 0.0;
    for (size_t j = 0; j < polygon.size(); ++j)
    {
        const QPointF& point = polygon[j];
        const QPointF& next = polygon[(j + 1) % polygon.size()];
        area += 0.5 * (point.x() * next.y() - next.x() * point.y());
    }
    return std::abs(area);
}

std::pair<double, double> RasterImageTest::getRoundedSides(double begin, double end)
{
    const std::pair<double, double> rounded(std::floor(begin + 0.5), std::floor(end + 0.5));
    return rounded.first < rounded.second ? rounded : std::pair<double, double>(begin, end);
}

double RasterImageTest::getPart(const std::pair<double, double>& sides, int pixel)
{
    return std::max(std::min(sides.second, pixel + 1.0) - std::max(sides.first, double(pixel)), 0.0);
}

RasterImageTest::JoinedStrips::JoinedStrips(const std::vector<StripPart>& parts, const std::optional<std::array<QPointF, 3>>& clip) :
    triangle(clip),
    rows(SIZE)
{
    for (const StripPart& part : parts)
    {
        box = part.image.isEmpty() ? box : box.united(part.image);
        for (int y = std::max(int(std::floor(part.image.top())), 0); y < std::min(int(std::ceil(part.image.bottom())), SIZE); ++y)
        {
            rows[size_t(y)].push_back(part);
        }
    }

    // The sides are those of one image, but no image is lost by it
    const std::pair<double, double> rounded = getRoundedSides(box.left(), box.right());
    const std::pair<double, double> roundedRows = getRoundedSides(box.top(), box.bottom());
    const auto isAny = [&parts](const auto& isHidden) { return std::any_of(parts.cbegin(), parts.cend(), [&isHidden](const StripPart& part) { return !part.image.isEmpty() && isHidden(part.image); }); };
    columnSides.first = isAny([&](const QRectF& image) { return image.right() < rounded.first + 1e-9; }) ? box.left() : rounded.first;
    columnSides.second = isAny([&](const QRectF& image) { return image.left() > rounded.second - 1e-9; }) ? box.right() : rounded.second;
    rowSides.first = isAny([&](const QRectF& image) { return image.bottom() < roundedRows.first + 1e-9; }) ? box.top() : roundedRows.first;
    rowSides.second = isAny([&](const QRectF& image) { return image.top() > roundedRows.second - 1e-9; }) ? box.bottom() : roundedRows.second;
}

std::pair<double, double> RasterImageTest::JoinedStrips::getPixel(int x, int y) const
{
    // The rule of joined images, which fill a rectangle: its sides are those of one image, and inside of it a pixel is the mean by the exact areas
    const QRectF pixel(x, y, 1.0, 1.0);
    double area = 0.0;
    double shape = 0.0;
    double alpha = 0.0;
    double color = 0.0;
    for (const StripPart& part : rows[size_t(y)])
    {
        const QRectF common = part.area.intersected(pixel);
        if (common.isEmpty())
        {
            continue;
        }
        const double weight = common.width() * common.height();
        area += weight;
        shape += weight * part.shape;
        alpha += weight * part.shape * part.opacity;
        color += weight * part.shape * part.opacity * part.color;
    }
    if (shape == 0.0)
    {
        return { 0.0, 0.0 };
    }

    // Under a triangle the part of the pixel in both is painted
    const QRectF sides(QPointF(columnSides.first, rowSides.first), QPointF(columnSides.second, rowSides.second));
    const double painted = triangle ? getArea(pixel.intersected(sides), *triangle) : getPart(columnSides, x) * getPart(rowSides, y);
    const double factor = painted / area;
    return { alpha * factor, color * factor };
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
    // alpha. One by one they would make stripes. The outer sides are rounded. The producer has rounded the matrices to 3 places.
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
        const double coverage = along >= 20 && along < 150 && sums[size_t(across)] > 0.0 ? getPart(getRoundedSides(30.0, getSide(count)), across) : 0.0;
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
    for (const QRectF& side : { QRectF(20.0, 39.65, 100.0, 0.35), QRectF(20.0, 100.0, 100.0, 0.35), QRectF(19.65, 40.0, 0.35, 60.0), QRectF(120.0, 40.0, 0.35, 60.0) })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
        page.add(drawImage(image, createMatrix(QRectF(20.0, 40.0, 100.0, 60.0), 0, false)) + drawImage(image, createMatrix(side, 0, false)));
        const RasterTestImage result = draw(page);
        const float alpha = result.getValue(side.width() > 1.0 ? 60 : int(std::floor(side.left())), side.width() > 1.0 ? int(std::floor(side.top())) : 60, 1);
        QVERIFY2(std::abs(alpha - 0.35f) < 1e-4f, qPrintable(QString::number(alpha)));
    }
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

void RasterImageTest::joinedColors_data()
{
    QTest::addColumn<QByteArray>("groupSpace");
    QTest::addColumn<int>("inkCount");
    QTest::addColumn<QList<int>>("inks");
    // An ink of an image, or -1 for an image in the space of the group, or -2 for one with all the inks
    QTest::newRow("DeviceRGB") << QByteArray("/DeviceRGB") << 0 << QList<int>{ -1, -1, -1 };
    QTest::newRow("DeviceCMYK") << QByteArray("/DeviceCMYK") << 0 << QList<int>{ -1, -1, -1 };
    QTest::newRow("an ink between DeviceCMYK") << QByteArray("/DeviceCMYK") << 1 << QList<int>{ -1, 0, -1 };
    QTest::newRow("DeviceCMYK between an ink") << QByteArray("/DeviceCMYK") << 1 << QList<int>{ 0, -1, 0 };
    QTest::newRow("two inks") << QByteArray("/DeviceCMYK") << 2 << QList<int>{ 0, 1, 0 };
    QTest::newRow("the last inks") << QByteArray("/DeviceCMYK") << 32 << QList<int>{ 31, 30, -1 };
    QTest::newRow("DeviceN") << QByteArray("/DeviceCMYK") << 8 << QList<int>{ -1, -2, -2 };
}

void RasterImageTest::joinedColors()
{
    // Three images beside each other, the middle one of 0.4 px. Each component of a pixel is the mean by the areas of the images in it (8.9.5), a
    // component that an image does not have is 0 there.
    QFETCH(QByteArray, groupSpace);
    QFETCH(int, inkCount);
    QFETCH(QList<int>, inks);
    constexpr int SAMPLE_COUNT = 5;
    const QList<QRectF> areas = { QRectF(50.0, 10.0, 100.0, 20.55), QRectF(50.0, 30.55, 100.0, 0.4), QRectF(50.0, 30.95, 100.0, 100.05) };
    const int groupCount = groupSpace == "/DeviceRGB" ? 3 : 4;
    const int componentCount = groupCount + inkCount;
    RasterTestDrawOptions options;
    for (int i = 0; i < inkCount; ++i)
    {
        options.spotInks.push_back("Ink" + QByteArray::number(i));
    }
    for (const bool isTurned : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS " + groupSpace);
        std::vector<std::vector<double>> colors;    // For each image and its sample all the components of the page
        for (int i = 0; i < 3; ++i)
        {
            const int ink = inks[i];
            const int count = ink == -1 ? groupCount : ink == -2 ? inkCount : 1;
            const int firstComponent = ink == -1 ? 0 : groupCount + std::max(ink, 0);
            const QByteArray space = ink == -1 ? groupSpace : ink == -2 ? page.createDeviceN(QByteArrayList(options.spotInks.cbegin(), options.spotInks.cend()), std::vector<std::vector<double>>(size_t(inkCount), { 0.1, 0.0, 0.1, 0.0 })) :
                                                                         RasterTestPage::createSeparation(options.spotInks[size_t(ink)], "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.3, 0.5, 1, 0 });
            RasterTestImageData image{ isTurned ? 1 : SAMPLE_COUNT, isTurned ? SAMPLE_COUNT : 1, 8, space, { }, QByteArray() };
            for (int sample = 0; sample < SAMPLE_COUNT; ++sample)
            {
                std::vector<double> color(size_t(componentCount), 0.0);
                for (int component = 0; component < count; ++component)
                {
                    const unsigned int value = unsigned(40 + (i * 83 + sample * 47 + component * 61) % 200);
                    image.samples.push_back(value);
                    color[size_t(firstComponent + component)] = value / 255.0;
                }
                colors.push_back(color);
            }
            const QRectF& area = areas[i];
            page.add(drawImage(page.addImage(image), createMatrix(isTurned ? QRectF(area.top(), area.left(), area.height(), area.width()) : area, 0, false)));
        }
        const auto getExpected = [&](int x, int y)
        {
            const int across = isTurned ? x : y;
            const int along = isTurned ? y : x;
            std::vector<double> expected = getNothing(componentCount);
            if (along < 50 || along >= 150 || across < 10 || across >= 131)
            {
                return expected;
            }
            for (int i = 0; i < 3; ++i)
            {
                const double part = std::max(std::min(areas[i].bottom(), across + 1.0) - std::max(areas[i].top(), double(across)), 0.0);
                for (int component = 0; component < componentCount; ++component)
                {
                    expected[size_t(component)] += part * colors[size_t(i * SAMPLE_COUNT + (along - 50) / 20)][size_t(component)];
                }
            }
            expected.back() = 1.0;
            return expected;
        };

        const PDFDocument document = page.build();
        QCOMPARE(RasterTestTileDrawer(Kind::PageGroup).createPage(document, 0, options).drawList->getElementCount(), 1);
        for (const int tileSize : { 64, 128, 256 })
        {
            RasterTestTileDrawer drawer(Kind::PageGroup);
            drawer.setSettingsFunction([tileSize](Settings& settings) { settings.tileSize = tileSize; });
            const RasterTestImage image = drawer.draw(document, 0, options);
            QCOMPARE(image.channels.size(), qsizetype(componentCount + 1));
            const QString failure = compare(image, getExpected);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("Tiles %1, turned %2: %3").arg(tileSize).arg(isTurned).arg(failure)));
            const QString sourceFailure = checkSources(document, options, tileSize, 1);
            QVERIFY2(sourceFailure.isEmpty(), qPrintable(QString("Tiles %1, turned %2: %3").arg(tileSize).arg(isTurned).arg(sourceFailure)));
        }
    }
}

void RasterImageTest::joinedKinds_data()
{
    QTest::addColumn<QByteArray>("first");
    QTest::addColumn<QByteArray>("second");
    QTest::addColumn<int>("elementCount");
    QTest::addColumn<bool>("isOverprintUsed");
    const auto addRow = [](const char* name, const char* first, const char* second, int elementCount, bool isOverprintUsed = true) { QTest::newRow(name) << QByteArray(first) << QByteArray(second) << elementCount << isOverprintUsed; };
    addRow("images", "IMAGE", "IMAGE", 1);
    addRow("opacities", "/HALF gs IMAGE", "/ALMOST gs IMAGE", 1);
    addRow("opacities of strokes", "/STROKE gs IMAGE", "IMAGE", 1);
    addRow("spaces", "IMAGE", "INKS", 1);
    addRow("spaces, overprint", "/OVERPRINT gs IMAGE", "/OVERPRINT gs INKS", 2);
    addRow("one space, overprint", "/OVERPRINT gs INKS", "/OVERPRINT gs INKS", 1);
    addRow("equal spaces, overprint", "/OVERPRINT gs INKS", "/OVERPRINT gs EQUALINKS", 1);
    addRow("functions of one ink, overprint", "/OVERPRINT gs INKS", "/OVERPRINT gs OTHERINKS", 2);
    addRow("spaces, overprint that is not used", "/OVERPRINT gs IMAGE", "/OVERPRINT gs INKS", 1, false);
    addRow("intents", "/Perceptual ri IMAGE", "/Saturation ri IMAGE", 1);
    addRow("black point", "/BLACKON gs IMAGE", "/BLACKOFF gs IMAGE", 1);
    addRow("blend modes", "IMAGE", "/MULTIPLY gs IMAGE", 2);
    addRow("AIS", "IMAGE", "/AISON gs IMAGE", 2);
    addRow("an image and a stencil", "0 g IMAGE", "0 g STENCIL", 2);
    addRow("a stencil and an image", "0 g STENCIL", "0 g IMAGE", 2);
    addRow("stencils", "0.2 g STENCIL", "0.2 g STENCIL", 1);
    addRow("stencils, opacities", "0.2 g /HALF gs STENCIL", "0.2 g /ALMOST gs STENCIL", 1);
    addRow("stencils, intents", "/Perceptual ri 0.2 g STENCIL", "/Saturation ri 0.2 g STENCIL", 2);
    addRow("stencils, colors", "0.2 g STENCIL", "0.3 g STENCIL", 2);
    addRow("stencils, one ink", "/ORANGE cs 0.6 scn STENCIL", "/ORANGE cs 0.6 scn STENCIL", 1);
    addRow("stencils, DeviceCMYK", "0 0.8 0 0 k STENCIL", "0 0.8 0 0 k STENCIL", 1);
    addRow("stencils, DeviceCMYK and the name of its default", "0 0.8 0 0 k STENCIL", "/DefaultCMYK cs 0 0.8 0 0 scn STENCIL", 2);
    addRow("stencils, functions of one ink", "/ORANGE cs 0.6 scn STENCIL", "/OTHERORANGE cs 0.6 scn STENCIL", 2);
    addRow("stencils, equal spaces of one ink", "/ORANGE cs 0.6 scn STENCIL", "/EQUALORANGE cs 0.6 scn STENCIL", 1);
    addRow("stencils, equal spaces of two inks", "/TWOINKS cs 0.6 0.2 scn STENCIL", "/EQUALTWOINKS cs 0.6 0.2 scn STENCIL", 1);
    addRow("stencils, functions of two inks", "/TWOINKS cs 0.6 0.2 scn STENCIL", "/OTHERTWOINKS cs 0.6 0.2 scn STENCIL", 2);
    addRow("stencils, inks", "/ORANGE cs 0.6 scn STENCIL", "/GREEN cs 0.6 scn STENCIL", 2);
    addRow("stencils, one pattern", "/Pattern cs /CELLS scn STENCIL", "/Pattern cs /CELLS scn STENCIL", 1);
    addRow("stencils, one pattern, opacities", "/Pattern cs /CELLS scn /HALF gs STENCIL", "/Pattern cs /CELLS scn /ALMOST gs STENCIL", 2);
    addRow("stencils, patterns", "/Pattern cs /CELLS scn STENCIL", "/Pattern cs /OTHER scn STENCIL", 2);
    addRow("stencils, the first tiling and the first shading", "/Pattern cs /CELLS scn STENCIL", "/Pattern cs /GRADIENT scn STENCIL", 2);
    addRow("stencils, a color and a pattern", "0.2 g STENCIL", "/Pattern cs /CELLS scn STENCIL", 2);
}

void RasterImageTest::joinedKinds()
{
    // What can be different in the images of one object
    QFETCH(QByteArray, first);
    QFETCH(QByteArray, second);
    QFETCH(int, elementCount);
    QFETCH(bool, isOverprintUsed);
    RasterTestPage page;
    page.setGroup("/CS /DeviceCMYK");
    page.setResource("ColorSpace", "DefaultCMYK", page.createIccBased(RasterTestProfiles::createCmyk(), 4));
    const QByteArray orange = RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 });
    const std::vector<std::pair<QByteArray, QByteArray>> names =
    {
        { "/HALF", page.addState("/ca 0.5") }, { "/ALMOST", page.addState("/ca 0.75") }, { "/BLACKON", page.addState("/UseBlackPtComp /ON") }, { "/BLACKOFF", page.addState("/UseBlackPtComp /OFF") },
        { "/MULTIPLY", page.addState("/BM /Multiply") }, { "/AISON", page.addState("/AIS true") },
        { "/STROKE", page.addState("/CA 0.5") }, { "/OVERPRINT", page.addState("/op true") },
        { "/ORANGE", page.addColorSpace(orange) }, { "/OTHERORANGE", page.addColorSpace(RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.3, 1, 0 })) },
        { "/EQUALORANGE", page.addColorSpace(orange) },
        { "/TWOINKS", page.addColorSpace(page.createDeviceN({ "Orange", "Violet" }, { { 0, 0.5, 1, 0 }, { 0.7, 1, 0, 0 } })) }, { "/EQUALTWOINKS", page.addColorSpace(page.createDeviceN({ "Orange", "Violet" }, { { 0, 0.5, 1, 0 }, { 0.7, 1, 0, 0 } })) },
        { "/OTHERTWOINKS", page.addColorSpace(page.createDeviceN({ "Orange", "Violet" }, { { 0, 0.5, 1, 0 }, { 0.6, 1, 0, 0 } })) },
        { "/GREEN", page.addColorSpace(RasterTestPage::createSeparation("Green", "/DeviceCMYK", { 0, 0, 0, 0 }, { 1, 0, 1, 0 })) },
        { "/CELLS", page.addTilingPattern("0 g 0 0 20 20 re f", QRectF(0, 0, 20, 20), 20.0, 20.0) }, { "/OTHER", page.addTilingPattern("0.5 g 0 0 20 20 re f", QRectF(0, 0, 20, 20), 20.0, 20.0) },
        { "/GRADIENT", page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0.0 }, { 1.0 })) }
    };
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    const QByteArray inks = page.addImage(RasterTestImageData{ 1, 1, 8, orange, { 51 }, QByteArray() });
    const QByteArray equalInks = page.addImage(RasterTestImageData{ 1, 1, 8, orange, { 102 }, QByteArray() });
    const QByteArray otherInks = page.addImage(RasterTestImageData{ 1, 1, 8, RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.3, 1, 0 }), { 51 }, QByteArray() });
    const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
    for (int i = 0; i < 2; ++i)
    {
        const QTransform matrix = createMatrix(QRectF(20.0, 30.3 + 0.4 * i, 100.0, 0.4), 0, false);
        QByteArray content = i == 0 ? first : second;
        std::for_each(names.cbegin(), names.cend(), [&content](const std::pair<QByteArray, QByteArray>& name) { content.replace(name.first, name.second); });
        content.replace("IMAGE", drawImage(image, matrix));
        content.replace("EQUALINKS", drawImage(equalInks, matrix));
        content.replace("OTHERINKS", drawImage(otherInks, matrix));
        content.replace("INKS", drawImage(inks, matrix));
        content.replace("STENCIL", drawImage(stencil, matrix));
        page.add("q " + content + "Q ");
    }
    RasterTestTileDrawer drawer(Kind::PageGroup);
    drawer.setSettingsFunction([isOverprintUsed](Settings& settings) { settings.isOverprintUsed = isOverprintUsed; });
    const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
    QVERIFY(list.errors.isEmpty());
    QCOMPARE(list.drawList->getElementCount(), elementCount);
}

void RasterImageTest::joinedAreas_data()
{
    QTest::addColumn<QList<QRectF>>("areas");
    QTest::addColumn<int>("elementCount");
    // The clip ends at 150
    const QRectF line(20.0, 30.1, 80.0, 0.4);
    const QRectF next(20.0, 30.5, 80.0, 0.4);
    const QRectF hidden(20.0, 160.0, 80.0, 20.0);
    QTest::newRow("two lines") << QList<QRectF>{ line, next } << 1;
    QTest::newRow("from the other side") << QList<QRectF>{ next, line } << 1;
    QTest::newRow("a side near") << QList<QRectF>{ line, next.adjusted(0.04, 0.0, 0.0, 0.0) } << 1;
    QTest::newRow("another side near") << QList<QRectF>{ line, next.adjusted(0.0, 0.0, -0.04, 0.0) } << 1;
    QTest::newRow("a side farther") << QList<QRectF>{ line, next.adjusted(0.06, 0.0, 0.0, 0.0) } << 2;
    QTest::newRow("another side farther") << QList<QRectF>{ line, next.adjusted(0.0, 0.0, -0.06, 0.0) } << 2;
    QTest::newRow("a small gap") << QList<QRectF>{ QRectF(20.0, 30.1, 80.0, 0.1), QRectF(20.0, 30.22, 80.0, 0.1) } << 1;
    QTest::newRow("a gap") << QList<QRectF>{ QRectF(20.0, 30.1, 80.0, 0.1), QRectF(20.0, 30.23, 80.0, 0.1) } << 2;
    QTest::newRow("a gap beside a photograph") << QList<QRectF>{ QRectF(20.0, 10.1, 80.0, 20.0), QRectF(20.0, 30.13, 80.0, 0.1) } << 2;
    QTest::newRow("a small gap beside a photograph") << QList<QRectF>{ QRectF(20.0, 10.1, 80.0, 20.0), QRectF(20.0, 30.12, 80.0, 0.1) } << 1;
    QTest::newRow("an overlap") << QList<QRectF>{ line, QRectF(20.0, 30.3, 80.0, 0.4) } << 2;
    QTest::newRow("the same place") << QList<QRectF>{ line, line } << 2;
    QTest::newRow("a divided band") << QList<QRectF>{ QRectF(20.0, 30.1, 30.0, 0.4), QRectF(50.0, 30.1, 50.0, 0.4), next } << 1;
    QTest::newRow("another band divided from its middle") << QList<QRectF>{ line, QRectF(50.0, 30.5, 10.0, 0.4), QRectF(60.0, 30.5, 40.0, 0.4), QRectF(20.0, 30.5, 30.0, 0.4) } << 1;
    QTest::newRow("an unfinished band") << QList<QRectF>{ line, next, QRectF(20.0, 30.9, 30.0, 0.4), QRectF(50.0, 30.9, 40.0, 0.4) } << 2;
    QTest::newRow("a band after an unfinished one") << QList<QRectF>{ line, QRectF(20.0, 30.5, 30.0, 0.4), QRectF(20.0, 30.9, 80.0, 0.4) } << 3;
    QTest::newRow("over the side of the page") << QList<QRectF>{ QRectF(-100.0, 30.1, 110.0, 0.4), QRectF(-100.0, 30.5, 110.0, 0.4), QRectF(-100.0, 30.9, 110.0, 0.4) } << 1;
    QTest::newRow("a corner") << QList<QRectF>{ QRectF(20.0, 30.1, 40.0, 0.4), QRectF(60.0, 30.5, 40.0, 0.4) } << 2;
    QTest::newRow("a band of another height") << QList<QRectF>{ QRectF(20.0, 30.1, 40.0, 0.4), QRectF(60.0, 30.1, 40.0, 0.8) } << 2;
    QTest::newRow("columns") << QList<QRectF>{ QRectF(20.1, 30.0, 0.4, 80.0), QRectF(20.5, 30.0, 0.4, 30.0), QRectF(20.5, 60.0, 0.4, 50.0) } << 1;
    QTest::newRow("nothing thin") << QList<QRectF>{ QRectF(20.0, 10.0, 80.0, 20.0), QRectF(20.0, 30.0, 80.0, 20.0) } << 2;
    QTest::newRow("nothing thin, one hidden") << QList<QRectF>{ QRectF(20.0, 10.0, 80.0, 20.0), hidden, QRectF(20.0, 30.0, 80.0, 20.0) } << 2;
    QTest::newRow("one hidden") << QList<QRectF>{ hidden, line, hidden, next, hidden } << 1;
    QTest::newRow("one hidden in an unfinished band") << QList<QRectF>{ line, QRectF(20.0, 30.5, 30.0, 0.4), hidden } << 2;
    QTest::newRow("one of another height between") << QList<QRectF>{ QRectF(20.0, 30.1, 40.0, 0.3), QRectF(60.0, 30.1, 40.0, 20.0), QRectF(20.0, 30.4, 40.0, 19.7) } << 3;
    QTest::newRow("one hidden in a band") << QList<QRectF>{ line, QRectF(20.0, 30.5, 30.0, 0.4), hidden, QRectF(50.0, 30.5, 50.0, 0.4) } << 1;
}

void RasterImageTest::joinedAreas()
{
    // Images are one object only if they fill a rectangle
    QFETCH(QList<QRectF>, areas);
    QFETCH(int, elementCount);
    // The clip would cut the areas over the side of the page
    const bool isClipped = std::none_of(areas.cbegin(), areas.cend(), [](const QRectF& area) { return area.left() < 0.0; });
    for (const bool isTurned : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        if (isClipped)
        {
            page.add(isTurned ? "0 0 150 200 re W n " : "0 50 200 150 re W n ");
        }
        for (const QRectF& area : areas)
        {
            page.add(drawImage(image, createMatrix(isTurned ? QRectF(area.top(), area.left(), area.height(), area.width()) : area, 0, false)));
        }
        const RasterTestTileDrawer drawer(Kind::PageGroup);
        QCOMPARE(drawer.createPage(page.build(), 0, RasterTestDrawOptions()).drawList->getElementCount(), elementCount);
    }
}

void RasterImageTest::transparentStrips_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<double>("size");
    QTest::addColumn<double>("gap");
    for (const double size : { 0.3, 0.72, 0.9 })
    {
        for (const char* type : { "SMask", "clip", "key", "tiling", "tiling with holes", "tiling with alpha", "shading", "intents", "alphas", "soft and plain" })
        {
            QTest::addRow("%s, %.2f px", type, size) << QByteArray(type) << size << 0.0;
        }
    }
    for (const char* type : { "Separation", "DeviceN", "Separation, overprint" })
    {
        QTest::newRow(type) << QByteArray(type) << 0.25 << 0.0;
    }
    QTest::newRow("gaps") << QByteArray("plain") << 0.4 << 0.04;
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
    const bool isAlphaInCell = type == "tiling with alpha";
    QByteArray content = type == "SMask" || type == "alphas" || type == "soft and plain" || isAlphaInCell ? QByteArray() : half;
    const bool isTiling = type.startsWith("tiling");
    if (isTiling)
    {
        content += "/Pattern cs " + page.addTilingPattern((isAlphaInCell ? half : QByteArray()) + (type == "tiling with holes" ? "0 g 0 0 10.5 20 re f" : "0 g 0 0 20 20 re f"), QRectF(0, 0, 20, 20), 20.0, 20.0) + " scn ";
    }
    if (type == "shading")
    {
        content += "/Pattern cs " + page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction({ 0.0 }, { 0.0 })) + " scn ";
    }
    const int count = int(100.0 / (size + gap));

    // Two equal spaces are different objects of the document
    std::array<QByteArray, 2> inks;
    std::array<QByteArray, 2> inkImages;
    const bool isInkStencil = type == "Separation" || type == "DeviceN";
    if (isInkStencil || type == "Separation, overprint")
    {
        for (size_t i = 0; i < inks.size(); ++i)
        {
            const QByteArray space = type == "DeviceN" ? page.createDeviceN({ "Orange" }, { { 0, 0.5, 1, 0 } }) : RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0.5, 1, 0 });
            inks[i] = page.addColorSpace(space) + " cs 1 scn ";
            inkImages[i] = page.addImage(RasterTestImageData{ 1, 1, 8, space, { 255 }, QByteArray() });
        }
        content += page.addState("/op true") + " gs ";
    }
    for (int i = 0; i < count; ++i)
    {
        const QByteArray strip = drawImage(type == "SMask" || (type == "soft and plain" && i % 2 == 0) ? soft : type == "key" ? key : isTiling || type == "shading" || isInkStencil ? stencil :
                                           type == "Separation, overprint" ? inkImages[size_t(i % 2)] : plain,
                                           createMatrix(QRectF(20.0, 30.0 + i * (size + gap), 100.0, size), 0, false));
        const QByteArray prefix = type == "clip" ? QByteArray("25.5 10 80 160 re W n ") : type == "intents" ? QByteArray(i % 2 == 0 ? "/Perceptual ri " : "/Saturation ri ") :
                                  type == "soft and plain" ? (i % 2 == 0 ? whole : half) : type == "alphas" ? page.addState(i % 2 == 0 ? "/ca 0.5" : "/ca 0.500001") + " gs " :
                                  isInkStencil ? inks[size_t(i % 2)] : QByteArray();
        content += "q " + prefix + strip + "Q ";
    }
    page.add(content);
    const RasterTestImage image = draw(page);
    QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
    std::vector<StripPart> parts;
    for (int i = 0; i < count; ++i)
    {
        StripPart part;
        part.area = type == "clip" ? QRectF(25.5, 30.0 + i * (size + gap), 80.0, size) : QRectF(20.0, 30.0 + i * (size + gap), 100.0, size);
        part.image = part.area;
        part.opacity = 0.5;
        parts.push_back(part);
    }
    const JoinedStrips joined(parts);
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            const double painted = type == "tiling with holes" ? std::clamp(10.5 - x % 20, 0.0, 1.0) : 1.0;
            const double alpha = joined.getPixel(x, y).first * painted;
            QVERIFY2(std::abs(image.getValue(x, y, 1) - alpha) < 2e-5, qPrintable(QString("[%1, %2]: %3, expected %4").arg(x).arg(y).arg(image.getValue(x, y, 1)).arg(alpha)));

            // The numbers themselves: inside of the picture, and in the large gaps
            if (type != "plain" && x > 26 && x < 100 && y > 31 && y < 125)
            {
                QVERIFY(std::abs(image.getValue(x, y, 1) - 0.5 * painted) < 2e-5);
            }
        }
    }
}

void RasterImageTest::maskedStrips()
{
    // Every second strip is not painted, its color is the color key: a half of each pixel is painted, and it has the color of the other strips
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    std::array<QByteArray, 2> images;
    for (unsigned int i = 0; i < 2; ++i)
    {
        images[i] = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { i == 0 ? 204u : 7u }, "/Mask [5 9]" });
    }
    for (int i = 0; i < 200; ++i)
    {
        page.add(drawImage(images[size_t(i % 2)], createMatrix(QRectF(20.0, 30.0 + 0.5 * i, 100.0, 0.5), 0, false)));
    }
    const QString failure = compare(draw(page), [](int x, int y) { return std::vector<double>{ 0.8, QRect(20, 30, 100, 100).contains(x, y) ? 0.5 : 0.0 }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterImageTest::stripsOverBackdrop()
{
    // Strips of stencil masks painted by a pattern, whose cells are multiplied by the page under them (11.6.7): 0.5 * 0.4
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
    page.add("0.5 g 0 0 200 200 re f /Pattern cs " + page.addTilingPattern(page.addState("/BM /Multiply") + " gs 0.4 g 0 0 20 20 re f", QRectF(0, 0, 20, 20), 20.0, 20.0) + " scn ");
    for (int i = 0; i < 200; ++i)
    {
        page.add(drawImage(stencil, createMatrix(QRectF(20.0, 30.0 + 0.5 * i, 100.0, 0.5), 0, false)));
    }
    QString failure = compare(draw(page), [](int x, int y) { return std::vector<double>{ QRect(20, 30, 100, 100).contains(x, y) ? 0.2 : 0.5, 1.0 }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // Painted by a shading with the overprint: DeviceCMYK specifies all the colorants of the page, so none of them is kept (11.7.4.3)
    RasterTestPage inkPage;
    inkPage.setGroup("/CS /DeviceCMYK");
    const QByteArray inkStencil = inkPage.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
    const std::vector<double> color = { 0.1, 0.2, 0.3, 0.4 };
    inkPage.add("0.5 0.6 0 0.1 k 0 0 200 200 re f " + inkPage.addState("/op true") + " gs /Pattern cs " +
                inkPage.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceCMYK /Coords [0 0 200 0] /Function " + RasterTestPage::createExponentialFunction(color, color)) + " scn ");
    for (int i = 0; i < 200; ++i)
    {
        inkPage.add(drawImage(inkStencil, createMatrix(QRectF(20.0, 30.0 + 0.5 * i, 100.0, 0.5), 0, false)));
    }
    failure = compare(draw(inkPage), [](int x, int y) { return QRect(20, 30, 100, 100).contains(x, y) ? std::vector<double>{ 0.1, 0.2, 0.3, 0.4, 1.0 } : std::vector<double>{ 0.5, 0.6, 0.0, 0.1, 1.0 }; });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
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
    // Strips of different widths are not one object, and none of them is painted as wide as the widest one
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
        for (int i = 0; i < 200; ++i)
        {
            const double begin = 90.0 + 0.3 * i;
            const int side = int(std::floor(60.5 + 0.04 * i));
            if (begin + 0.3 > y && begin < y + 1.0)
            {
                QCOMPARE(result.getValue(side - 2, y, 1), 1.0f);
                QCOMPARE(result.getValue(side + 1, y, 1), 0.0f);
            }
        }
    }
}

void RasterImageTest::randomStrips_data()
{
    QTest::addColumn<int>("seed");
    QTest::addColumn<QByteArray>("type");
    for (const auto& [type, count] : std::vector<std::pair<const char*, int>>{ { "joined", 24 }, { "divided", 12 }, { "alone", 10 }, { "gaps", 10 }, { "overlaps", 8 }, { "triangle", 8 } })
    {
        for (int i = 0; i < count; ++i)
        {
            QTest::addRow("%s %d", type, i) << i << QByteArray(type);
        }
    }
}

void RasterImageTest::randomStrips()
{
    // Images that fill a rectangle in any order, with any masks, opacities and clips, with a strip thinner than a pixel among them. The colors and the
    // masks change in the middle of an image, which is at a side of a pixel.
    //
    // divided: a band has more images side by side. They have one color.
    // alone: images that cannot be one object (AIS is not the same, which has no effect on their picture) are composited one over another. Each of them has
    // rounded sides, if it has a middle of a pixel, and does not depend on the others.
    // gaps: with a gap or with other widths they are not one object either.
    // overlaps: the common area of two images, at most 0.05 px, is counted in both.
    // triangle: a common clip that is not a rectangle.
    QFETCH(int, seed);
    QFETCH(QByteArray, type);
    std::mt19937 generator{ unsigned(seed) };
    const auto random = [&generator](double minimum, double maximum) { return std::uniform_real_distribution<double>(minimum, maximum)(generator); };
    constexpr int PAGE_COUNT = 8;
    int comparedCount = 0;
    int paintedCount = 0;
    for (int attempt = 0; attempt < 100 && comparedCount < PAGE_COUNT; ++attempt)
    {
        std::vector<StripPart> parts;    // Two for each image
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        page.add("0.2 g ");
        const bool isRow = generator() % 2 == 0;
        const bool isReversed = generator() % 2 == 0;
        const bool isStencil = generator() % 3 == 0;
        const bool isWidthEqual = type != "gaps" || generator() % 2 == 0;
        const int clipType = type == "triangle" || type == "divided" ? 0 : type == "gaps" || type == "overlaps" ? 2 * int(generator() % 2) : int(generator() % 4);
        const double thickness = generator() % 2 == 0 ? 0.9 : 4.0;
        const QRectF commonClip(random(20.0, 40.0), random(20.0, 40.0), random(60.0, 120.0), random(60.0, 120.0));
        const std::array<QPointF, 3> triangle = { QPointF(random(10.0, 60.0), random(10.0, 60.0)), QPointF(random(120.0, 190.0), random(20.0, 100.0)), QPointF(random(30.0, 120.0), random(120.0, 190.0)) };
        std::vector<QByteArray> contents;
        const int count = 2 + int(generator() % 60);
        double position = random(10.0, 60.0);
        double previousLength = 0.0;
        bool isThin = false;
        const double commonBegin = random(10.0, 50.0);
        const double commonMiddle = std::floor(random(60.0, 110.0));
        for (int i = 0; i < count; ++i)
        {
            const double length = random(0.03, thickness);
            if (type == "overlaps" && i > 0)
            {
                position -= random(0.0, 0.95) * std::min(0.05, 0.25 * std::min(length, previousLength));
            }
            previousLength = length;
            const double begin = isWidthEqual ? commonBegin : random(10.0, 50.0);
            const double middle = isWidthEqual ? commonMiddle : std::floor(random(60.0, 110.0));
            const double end = 2.0 * middle - begin;
            const QRectF box = isRow ? QRectF(begin, position, end - begin, length) : QRectF(position, begin, length, end - begin);
            const double bandPosition = position;
            const std::array<QRectF, 2> halves = { isRow ? QRectF(begin, position, middle - begin, length) : QRectF(position, begin, length, middle - begin),
                                                   isRow ? QRectF(middle, position, end - middle, length) : QRectF(position, middle, length, end - middle) };
            position += length + (type == "gaps" ? random(0.06, 0.9) : 0.0);
            if (position > 190.0)
            {
                break;
            }

            if (type == "divided")
            {
                std::vector<double> sides = { begin, end };
                for (int j = int(generator() % 4); j > 0; --j)
                {
                    sides.push_back(random(begin + 1.0, end - 1.0));
                }
                std::sort(sides.begin(), sides.end());
                const bool isBackward = generator() % 2 == 0;
                std::vector<QByteArray> band;
                for (size_t j = 0; j + 1 < sides.size(); ++j)
                {
                    StripPart part;
                    part.area = isRow ? QRectF(sides[j], bandPosition, sides[j + 1] - sides[j], length) : QRectF(bandPosition, sides[j], length, sides[j + 1] - sides[j]);
                    part.image = part.area;
                    const unsigned int sample = generator() % 256;
                    part.color = sample / 255.0;
                    part.opacity = int(random(1.0, 100.0)) / 100.0;
                    isThin = isThin || std::floor(bandPosition + 0.5) >= std::floor(bandPosition + length + 0.5);
                    parts.push_back(part);
                    band.push_back(page.addState("/ca " + RasterTestPage::number(part.opacity)) + " gs " + drawImage(page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { sample }, QByteArray() }), createMatrix(part.area, 0, false)));
                }
                if (isBackward)
                {
                    std::reverse(band.begin(), band.end());
                }
                contents.push_back(std::accumulate(band.cbegin(), band.cend(), QByteArray()));
                continue;
            }

            // Two samples along the strip
            const int width = isRow ? 2 : 1;
            const int height = isRow ? 1 : 2;
            const std::vector<unsigned int> samples = { (unsigned int)(generator() % 256), (unsigned int)(generator() % 256) };
            const std::vector<unsigned int> masks = { (unsigned int)(generator() % 256), (unsigned int)(generator() % 256) };
            const std::vector<unsigned int> bits = { masks[0] / 160, masks[1] / 160 };
            const double alpha = generator() % 3 == 0 ? 0.5 : generator() % 2 == 0 ? 1.0 : int(random(0.0, 100.0)) / 100.0;
            const int maskType = isStencil ? 5 : int(generator() % 5);
            RasterTestImageData data{ width, height, 8, "/DeviceGray", samples, QByteArray() };
            switch (maskType)
            {
                case 0:
                    data.entries = "/SMask " + page.addImageObject(RasterTestImageData{ width, height, 8, "/DeviceGray", masks, QByteArray() });
                    break;
                case 1:
                    data.entries = "/Mask " + page.addImageObject(RasterTestImageData{ width, height, 1, "", bits, "/ImageMask true" });
                    break;
                case 2:
                    data.entries = "/Mask [100 200]";
                    break;
                case 5:
                    data = RasterTestImageData{ width, height, 1, "", bits, "/ImageMask true" };
                    break;
                default:
                    break;
            }

            // No clip, a common one, its own outline, and its own one that cuts a side
            const QRectF ownClip = box.adjusted(isRow ? 7.3 : 0.0, isRow ? 0.0 : 7.3, 0.0, 0.0);
            const QRectF clip = clipType == 1 ? commonClip : clipType == 2 ? box : ownClip;
            const QRectF area = clipType == 0 ? box : box.intersected(clip);
            const auto isWithoutMiddle = [](double first, double last) { return std::floor(first + 0.5) >= std::floor(last + 0.5); };
            isThin = isThin || (!area.isEmpty() && (isWithoutMiddle(area.top(), area.bottom()) || isWithoutMiddle(area.left(), area.right())));
            for (size_t half = 0; half < 2; ++half)
            {
                StripPart part;
                part.image = area;
                part.area = clipType == 0 ? halves[half] : halves[half].intersected(clip);
                part.color = isStencil ? 0.2 : samples[half] / 255.0;
                const bool isKeyed = samples[half] >= 100 && samples[half] <= 200;
                part.opacity = alpha * (maskType == 0 ? masks[half] / 255.0 : 1.0);
                part.shape = maskType == 1 || maskType == 5 ? 1.0 - bits[half] : maskType == 2 && isKeyed ? 0.0 : 1.0;
                parts.push_back(part);
            }
            const QByteArray clipContent = clipType == 0 ? QByteArray() : RasterTestPage::rect(QRectF(clip.left(), SIZE - clip.bottom(), clip.width(), clip.height())) + "W n ";
            const QByteArray state = page.addState("/ca " + RasterTestPage::number(alpha) + (type == "alone" && i % 2 == 0 ? " /AIS true" : " /AIS false")) + " gs ";
            contents.push_back("q " + clipContent + state + drawImage(page.addImage(data), createMatrix(box, 0, false)) + "Q ");
        }
        if (!isThin)
        {
            // Every image is alone
            continue;
        }
        if (type == "triangle")
        {
            for (size_t i = 0; i < 3; ++i)
            {
                page.add(RasterTestPage::numbers({ triangle[i].x(), SIZE - triangle[i].y() }) + (i == 0 ? " m " : " l "));
            }
            page.add("h W n ");
        }
        if (isReversed)
        {
            std::reverse(contents.begin(), contents.end());
            std::reverse(parts.begin(), parts.end());
        }
        std::for_each(contents.cbegin(), contents.cend(), [&page](const QByteArray& content) { page.add(content); });

        const RasterTestImage image = draw(page);
        QVERIFY2(image.isValid() && image.errors.isEmpty(), qPrintable(image.errors.join("; ")));
        ++comparedCount;
        const JoinedStrips joined(parts, type == "triangle" ? std::optional(triangle) : std::nullopt);
        const auto getAlone = [&parts](int x, int y)
        {
            std::pair<double, double> result(0.0, 0.0);
            for (const StripPart& part : parts)
            {
                // The half with the middle of the pixel; an image thinner than a pixel is longer in the other direction
                const double coverage = part.image.isEmpty() ? 0.0 : getPart(getRoundedSides(part.image.left(), part.image.right()), x) * getPart(getRoundedSides(part.image.top(), part.image.bottom()), y);
                if (coverage == 0.0)
                {
                    continue;
                }
                const QPointF point(std::clamp(x + 0.5, part.image.left(), part.image.right()), std::clamp(y + 0.5, part.image.top(), part.image.bottom()));
                const double alpha = part.area.contains(point) ? coverage * part.shape * part.opacity : 0.0;
                result = { result.first * (1.0 - alpha) + alpha, result.second * (1.0 - alpha) + alpha * part.color };
            }
            return result;
        };
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const auto [alpha, color] = type == "alone" || type == "gaps" ? getAlone(x, y) : joined.getPixel(x, y);
                const double value = image.getValue(x, y, 1);
                const double valueColor = value * image.getValue(x, y, 0);
                paintedCount += alpha > 0.01 ? 1 : 0;
                if (std::abs(value - alpha) > 3e-5 || std::abs(valueColor - color) > 3e-5)
                {
                    QFAIL(qPrintable(QString("Page %1, [%2, %3]: alpha %4, expected %5, color times alpha %6, expected %7").arg(attempt).arg(x).arg(y).arg(value).arg(alpha).arg(valueColor).arg(color)));
                }
            }
        }
    }

    // Nothing is skipped
    QCOMPARE(comparedCount, PAGE_COUNT);
    QVERIFY2(paintedCount > PAGE_COUNT * 100, qPrintable(QString::number(paintedCount)));
}

void RasterImageTest::opaqueStrips_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<double>("size");
    QTest::addColumn<bool>("isTurned");
    for (const char* type : { "stencil over each strip", "images and stencils in turns", "stencils of two colors", "own triangles", "a path in the middle" })
    {
        for (const double size : { 0.34, 0.72, 0.95 })
        {
            QTest::addRow("%s, %.2f px", type, size) << QByteArray(type) << size << false;
        }
        QTest::addRow("%s, 0.72 px, columns", type) << QByteArray(type) << 0.72 << true;
    }
}

void RasterImageTest::opaqueStrips()
{
    // Opaque strips that cannot be one object stay opaque: a pixel with its middle in one of them is complete, whatever is beside it
    QFETCH(QByteArray, type);
    QFETCH(double, size);
    QFETCH(bool, isTurned);
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
    const int count = int(80.0 / size);
    for (int i = 0; i < count; ++i)
    {
        const QRectF strip(20.3, 30.2 + i * size, 100.0, size);
        const QTransform matrix = createMatrix(isTurned ? QRectF(strip.top(), strip.left(), strip.height(), strip.width()) : strip, 0, false);
        const bool isOdd = i % 2 != 0;
        if (type == "stencil over each strip")
        {
            page.add(drawImage(image, matrix) + drawImage(stencil, matrix));
        }
        else if (type == "images and stencils in turns")
        {
            page.add(drawImage(isOdd ? image : stencil, matrix));
        }
        else if (type == "stencils of two colors")
        {
            page.add((isOdd ? "0 g " : "0.001 g ") + drawImage(stencil, matrix));
        }
        else if (type == "own triangles")
        {
            page.add("q -300 " + RasterTestPage::number(-300.0 - i) + " m 900 -300 l -300 900 l h W n " + drawImage(image, matrix) + "Q ");
        }
        else
        {
            page.add((i == count / 2 ? "0 0 1 1 re f " : "") + drawImage(image, matrix));
        }
    }
    const RasterTestImage result = draw(page);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    const double end = 30.2 + count * size;
    for (int along = 0; along < SIZE; ++along)
    {
        for (int across = 0; across < SIZE; ++across)
        {
            if (along + 0.5 > 20.3 && along + 0.5 < 120.3 && across + 0.5 > 30.2 && across + 0.5 < end)
            {
                const double alpha = isTurned ? result.getValue(across, along, 1) : result.getValue(along, across, 1);
                QVERIFY2(alpha > 1.0 - 1e-5, qPrintable(QString("[%1, %2]: %3").arg(along).arg(across).arg(alpha)));
            }
        }
    }
}

void RasterImageTest::randomOpaqueStrips_data()
{
    QTest::addColumn<int>("seed");
    for (int i = 0; i < 30; ++i)
    {
        QTest::addRow("%d", i) << i;
    }
}

void RasterImageTest::randomOpaqueStrips()
{
    // Layers of opaque images and stencils beside each other, with paths between them and with clips that cover them: every pixel with its middle in a layer
    // is complete. The images of a layer are the parts of one rectangle; ordinary images have any sides and gaps, with thin ones between them.
    QFETCH(int, seed);
    std::mt19937 generator{ unsigned(seed) };
    const auto random = [&generator](double minimum, double maximum) { return std::uniform_real_distribution<double>(minimum, maximum)(generator); };
    for (int run = 0; run < 6; ++run)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 77 }, QByteArray() });
        const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
        const QByteArray opaque = page.addState("/AIS false") + " gs ";
        const QByteArray other = page.addState("/AIS true") + " gs ";
        const int kindCount = 1 + int(generator() % 6);
        std::vector<QRectF> areas;
        const int layerCount = 1 + int(generator() % 3);
        for (int layer = 0; layer < layerCount; ++layer)
        {
            const bool isRow = generator() % 2 == 0;
            const bool isOrdinary = generator() % 3 == 0;
            const double thickness = generator() % 2 == 0 ? 0.95 : 3.0;
            const double begin = random(10.0, 60.0);
            const double end = random(90.0, 190.0);
            std::vector<QRectF> strips;
            for (double position = random(10.0, 60.0); position < 150.0;)
            {
                // An ordinary image can have a thin one of another width beside it
                const bool isThin = !isOrdinary || strips.size() % 2 != 0;
                const double length = isThin ? random(0.05, isOrdinary ? 0.95 : thickness) : random(1.0, 20.0);
                const double stripBegin = isOrdinary ? random(10.0, 60.0) : begin;
                const double stripEnd = isOrdinary ? random(90.0, 190.0) : end;
                strips.push_back(isRow ? QRectF(stripBegin, position, stripEnd - stripBegin, length) : QRectF(position, stripBegin, length, stripEnd - stripBegin));
                position += length + (isOrdinary ? random(0.0, 0.9) : 0.0);
                if (!isOrdinary || !isThin)
                {
                    areas.push_back(strips.back());
                }
            }
            if (!isOrdinary)
            {
                // A pixel is complete also with its middle at the side of two strips
                areas.push_back(std::accumulate(strips.cbegin(), strips.cend(), QRectF(), [](const QRectF& sum, const QRectF& strip) { return sum.united(strip); }));
            }
            if (generator() % 2 == 0)
            {
                std::reverse(strips.begin(), strips.end());
            }
            for (const QRectF& strip : strips)
            {
                const QByteArray outline = RasterTestPage::rect(QRectF(strip.left() - 0.5, SIZE - strip.bottom() - 0.5, strip.width() + 1.0, strip.height() + 1.0));
                const QTransform matrix = createMatrix(strip, 0, false);
                switch (generator() % (unsigned int)(kindCount))
                {
                    case 0:
                        page.add(opaque + drawImage(image, matrix));
                        break;
                    case 1:
                        page.add(opaque + "0.3 g " + drawImage(stencil, matrix));
                        break;
                    case 2:
                        page.add(opaque + "0.6 g " + drawImage(image, matrix) + drawImage(stencil, matrix));
                        break;
                    case 3:
                        page.add("1 1 3 3 re f " + drawImage(image, matrix));
                        break;
                    case 4:
                        page.add("q " + outline + "W n " + drawImage(image, matrix) + "Q ");
                        break;
                    default:
                        page.add("q -300 " + RasterTestPage::number(-300.0 - int(generator() % 50)) + " m 900 -300 l -300 900 l h W n " + other + drawImage(image, matrix) + "Q ");
                        break;
                }
            }
        }
        const RasterTestImage result = draw(page);
        QVERIFY(result.isValid() && result.errors.isEmpty());
        for (const QRectF& area : areas)
        {
            for (int y = int(std::ceil(area.top() - 0.4999)); y + 0.5001 < area.bottom(); ++y)
            {
                for (int x = int(std::ceil(area.left() - 0.4999)); x + 0.5001 < area.right(); ++x)
                {
                    if (result.getValue(x, y, 1) < 1.0f - 1e-5f)
                    {
                        QFAIL(qPrintable(QString("Run %1, [%2, %3]: %4").arg(run).arg(x).arg(y).arg(result.getValue(x, y, 1))));
                    }
                }
            }
        }
    }
}

void RasterImageTest::opaqueDivision_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<int>("seed");
    QTest::newRow("two columns, 0.72 px, a path") << QByteArray("columns path 0.72") << 0;
    QTest::newRow("two columns, 0.30 px, a path") << QByteArray("columns path 0.3") << 0;
    QTest::newRow("two columns, 0.72 px, a stencil") << QByteArray("columns stencil 0.72") << 0;
    QTest::newRow("two columns, 0.30 px, a stencil") << QByteArray("columns stencil 0.3") << 0;
    QTest::newRow("a high band before lines") << QByteArray("high") << 0;
    for (const char* type : { "grid", "nested", "nested thin" })
    {
        for (int i = 0; i < 12; ++i)
        {
            QTest::addRow("%s %d", type, i) << QByteArray(type) << i;
        }
    }
}

void RasterImageTest::opaqueDivision()
{
    // Opaque images that cover an area without gaps paint all its pixels completely, whatever their order, sizes and the objects between them are
    QFETCH(QByteArray, type);
    QFETCH(int, seed);
    std::mt19937 generator{ unsigned(seed) };
    const auto random = [&generator](double minimum, double maximum) { return std::uniform_real_distribution<double>(minimum, maximum)(generator); };
    const bool isGiven = type == "high" || type.startsWith("columns");
    const int runCount = isGiven ? 1 : 6;
    for (int run = 0; run < runCount; ++run)
    {
        QRectF area(random(10.0, 30.0), random(10.0, 30.0), random(20.0, 80.0), random(20.0, 80.0));
        std::vector<QRectF> images;
        int specialImage = -1;
        bool isStencil = false;
        if (type.startsWith("columns"))
        {
            const double size = type.split(' ').back().toDouble();
            isStencil = type.contains("stencil");
            specialImage = isStencil ? 50 : 40;
            area = QRectF(20.0, 20.0, 160.0, 60.0 * size);
            for (int i = 0; i < 60; ++i)
            {
                images.emplace_back(20.0, 20.0 + i * size, 80.6, size);
                images.emplace_back(100.6, 20.0 + i * size, 79.4, size);
            }
        }
        else if (type == "high")
        {
            // The images are higher than wide and end in the next tile
            area = QRectF(20.0, 5.0, 100.0, 190.0);
            for (int i = 0; i < 10; ++i)
            {
                images.emplace_back(20.0 + 10.0 * i, 5.0, 10.0, 130.0);
            }
            for (int i = 0; i < 200; ++i)
            {
                images.emplace_back(20.0, 135.0 + 0.3 * i, 100.0, 0.3);
            }
        }
        else if (type == "grid")
        {
            const int columnCount = 1 + int(generator() % 12);
            const int rowCount = 10 + int(generator() % 90);
            const bool isByRows = generator() % 2 == 0;
            for (int i = 0; i < columnCount * rowCount; ++i)
            {
                const int column = isByRows ? i % columnCount : i / rowCount;
                const int row = isByRows ? i / columnCount : i % rowCount;
                images.emplace_back(area.left() + column * area.width() / columnCount, area.top() + row * area.height() / rowCount, area.width() / columnCount, area.height() / rowCount);
            }
        }
        else
        {
            // Every part is divided into two or more, until it is small
            const double smallest = type == "nested thin" ? 0.3 : 3.0;
            std::vector<QRectF> stack = { area };
            while (!stack.empty())
            {
                const QRectF part = stack.back();
                stack.pop_back();
                const bool isRow = part.height() * random(0.3, 3.0) > part.width();
                const double length = isRow ? part.height() : part.width();
                if (length < 2.0 * smallest || images.size() + stack.size() > 300 || (images.size() > 20 && generator() % 8 == 0))
                {
                    images.push_back(part);
                    continue;
                }
                const int count = 2 + int(generator() % (type == "nested thin" ? 20 : 3));
                std::vector<double> sides = { 0.0, length };
                for (int i = 1; i < count; ++i)
                {
                    sides.push_back(random(0.0, length));
                }
                std::sort(sides.begin(), sides.end());
                for (size_t i = 0; i + 1 < sides.size(); ++i)
                {
                    const double size = sides[i + 1] - sides[i];
                    stack.push_back(isRow ? QRectF(part.left(), part.top() + sides[i], part.width(), size) : QRectF(part.left() + sides[i], part.top(), size, part.height()));
                }
            }
        }
        if (!isGiven && generator() % 2 == 0)
        {
            specialImage = int(generator() % images.size());
            isStencil = generator() % 2 == 0;
        }
        if (!isGiven && generator() % 4 == 0)
        {
            std::shuffle(images.begin(), images.end(), generator);
        }

        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 77 }, QByteArray() });
        const QByteArray stencil = page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
        for (size_t i = 0; i < images.size(); ++i)
        {
            const bool isSpecial = int(i) == specialImage;
            page.add((isSpecial && !isStencil ? "0 0 1 1 re f " : "") + drawImage(isSpecial && isStencil ? stencil : image, createMatrix(images[i], 0, false)));
        }
        RasterTestTileDrawer drawer(Kind::PageGroup);
        drawer.setSettingsFunction([](Settings& settings) { settings.tileSize = 64; });
        const RasterTestImage result = drawer.draw(page.build(), 0, RasterTestDrawOptions());
        QVERIFY(result.isValid() && result.errors.isEmpty());
        for (int y = int(std::ceil(area.top() - 0.4999)); y + 0.5001 < area.bottom(); ++y)
        {
            for (int x = int(std::ceil(area.left() - 0.4999)); x + 0.5001 < area.right(); ++x)
            {
                const bool isColorRight = (specialImage >= 0 && isStencil) || std::abs(result.getValue(x, y, 0) - 77.0 / 255.0) < 1e-4;
                if (result.getValue(x, y, 1) < 1.0f - 1e-5f || !isColorRight)
                {
                    QFAIL(qPrintable(QString("Run %1, [%2, %3]: %4, %5").arg(run).arg(x).arg(y).arg(result.getValue(x, y, 1)).arg(result.getValue(x, y, 0))));
                }
            }
        }
    }
}

void RasterImageTest::photographBesideLine_data()
{
    QTest::addColumn<double>("side");
    QTest::addColumn<bool>("isBetween");
    for (const double side : { 100.0, 100.3, 100.6, 100.8 })
    {
        QTest::addRow("%.1f", side) << side << false;
        QTest::addRow("%.1f, a path between", side) << side << true;
    }
}

void RasterImageTest::photographBesideLine()
{
    // A photograph has whole sides, whatever is beside it: a thin line of a half of its width under it, and another photograph above it, which is painted
    // after a path or directly
    QFETCH(double, side);
    QFETCH(bool, isBetween);
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 255 }, QByteArray() });
    const QByteArray black = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const double bottom = side + 30.0;
    page.add(drawImage(image, createMatrix(QRectF(20.4, side, 100.0, 30.0), 0, false)) + drawImage(black, createMatrix(QRectF(20.4, bottom, 50.0, 0.4), 0, false)));
    page.add((isBetween ? "0 0 1 1 re f " : "") + drawImage(image, createMatrix(QRectF(20.4, side - 40.0, 100.0, 40.0), 0, false)));
    const RasterTestImage result = draw(page);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    const int end = int(std::floor(bottom + 0.5));
    for (int y = 0; y < SIZE; ++y)
    {
        // To the right of the line, and left of it
        for (const int x : { 19, 90, 119, 120 })
        {
            const float expected = x >= 20 && x < 120 && y >= int(std::floor(side - 39.5)) && y < end ? 1.0f : 0.0f;
            QVERIFY2(std::abs(result.getValue(x, y, 1) - expected) < 1e-5f, qPrintable(QString("[%1, %2]: %3").arg(x).arg(y).arg(result.getValue(x, y, 1))));
        }
    }

    // The line is there: under the photograph, or in its last pixel
    const int row = int(std::floor(bottom));
    const float value = result.getValue(40, row, 1) * (1.0f - result.getValue(40, row, 0)) + result.getValue(40, row + 1, 1);
    QVERIFY2(value > 0.19f, qPrintable(QString::number(value)));
}

void RasterImageTest::stripsWithOthers_data()
{
    QTest::addColumn<QByteArray>("before");
    QTest::addColumn<QByteArray>("between");
    QTest::addColumn<int>("elementCount");
    QTest::addColumn<double>("firstAlpha");
    QTest::addColumn<double>("secondAlpha");
    const QByteArray none;
    const QByteArray turned = "q 40 10 -10 40 50 50 cm IMAGE Do Q ";
    const QByteArray over = "q 100 0 0 100 200 10 cm IMAGE Do Q ";
    QTest::newRow("nothing") << none << none << 1 << 0.5 << 0.5;
    QTest::newRow("a turned image before them") << turned << none << 2 << 0.5 << 0.5;
    QTest::newRow("an image under them") << over << none << 2 << 0.75 << 0.75;
    QTest::newRow("a turned image between them") << none << turned << 3 << 0.5 << 0.5;
    QTest::newRow("an image between them") << none << over << 3 << 0.75 << 0.75;
    QTest::newRow("a clip for the second ones") << none << QByteArray("0 0 m 100 0 l 0 100 l h W n ") << 1 << 0.5 << 0.0;
    QTest::newRow("a clip that ends") << QByteArray("q 0 0 m 100 0 l 0 100 l h W n ") << QByteArray("Q /HALF gs ") << 1 << 0.0 << 0.5;
}

void RasterImageTest::stripsWithOthers()
{
    // The strips are found after an image that is not beside them too, and each of them keeps its own clip. The page is not a square.
    QFETCH(QByteArray, before);
    QFETCH(QByteArray, between);
    QFETCH(int, elementCount);
    QFETCH(double, firstAlpha);
    QFETCH(double, secondAlpha);
    const QSize size(300, 120);
    RasterTestPage page(QRectF(QPointF(0.0, 0.0), QSizeF(size)));
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const QByteArray half = page.addState("/ca 0.5");
    const auto addOther = [&](QByteArray content) { page.add(content.replace("IMAGE", image).replace("/HALF", half)); };
    const auto addStrips = [&](int first, int count)
    {
        // Under a clip that is a rectangle on the right side of the page
        for (int i = first; i < first + count; ++i)
        {
            page.add("q 215 5 60 110 re W n q 70.3 0 0 0.4 210.2 " + RasterTestPage::number(20.2 + 0.4 * i) + " cm " + image + " Do Q Q ");
        }
    };
    page.add(half + " gs ");
    addOther(before);
    addStrips(0, 100);
    addOther(between);
    addStrips(100, 100);
    const PDFDocument document = page.build();
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    RasterTestDrawOptions options;
    options.size = size;
    QCOMPARE(drawer.createPage(document, 0, options).drawList->getElementCount(), elementCount);
    const RasterTestImage result = drawer.draw(document, 0, options);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    for (int y = 0; y < size.height(); ++y)
    {
        // The distance from the bottom: the strips are from 20.2 to 60.2 and from there to 100.2
        const double position = size.height() - y - 0.5;
        const double alpha = position > 21.0 && position < 60.0 ? firstAlpha : position > 61.0 && position < 100.0 ? secondAlpha : -1.0;
        for (const int x : { 215, 240, 274 })
        {
            QVERIFY2(alpha < 0.0 || std::abs(result.getValue(x, y, 1) - alpha) < 1e-5, qPrintable(QString("[%1, %2]: %3").arg(x).arg(y).arg(result.getValue(x, y, 1))));
        }
        for (const int x : { 212, 214, 275, 279 })
        {
            QCOMPARE(result.getValue(x, y, 1), before.contains("200 10 cm") || between.contains("200 10 cm") ? (y >= 10 && y < 110 ? 0.5f : 0.0f) : 0.0f);
        }
    }
}

void RasterImageTest::stripsWithTwoClips()
{
    // The strips from 30 to 70 have no clip, those from 70 to 110 have a triangle to the left of the line from [180, 70] to [20, 110]
    for (const bool isReversed : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
        std::array<QByteArray, 2> contents;
        contents[1] = "q 0 130 m 180 130 l 20 90 l 0 85 l h W n ";
        for (int i = 0; i < 200; ++i)
        {
            contents[i < 100 ? 0 : 1] += drawImage(image, createMatrix(QRectF(10.0, 30.0 + 0.4 * i, 180.0, 0.4), 0, false));
        }
        contents[1] += "Q ";
        page.add(page.addState("/ca 0.5") + " gs " + contents[isReversed ? 1 : 0] + contents[isReversed ? 0 : 1]);
        const PDFDocument document = page.build();
        const RasterTestTileDrawer drawer(Kind::PageGroup);
        QCOMPARE(drawer.createPage(document, 0, RasterTestDrawOptions()).drawList->getElementCount(), 2);
        const RasterTestImage result = drawer.draw(document, 0, RasterTestDrawOptions());
        QCOMPARE(result.getValue(185, 50, 1), 0.5f);
        QCOMPARE(result.getValue(20, 50, 1), 0.5f);
        QCOMPARE(result.getValue(20, 90, 1), 0.5f);
        QCOMPARE(result.getValue(90, 80, 1), 0.5f);
        QCOMPARE(result.getValue(150, 100, 1), 0.0f);
        QCOMPARE(result.getValue(185, 90, 1), 0.0f);
    }
}

void RasterImageTest::hiddenStrips()
{
    // The filter of the content hides all images: also the strips, which are searched before they are painted
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    for (int i = 0; i < 40; ++i)
    {
        page.add(drawImage(image, createMatrix(QRectF(20.0, 30.0 + 0.25 * i, 100.0, 0.25), 0, false)));
    }
    const PDFDocument document = page.build();
    for (const bool isHidden : { false, true })
    {
        PDFRasterContentFilter filter;
        filter.hiddenContents = isHidden ? PDFRasterContentFilter::Images : PDFRasterContentFilter::Contents();
        const RasterTestTileDrawer drawer(Kind::PageGroup, Settings::AllShortcuts, RenderingIntent::RelativeColorimetric, filter);
        QCOMPARE(drawer.createPage(document, 0, RasterTestDrawOptions()).drawList->getElementCount(), isHidden ? 0 : 1);
        QCOMPARE(drawer.draw(document, 0, RasterTestDrawOptions()).getValue(50, 35, 1), isHidden ? 0.0f : 1.0f);
    }
}

void RasterImageTest::stripsWithClippedImages()
{
    // An image that its clip hides is before every strip. It paints nothing, and the strips are one object still: in a pixel of four strips, each
    // of a quarter, the alpha is 0.5, not the union of four objects.
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    page.add(page.addState("/ca 0.5") + " gs ");
    for (int i = 0; i < 40; ++i)
    {
        const QRectF strip(20.0, 30.25 + 0.25 * i, 100.0, 0.25);
        page.add("q 500 500 5 5 re W n " + drawImage(image, createMatrix(QRectF(20.0, 90.0, 100.0, 0.25), 0, false)) + " Q " + drawImage(image, createMatrix(strip, 0, false)));
    }
    const RasterTestImage result = draw(page);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    for (int y = 31; y < 40; ++y)
    {
        QVERIFY2(std::abs(result.getValue(50, y, 1) - 0.5f) < 1e-5f && std::abs(result.getValue(50, y, 0) - 0.2f) < 1e-5f, qPrintable(QString("Row %1: %2").arg(y).arg(result.getValue(50, y, 1))));
    }
    QCOMPARE(result.getValue(50, 90, 1), 0.0f);
}

void RasterImageTest::stripsAtSideOfClip()
{
    // The upper side of the strips is also that of their clip, a pentagon, and 0.4 of the pixel is under it. It is one side, so the alpha is
    // 0.4 * 0.5; with the coverages of the strips and of the clip multiplied it would be 0.4 * 0.4 * 0.5.
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    page.add(page.addState("/ca 0.5") + " gs ");
    for (int i = 0; i < 40; ++i)
    {
        page.add("q 20 20 m 180 20 l 180 189.4 l 60 189.4 l 20 100 l h W n 150 0 0 0.25 30 " + RasterTestPage::number(189.4 - 0.25 * (i + 1)) + " cm " + image + " Do Q ");
    }
    const RasterTestImage result = draw(page);
    QVERIFY(result.isValid() && result.errors.isEmpty());
    QVERIFY2(std::abs(result.getValue(100, 10, 1) - 0.2f) < 1e-4f, qPrintable(QString::number(result.getValue(100, 10, 1))));
    QCOMPARE(result.getValue(100, 9, 1), 0.0f);
    QCOMPARE(result.getValue(100, 11, 1), 0.5f);
    QCOMPARE(result.getValue(100, 18, 1), 0.5f);
}

void RasterImageTest::stripsOnHighPage()
{
    // A clip near the end of a page that is higher than wide
    const QSize size(100, 300);
    RasterTestPage page(QRectF(QPointF(0.0, 0.0), QSizeF(size)));
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    page.add(page.addState("/ca 0.5") + " gs 20 10 50 60 re W n ");
    for (int i = 0; i < 100; ++i)
    {
        page.add("q 80 0 0 0.4 10 " + RasterTestPage::number(20.2 + 0.4 * i) + " cm " + image + " Do Q ");
    }
    const PDFDocument document = page.build();
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    RasterTestDrawOptions options;
    options.size = size;
    QCOMPARE(drawer.createPage(document, 0, options).drawList->getElementCount(), 1);
    const RasterTestImage result = drawer.draw(document, 0, options);
    QCOMPARE(result.getValue(50, 260, 1), 0.5f);
    QCOMPARE(result.getValue(15, 260, 1), 0.0f);
}

void RasterImageTest::thinTiles_data()
{
    QTest::addColumn<int>("columnCount");
    QTest::addColumn<int>("rowCount");
    QTest::addColumn<QSizeF>("size");
    QTest::newRow("2 x 2, both thin") << 2 << 2 << QSizeF(0.43, 0.38);
    QTest::newRow("2 x 2, thin rows") << 2 << 2 << QSizeF(30.3, 0.38);
    QTest::newRow("2 x 2, thin columns") << 2 << 2 << QSizeF(0.43, 20.7);
    QTest::newRow("7 x 90, both thin") << 7 << 90 << QSizeF(0.83, 0.31);
    QTest::newRow("90 x 7, both thin") << 90 << 7 << QSizeF(0.31, 0.83);
    QTest::newRow("5 x 60, thin rows") << 5 << 60 << QSizeF(17.3, 0.71);
}

void RasterImageTest::thinTiles()
{
    // A picture divided into tiles, painted by rows or by columns from any corner, is one object
    QFETCH(int, columnCount);
    QFETCH(int, rowCount);
    QFETCH(QSizeF, size);
    for (int order = 0; order < 8; ++order)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        std::vector<StripPart> parts;
        for (int i = 0; i < columnCount * rowCount; ++i)
        {
            const bool isByRows = (order & 1) == 0;
            int column = isByRows ? i % columnCount : i / rowCount;
            int row = isByRows ? i / columnCount : i % rowCount;
            column = (order & 2) ? columnCount - 1 - column : column;
            row = (order & 4) ? rowCount - 1 - row : row;
            const unsigned int sample = (unsigned int)((column * 71 + row * 113) % 256);
            const QRectF tile(20.2 + column * size.width(), 30.7 + row * size.height(), size.width(), size.height());
            StripPart part;
            part.area = tile;
            part.image = tile;
            part.color = sample / 255.0;
            part.opacity = 0.3 + 0.1 * ((column + 2 * row) % 5);
            parts.push_back(part);
            const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { sample }, QByteArray() });
            page.add(page.addState("/ca " + RasterTestPage::number(part.opacity)) + " gs " + drawImage(image, createMatrix(tile, 0, false)));
        }
        const PDFDocument document = page.build();
        const RasterTestTileDrawer drawer(Kind::PageGroup);
        QCOMPARE(drawer.createPage(document, 0, RasterTestDrawOptions()).drawList->getElementCount(), 1);
        const JoinedStrips joined(parts);
        const QString failure = compare(drawer.draw(document, 0, RasterTestDrawOptions()), [&joined](int x, int y)
        {
            const auto [alpha, color] = joined.getPixel(x, y);
            return std::vector<double>{ alpha > 0.0 ? color / alpha : 0.0, alpha };
        });
        QVERIFY2(failure.isEmpty(), qPrintable(QString("Order %1: %2").arg(order).arg(failure)));
    }
}

void RasterImageTest::canceledStrips()
{
    // The search of the strips asks for each of them, the creation of their source after each 64 of them. A list canceled at any question is not valid.
    const auto getQuestions = [](int count, int canceledQuestion, const QByteArray& content = QByteArray(), double distance = 0.1)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        page.add(content);
        for (int i = 0; i < count; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(20.0, 30.0 + distance * i, 100.0, 0.1), 0, false)));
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

    // Strips cut away by their clip and those with gaps are searched only once too
    QVERIFY(getQuestions(COUNT, std::numeric_limits<int>::max(), QByteArray(), 0.2).first < 4 * COUNT);
    QVERIFY(getQuestions(COUNT, std::numeric_limits<int>::max(), "0 0 10 10 re W n ").first < 4 * COUNT);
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

void RasterImageTest::tinyImages()
{
    // Images much smaller than a pixel in both directions have their area, also when they are turned
    for (int quarters = 0; quarters < 4; ++quarters)
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceGray");
        const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
        for (int i = 0; i < 1600; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(50.2 + 0.0008 * (i % 40), 60.2 + 0.0006 * (i / 40), 0.0008, 0.0006), quarters, false)));
        }
        const RasterTestImage result = draw(page);
        QVERIFY(result.isValid() && result.errors.isEmpty());
        QVERIFY2(std::abs(result.getValue(50, 60, 1) - 0.032 * 0.024) < 1e-5, qPrintable(QString("%1: %2").arg(quarters).arg(result.getValue(50, 60, 1))));
        QVERIFY(std::abs(result.getValue(50, 60, 0) - 0.2) < 1e-4);
    }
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

    // A turned image has its own clip, not the one of the object before it
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add("q 5 5 10 10 re W n 0 g 5 5 10 10 re f Q q 60 60 80 80 re W n " + drawImage(page.addImage(data), createTurnedMatrix(200.0, 200.0, 25.0)) + "Q ");
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid() && image.errors.isEmpty());
    for (int y = 0; y < SIZE; ++y)
    {
        for (int x = 0; x < SIZE; ++x)
        {
            QCOMPARE(image.getValue(x, y, 1), QRect(60, 60, 80, 80).contains(x, y) || QRect(5, 185, 10, 10).contains(x, y) ? 1.0f : 0.0f);
        }
    }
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
    QTest::addColumn<bool>("hasAreas");
    for (const QSize& size : { QSize(120, 90), QSize(299, 211), QSize(23, 17) })
    {
        QTest::addRow("SMask, %d x %d, areas", size.width(), size.height()) << QByteArray("SMask") << 8 << size << false << true;
    }
    for (const bool isInverted : { false, true })
    {
        const char* suffix = isInverted ? ", Decode" : "";
        for (const QSize& size : { QSize(120, 90), QSize(299, 211), QSize(23, 17) })
        {
            QTest::addRow("SMask, %d x %d%s", size.width(), size.height(), suffix) << QByteArray("SMask") << 8 << size << isInverted << false;
            QTest::addRow("Mask, %d x %d%s", size.width(), size.height(), suffix) << QByteArray("Mask") << 1 << size << isInverted << false;
        }
        QTest::addRow("SMask, 1 bit%s", suffix) << QByteArray("SMask") << 1 << QSize(299, 211) << isInverted << false;
        QTest::addRow("SMask, 4 bits%s", suffix) << QByteArray("SMask") << 4 << QSize(120, 90) << isInverted << false;
        QTest::addRow("SMask, 16 bits%s", suffix) << QByteArray("SMask") << 16 << QSize(120, 90) << isInverted << false;
        QTest::addRow("stencil%s", suffix) << QByteArray("ImageMask") << 1 << QSize(299, 211) << isInverted << false;
    }
}

void RasterImageTest::masks()
{
    // The alpha is the mean of the mask in its own resolution, the color is the mean of the colors weighted by their alpha
    QFETCH(QByteArray, type);
    QFETCH(int, bits);
    QFETCH(QSize, maskSize);
    QFETCH(bool, isInverted);
    QFETCH(bool, hasAreas);
    const bool isStencil = type == "ImageMask";
    const bool isSoft = type == "SMask";
    const QByteArray decode = isInverted ? "/Decode [1 0] " : "";
    RasterTestImageData mask = RasterTestImageData::createRandom(maskSize.width(), maskSize.height(), bits, 1, isSoft ? "/DeviceGray" : "", 21, decode + (isSoft ? "" : "/ImageMask true"));
    for (int i = 0; hasAreas && i < int(mask.samples.size()); ++i)
    {
        // The rows change from transparent to random and to opaque ones, and the last quarter of each row is another one
        const int column = i % maskSize.width();
        const int row = i / maskSize.width();
        const int area = (5 * row / maskSize.height() + (4 * column >= 3 * maskSize.width() && row % 7 == 0 ? 1 : 0)) % 3;
        mask.samples[size_t(i)] = area == 1 ? mask.samples[size_t(i)] : area == 0 ? 0 : 255;
    }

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
    // The colors under the zero alpha are not visible in a reduced picture, also turned, from a level and reduced in one direction only: white columns
    // that are not painted between the red ones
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
            page.add(drawImage(image, createMatrix(QRectF(10.0, 10.0, 100.0, 40.0), 0, false)) + drawImage(image, QTransform(60.0, 20.0, 20.0, -60.0, 60.0, 140.0)) +
                     drawImage(image, createMatrix(QRectF(145.0, -30.0, 50.0, 260.0), 0, false)));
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
//  Conversion by a table
// ---------------------------------------------------------------------------------------------------------------------

std::shared_ptr<PDFRasterImageColors> RasterImageTest::createImageColors(const QByteArray& space, const QByteArray& groupSpace, float offset, float factor)
{
    RasterTestPage page;
    const auto getSpace = [&page](QByteArray text)
    {
        text.replace("$GRAY", "[/ICCBased " + page.addStream("/N 1", RasterTestProfiles::createGray(1.7)) + "]");
        text.replace("$RGB", "[/ICCBased " + page.addStream("/N 3", RasterTestProfiles::createRgb(2.2)) + "]");
        text.replace("$CMYK", "[/ICCBased " + page.addStream("/N 4", RasterTestProfiles::createCmyk()) + "]");
        return text;
    };
    const QByteArray spaceText = getSpace(space);
    const QByteArray groupText = getSpace(groupSpace);
    const PDFDocument document = page.build();
    const auto parse = [&document](const QByteArray& text)
    {
        PDFParser parser(text, nullptr, PDFParser::None);
        return PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    };
    static const PDFCMSPointer cms = RasterTestDrawer::createColorManagement(PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    const auto group = std::make_shared<PDFRasterGroupColors>();
    group->spaces = { parse(groupText) };
    group->cms = cms;
    return std::make_shared<PDFRasterImageColors>(parse(spaceText), group, PDFRasterConversionMode(), offset, factor);
}

std::vector<float> RasterImageTest::convertAll(const PDFRasterImageColors& colors, float offset, float factor)
{
    // By blocks of another size than the table has
    constexpr int COUNT = 65536;
    constexpr int BLOCK = 4096;
    const PDFRasterObjectColorConversion& conversion = colors.getConversion();
    const int planeCount = std::popcount(conversion.getComponents());
    std::vector<float> result(size_t(planeCount) * COUNT);
    PDFGraphicsKernelMemory memory;
    memory.allocate(size_t(planeCount + 1) * BLOCK * sizeof(float) + size_t(conversion.getMemorySize(BLOCK)) + 1024);
    float* block = memory.takeFloats(BLOCK);
    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    std::generate_n(planes.begin(), planeCount, [&memory]() { return memory.takeFloats(BLOCK); });
    for (int first = 0; first < COUNT; first += BLOCK)
    {
        for (int i = 0; i < BLOCK; ++i)
        {
            const float value = float(first + i) * (1.0f / 65535.0f);
            block[i] = offset + value * factor;
        }
        conversion.convert(block, planes.data(), BLOCK, memory);
        for (int j = 0; j < planeCount; ++j)
        {
            std::copy_n(planes[size_t(j)], BLOCK, result.data() + size_t(j) * COUNT + first);
        }
    }
    return result;
}

std::vector<float> RasterImageTest::convertByTable(const PDFRasterImageColors& colors, const std::vector<int>& numbers)
{
    constexpr int BLOCK = 128 * 128;
    const int planeCount = std::popcount(colors.getConversion().getComponents());
    std::vector<float> result(size_t(planeCount) * numbers.size());
    PDFGraphicsKernelMemory memory;
    memory.allocate(size_t(planeCount + 1) * BLOCK * sizeof(float) + size_t(colors.getMemorySize(BLOCK)) + 1024);
    float* values = memory.takeFloats(BLOCK);
    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    std::generate_n(planes.begin(), planeCount, [&memory]() { return memory.takeFloats(BLOCK); });
    for (size_t first = 0; first < numbers.size(); first += BLOCK)
    {
        const size_t count = std::min(size_t(BLOCK), numbers.size() - first);
        std::transform(numbers.cbegin() + std::ptrdiff_t(first), numbers.cbegin() + std::ptrdiff_t(first + count), values, [](int number) { return float(number) * (1.0f / 65535.0f); });
        colors.convert(values, planes.data(), int(count), memory);
        for (int j = 0; j < planeCount; ++j)
        {
            std::copy_n(planes[size_t(j)], count, result.data() + size_t(j) * numbers.size() + first);
        }
    }
    return result;
}

void RasterImageTest::valuesOfTable_data()
{
    QTest::addColumn<QByteArray>("space");
    QTest::addColumn<QByteArray>("groupSpace");
    const QByteArray calibrated = "[/CalGray << /WhitePoint [0.9505 1 1.089] /Gamma 2.1 >>]";
    const QByteArray separation = RasterTestPage::createSeparation("Orange", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0.1, 0.5, 1, 0 });
    const QByteArray separationOfProfile = RasterTestPage::createSeparation("Orange", "$RGB", { 1, 1, 1 }, { 1, 0.5, 0 });
    for (const char* group : { "$GRAY", "$RGB", "$CMYK" })
    {
        if (QByteArray(group) != "$GRAY")
        {
            QTest::addRow("ICCBased to %s", group + 1) << QByteArray("$GRAY") << QByteArray(group);
        }
        QTest::addRow("CalGray to %s", group + 1) << calibrated << QByteArray(group);
        QTest::addRow("Separation to %s", group + 1) << separation << QByteArray(group);
        QTest::addRow("Separation of a profile to %s", group + 1) << separationOfProfile << QByteArray(group);
    }
}

void RasterImageTest::valuesOfTable()
{
    // The table gives the same bits as the conversion, for all the values of a reduced image and in any order
    QFETCH(QByteArray, space);
    QFETCH(QByteArray, groupSpace);
    std::vector<int> numbers(65536);
    std::iota(numbers.begin(), numbers.end(), 0);
    std::mt19937 generator{ 5 };
    std::shuffle(numbers.begin(), numbers.end(), generator);
    for (const auto& [offset, factor] : { std::pair<float, float>(0.0f, 1.0f), std::pair<float, float>(1.0f, -1.0f), std::pair<float, float>(0.1f, 0.7f) })
    {
        const std::shared_ptr<PDFRasterImageColors> colors = createImageColors(space, groupSpace, offset, factor);
        const int planeCount = std::popcount(colors->getConversion().getComponents());
        const qint64 tableSize = qint64(65536) * planeCount * 4;

        // Only for enough pixels, and if there is memory for it
        PDFRasterDrawListSettings settings;
        settings.maximumPreparationMemory = 8 * tableSize - 8;
        PDFRasterPreparation smallPreparation(settings);
        settings.maximumPreparationMemory = 8 * tableSize;
        PDFRasterPreparation preparation(settings);
        colors->addPixels(65535);
        colors->createTable(preparation);
        QVERIFY(!colors->hasTable());
        colors->addPixels(1);
        colors->createTable(smallPreparation);
        QVERIFY(!colors->hasTable());
        QCOMPARE(preparation.remainingOptionalMemory, tableSize);
        colors->createTable(preparation);
        colors->createTable(preparation);
        QVERIFY(colors->hasTable());
        QCOMPARE(preparation.remainingOptionalMemory, qint64(0));

        // The second time the values are in the table
        const std::vector<float> expected = convertAll(*colors, offset, factor);
        for (int i = 0; i < 2; ++i)
        {
            const std::vector<float> result = convertByTable(*colors, numbers);
            for (size_t j = 0; j < result.size(); ++j)
            {
                const size_t number = j / 65536 * 65536 + size_t(numbers[j % 65536]);
                if (std::bit_cast<quint32>(result[j]) != std::bit_cast<quint32>(expected[number]))
                {
                    QFAIL(qPrintable(QString("%1: %2, expected %3").arg(number).arg(result[j]).arg(expected[number])));
                }
            }
        }
        QVERIFY(*std::max_element(expected.cbegin(), expected.cend()) > *std::min_element(expected.cbegin(), expected.cend()) + 0.1f);
    }
}

void RasterImageTest::tableByThreads()
{
    // More threads need the same values at once
    constexpr int THREAD_COUNT = 8;
    const std::shared_ptr<PDFRasterImageColors> colors = createImageColors("$GRAY", "$CMYK", 0.0f, 1.0f);
    PDFRasterPreparation preparation{ PDFRasterDrawListSettings() };
    colors->addPixels(100000);
    colors->createTable(preparation);
    QVERIFY(colors->hasTable());
    std::array<std::vector<int>, THREAD_COUNT> numbers;
    std::array<std::vector<float>, THREAD_COUNT> results;
    std::vector<std::thread> threads;
    for (size_t i = 0; i < THREAD_COUNT; ++i)
    {
        numbers[i].resize(65536);
        std::iota(numbers[i].begin(), numbers[i].end(), 0);
        std::shuffle(numbers[i].begin(), numbers[i].end(), std::mt19937(unsigned(i / 2)));
        threads.emplace_back([&colors, &numbers, &results, i]() { results[i] = convertByTable(*colors, numbers[i]); });
    }
    std::for_each(threads.begin(), threads.end(), [](std::thread& thread) { thread.join(); });
    const std::vector<float> expected = convertAll(*colors, 0.0f, 1.0f);
    for (size_t i = 0; i < THREAD_COUNT; ++i)
    {
        QCOMPARE(results[i].size(), expected.size());
        for (size_t j = 0; j < expected.size(); ++j)
        {
            if (results[i][j] != expected[j / 65536 * 65536 + size_t(numbers[i][j % 65536])])
            {
                QFAIL(qPrintable(QString("Thread %1, %2").arg(i).arg(j)));
            }
        }
    }
}

void RasterImageTest::compareTables(RasterTestPage& page, int tableCount)
{
    // The second picture has less memory than a table of four planes needs
    const PDFDocument document = page.build();
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    options.spotInks = { "Green" };
    RasterTestTileDrawer drawer(Kind::PageGroup);
    PDFRasterDrawListSettings settings;
    drawer.setSettingsFunction([&settings](Settings& listSettings) { settings = listSettings; });
    const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, options);
    QVERIFY(list.errors.isEmpty() && list.drawList->isValid());
    const RasterTestImage result = drawer.draw(document, 0, options);

    // The same list with a preparation that is known here
    const PDFRasterContentFactory sourceFactory;
    settings.sourceFactory = &sourceFactory;
    PDFRasterDrawListRoot root;
    root.nesting.preparation = std::make_shared<PDFRasterPreparation>(settings);
    const PDFRasterDrawList known(*list.scene, settings, root);
    QVERIFY(known.isValid());
    std::set<const PDFRasterImageColors*> tables;
    for (const auto& [key, entry] : root.nesting.preparation->imageColors)
    {
        if (entry.colors->hasTable())
        {
            tables.insert(entry.colors.get());
        }
    }
    QCOMPARE(int(tables.size()), tableCount);

    drawer.setSettingsFunction([](Settings& listSettings) { listSettings.maximumPreparationMemory = 8 * qint64(65536) * 3 * 4; });
    const RasterTestImage expected = drawer.draw(document, 0, options);
    QVERIFY(result.isValid() && expected.isValid() && expected.errors.isEmpty());
    QCOMPARE(result.values.size(), expected.values.size());
    for (size_t i = 0; i < result.values.size(); ++i)
    {
        if (std::bit_cast<quint32>(result.values[i]) != std::bit_cast<quint32>(expected.values[i]))
        {
            QFAIL(qPrintable(QString("%1: %2, expected %3").arg(i).arg(result.values[i]).arg(expected.values[i])));
        }
    }
}

void RasterImageTest::tableOfPicture_data()
{
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<int>("tableCount");
    for (const char* type : { "gray", "16 bits", "Decode", "SMask", "matte", "matte, Decode", "color key", "Separation", "Separation, overprint", "DeviceN", "turned", "interpolated", "strips", "small images", "one new pixel" })
    {
        QTest::newRow(type) << QByteArray(type) << 1;
    }
    QTest::newRow("two decodings") << QByteArray("two decodings") << 2;
    QTest::newRow("two ends of a decoding") << QByteArray("two ends") << 2;
    QTest::newRow("two objects of a space") << QByteArray("two objects") << 1;
    QTest::newRow("two functions of tints") << QByteArray("two functions") << 2;
    QTest::newRow("two intents") << QByteArray("two intents") << 2;
    QTest::newRow("an ink of the output") << QByteArray("ink") << 0;
    QTest::newRow("few pixels") << QByteArray("few pixels") << 0;
    QTest::newRow("RGB") << QByteArray("RGB") << 0;
}

void RasterImageTest::tableOfPicture()
{
    QFETCH(QByteArray, type);
    QFETCH(int, tableCount);
    RasterTestPage page;
    page.setGroup("/CS " + page.createIccBased(RasterTestProfiles::createCmyk(), 4));
    page.add("0.1 0.2 0.3 0 k 0 0 200 100 re f ");
    const QByteArray gray = page.createIccBased(RasterTestProfiles::createGray(1.8), 1);
    const QByteArray separation = RasterTestPage::createSeparation(type == "ink" ? "Green" : "Orange", page.createIccBased(RasterTestProfiles::createRgb(2.2), 3), { 1, 1, 1 }, { 1, 0.5, 0 });
    const QByteArray space = type.startsWith("Separation") || type == "ink" || type == "two functions" ? separation : type == "DeviceN" ? page.createDeviceN({ "Orange" }, { { 0.1, 0.5, 1, 0 } }) :
                             type == "RGB" ? page.createIccBased(RasterTestProfiles::createRgb(2.2), 3) : gray;
    QByteArray entries = type.endsWith("Decode") ? "/Decode [0.9 0.15] " : type == "color key" ? "/Mask [60 90] " : type == "interpolated" ? "/Interpolate true " : "";
    const bool hasMatte = type.startsWith("matte");
    if (type == "SMask" || hasMatte)
    {
        entries += "/SMask " + page.addImageObject(RasterTestImageData::createRandom(310, 290, 8, 1, "/DeviceGray", 4, hasMatte ? "/Matte [0.3]" : ""));
    }
    const int bits = type == "16 bits" ? 16 : 8;
    const auto addImage = [&page, &space, bits](const QByteArray& imageEntries) { return page.addImage(RasterTestImageData::createRandom(310, 290, bits, space.contains("/N 3") ? 3 : 1, space, 3, imageEntries)); };
    const QByteArray image = type == "RGB" ? page.addImage(RasterTestImageData::createRandom(310, 290, 8, 3, space, 3)) : addImage(entries);
    const QTransform large = createMatrix(QRectF(-20.0, -30.0, type == "interpolated" ? 900.0 : 280.0, 270.0), 0, false);
    if (type.contains("overprint"))
    {
        page.add(page.addState("/op true") + " gs ");
    }
    if (type == "turned")
    {
        page.add(drawImage(image, QTransform(250.0, 40.0, 30.0, -260.0, -40.0, 210.0)) + drawImage(image, QTransform(250.0, -40.0, 30.0, 260.0, -40.0, 10.0)));
    }
    else if (type == "strips")
    {
        for (int i = 0; i < 300; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(0.0, 0.6 * i, 200.0, 0.6), 0, false)));
        }
    }
    else if (type == "small images")
    {
        for (int i = 0; i < 400; ++i)
        {
            page.add(drawImage(image, createMatrix(QRectF(9.0 * (i % 20), 9.0 * (i / 20), 13.0, 13.0), 0, false)));
        }
    }
    else if (type == "one new pixel")
    {
        // The value of a single pixel is not in the table, when the second image is painted. The first one is seen through it.
        page.add(page.addState("/ca 0.5") + " gs ");
        for (const unsigned int value : { 200u, 90u })
        {
            RasterTestImageData data{ SIZE, SIZE, 8, space, std::vector<unsigned int>(size_t(SIZE) * SIZE, 200u), QByteArray() };
            data.samples[size_t(100 * SIZE + 70)] = value;
            page.add(drawImage(page.addImage(data), createMatrix(QRectF(0.0, 0.0, SIZE, SIZE), 0, false)));
        }
    }
    else if (type == "few pixels")
    {
        page.add(drawImage(image, createMatrix(QRectF(0.0, 0.0, 200.0, 180.0), 0, false)));
    }
    else
    {
        // Each of them twice over the page, 80,000 pixels; the two objects of one space once
        const QByteArray otherSpace = RasterTestPage::createSeparation("Orange", page.createIccBased(RasterTestProfiles::createRgb(2.2), 3), { 1, 1, 1 }, { 0.3, 0.5, 0.9 });
        const QByteArray second = type == "two decodings" ? addImage("/Decode [1 0]") : type == "two ends" ? addImage("/Decode [0 0.6]") : type == "two objects" ? addImage("") :
                                  type == "two functions" ? page.addImage(RasterTestImageData::createRandom(310, 290, 8, 1, otherSpace, 3)) : image;
        for (int i = 0; i < std::max(tableCount, 1); ++i)
        {
            page.add("/RelativeColorimetric ri " + drawImage(image, large) + (type == "two intents" ? "/Perceptual ri " : "") + drawImage(second, large));
        }
    }

    compareTables(page, tableCount);
}

// ---------------------------------------------------------------------------------------------------------------------
//  JPEG 2000
// ---------------------------------------------------------------------------------------------------------------------

void RasterImageTest::tableOfCells_data()
{
    // The page has 40,000 pixels and a table is made for 65,536 painted ones. $ is an image without its matrix, @ the space of the patterns.
    QTest::addColumn<QByteArray>("cell");
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<double>("step");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("tableCount");
    const auto addRow = [](const char* name, const char* cell, const QRectF& box, double step, const char* content, int tableCount) { QTest::newRow(name) << QByteArray(cell) << box << step << QByteArray(content) << tableCount; };
    const QRectF small(0, 0, 40.3, 40.3);
    const QRectF large(0, 0, 200, 200);
    constexpr const char* PAGE = "@ 0 0 200 200 re f ";
    constexpr const char* PAGES = "@ 0 0 200 200 re f @ 0 0 200 200 re f ";
    constexpr const char* FULL = "q 40.3 0 0 40.3 0 0 cm $ Q ";
    addRow("one object", FULL, small, 40.3, PAGE, 0);
    addRow("two objects", FULL, small, 40.3, PAGES, 1);
    addRow("small parts of the cells", "q 10 0 0 10 3 5 cm $ Q ", small, 40.3, PAGES, 0);
    addRow("many objects", FULL, small, 40.3, "@ 0 0 200 90 re f @ 0 90 200 80 re f @ 0 170 200 30 re f @ 20 0 180 200 re f ", 1);
    addRow("the page and the cells", FULL, small, 40.3, "q 200 0 0 200 0 0 cm $ Q @ 0 0 200 200 re f ", 1);
    addRow("the cells and the page", FULL, small, 40.3, "@ 0 0 200 200 re f q 200 0 0 200 0 0 cm $ Q ", 1);
    addRow("a part of the page and the cells", FULL, small, 40.3, "q 100 0 0 100 0 0 cm $ Q @ 0 0 200 200 re f ", 0);

    // One cell is visible, however large its step is; the images are over each other
    addRow("large step", "q 200 0 0 200 0 0 cm $ Q ", large, 1000.0, PAGES, 1);
    addRow("large step, one object", "q 200 0 0 200 0 0 cm $ Q ", large, 1000.0, PAGE, 0);
    addRow("visible part of the cell", "q 100 0 0 200 0 0 cm $ Q q 100 0 0 200 0 0 cm $ Q ", large, 1000.0, "@ 0 0 100 200 re f @ 0 0 100 200 re f ", 1);
    addRow("part of the cell without the image", "q 100 0 0 200 0 0 cm $ Q q 100 0 0 200 0 0 cm $ Q ", large, 1000.0, "@ 101 0 99 200 re f @ 101 0 99 200 re f ", 0);
    addRow("cut away", "q 200 0 0 200 0 0 cm $ Q q 200 0 0 200 0 0 cm $ Q ", large, 1000.0, "@ 50 60 20 20 re f ", 0);

    // A cell larger than the picture is prepared at each place
    const QRectF huge(-50, -50, 400, 400);
    addRow("cells at their places", "q 400 0 0 400 -50 -50 cm $ Q ", huge, 400.0, PAGES, 1);
    addRow("cells at their places, one object", "q 400 0 0 400 -50 -50 cm $ Q ", huge, 400.0, PAGE, 0);
    addRow("cells at their places, cut away", "q 400 0 0 400 -50 -50 cm $ Q q 400 0 0 400 -50 -50 cm $ Q ", huge, 400.0, "@ 50 60 20 20 re f ", 0);

    // The period is drawn once, whatever is painted by it: 40 x 40 pixels, or 32 x 32 pixels under 39 cells with two images
    addRow("period", "q 40 0 0 40 0 0 cm $ Q ", QRectF(0, 0, 40, 40), 40.0, "@ 0 0 200 200 re f @ 0 0 200 200 re f @ 0 0 200 200 re f ", 0);
    addRow("period of overlapping cells", "q 200 0 0 200 0 0 cm $ Q q 200 0 0 200 0 0 cm $ Q ", large, 32.0, "@ 0 0 10 10 re f ", 1);

    addRow("strips", "q 40.3 0 0 0.4 0 0 cm $ Q q 40.3 0 0 0.4 0 0.4 cm $ Q q 40.3 0 0 39.5 0 0.8 cm $ Q ", small, 40.3, PAGES, 1);
}

void RasterImageTest::tableOfCells()
{
    // The images in the cells of a pattern are painted at many places
    QFETCH(QByteArray, cell);
    QFETCH(QRectF, box);
    QFETCH(double, step);
    QFETCH(QByteArray, content);
    QFETCH(int, tableCount);
    RasterTestPage page;
    page.setGroup("/CS " + page.createIccBased(RasterTestProfiles::createCmyk(), 4));
    const QByteArray image = page.addImage(RasterTestImageData::createRandom(30, 30, 8, 1, page.createIccBased(RasterTestProfiles::createGray(1.8), 1), 3)) + " Do";
    const QByteArray pattern = page.addTilingPattern(cell.replace("$", image), box, step, step);
    page.add(content.replace("$", image).replace("@", "/Pattern cs " + pattern + " scn"));
    compareTables(page, tableCount);
}

void RasterImageTest::tableOfNestedCells_data()
{
    // An image of 10.3 x 10.3 pixels in the inner cells, their object fills the outer ones
    QTest::addColumn<QByteArray>("type");
    QTest::addColumn<double>("innerStep");
    QTest::addColumn<int>("objectCount");
    QTest::addColumn<int>("tableCount");
    for (const char* type : { "pattern", "stencil", "soft mask" })
    {
        QTest::addRow("%s, one object", type) << QByteArray(type) << 10.3 << 1 << 0;
        QTest::addRow("%s, two objects", type) << QByteArray(type) << 10.3 << 2 << 1;
    }

    // The inner cells have a period, but the outer cells move it to parts of the pixels
    QTest::newRow("period in a pattern, one object") << QByteArray("pattern") << 10.0 << 1 << 0;
    QTest::newRow("period in a pattern, two objects") << QByteArray("pattern") << 10.0 << 2 << 1;
}

void RasterImageTest::tableOfNestedCells()
{
    QFETCH(QByteArray, type);
    QFETCH(double, innerStep);
    QFETCH(int, objectCount);
    QFETCH(int, tableCount);
    RasterTestPage page;
    page.setGroup("/CS " + page.createIccBased(RasterTestProfiles::createCmyk(), 4));
    const QByteArray gray = page.createIccBased(RasterTestProfiles::createGray(1.8), 1);
    const QByteArray image = page.addImage(RasterTestImageData::createRandom(30, 30, 8, 1, gray, 3)) + " Do ";
    const QByteArray size = QByteArray::number(innerStep);
    const QByteArray inner = "/Pattern cs " + page.addTilingPattern("q " + size + " 0 0 " + size + " 0 0 cm " + image + "Q ", QRectF(0, 0, innerStep, innerStep), innerStep, innerStep) + " scn ";
    QByteArray cell = inner + "0 0 50.7 50.7 re f ";
    if (type == "stencil")
    {
        cell = inner + "q 50.7 0 0 50.7 0 0 cm " + page.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" }) + " Do Q ";
    }
    else if (type == "soft mask")
    {
        const QByteArray group = page.addGroup("q 50.7 0 0 50.7 0 0 cm " + image + "Q ", true, false, page.createIccBased(RasterTestProfiles::createRgb(2.2), 3));
        cell = page.addState("/SMask " + page.createSoftMask("Luminosity", group)) + " gs 0.2 g 0 0 50.7 50.7 re f ";
    }
    const QByteArray outer = page.addTilingPattern(cell, QRectF(0, 0, 50.7, 50.7), 50.7, 50.7);
    for (int i = 0; i < objectCount; ++i)
    {
        page.add("/Pattern cs " + outer + " scn 0 0 200 200 re f ");
    }
    compareTables(page, tableCount);
}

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

void RasterImageTest::jpeg2000ColorKeys_data()
{
    QTest::addColumn<int>("first");
    QTest::addColumn<int>("last");
    QTest::addColumn<int>("bits");
    QTest::addColumn<bool>("isIndexed");
    QTest::newRow("inside") << 3 << 5 << 4 << false;
    QTest::newRow("one sample") << 7 << 7 << 4 << false;
    QTest::newRow("the first one") << 0 << 0 << 4 << false;
    QTest::newRow("the last one") << 15 << 15 << 4 << false;
    QTest::newRow("from a negative number") << -1 << 3 << 4 << false;
    QTest::newRow("over the largest sample") << 12 << 20 << 4 << false;
    QTest::newRow("only negative numbers") << -5 << -1 << 4 << false;
    QTest::newRow("only larger numbers") << 16 << 20 << 4 << false;
    QTest::newRow("only negative numbers, 8 bits") << -5 << -1 << 8 << false;
    QTest::newRow("only larger numbers, 8 bits") << 256 << 300 << 8 << false;
    QTest::newRow("only negative numbers, Indexed") << -5 << -1 << 8 << true;
    QTest::newRow("only larger numbers, Indexed") << 256 << 300 << 8 << true;
    QTest::newRow("the last one, Indexed") << 255 << 300 << 8 << true;
}

void RasterImageTest::jpeg2000ColorKeys()
{
    // The key is in the samples of the data, also if it goes out of them (8.9.6.4)
    QFETCH(int, first);
    QFETCH(int, last);
    QFETCH(int, bits);
    QFETCH(bool, isIndexed);
    std::vector<unsigned char> table(256);
    std::iota(table.begin(), table.end(), static_cast<unsigned char>(0));
    RasterTestImageData data{ 16, 1, bits, isIndexed ? RasterTestPage::createIndexed("/DeviceGray", table, 1) : QByteArray("/DeviceGray"), { }, "/Mask [" + QByteArray::number(first) + " " + QByteArray::number(last) + "]" };
    const int step = bits == 8 ? 17 : 1;
    for (int i = 0; i < 16; ++i)
    {
        data.samples.push_back(unsigned(i * step));
    }
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(data, 1, RasterTestJpeg2000Options())), createMatrix(QRectF(0.0, 0.0, 160.0, 20.0), 0, false)));
    const RasterTestImage image = draw(page);
    QVERIFY(image.isValid() && image.errors.isEmpty());
    for (int i = 0; i < 16; ++i)
    {
        const int sample = i * step;
        const float alpha = image.getValue(10 * i + 5, 10, 1);
        QVERIFY2(alpha == (sample >= first && sample <= last ? 0.0f : 1.0f), qPrintable(QString("%1: %2").arg(sample).arg(alpha)));
        QVERIFY(alpha == 0.0f || std::abs(image.getValue(10 * i + 5, 10, 0) - i / 15.0) < 1e-5);
    }
}

void RasterImageTest::jpeg2000Bits()
{
    // 8 bits are enough for the samples of 1, 2, 4 and 8 bits, for all the indices, and one for an image mask
    const auto getSize = [](int bits, const QByteArray& space, const QByteArray& entries)
    {
        RasterTestPage page;
        const RasterTestImageData data = RasterTestImageData::createRandom(32, 10, bits, 1, space, 1, entries);
        page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(data, 1, RasterTestJpeg2000Options())), createMatrix(QRectF(0.0, 0.0, 32.0, 10.0), 0, false)));
        const RasterTestTileDrawer drawer(Kind::PageGroup);
        const RasterTestTileDrawer::Page list = drawer.createPage(page.build(), 0, RasterTestDrawOptions());
        return list.scene->images.size() == 1 ? list.scene->images.front()->getMemorySize() : qint64(-1);
    };
    for (const int bits : { 1, 2, 3, 4, 5, 8, 12, 16 })
    {
        QCOMPARE(getSize(bits, "/DeviceGray", QByteArray()), qint64(320 * (8 % bits == 0 ? 1 : 2)));
    }
    QCOMPARE(getSize(3, RasterTestPage::createIndexed("/DeviceGray", { 1, 2, 3, 4, 5, 6, 7, 8 }, 1), QByteArray()), qint64(320 + 256));
    QCOMPARE(getSize(1, QByteArray(), "/ImageMask true"), qint64(40));
}

void RasterImageTest::jpeg2000ManyBits()
{
    // A sample can have 31 bits. The data of 8 bits have another depth in the marker SIZ, so the samples are
    // moved to the middle of the larger range.
    RasterTestJpeg2000Options options;
    options.isCodestream = true;
    options.changeData = [](QByteArray& data) { data[42] = char(30); };
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    page.add(drawImage(page.addResource("XObject", page.addJpeg2000ImageObject(RasterTestImageData::createRandom(20, 20, 8, 1, "/DeviceGray", 3), 1, options)), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)));
    const QString failure = compare(draw(page), [](int, int) { return std::vector<double>{ 0.5, 1.0 }; }, 2e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // One number is not a /Decode, also not for the indices, whose /Decode is converted
    RasterTestPage wrongPage;
    const RasterTestImageData wrong{ 1, 1, 4, RasterTestPage::createIndexed("/DeviceGray", { 10, 20 }, 1), { 1 }, "/Decode [0]" };
    wrongPage.add(drawImage(wrongPage.addResource("XObject", wrongPage.addJpeg2000ImageObject(wrong, 1)), createMatrix(QRectF(0.0, 0.0, 200.0, 200.0), 0, false)));
    const RasterTestImage image = draw(wrongPage);
    QVERIFY(image.isValid());
    QCOMPARE(image.errors.size(), qsizetype(1));
    QCOMPARE(image.getValue(100, 100, 3), 0.0f);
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

QString RasterImageTest::checkSources(const PDFDocument& document, const RasterTestDrawOptions& options, int tileSize, int minimumSourceCount)
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    RasterTestTileDrawer drawer(Kind::PageGroup);
    drawer.setSettingsFunction([tileSize](Settings& settings) { settings.tileSize = tileSize; });
    const RasterTestTileDrawer::Page list = drawer.createPage(document, 0, options);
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
        if (source.getMemorySize(tileSize) > list.drawList->getMemorySize())
        {
            return QString("The source %1 has more memory than the page").arg(index);
        }
        const int columnCount = (SIZE + tileSize - 1) / tileSize;
        for (int pass = 0; pass < 2 * columnCount * columnCount; ++pass)
        {
            const int tile = pass / 2;
            const int rowLength = pass % 2 == 0 ? tileSize : tileSize + 16;
            using Mark = PDFGraphicsKernelMemory::Mark;
            PDFTileRenderer renderer(*list.drawList, sink);
            PDFGraphicsKernelMemory& memory = renderer.getMemory();
            const Mark size = Mark(source.getMemorySize(tileSize));
            if (memory.getSize() < size)
            {
                memory.allocate(size);
            }
            memory.takeBytes(memory.getSize() - (size + 63) / 64 * 64);
            const Mark mark = memory.getMark();
            const Mark floatCount = (memory.getSize() - mark) / sizeof(float);
            std::fill_n(memory.takeFloats(floatCount), floatCount, NOT_A_NUMBER);
            memory.release(mark);

            // Each plane has a row more
            PDFGraphicsKernelMemory targets;
            const Mark planeSize = Mark(rowLength) * Mark(tileSize + 1);
            targets.allocate((PDFRasterComponents::MAXIMUM + 2) * planeSize * sizeof(float));
            std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
            std::vector<const float*> planes;
            const auto takePlane = [&]()
            {
                float* plane = targets.takeFloats(planeSize);
                std::fill_n(plane, planeSize, -7.0f);
                for (int y = 0; y < tileSize; ++y)
                {
                    std::fill_n(plane + qsizetype(y) * rowLength, tileSize, NOT_A_NUMBER);
                }
                planes.push_back(plane);
                return plane;
            };
            for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
            {
                colors[size_t(i)] = (source.getComponents() >> i) & 1 ? takePlane() : nullptr;
            }
            PDFRasterSource::Rows rows;
            rows.area = QRect((tile % columnCount) * tileSize, tile / columnCount * tileSize, tileSize, tileSize);
            rows.rowLength = rowLength;
            rows.colors = colors.data();
            rows.shape = source.hasShape() ? takePlane() : nullptr;
            rows.opacity = source.hasOpacity() ? takePlane() : nullptr;
            source.getRows(rows, renderer);
            if (memory.getMark() != mark)
            {
                return QString("The source %1 did not release its memory").arg(index);
            }
            for (size_t i = 0; i < planes.size(); ++i)
            {
                for (int y = 0; y <= tileSize; ++y)
                {
                    const float* row = planes[i] + qsizetype(y) * rowLength;
                    const float* end = y < tileSize ? row + tileSize : row;
                    if (!std::all_of(row, end, [](float value) { return value >= 0.0f && value <= 1.0001f; }))
                    {
                        return QString("The source %1, the plane %2: a wrong value in the row %3").arg(index).arg(i).arg(y);
                    }
                    if (!std::all_of(end, row + rowLength, [](float value) { return value == -7.0f; }))
                    {
                        return QString("The source %1, the plane %2: written behind the area in the row %3").arg(index).arg(i).arg(y);
                    }
                }
            }
        }
    }
    return sourceCount >= minimumSourceCount ? QString() : QString("Only %1 sources").arg(sourceCount);
}

void RasterImageTest::memoryOfSources()
{
    // Each source works with exactly the memory it announced, also with longer rows of the target
    RasterTestPage page;
    addAllKinds(page);
    const PDFDocument document = page.build();
    for (const int tileSize : { 64, 256 })
    {
        const QString failure = checkSources(document, RasterTestDrawOptions(), tileSize, 21);
        QVERIFY2(failure.isEmpty(), qPrintable(QString("Tiles %1: %2").arg(tileSize).arg(failure)));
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
    // The work of a pixel grows with the samples read for it: 8 pixels and a quarter for each number. The rows are read by whole 16 pixels, and each drawing
    // has a preparation. The work of the pattern under a stencil is added, the limit is only for that one.
    constexpr qint64 DRAWING_WORK = 500;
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
    QCOMPARE(getWorks(colors, QSizeF(240.0, 120.0), false, bounds), Works(640 * 8 + DRAWING_WORK, 0));
    QCOMPARE(getWorks(colors, QSizeF(480.0, 30.0), false, bounds), Works(640 * (8 + 4 * 3 / 4) + DRAWING_WORK, 0));
    QCOMPARE(getWorks(colors, QSizeF(60.0, 30.0), false, bounds), Works(640 * (8 + 16 * 3 / 4) + DRAWING_WORK, 0));
    QCOMPARE(getWorks(colors, QSizeF(60.0, 30.0), false, QRect(0, 0, 30, 10)), Works(320 * (8 + 16 * 3 / 4) + DRAWING_WORK, 0));

    // From the level 4 x 4
    QCOMPARE(getWorks(colors, QSizeF(15.0, 7.5), false, bounds), Works(640 * (8 + 16 * 3 / 4) + DRAWING_WORK, 0));

    const RasterTestImageData stencil = RasterTestImageData::createRandom(240, 120, 1, 1, "", 3, "/ImageMask true");
    const Works plain = getWorks(stencil, QSizeF(60.0, 30.0), false, bounds);
    const Works painted = getWorks(stencil, QSizeF(60.0, 30.0), true, bounds);
    QCOMPARE(plain, Works(640 * (8 + 16 / 4) + DRAWING_WORK, 0));
    QVERIFY(painted.second > 0);
    QCOMPARE(painted.first, plain.first + painted.second);

    // Joined strips have the sum of the pixels that they touch: 11, 2 and 9 rows, by whole 16 pixels. The same strips side by side have the same work.
    // Only the work above that of one image is limited.
    RasterTestPage page;
    page.setGroup("/CS /DeviceGray");
    const QByteArray image = page.addImage(RasterTestImageData{ 1, 1, 8, "/DeviceGray", { 51 }, QByteArray() });
    RasterTestPage turnedPage = page;
    const std::array<std::pair<double, double>, 3> rows = { { { 0.0, 10.6 }, { 10.6, 0.6 }, { 11.2, 8.8 } } };
    for (const auto& [begin, length] : rows)
    {
        page.add(drawImage(image, createMatrix(QRectF(0.0, begin, 30.0, length), 0, false)));
        turnedPage.add(drawImage(image, createMatrix(QRectF(begin, 0.0, length, 30.0), 0, false)));
    }
    const RasterTestTileDrawer drawer(Kind::PageGroup);
    for (const bool isTurned : { false, true })
    {
        const RasterTestTileDrawer::Page list = drawer.createPage(isTurned ? turnedPage.build() : page.build(), 0, RasterTestDrawOptions());
        QCOMPARE(list.drawList->getElementCount(), 1);
        const PDFRasterSource& strips = list.drawList->getSource(list.drawList->getElement(0).fill.source);
        const auto getBounds = [isTurned](int first, int count) { return isTurned ? QRect(first, 0, count, 30) : QRect(0, first, 30, count); };
        QCOMPARE(strips.getWork(getBounds(0, 20)), qint64((11 + 2 + 9) * 32 * 8) + 3 * DRAWING_WORK);
        QCOMPARE(strips.getWork(getBounds(11, 5)), qint64((1 + 5) * 32 * 8) + 2 * DRAWING_WORK);
        QCOMPARE(strips.getLimitedWork(getBounds(0, 20)), qint64(((11 + 2 + 9) * 32 - 20 * 30) * 8) + 3 * DRAWING_WORK);
        QCOMPARE(strips.getLimitedWork(getBounds(0, 10)), qint64(10 * 2 * 8) + DRAWING_WORK);
        QCOMPARE(strips.getLimitedWork(QRect(0, 0, 200, 200)), qint64(0));
    }

    // The work of the pattern of stencils is added
    std::array<Works, 2> works;
    for (const bool hasPattern : { false, true })
    {
        RasterTestPage stencilPage;
        stencilPage.setGroup("/CS /DeviceRGB");
        RasterTestMeshData mesh;
        mesh.addFlag(0).addPoint(QPointF(0, 0)).addColor({ 0, 0, 0 }).addFlag(0).addPoint(QPointF(200, 0)).addColor({ 1, 0, 0 }).addFlag(0).addPoint(QPointF(0, 200)).addColor({ 0, 1, 0 });
        stencilPage.add(hasPattern ? "/Pattern cs " + stencilPage.addPatternOfShading(stencilPage.addMeshShading("/ShadingType 4 /ColorSpace /DeviceRGB", mesh, 3)) + " scn " : QByteArray("0 g "));
        const QByteArray plainStencil = stencilPage.addImage(RasterTestImageData{ 1, 1, 1, "", { 0 }, "/ImageMask true" });
        for (const auto& [begin, length] : rows)
        {
            stencilPage.add(drawImage(plainStencil, createMatrix(QRectF(0.0, begin, 30.0, length), 0, false)));
        }
        const RasterTestTileDrawer::Page list = drawer.createPage(stencilPage.build(), 0, RasterTestDrawOptions());
        QCOMPARE(list.drawList->getElementCount(), 1);
        const PDFRasterSource& source = list.drawList->getSource(list.drawList->getElement(0).fill.source);
        works[hasPattern ? 1 : 0] = Works(source.getWork(bounds), source.getLimitedWork(bounds));
    }
    QVERIFY(works[1].second > works[0].second);
    QCOMPARE(works[1].first - works[0].first, works[1].second - works[0].second);

    // Over the limit they are left out with an error
    RasterTestTileDrawer limitedDrawer(Kind::PageGroup);
    limitedDrawer.setSettingsFunction([](Settings& settings) { settings.maximumWork = 800; });
    const RasterTestTileDrawer::Page list = limitedDrawer.createPage(page.build(), 0, RasterTestDrawOptions());
    QCOMPARE(list.drawList->getElementCount(), 0);
    QVERIFY(!list.errors.isEmpty());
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
