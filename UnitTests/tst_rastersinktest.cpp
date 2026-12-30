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

#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfparser.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"
#include "rastertesttree.h"

#include <QtTest>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

using namespace pdftest;

/// The sinks of the tools of the prepress: the amounts of the inks, their picture and their sums. The expected values are computed from the
/// numbers of the painted objects, or by the reference compositor.
class RasterSinkTest : public QObject
{
    Q_OBJECT

private slots:
    void amountsOfRandomTrees_data();
    void amountsOfRandomTrees();
    void planesOfPresentInks();
    void values();
    void shapeOfPage();
    void pictureOfProcessInks();
    void pictureOfSpotInks();
    void pictureOfManyInks();
    void pictureOfRgbOutput();
    void sums();
    void sumsOfActiveInks();
    void coverageLimit();
    void richBlack_data();
    void richBlack();
    void richBlackOnlyInCmyk();
    void peak_data();
    void peak();
    void peakOfSmallBox();
    void sameResultForAllTiles();
    void pixelsOfBox();
    void boxOutOfPage();

private:
    using Node = RasterTestTreeNode;
    using Model = RasterColorSpace::Model;
    using Settings = pdf::PDFRasterDrawListSettings;
    using InkSink = pdf::PDFRasterInkSink;
    using CoverageSink = pdf::PDFRasterCoverageSink;
    using InkPicture = pdf::PDFRasterInkPicture;

    static constexpr int SPOT = pdf::PDFRasterComponents::MAXIMUM_PROCESS;

    static RasterTestTree createTree(QSize size, std::vector<Node> nodes)
    {
        RasterTestTree tree;
        tree.size = size;
        tree.pageSpace = Model::CMYK;
        tree.spotInks = { "Orange", "Lime" };
        tree.children = std::move(nodes);
        return tree;
    }

    static RasterSourceColor spot(const QByteArray& name, double tint) { return RasterSourceColor::separation(name, tint, RasterColorSpace::gray(), { 0.0 }); }

    static std::unique_ptr<InkSink> createInks(const RasterTestTree& tree, const Settings& settings, Model output = Model::CMYK)
    {
        const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
        auto sink = std::make_unique<InkSink>(drawList, RasterTestTree::createSpace(output));
        pdf::PDFTileRenderer(drawList, *sink).draw(QRect(QPoint(0, 0), tree.size));
        return sink;
    }

    static std::unique_ptr<InkSink> createInks(const RasterTestTree& tree) { return createInks(tree, tree.createSettings()); }

    static CoverageSink::Result measure(const RasterTestTree& tree, const CoverageSink::Settings& coverageSettings, int tileSize = 128, Model output = Model::CMYK)
    {
        Settings settings = tree.createSettings();
        settings.tileSize = tileSize;
        const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
        CoverageSink sink(drawList, RasterTestTree::createSpace(output), coverageSettings);
        pdf::PDFTileRenderer(drawList, sink).draw(QRect(QPoint(0, 0), tree.size));
        return sink.getResult();
    }

    /// A Separation or DeviceN space with a linear tint transformation of its first colorant
    static pdf::PDFColorSpacePointer createSpace(const QByteArray& text)
    {
        const pdf::PDFDocument document;
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    }

    static QRgb getExpectedPixel(double c, double m, double y, double k, std::array<double, 3> paper = { 1.0, 1.0, 1.0 })
    {
        // 10.4.2.5, then the light goes through the inks to the paper
        const auto get = [k](double ink, double paperValue) { return int(std::floor((1.0 - std::min(1.0, ink + k)) * paperValue * 255.0 + 0.5)); };
        return qRgb(get(c, paper[0]), get(m, paper[1]), get(y, paper[2]));
    }

    static bool isNear(QRgb first, QRgb second)
    {
        // One step: a half can be rounded to both sides
        return std::abs(qRed(first) - qRed(second)) <= 1 && std::abs(qGreen(first) - qGreen(second)) <= 1 && std::abs(qBlue(first) - qBlue(second)) <= 1 && qAlpha(first) == 255;
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Amounts of the inks
// ---------------------------------------------------------------------------------------------------------------------

void RasterSinkTest::amountsOfRandomTrees_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("output");
    QTest::newRow("CMYK") << int(Model::CMYK) << int(Model::CMYK);
    QTest::newRow("RGB to CMYK") << int(Model::RGB) << int(Model::CMYK);
    QTest::newRow("gray to CMYK") << int(Model::Gray) << int(Model::CMYK);
    QTest::newRow("CMYK to RGB") << int(Model::CMYK) << int(Model::RGB);
    QTest::newRow("RGB") << int(Model::RGB) << int(Model::RGB);
}

void RasterSinkTest::amountsOfRandomTrees()
{
    // The page group is converted to the space of the output, then its tints are multiplied by the alpha. The page is larger than a tile and its
    // last tiles are not full.
    QFETCH(int, space);
    QFETCH(int, output);

    const RasterColorSpace outputSpace{ Model(output), QByteArray() };
    for (quint64 seed = 1; seed <= 3; ++seed)
    {
        const RasterTestTree tree = RasterTestTreeGenerator(seed).create(Model(space), QSize(130, 70), 2, 4);
        Settings settings = tree.createSettings();
        settings.isPageShapeUsed = true;
        std::unique_ptr<InkSink> first;
        for (const int tileSize : { 64, 128, 256 })
        {
            settings.tileSize = tileSize;
            const std::unique_ptr<InkSink> sink = createInks(tree, settings, Model(output));
            QCOMPARE(sink->getTileCount(), tileSize == 64 ? 6 : tileSize == 128 ? 2 : 1);
            for (int y = 0; y < tree.size.height(); ++y)
            {
                for (int x = 0; x < tree.size.width(); ++x)
                {
                    if (first)
                    {
                        for (int plane = 0; plane < InkSink::PLANES; ++plane)
                        {
                            QCOMPARE(sink->getValue(plane, QPoint(x, y)), first->getValue(plane, QPoint(x, y)));
                        }
                        continue;
                    }

                    const RasterReferenceCompositor::Result result = tree.getExpected(x, y);
                    if (result.isIllConditioned)
                    {
                        continue;
                    }
                    constexpr double TOLERANCE = 3.0e-5;
                    const RasterColorValues process = RasterReferenceCompositor::convertDeviceColor(result.process, RasterColorSpace{ Model(space), QByteArray() }, outputSpace);
                    for (size_t i = 0; i < process.size(); ++i)
                    {
                        const double tint = outputSpace.isSubtractive() ? process[i] : 1.0 - process[i];
                        QVERIFY2(std::abs(sink->getValue(int(i), QPoint(x, y)) - tint * result.alpha) < TOLERANCE, qPrintable(QString("Seed %1, pixel %2 %3").arg(seed).arg(x).arg(y)));
                    }
                    for (size_t i = 0; i < result.spots.size(); ++i)
                    {
                        QVERIFY(std::abs(sink->getValue(SPOT + int(i), QPoint(x, y)) - result.spots[i] * result.alpha) < TOLERANCE);
                    }
                    QVERIFY(std::abs(sink->getValue(InkSink::ALPHA, QPoint(x, y)) - result.alpha) < TOLERANCE);
                    QVERIFY(std::abs(sink->getValue(InkSink::SHAPE, QPoint(x, y)) - result.shape) < TOLERANCE);
                }
            }
            if (!first)
            {
                first = createInks(tree, settings, Model(output));
            }
        }
    }
}

void RasterSinkTest::planesOfPresentInks()
{
    // 4 x 2 tiles. Black is in two of them, Orange in one, a white object leaves no ink, but it is not empty.
    const RasterTestTree tree = createTree(QSize(480, 200), { Node::fill(QRectF(100, 10, 60, 20), RasterSourceColor::cmyk(0, 0, 0, 1)), Node::fill(QRectF(400, 150, 80, 50), spot("Orange", 0.5)),
                                                              Node::fill(QRectF(10, 140, 10, 10), RasterSourceColor::cmyk(0, 0, 0, 0)) });
    const std::unique_ptr<InkSink> sink = createInks(tree);
    QCOMPARE(sink->getTileCount(), 8);
    QCOMPARE(sink->getTileRect(7), QRect(384, 128, 96, 72));
    QCOMPARE(sink->getSize(), tree.size);
    QCOMPARE(sink->getTileSize(), 128);
    for (int tile = 0; tile < 8; ++tile)
    {
        for (int plane = 0; plane < InkSink::PLANES; ++plane)
        {
            const bool isBlack = plane == 3 && tile <= 1;
            const bool isOrange = plane == SPOT && tile == 7;
            const bool isAlpha = plane == InkSink::ALPHA && (tile <= 1 || tile == 4 || tile == 7);
            QVERIFY2((sink->getPlane(tile, plane) != nullptr) == (isBlack || isOrange || isAlpha), qPrintable(QString("Tile %1, plane %2").arg(tile).arg(plane)));
        }
    }

    // Two and two full tiles of 128 x 128 pixels, one of 128 x 72 and two of 96 x 72, in 2 bytes
    const qint64 pixels = 4 * 128 * 128 + 128 * 72 + 2 * 96 * 72;
    const RasterTestTree empty = createTree(tree.size, { });
    QCOMPARE(sink->getSizeInBytes() - createInks(empty)->getSizeInBytes(), 2 * pixels);
}

void RasterSinkTest::values()
{
    const RasterTestTree tree = createTree(QSize(200, 140), { Node::fill(QRectF(190, 130, 10, 10), RasterSourceColor::cmyk(0.2, 0, 0, 1), RasterBlendMode::Normal, 0.5), Node::fill(QRectF(0, 0, 1, 1), spot("Lime", 0.4)) });
    const std::unique_ptr<InkSink> sink = createInks(tree);
    const auto isValue = [&sink](int plane, QPoint pixel, double value) { return std::abs(sink->getValue(plane, pixel) - value) <= 0.51 / 65535.0; };
    QVERIFY(isValue(0, QPoint(199, 139), 0.1));
    QVERIFY(isValue(3, QPoint(190, 130), 0.5));
    QVERIFY(isValue(InkSink::ALPHA, QPoint(190, 139), 0.5));
    QVERIFY(isValue(SPOT + 1, QPoint(0, 0), 0.4));
    QCOMPARE(sink->getValue(3, QPoint(189, 130)), 0.0);
    QCOMPARE(sink->getValue(SPOT, QPoint(0, 0)), 0.0);
    QCOMPARE(sink->getValue(SPOT + 1, QPoint(1, 0)), 0.0);
    for (const QPoint pixel : { QPoint(200, 139), QPoint(199, 140), QPoint(-1, 0), QPoint(0, -1) })
    {
        QCOMPARE(sink->getValue(3, pixel), 0.0);
    }

    // A list that is not valid has no tiles
    RasterTestTree wrong = tree;
    wrong.size = QSize();
    const std::unique_ptr<InkSink> wrongSink = createInks(wrong);
    QCOMPARE(wrongSink->getTileCount(), 0);
    QCOMPARE(wrongSink->getValue(0, QPoint(0, 0)), 0.0);
}

void RasterSinkTest::shapeOfPage()
{
    // The union of the shapes: the alpha is a part of it only with AIS
    const RasterTestTree tree = createTree(QSize(16, 6), { Node::fill(QRectF(0, 0, 4, 6), RasterSourceColor::cmyk(0, 0, 0, 1)).withAlpha(0.25), Node::fill(QRectF(4, 0, 4, 6), RasterSourceColor::cmyk(0, 0, 0, 1)).withAlpha(0.25, true) });
    Settings settings = tree.createSettings();
    QVERIFY(!createInks(tree, settings)->getPlane(0, InkSink::SHAPE));
    settings.isPageShapeUsed = true;
    const std::unique_ptr<InkSink> sink = createInks(tree, settings);
    QCOMPARE(sink->getValue(InkSink::SHAPE, QPoint(1, 1)), 1.0);
    QVERIFY(std::abs(sink->getValue(InkSink::SHAPE, QPoint(5, 1)) - 0.25) < 1.0e-5);
    QCOMPARE(sink->getValue(InkSink::SHAPE, QPoint(9, 1)), 0.0);
    QVERIFY(std::abs(sink->getValue(InkSink::ALPHA, QPoint(1, 1)) - 0.25) < 1.0e-5);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Picture of the inks
// ---------------------------------------------------------------------------------------------------------------------

void RasterSinkTest::pictureOfProcessInks()
{
    const RasterTestTree tree = createTree(QSize(200, 140), { Node::fill(QRectF(0, 0, 200, 70), RasterSourceColor::cmyk(0.2, 0.4, 0.6, 0.1)), Node::fill(QRectF(150, 0, 50, 140), RasterSourceColor::cmyk(0, 0, 0, 0)),
                                                              Node::fill(QRectF(0, 100, 50, 40), RasterSourceColor::cmyk(1, 0, 0, 0.5), RasterBlendMode::Normal, 0.5) });
    const std::unique_ptr<InkSink> sink = createInks(tree);
    InkPicture::Settings settings;
    InkPicture picture(*sink, settings);
    picture.draw();
    QCOMPARE(picture.getImage().size(), tree.size);
    QVERIFY(isNear(picture.getImage().pixel(10, 10), getExpectedPixel(0.2, 0.4, 0.6, 0.1)));
    QVERIFY(isNear(picture.getImage().pixel(199, 10), qRgb(255, 255, 255)));
    QVERIFY(isNear(picture.getImage().pixel(100, 100), qRgb(255, 255, 255)));
    QVERIFY(isNear(picture.getImage().pixel(49, 139), getExpectedPixel(0.5, 0, 0, 0.25)));

    // The paper is visible through the inks, a white object is no ink. The switched off inks do not change the values.
    const std::array<double, 3> paper = { 0.8, 0.9, 0.5 };
    settings.paper = { 0.8f, 0.9f, 0.5f };
    settings.activeComponents = ~pdf::PDFRasterComponents::Mask(0b1010);
    InkPicture paperPicture(*sink, settings);
    paperPicture.draw();
    QVERIFY(isNear(paperPicture.getImage().pixel(10, 10), getExpectedPixel(0.2, 0, 0.6, 0, paper)));
    QVERIFY(isNear(paperPicture.getImage().pixel(199, 10), getExpectedPixel(0, 0, 0, 0, paper)));
    QVERIFY(isNear(paperPicture.getImage().pixel(100, 100), getExpectedPixel(0, 0, 0, 0, paper)));
    QVERIFY(std::abs(sink->getValue(1, QPoint(10, 10)) - 0.4) < 1.0e-5);

    // A tile alone
    InkPicture part(*sink, InkPicture::Settings());
    pdf::PDFGraphicsKernelMemory memory;
    part.drawTile(1, memory);
    const QImage image = part.getImage();
    QCOMPARE(image.copy(sink->getTileRect(1)), picture.getImage().copy(sink->getTileRect(1)));
}

void RasterSinkTest::pictureOfSpotInks()
{
    // Orange with the tint t is t * (0, 0.5, 1, 0) in its alternate space; it is added to the process inks and limited by 1
    RasterTestTree tree = createTree(QSize(200, 140), { Node::fill(QRectF(0, 0, 200, 140), RasterSourceColor::cmyk(0.2, 0.4, 0.3, 0)), Node::fill(QRectF(0, 0, 100, 140), spot("Orange", 0.8)).withOverprint(),
                                                        Node::fill(QRectF(150, 0, 50, 140), spot("Lime", 0.6)) });
    const std::unique_ptr<InkSink> sink = createInks(tree);

    const QByteArray function = "<< /FunctionType 2 /Domain [0 1] /N 1 /C0 [0 0 0 0] /C1 [0 0.5 1 0] >>";
    InkPicture::Ink orange{ "Orange", createSpace("[/Separation /Orange /DeviceCMYK " + function + "]"), 0 };

    // The tint transformation of DeviceN [Orange Lime]: Lime alone is (t, 0, t, 0). A constant one is enough for the test: the ink is present.
    const RasterSourceColor lime = RasterSourceColor::deviceN({ { "Other", 0.0 }, { "Lime", 1.0 } }, RasterColorSpace::cmyk(), { 0.6, 0.0, 0.5, 0.0 });
    InkPicture::Ink limeInk{ "Lime", RasterTestTree::createSpace(lime), 1 };

    const auto draw = [&sink](std::vector<InkPicture::Ink> inks, pdf::PDFRasterComponents::Mask active)
    {
        InkPicture::Settings settings;
        settings.inks = std::move(inks);
        settings.activeComponents = active;
        InkPicture picture(*sink, settings);
        picture.draw();
        return picture.getImage();
    };
    const pdf::PDFRasterComponents::Mask all = ~pdf::PDFRasterComponents::Mask(0);
    const QImage image = draw({ limeInk, orange }, all);
    QVERIFY(isNear(image.pixel(50, 50), getExpectedPixel(0.2, 0.8, 1.0, 0)));
    QVERIFY(isNear(image.pixel(120, 50), getExpectedPixel(0.2, 0.4, 0.3, 0)));
    QVERIFY(isNear(image.pixel(180, 50), getExpectedPixel(0.6, 0, 0.5, 0)));

    // Without the ink: switched off, unknown, without a space, with a wrong component
    const QImage withoutOrange = draw({ limeInk, orange }, all & ~pdf::PDFRasterComponents::getMask(SPOT));
    QVERIFY(isNear(withoutOrange.pixel(50, 50), getExpectedPixel(0.2, 0.4, 0.3, 0)));
    QVERIFY(isNear(withoutOrange.pixel(180, 50), getExpectedPixel(0.6, 0, 0.5, 0)));
    QCOMPARE(draw({ limeInk }, all), withoutOrange);
    InkPicture::Ink wrong = orange;
    wrong.component = 1;
    QCOMPARE(draw({ limeInk, wrong }, all), withoutOrange);
    wrong.component = -1;
    QCOMPARE(draw({ limeInk, wrong }, all), withoutOrange);
    wrong = orange;
    wrong.colorSpace.reset();
    QCOMPARE(draw({ limeInk, wrong }, all), withoutOrange);

    // An ink of a colorant None has no color
    wrong.colorSpace = createSpace("[/Separation /None /DeviceCMYK " + function + "]");
    QCOMPARE(draw({ limeInk, wrong }, all), withoutOrange);

    // The component of the space
    limeInk.component = 0;
    QVERIFY(isNear(draw({ limeInk }, all).pixel(180, 50), getExpectedPixel(0.6, 0, 0.5, 0)));
}

void RasterSinkTest::pictureOfManyInks()
{
    // The component of the ink in a DeviceN space decides about its color: the function gives the first colorant to C, the second to M
    RasterTestTree tree = createTree(QSize(70, 70), { Node::fill(QRectF(0, 0, 35, 70), spot("Orange", 0.5)), Node::fill(QRectF(35, 0, 35, 70), spot("Lime", 0.25)) });
    const std::unique_ptr<InkSink> sink = createInks(tree);
    class Tints : public pdf::PDFFunction
    {
    public:
        Tints() : pdf::PDFFunction(2, 4, { 0, 1, 0, 1 }, { 0, 1, 0, 1, 0, 1, 0, 1 }) { }
        virtual FunctionResult apply(const_iterator x_1, const_iterator, iterator y_1, iterator) const override
        {
            y_1[0] = x_1[0];
            y_1[1] = x_1[1];
            y_1[2] = 0.0;
            y_1[3] = 0.0;
            return true;
        }
    };
    using DeviceN = pdf::PDFDeviceNColorSpace;
    DeviceN::Colorants colorants = { DeviceN::ColorantInfo{ "Orange", { }, 0.0, { } }, DeviceN::ColorantInfo{ "Lime", { }, 0.0, { } } };
    const pdf::PDFColorSpacePointer space(new DeviceN(DeviceN::Type::DeviceN, std::move(colorants), RasterTestTree::createSpace(Model::CMYK), pdf::PDFColorSpacePointer(), std::make_shared<Tints>(), { }, { }));
    InkPicture::Settings settings;
    settings.inks = { InkPicture::Ink{ "Orange", space, 0 }, InkPicture::Ink{ "Lime", space, 1 } };
    InkPicture picture(*sink, settings);
    picture.draw();
    QVERIFY(isNear(picture.getImage().pixel(34, 69), getExpectedPixel(0.5, 0, 0, 0)));
    QVERIFY(isNear(picture.getImage().pixel(35, 69), getExpectedPixel(0, 0.25, 0, 0)));
}

void RasterSinkTest::pictureOfRgbOutput()
{
    // An additive output: the amounts are the complements of the colors, and the picture has the colors back
    RasterTestTree tree = createTree(QSize(20, 10), { Node::fill(QRectF(0, 0, 10, 10), RasterSourceColor::rgb(0.2, 0.4, 0.6)) });
    tree.pageSpace = Model::RGB;
    const std::unique_ptr<InkSink> sink = createInks(tree, tree.createSettings(), Model::RGB);
    QVERIFY(std::abs(sink->getValue(0, QPoint(5, 5)) - 0.8) < 1.0e-5);
    InkPicture picture(*sink, InkPicture::Settings());
    picture.draw();
    QCOMPARE(picture.getImage().pixel(5, 5), qRgb(51, 102, 153));
    QCOMPARE(picture.getImage().pixel(15, 5), qRgb(255, 255, 255));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Sums of the inks
// ---------------------------------------------------------------------------------------------------------------------

void RasterSinkTest::sums()
{
    // Cyan 0.4 on 100 x 50 pixels, half of them in the box; Orange with the alpha 0.5 on a fractional area
    const RasterTestTree tree = createTree(QSize(300, 200), { Node::fill(QRectF(100, 100, 100, 50), RasterSourceColor::cmyk(0.4, 0, 0, 0)), Node::fill(QRectF(200.5, 10, 10, 10), spot("Orange", 0.8), RasterBlendMode::Normal, 0.5) });
    CoverageSink::Settings settings;
    settings.box = QRect(150, 0, 100, 200);
    const CoverageSink::Result result = measure(tree, settings);
    const auto isSum = [](double value, double expected, double pixels) { return std::abs(value - expected) <= pixels / 65535.0; };
    QVERIFY(isSum(result.pageSums[0], 0.4 * 5000, 5000));
    QVERIFY(isSum(result.boxSums[0], 0.4 * 2500, 2500));
    QVERIFY(isSum(result.pageSums[SPOT], 0.4 * 100, 110));
    QVERIFY(isSum(result.boxSums[SPOT], 0.4 * 100, 110));
    for (size_t i = 0; i < result.pageSums.size(); ++i)
    {
        if (i != 0 && i != size_t(SPOT))
        {
            QCOMPARE(result.pageSums[i], 0.0);
            QCOMPARE(result.boxSums[i], 0.0);
        }
    }
    QCOMPARE(result.boxPixels, qint64(20000));
    QCOMPARE(result.pixelsOverLimit, qint64(0));
    QCOMPARE(result.richBlackPixels, qint64(0));
    QVERIFY(std::abs(result.peak - 0.4) < 1.0e-5);
}

void RasterSinkTest::sumsOfActiveInks()
{
    // The coverage and the rich black are of the active inks only, the sums are of all of them
    const RasterTestTree tree = createTree(QSize(20, 10), { Node::fill(QRectF(0, 0, 20, 10), RasterSourceColor::cmyk(1, 0.5, 0, 1)), Node::fill(QRectF(0, 0, 20, 5), spot("Lime", 1)).withOverprint() });
    CoverageSink::Settings settings;
    settings.box = QRect(0, 0, 20, 10);
    settings.coverageLimit = 2.5;
    CoverageSink::Result result = measure(tree, settings);
    QCOMPARE(result.pixelsOverLimit, qint64(100));
    QCOMPARE(result.richBlackPixels, qint64(200));
    QVERIFY(std::abs(result.peak - 3.5) < 1.0e-4);

    const auto getMask = [](int component) { return pdf::PDFRasterComponents::getMask(component); };
    settings.activeComponents = ~getMask(SPOT + 1);
    result = measure(tree, settings);
    QCOMPARE(result.pixelsOverLimit, qint64(0));
    QVERIFY(std::abs(result.peak - 2.5) < 1.0e-4);
    QCOMPARE(result.pageSums[SPOT + 1], 100.0);

    settings.activeComponents = ~getMask(3);
    result = measure(tree, settings);
    QCOMPARE(result.richBlackPixels, qint64(0));
    QCOMPARE(result.pageSums[3], 200.0);

    settings.activeComponents = getMask(3) | getMask(SPOT + 1);
    result = measure(tree, settings);
    QCOMPARE(result.richBlackPixels, qint64(0));
    QVERIFY(std::abs(result.peak - 2.0) < 1.0e-4);
}

void RasterSinkTest::coverageLimit()
{
    // A coverage exactly at the limit is not over it, whatever the rounding of its inks to 16 bits is
    for (const double tint : { 0.75, 0.7500076, 0.6, 0.33333 })
    {
        const RasterTestTree tree = createTree(QSize(20, 10), { Node::fill(QRectF(0, 0, 20, 10), RasterSourceColor::cmyk(tint, tint, tint, tint)) });
        CoverageSink::Settings settings;
        settings.box = QRect(0, 0, 20, 10);
        settings.coverageLimit = 4.0 * tint;
        QCOMPARE(measure(tree, settings).pixelsOverLimit, qint64(0));
        settings.coverageLimit = 4.0 * tint - 0.0001;
        QCOMPARE(measure(tree, settings).pixelsOverLimit, qint64(200));
    }

    // Limits out of the possible coverages
    const RasterTestTree tree = createTree(QSize(20, 10), { Node::fill(QRectF(0, 0, 10, 10), RasterSourceColor::cmyk(1, 1, 1, 1)) });
    CoverageSink::Settings settings;
    settings.box = QRect(0, 0, 20, 10);
    settings.coverageLimit = -1.0;
    QCOMPARE(measure(tree, settings).pixelsOverLimit, qint64(100));
    settings.coverageLimit = 1.0e300;
    QCOMPARE(measure(tree, settings).pixelsOverLimit, qint64(0));
}

void RasterSinkTest::richBlack_data()
{
    QTest::addColumn<QList<double>>("inks");
    QTest::addColumn<double>("limit");
    QTest::addColumn<bool>("isRich");
    QTest::newRow("only black") << QList<double>{ 0, 0, 0, 1 } << 0.95 << false;
    QTest::newRow("cyan") << QList<double>{ 0.01, 0, 0, 1 } << 0.95 << true;
    QTest::newRow("magenta") << QList<double>{ 0, 0.01, 0, 1 } << 0.95 << true;
    QTest::newRow("yellow") << QList<double>{ 0, 0, 0.01, 1 } << 0.95 << true;
    QTest::newRow("all") << QList<double>{ 1, 1, 1, 1 } << 0.95 << true;
    QTest::newRow("at the limit") << QList<double>{ 0.5, 0, 0, 0.95 } << 0.95 << true;
    QTest::newRow("under the limit") << QList<double>{ 0.5, 0, 0, 0.9499 } << 0.95 << false;
    QTest::newRow("error of a conversion") << QList<double>{ 0.0001, 0.0001, 0.0001, 1 } << 0.95 << false;
    QTest::newRow("smallest ink") << QList<double>{ 0, 0.00012, 0, 1 } << 0.95 << true;
    QTest::newRow("no black") << QList<double>{ 1, 1, 1, 0 } << 0.95 << false;
    QTest::newRow("limit 1") << QList<double>{ 1, 0, 0, 1 } << 1.0 << true;
    QTest::newRow("limit over 1") << QList<double>{ 1, 0, 0, 1 } << 7.0 << true;
    QTest::newRow("limit 1, less black") << QList<double>{ 1, 0, 0, 0.9999 } << 1.0 << false;
}

void RasterSinkTest::richBlack()
{
    QFETCH(QList<double>, inks);
    QFETCH(double, limit);
    QFETCH(bool, isRich);

    // Half of the box; the same color out of the box does not count
    const RasterSourceColor color = RasterSourceColor::cmyk(inks[0], inks[1], inks[2], inks[3]);
    const RasterTestTree tree = createTree(QSize(40, 10), { Node::fill(QRectF(0, 0, 10, 10), color), Node::fill(QRectF(20, 0, 20, 10), color) });
    CoverageSink::Settings settings;
    settings.box = QRect(0, 0, 20, 10);
    settings.richBlackLimit = limit;
    QCOMPARE(measure(tree, settings).richBlackPixels, qint64(isRich ? 100 : 0));
}

void RasterSinkTest::richBlackOnlyInCmyk()
{
    // The fourth plane of an RGB output is the first spot ink never: it does not exist
    RasterTestTree tree = createTree(QSize(20, 10), { Node::fill(QRectF(0, 0, 20, 10), RasterSourceColor::rgb(0, 0, 0)), Node::fill(QRectF(0, 0, 20, 10), spot("Orange", 1)).withOverprint() });
    tree.pageSpace = Model::RGB;
    CoverageSink::Settings settings;
    settings.box = QRect(0, 0, 20, 10);
    settings.richBlackLimit = 0.0;
    const CoverageSink::Result result = measure(tree, settings, 128, Model::RGB);
    QCOMPARE(result.richBlackPixels, qint64(0));
    QCOMPARE(result.pageSums[3], 0.0);
    QCOMPARE(result.pageSums[SPOT], 200.0);
    QCOMPARE(result.peak, 4.0);
}

void RasterSinkTest::peak_data()
{
    // The page has 200 % and an area with 400 % in it
    QTest::addColumn<QRectF>("area");
    QTest::addColumn<int>("peakSize");
    QTest::addColumn<double>("lowest");
    QTest::addColumn<double>("highest");
    QTest::newRow("a pixel") << QRectF(77, 33, 1, 1) << 1 << 4.0 << 4.0;
    QTest::newRow("a pixel, size 0") << QRectF(77, 33, 1, 1) << 0 << 4.0 << 4.0;
    // One pixel of a square of 8 x 8
    QTest::newRow("a pixel in a square") << QRectF(77, 33, 1, 1) << 8 << 2.0 + 2.0 / 64 << 2.0 + 2.0 / 64;
    QTest::newRow("a pixel in an odd square") << QRectF(77, 33, 1, 1) << 7 << 2.0 + 2.0 / 64 << 2.0 + 2.0 / 64;
    // An area with the side 1.5 times larger has a square completely inside, wherever it is
    QTest::newRow("over the edge of tiles") << QRectF(121, 122, 12, 12) << 8 << 4.0 << 4.0;
    QTest::newRow("left upper corner of the box") << QRectF(10, 5, 12, 12) << 8 << 4.0 << 4.0;
    QTest::newRow("right lower corner of the box") << QRectF(199, 175, 12, 12) << 8 << 4.0 << 4.0;
    QTest::newRow("size of the square") << QRectF(71, 31, 8, 8) << 8 << 2.0 + 2.0 * 36 / 64 << 4.0;
    // A line has the width 1 of the 8
    QTest::newRow("line") << QRectF(10, 60, 200, 1) << 8 << 2.25 << 2.25;
    // The marks beside the trim box
    QTest::newRow("out of the box") << QRectF(0, 0, 9, 190) << 8 << 2.0 << 2.0;
}

void RasterSinkTest::peak()
{
    QFETCH(QRectF, area);
    QFETCH(int, peakSize);
    QFETCH(double, lowest);
    QFETCH(double, highest);

    const RasterTestTree tree = createTree(QSize(220, 190), { Node::fill(QRectF(0, 0, 220, 190), RasterSourceColor::cmyk(1, 1, 0, 0)), Node::fill(area, RasterSourceColor::cmyk(1, 1, 1, 1)) });
    CoverageSink::Settings settings;
    settings.box = QRect(10, 5, 201, 182);
    settings.peakSize = peakSize;
    for (const int tileSize : { 64, 128, 256 })
    {
        const double value = measure(tree, settings, tileSize).peak;
        QVERIFY2(value >= lowest - 1.0e-9 && value <= highest + 1.0e-9, qPrintable(QString::number(value, 'g', 12)));
    }
}

void RasterSinkTest::peakOfSmallBox()
{
    // A box smaller than the square: the mean of the box. Also squares of a size that cannot be doubled in int.
    const RasterTestTree tree = createTree(QSize(100, 100), { Node::fill(QRectF(20, 20, 5, 10), RasterSourceColor::cmyk(1, 1, 1, 0)) });
    CoverageSink::Settings settings;
    settings.box = QRect(20, 20, 10, 10);
    for (const int size : { 10, 20, 1000, std::numeric_limits<int>::max() })
    {
        settings.peakSize = size;
        QCOMPARE(measure(tree, settings).peak, 1.5);
    }
    // Wide, but low: the squares of 20 x 10 pixels
    settings.box = QRect(0, 20, 100, 10);
    settings.peakSize = 20;
    QCOMPARE(measure(tree, settings).peak, 0.75);
}

void RasterSinkTest::sameResultForAllTiles()
{
    // Whole numbers are added, so the size and the order of the tiles and the threads make no difference at all
    const RasterTestTree tree = RasterTestTreeGenerator(5).create(Model::RGB, QSize(300, 280), 2, 6);
    CoverageSink::Settings coverageSettings;
    coverageSettings.box = QRect(33, 21, 250, 239);
    coverageSettings.coverageLimit = 1.0;
    coverageSettings.richBlackLimit = 0.2;
    coverageSettings.peakSize = 9;
    const CoverageSink::Result expected = measure(tree, coverageSettings, 128);
    QVERIFY(expected.pixelsOverLimit > 0 && expected.richBlackPixels > 0 && expected.peak > 1.0);

    const auto isSame = [&expected](const CoverageSink::Result& result)
    {
        return result.pageSums == expected.pageSums && result.boxSums == expected.boxSums && result.boxPixels == expected.boxPixels && result.pixelsOverLimit == expected.pixelsOverLimit &&
               result.richBlackPixels == expected.richBlackPixels && result.peak == expected.peak;
    };
    QVERIFY(isSame(measure(tree, coverageSettings, 64)));
    QVERIFY(isSame(measure(tree, coverageSettings, 256)));

    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    CoverageSink sink(drawList, RasterTestTree::createSpace(Model::CMYK), coverageSettings);
    std::vector<std::thread> threads;
    for (int thread = 0; thread < 4; ++thread)
    {
        threads.emplace_back([&drawList, &sink, thread]()
        {
            pdf::PDFTileRenderer renderer(drawList, sink);
            for (int tile = drawList.getTileCount() - 1 - thread; tile >= 0; tile -= 4)
            {
                renderer.drawTile(tile);
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    QVERIFY(isSame(sink.getResult()));
}

void RasterSinkTest::pixelsOfBox()
{
    // The centers of the pixels are at 0.5; a center on the left side is in, on the right side out
    QCOMPARE(CoverageSink::getPixels(QRectF(QPointF(0, 0), QPointF(10, 20))), QRect(0, 0, 10, 20));
    QCOMPARE(CoverageSink::getPixels(QRectF(QPointF(0.5, 0.51), QPointF(10.5, 20.51))), QRect(0, 1, 10, 20));
    QCOMPARE(CoverageSink::getPixels(QRectF(QPointF(-0.6, -1.4), QPointF(1.6, 1.4))), QRect(QPoint(-1, -1), QPoint(1, 0)));
    QVERIFY(!CoverageSink::getPixels(QRectF(QPointF(3.6, 3.6), QPointF(4.4, 9.0))).isValid());
    QVERIFY(CoverageSink::getPixels(QRectF(QPointF(-1.0e300, 0), QPointF(1.0e300, 1))).isValid());
}

void RasterSinkTest::boxOutOfPage()
{
    const RasterTestTree tree = createTree(QSize(100, 100), { Node::fill(QRectF(0, 0, 100, 100), RasterSourceColor::cmyk(1, 1, 1, 1)) });
    CoverageSink::Settings settings;
    settings.coverageLimit = 1.0;
    for (const QRect& box : { QRect(), QRect(200, 0, 10, 10), QRect(0, -20, 10, 10), QRect(QPoint(40, 10), QPoint(39, 60)), QRect(QPoint(10, 40), QPoint(60, 39)) })
    {
        for (const int peakSize : { 1, 8 })
        {
            settings.box = box;
            settings.peakSize = peakSize;
            const CoverageSink::Result result = measure(tree, settings);
            QCOMPARE(result.boxPixels, qint64(0));
            QCOMPARE(result.boxSums[0], 0.0);
            QCOMPARE(result.pageSums[0], 10000.0);
            QCOMPARE(result.pixelsOverLimit, qint64(0));
            QCOMPARE(result.richBlackPixels, qint64(0));
            QCOMPARE(result.peak, 0.0);
        }
    }

    // A box partly out of the page is cut
    settings.box = QRect(90, 90, 50, 50);
    QCOMPARE(measure(tree, settings).boxPixels, qint64(100));
    QCOMPARE(measure(tree, settings).pixelsOverLimit, qint64(100));
}

QTEST_MAIN(RasterSinkTest)

#include "tst_rastersinktest.moc"
