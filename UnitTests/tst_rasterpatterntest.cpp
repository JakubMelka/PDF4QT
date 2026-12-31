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

// Tests of the tiling patterns in the new transparency renderer (pdfrasterpattern.h, ISO 32000-2, 8.7.3, 11.6.7). The expected values are
// computed from the specification in the test, or by the reference compositor.

#include <QtTest>

#include "pdfcolorspaces.h"
#include "pdfdecodedimage.h"
#include "pdfdocument.h"
#include "pdfimage.h"
#include "pdfoperationcontrol.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"
#include "rastertestcatalog.h"
#include "rastertestdrawer.h"
#include "rastertestpages.h"
#include "rastertestscene.h"
#include "rastertesttree.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <latch>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <thread>
#include <utility>
#include <vector>

using namespace pdftest;

/// A source in a cell: the color, the shape and the alpha are functions of the place in the cell
class RasterPatternTestSource : public pdf::PDFRasterSource
{
public:
    explicit RasterPatternTestSource(bool isMovable, QPointF corner, int* count, std::vector<QPointF>* offsets, std::vector<pdf::PDFRasterDrawing>* drawings) :
        m_isMovable(isMovable),
        m_corner(corner),
        m_count(count),
        m_offsets(offsets),
        m_drawings(drawings)
    {

    }

    virtual pdf::PDFRasterComponents::Mask getComponents() const override { return 7; }
    virtual bool hasShape() const override { return false; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual bool isMovable() const override { return m_isMovable; }
    virtual void addDrawing(const pdf::PDFRasterDrawing& drawing) const override { m_drawings->push_back(drawing); }

    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        ++*m_count;
        m_offsets->push_back(rows.offset);
        for (int y = 0; y < rows.area.height(); ++y)
        {
            for (int x = 0; x < (rows.area.width() + 15) / 16 * 16; ++x)
            {
                // The center of the pixel in the pixels from the corner of the cell
                const QPointF point = QPointF(rows.area.left() + x + 0.5, rows.area.top() + y + 0.5) - rows.offset - m_corner;
                const qsizetype index = qsizetype(y) * rows.rowLength + x;
                rows.colors[0][index] = getRed(point);
                rows.colors[1][index] = getGreen(point);
                rows.colors[2][index] = 0.5f;
            }
        }
    }

    // Tints
    static float getRed(const QPointF& point) { return float(std::clamp(point.x() / 32.0, 0.0, 1.0)); }
    static float getGreen(const QPointF& point) { return float(std::clamp(point.y() / 32.0, 0.0, 1.0)); }

private:
    bool m_isMovable;
    QPointF m_corner;
    int* m_count;
    std::vector<QPointF>* m_offsets;
    std::vector<pdf::PDFRasterDrawing>* m_drawings;
};

/// The content factory with this source in place of the shadings
class RasterPatternTestFactory : public pdf::PDFRasterContentFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        if (request.item->fill.type == pdf::PDFRasterPaint::Type::Shading)
        {
            ++sourceCount;
            return std::make_shared<RasterPatternTestSource>(isMovable, request.settings->toDevice.map(QPointF(0, 0)), &drawnCount, &offsets, &drawings);
        }
        const std::shared_ptr<const pdf::PDFRasterSource> source = PDFRasterContentFactory::createSource(request);
        tilingSources.push_back(source);
        return source;
    }

    bool isMovable = true;
    mutable int sourceCount = 0;
    mutable int drawnCount = 0;
    mutable std::vector<QPointF> offsets;
    mutable std::vector<pdf::PDFRasterDrawing> drawings;
    mutable std::vector<std::shared_ptr<const pdf::PDFRasterSource>> tilingSources;
};

/// Is canceled from a question on
class RasterPatternTestControl : public pdf::PDFOperationControl
{
public:
    explicit RasterPatternTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++count >= m_canceledQuestion; }

    mutable int count = 0;

private:
    int m_canceledQuestion;
};

class RasterPatternTest : public QObject
{
    Q_OBJECT

private slots:
    void randomTrees_data();
    void randomTrees();
    void randomPages_data();
    void randomPages();
    void sameBits();
    void moreThreads();
    void recordedPages_data();
    void recordedPages();

    void placesOfCells_data();
    void placesOfCells();
    void touchingCells_data();
    void touchingCells();
    void narrowStrips_data();
    void narrowStrips();
    void limitOfStrips_data();
    void limitOfStrips();
    void narrowGaps();
    void stripsInPages_data();
    void stripsInPages();
    void stripsInKnockoutGroup_data();
    void stripsInKnockoutGroup();
    void inksInStrips_data();
    void inksInStrips();
    void contentsOfTouchingCells_data();
    void contentsOfTouchingCells();
    void strokeOverFill_data();
    void strokeOverFill();
    void overlappingCells();
    void imagesInTouchingCells_data();
    void imagesInTouchingCells();
    void stripsOverBox();
    void thinStripsInCells();
    void movedImages_data();
    void movedImages();
    void manyImages();
    void imagesInNestedCells();
    void textClipInTouchingCells();
    void complexClipsInTouchingCells();
    void boxInPixel_data();
    void boxInPixel();
    void gapsOfSmallCells();
    void touchingInOneDirection_data();
    void touchingInOneDirection();
    void complexShapeAtTurnedBox();
    void groupInTouchingCells();
    void groupOutOfBox();
    void backdropOfCells();
    void backdropOfOverlappingCells();
    void isolatedKnockoutGroup();
    void movedCells_data();
    void movedCells();
    void masksOfMovedCells();
    void areaInCells();
    void cellsOverPage();
    void movedText();
    void offsetOfSources();

    void repeatedCells_data();
    void repeatedCells();
    void repeatedCellsInCell();
    void longCells();
    void manyObjectsInCell();
    void glyphsOverEachOther();
    void stencilsWithOnePattern();
    void imageWithComplexClip();
    void drawingsOfCells_data();
    void drawingsOfCells();

    void emptyPatterns();
    void invalidPatterns();
    void depthLimit();
    void cycle();
    void workLimit();
    void workOfPixels();
    void nestedWork();
    void preparationBudget();
    void placeLimit();
    void canceledPreparation();
    void canceledDrawing();
    void memory();
    void memoryOfOverlappingCells();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Tiling = RasterTestTreeTiling;
    using Settings = pdf::PDFRasterDrawListSettings;
    using Model = RasterColorSpace::Model;

    static constexpr double TOLERANCE = 2e-5;

    /// The results of the reference compositor for the random trees by the space (+ 3 with narrow strips) and the seed. The rows of the shortcuts have the same trees.
    std::map<std::pair<int, quint64>, std::vector<std::optional<RasterReferenceCompositor::Result>>> m_expected;

    static RasterTestTree::Image drawScene(const pdf::PDFRasterScene& scene, const Settings& settings);

    static RasterSourceColor red() { return RasterSourceColor::rgb(0.9, 0.2, 0.1); }
    static RasterSourceColor blue() { return RasterSourceColor::rgb(0.1, 0.3, 0.8); }

    static Tiling createTiling(QRectF box, double xStep, double yStep, std::vector<Node> children, QPointF origin = QPointF());

    /// A picture painted by the pattern
    static RasterTestTree createTree(QSize size, const Tiling& tiling);

    /// Checks that each pixel of the scene with the tiling pattern has the alpha, also moved, scaled and without the shortcuts
    /// \param matrices Matrices of the pattern
    static void checkAlpha(pdf::PDFRasterScene scene, const Settings& settings, const std::vector<QTransform>& matrices, double alpha);

    /// A value of a pixel; the last channel is the alpha
    static double getValue(const RasterTestTree::Image& image, int width, int x, int y, int channel)
    {
        return double(image.values[(size_t(y) * size_t(width) + size_t(x)) * size_t(image.channelCount) + size_t(channel)]);
    }

    /// Compares two pictures: the alpha and the colors times the alpha. An empty text is a success.
    static QString compareImages(const RasterTestTree::Image& first, const RasterTestTree::Image& second, int width, double tolerance);

    /// Checks that all pixels of the page of 200 x 200 have the same values, with all shortcuts and with none
    /// \param expected Values of the channels, a negative one is not checked
    static void checkPage(RasterTestPage& page, const std::vector<double>& expected, const RasterTestDrawOptions& options = RasterTestDrawOptions());

    /// The item painted by the pattern of a tree with one object
    static pdf::PDFRasterItem& getItem(pdf::PDFRasterScene& scene, int group, int index) { return scene.items[size_t(scene.groups[size_t(group)].items[size_t(index)])]; }

    /// Paints the item by the source of the test
    static void setSource(pdf::PDFRasterItem& item)
    {
        item.fill = pdf::PDFRasterPaint();
        item.fill.type = pdf::PDFRasterPaint::Type::Shading;
        item.fill.pattern = 0;
    }

    /// An image in DeviceGray or DeviceRGB with 8 bits
    static pdf::PDFDecodedImagePointer createImage(int width, int height, const QByteArray& samples, bool isInterpolated = false);

    /// Changes the stencil mask of a tree to the image
    static void setImage(pdf::PDFRasterScene& scene, pdf::PDFRasterItem& item, pdf::PDFDecodedImagePointer image)
    {
        item.type = pdf::PDFRasterItem::Type::Image;
        item.fill = pdf::PDFRasterPaint();
        scene.images[size_t(item.image)] = std::move(image);
    }

    static bool isSame(const std::vector<float>& first, const std::vector<float>& second)
    {
        return first.size() == second.size() && !first.empty() && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0;
    }
};

RasterTestTree::Image RasterPatternTest::drawScene(const pdf::PDFRasterScene& scene, const Settings& settings)
{
    const pdf::PDFRasterDrawList drawList(scene, settings);
    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    renderer.draw(QRect(QPoint(0, 0), settings.size));
    return RasterTestTree::Image{ sink.getChannelCount(), sink.getValues(), drawList.getErrors() + renderer.getErrors() };
}

RasterTestTreeTiling RasterPatternTest::createTiling(QRectF box, double xStep, double yStep, std::vector<Node> children, QPointF origin)
{
    Tiling tiling;
    tiling.box = box;
    tiling.xStep = xStep;
    tiling.yStep = yStep;
    tiling.origin = origin;
    tiling.children = std::move(children);
    return tiling;
}

RasterTestTree RasterPatternTest::createTree(QSize size, const Tiling& tiling)
{
    RasterTestTree tree;
    tree.size = size;
    tree.children = { Node::fill(QRectF(QPointF(0, 0), QSizeF(size)), red()).withTiling(tiling) };
    return tree;
}

QString RasterPatternTest::compareImages(const RasterTestTree::Image& first, const RasterTestTree::Image& second, int width, double tolerance)
{
    if (!first.errors.isEmpty() || !second.errors.isEmpty() || first.values.size() != second.values.size() || first.values.empty())
    {
        return "Nothing was drawn.";
    }
    const size_t channelCount = size_t(first.channelCount);
    for (size_t i = 0; i < first.values.size(); ++i)
    {
        const size_t pixel = i / channelCount;
        const size_t alphaIndex = (pixel + 1) * channelCount - 1;
        const bool isAlpha = i == alphaIndex;
        const double firstValue = double(first.values[i]) * (isAlpha ? 1.0 : double(first.values[alphaIndex]));
        const double secondValue = double(second.values[i]) * (isAlpha ? 1.0 : double(second.values[alphaIndex]));
        if (!(std::abs(firstValue - secondValue) <= tolerance))
        {
            return QString("Pixel (%1, %2), channel %3: %4 and %5").arg(pixel % size_t(width)).arg(pixel / size_t(width)).arg(i % channelCount).arg(firstValue).arg(secondValue);
        }
    }
    return QString();
}

void RasterPatternTest::randomTrees_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("shortcuts");
    QTest::addColumn<int>("count");
    QTest::addColumn<bool>("isStrip");

    static const char* const spaces[] = { "gray", "RGB", "CMYK" };
    for (int space = 0; space < 3; ++space)
    {
        QTest::addRow("%s, all shortcuts", spaces[space]) << space << int(Settings::AllShortcuts) << 90 << false;
        QTest::addRow("%s, no shortcut", spaces[space]) << space << int(Settings::NoShortcut) << 45 << false;
        QTest::addRow("%s, narrow strips, all shortcuts", spaces[space]) << space << int(Settings::AllShortcuts) << 30 << true;
        QTest::addRow("%s, narrow strips, no shortcut", spaces[space]) << space << int(Settings::NoShortcut) << 15 << true;
    }
    for (int shortcut = 1; shortcut <= int(Settings::AllShortcuts); shortcut *= 2)
    {
        QTest::addRow("RGB, without the shortcut 0x%x", shortcut) << 1 << (int(Settings::AllShortcuts) & ~shortcut) << 24 << false;
        QTest::addRow("RGB, only the shortcut 0x%x", shortcut) << 1 << shortcut << 24 << false;
    }
}

void RasterPatternTest::randomTrees()
{
    QFETCH(int, space);
    QFETCH(int, shortcuts);
    QFETCH(int, count);
    QFETCH(bool, isStrip);

    // Fills, strokes, texts and B painted by patterns with gaps, touching and overlapping cells, with everything in the cells: blend modes, groups,
    // masks, other patterns
    const quint64 firstSeed = RasterRandomPages::getFirstSeed(2000);
    const int treeCount = RasterRandomPages::getCount(count);
    for (int i = 0; i < treeCount; ++i)
    {
        const quint64 seed = firstSeed + quint64(i);
        RasterTestTreeGenerator generator(seed);
        generator.setNested(i % 2 == 0, true, i % 3 != 0);
        generator.setStrips(isStrip);
        const RasterTestTree tree = generator.create(Model(space), QSize(20, 6), 2, 3);
        Settings settings = tree.createSettings();
        settings.shortcuts = Settings::Shortcuts(shortcuts);
        settings.tileSize = 64;     // Still one tile over the picture; the memory of a tile of the usual size takes most of the time
        if (!tree.check(settings, TOLERANCE, m_expected[{ isStrip ? 3 + space : space, seed }]).isEmpty())
        {
            const RasterTestTree reduced = tree.reduce(settings, TOLERANCE);
            QFAIL(qPrintable(QString("Seed %1: %2\n%3").arg(seed).arg(reduced.check(settings, TOLERANCE), reduced.toString())));
        }
    }
}

void RasterPatternTest::randomPages_data()
{
    QTest::addColumn<int>("set");
    for (int i = 0; i < int(RasterSceneOptions::getRandomSets().size()); ++i)
    {
        QTest::addRow("set %d", i) << i;
    }
}

void RasterPatternTest::randomPages()
{
    QFETCH(int, set);

    // Pages with colored and uncolored patterns under matrices, recorded from their content streams
    const RasterSceneOptions options = RasterSceneOptions::getRandomSets()[size_t(set)];
    for (const RasterTestImage::Kind kind : { RasterTestImage::Kind::Paper, RasterTestImage::Kind::PageGroup })
    {
        const RasterTestTileDrawer drawer(kind);
        const double tolerance = RasterTestComparison::getTolerance(kind);
        const QString failure = RasterRandomPages::run(RasterRandomPages::getFirstSeed(4000), RasterRandomPages::getCount(12), options,
                                                       [&drawer, tolerance](const RasterScene& scene) { return RasterRandomPages::checkScene(scene, drawer, tolerance); });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterPatternTest::recordedPages_data()
{
    QTest::addColumn<QByteArray>("resources");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QTransform>("place");
    QTest::addColumn<QByteArray>("clip");
    QTest::addColumn<QByteArray>("color");

    // The pattern P (colored) or U (uncolored) has the object [1 1 7 6] in the cell of 12 x 11. The expected picture are these rectangles in the matrix
    // of the pattern, then moved to its content stream (place), in the clip and with the color.
    const QTransform identity;
    const QTransform quarter = QTransform::fromTranslate(3.25, 5.5);
    const QByteArray green = "0 0.6 0.2 rg";
    const QByteArray rect = "20 30 100 90 re";
    const QByteArray painted = "/Pattern cs /P scn 20 30 100 90 re f";
    QTest::newRow("path") << QByteArray() << painted << quarter << identity << rect << green;
    // PaintType 2: the color belongs to scn, the color operators of the cell do nothing (8.7.3.3)
    QTest::newRow("uncolored") << QByteArray("space") << QByteArray("0.9 0.1 0.3 /U scn 20 30 100 90 re f") << quarter << identity << rect << QByteArray("0.9 0.1 0.3 rg");
    QTest::newRow("uncolored, two colors") << QByteArray("space") << QByteArray("0.1 0.1 0.9 /U scn 20 30 100 90 re f q 1 g 0 0 200 200 re f Q 0.9 0.8 0.3 /U scn 20 30 100 90 re f") << quarter << identity << QByteArray("1 g 0 0 200 200 re f " + rect) << QByteArray("0.9 0.8 0.3 rg");
    QTest::newRow("Type 3 font") << QByteArray("font") << QByteArray("/Pattern cs /P scn BT /T 100 Tf 20 30 Td (A) Tj ET") << quarter << identity << QByteArray("20 30 100 100 re") << green;
    // The form is painted by the color of the page. Its matrix and cm do not move the pattern, which belongs to the page.
    QTest::newRow("form painted by the pattern") << QByteArray("plain form") << QByteArray("/Pattern cs /P scn q 1 0 0 1 7 9 cm /X Do Q") << quarter << identity << QByteArray("32 45 100 90 re") << green;
    QTest::newRow("cm does not move the pattern") << QByteArray() << QByteArray("1 0 0 1 7 9 cm /Pattern cs /P scn 13 21 100 90 re f") << quarter << identity << rect << green;
    // In a form its pattern is in the space of the form at the moment of Do (8.7.3.1)
    QTest::newRow("pattern in a form") << QByteArray("pattern form") << QByteArray("q 1.5 0 0 1 7 9 cm /X Do Q") << quarter << QTransform::fromTranslate(5.0, 6.0) * QTransform(1.5, 0, 0, 1, 7, 9) << QByteArray("44.5 45 150 90 re") << green;
    QTest::newRow("pattern in a mask") << QByteArray("mask") << QByteArray("/M gs 0 0.6 0.2 rg 0 0 200 200 re f") << quarter << identity << rect << green;
    QTest::newRow("turned") << QByteArray() << painted << QTransform().translate(0.4, 0.3).rotate(37.0) << identity << rect << green;
    QTest::newRow("turned and skewed") << QByteArray() << painted << QTransform(1.2, 0.5, -0.8, 1.1, 3.3, 4.4) << identity << rect << green;
    QTest::newRow("skewed by a quarter") << QByteArray() << painted << QTransform(1.0, 0.0, 0.25, 1.0, 0.0, 0.0) << identity << rect << green;
    QTest::newRow("skewed by a quarter and mirrored") << QByteArray() << painted << QTransform(1.0, 0.0, 0.25, -1.0, 0.0, 0.0) << identity << rect << green;
}

void RasterPatternTest::recordedPages()
{
    QFETCH(QByteArray, resources);
    QFETCH(QByteArray, content);
    QFETCH(QTransform, matrix);
    QFETCH(QTransform, place);
    QFETCH(QByteArray, clip);
    QFETCH(QByteArray, color);

    RasterTestPair pair;
    pair.name = QTest::currentDataTag();
    pair.createFirst = [&]()
    {
        RasterTestPage page;
        const QByteArray cell = "0 0.6 0.2 rg 1 1 6 5 re f";
        const QRectF box(0, 0, 10, 10);
        const QByteArray colored = page.addTilingPattern(cell, box, 12.0, 11.0, matrix);
        const QByteArray uncolored = page.addTilingPattern(cell, box, 12.0, 11.0, matrix, false);
        QByteArray text = content;
        text.replace("/P ", colored + " ");
        text.replace("/U ", uncolored + " ");
        if (resources == "space")
        {
            text.prepend(page.addColorSpace("[/Pattern /DeviceRGB]") + " cs ");
        }
        else if (resources == "font")
        {
            text.replace("/T ", page.addSquareFont() + " ");
        }
        else if (resources == "plain form")
        {
            text.replace("/X ", page.addForm("20 30 100 90 re f", "/Matrix [1 0 0 1 5 6]") + " ");
        }
        else if (resources == "pattern form")
        {
            text.replace("/X ", page.addForm("/Pattern cs " + colored + " scn 20 30 100 90 re f", "/Matrix [1 0 0 1 5 6]") + " ");
        }
        else if (resources == "mask")
        {
            // A white pattern on black
            const QByteArray white = page.addTilingPattern("1 g 1 1 6 5 re f", box, 12.0, 11.0, matrix);
            const QByteArray group = page.addGroup("/Pattern cs " + white + " scn 20 30 100 90 re f", true, false, "/DeviceGray");
            text.replace("/M ", page.addMaskState(page.createSoftMask("Luminosity", group)) + " ");
        }
        page.add(text);
        return page.build();
    };
    pair.createSecond = [&]()
    {
        RasterTestPage page;
        page.add("q " + clip + " W n " + color);
        for (int row = -40; row < 40; ++row)
        {
            for (int column = -40; column < 40; ++column)
            {
                const QTransform cell = QTransform::fromTranslate(12.0 * column, 11.0 * row) * matrix * place;
                page.add("q " + RasterTestPage::numbers({ cell.m11(), cell.m12(), cell.m21(), cell.m22(), cell.dx(), cell.dy() }) + " cm 1 1 6 5 re f Q");
            }
        }
        page.add("Q");
        return page.build();
    };
    for (const RasterTestImage::Kind kind : { RasterTestImage::Kind::Paper, RasterTestImage::Kind::PageGroup })
    {
        const QString failure = pair.check(RasterTestTileDrawer(kind));
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterPatternTest::moreThreads()
{
    // Masks in cells and patterns in masks drawn by four threads at once: the prepared cells, masks and clips are shared
    RasterTestTree tree;
    tree.size = QSize(300, 200);
    int treeCount = 0;
    for (quint64 seed = 1; treeCount < 12; ++seed)
    {
        RasterTestTreeGenerator generator(900 + seed);
        generator.setNested(true, true, seed % 2 == 0);
        const RasterTestTree other = generator.create(Model::RGB, tree.size, 2, 4);
        Settings otherSettings = other.createSettings();
        otherSettings.maximumElementCount /= 24;
        if (!pdf::PDFRasterDrawList(other.createScene(), otherSettings).isValid())
        {
            // Too many cells smaller than a pixel, which cannot be moved: all the trees together would be over the limit
            continue;
        }
        ++treeCount;
        tree.children.insert(tree.children.end(), other.children.cbegin(), other.children.cend());
    }
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterScene scene = tree.createScene();
    QVERIFY(scene.tilings.size() > 5 && scene.softMasks.size() > 5);
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY2(drawList.isValid(), qPrintable(drawList.getErrors().isEmpty() ? QString() : drawList.getErrors().front().message));
    pdf::PDFRasterFloatSink expected(drawList);
    pdf::PDFTileRenderer(drawList, expected).draw(QRect(QPoint(0, 0), settings.size));

    constexpr int THREADS = 4;
    std::vector<std::unique_ptr<pdf::PDFRasterFloatSink>> sinks;
    std::vector<std::thread> threads;
    std::latch start(THREADS);
    for (int thread = 0; thread < THREADS; ++thread)
    {
        sinks.push_back(std::make_unique<pdf::PDFRasterFloatSink>(drawList));
        threads.emplace_back([&drawList, &start, &sink = *sinks.back(), thread]()
        {
            pdf::PDFTileRenderer renderer(drawList, sink);
            start.arrive_and_wait();
            const int tileCount = drawList.getTileCount();
            for (int i = 0; i < 3 * tileCount; ++i)
            {
                renderer.drawTile((thread % 2 == 0 ? i + 5 * thread : 3 * tileCount - 1 - i) % tileCount);
            }
        });
    }
    for (std::thread& thread : threads)
    {
        thread.join();
    }
    for (const auto& sink : sinks)
    {
        QVERIFY(isSame(sink->getValues(), expected.getValues()));
    }
}

void RasterPatternTest::placesOfCells_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QPointF>("steps");

    const QPointF steps(13.0, 9.0);
    QTest::newRow("whole pixels") << QTransform() << steps;
    QTest::newRow("part of a pixel") << QTransform::fromTranslate(0.37, 0.81) << steps;
    QTest::newRow("scaled") << QTransform::fromScale(1.337, 0.791) << steps;
    QTest::newRow("mirrored") << QTransform(-1.21, 0.0, 0.0, -0.93, 50.3, 20.7) << steps;
    QTest::newRow("turned by 90 degrees") << QTransform(0.0, 1.0, -1.0, 0.0, 3.0, 5.0) << steps;
    QTest::newRow("turned") << QTransform().rotate(33.0) << steps;
    QTest::newRow("skewed") << QTransform(1.0, 0.7, -0.4, 1.1, 0.0, 0.0) << steps;
    QTest::newRow("much skewed") << QTransform(1.0, 0.0, 3.0, 1.0, 0.0, 0.0) << steps;
    QTest::newRow("thirds of a pixel") << QTransform() << QPointF(12.0 + 1.0 / 3.0, 9.0 + 2.0 / 3.0);
    QTest::newRow("far origin") << QTransform::fromTranslate(-54321.25, 98765.5) << steps;
    QTest::newRow("overlapping boxes") << QTransform::fromScale(1.1, 1.3) << QPointF(5.0, 4.5);
}

void RasterPatternTest::placesOfCells()
{
    QFETCH(QTransform, matrix);
    QFETCH(QPointF, steps);

    // The same picture as the cells painted one after another (8.7.3.1): two rectangles with an alpha, painted in the matrix of each cell. The box is
    // larger than its content by two units and cuts nothing.
    const QSize size(150, 70);
    const std::vector<Node> content = { Node::fill(QRectF(2, 2, 6, 3), red(), Mode::Normal, 0.75), Node::fill(QRectF(4, 3, 5, 4), blue(), Mode::Normal, 0.5) };
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 11, 9), steps.x(), steps.y(), content));
    pdf::PDFRasterScene scene = tree.createScene();
    scene.tilings.front().matrix = matrix;

    // The cells which the picture can touch, the rows after each other
    RasterTestTree expectedTree;
    expectedTree.size = size;
    expectedTree.children = { Node::group(false, false, { Node::fill(QRectF(0, 0, 1, 1), red()) }) };
    pdf::PDFRasterScene expectedScene = expectedTree.createScene();
    pdf::PDFRasterGroup& group = expectedScene.groups[1];
    group.items.clear();
    expectedScene.groups[0].isolated = true;
    const QRectF area = matrix.inverted().mapRect(QRectF(-20, -20, size.width() + 40, size.height() + 40));
    const std::vector<int>& cellItems = scene.groups[size_t(scene.tilings.front().cell)].items;
    for (int row = int(std::floor((area.top() - 9.0) / steps.y())); row <= int(std::ceil(area.bottom() / steps.y())); ++row)
    {
        for (int column = int(std::floor((area.left() - 11.0) / steps.x())); column <= int(std::ceil(area.right() / steps.x())); ++column)
        {
            for (const int index : cellItems)
            {
                pdf::PDFRasterItem item = scene.items[size_t(index)];
                item.matrix = item.matrix * QTransform::fromTranslate(column * steps.x(), row * steps.y()) * matrix;
                group.items.push_back(int(expectedScene.items.size()));
                expectedScene.items.push_back(std::move(item));
            }
        }
    }

    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = tree.createSettings();
        settings.shortcuts = shortcuts;
        const RasterTestTree::Image image = drawScene(scene, settings);
        const QString failure = compareImages(image, drawScene(expectedScene, settings), size.width(), 1e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        QVERIFY(std::abs(*std::max_element(image.values.cbegin(), image.values.cend()) - 1.0f) < 1e-6f || getValue(image, size.width(), 75, 35, 3) > 0.5);
    }
}

void RasterPatternTest::touchingCells_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::newRow("scaled") << QTransform(1.0, 0.0, 0.0, 1.0, 0.25, 0.5);
    QTest::newRow("turned") << QTransform().rotate(27.0);
    QTest::newRow("skewed") << QTransform(1.1, 0.3, 0.2, 0.9, 0.0, 0.0);
    QTest::newRow("mirrored") << QTransform(-0.77, 0.0, 0.0, 0.83, 0.0, 0.0);
    QTest::newRow("smaller than a pixel") << QTransform::fromScale(0.09, 0.07);
}

void RasterPatternTest::touchingCells()
{
    QFETCH(QTransform, matrix);

    // Cells with a common edge cover different parts of a pixel, so nothing is visible between them: an opaque background, which ends at the box or goes
    // over it, gives the alpha 1 everywhere. The background is white and the upper half of the cell black: also the color of a pixel is the mean by the
    // areas, so over the whole height of a cell it is a half.
    for (const double overhang : { 0.0, 3.0 })
    {
        const QRectF box(0, 0, 7.3, 5.6);
        const std::vector<Node> content = { Node::fill(box.adjusted(-overhang, -overhang, overhang, overhang), RasterSourceColor::gray(1.0)), Node::fill(box.adjusted(-overhang, -overhang, overhang, -box.height() / 2), RasterSourceColor::gray(0.0)) };
        const QSize size(90, 60);
        const RasterTestTree tree = createTree(size, createTiling(box, box.width(), box.height(), content));
        pdf::PDFRasterScene scene = tree.createScene();
        scene.tilings.front().matrix = matrix;
        const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
        QVERIFY(image.errors.isEmpty());
        double sum = 0.0;
        for (int y = 0; y < size.height(); ++y)
        {
            for (int x = 0; x < size.width(); ++x)
            {
                // A pixel has up to 12 parts of cells, each is rounded to 2^-18
                QVERIFY2(std::abs(getValue(image, size.width(), x, y, 3) - 1.0) < 5e-5, qPrintable(QString("Pixel (%1, %2): %3").arg(x).arg(y).arg(getValue(image, size.width(), x, y, 3))));
                sum += getValue(image, size.width(), x, y, 0);
            }
        }
        QVERIFY2(std::abs(sum / (size.width() * size.height()) - 0.5) < 0.05, qPrintable(QString::number(sum)));
    }
}

void RasterPatternTest::narrowStrips_data()
{
    QTest::addColumn<double>("strip");
    for (const double strip : { 1e-8, 1e-6, 1e-3, 0.01, 0.05, 0.1, 0.124 })
    {
        QTest::addRow("%g", strip) << strip;
    }
}

void RasterPatternTest::narrowStrips()
{
    QFETCH(double, strip);

    // The box is larger than the steps by the strip (in pixels, or in the steps of smaller cells), as when its numbers are rounded. The figure of the cell
    // fills it, so the area is filled by one color of one alpha (8.7.3.1) and nothing is visible between the cells.
    const std::vector<QTransform> matrices = { QTransform::fromTranslate(0.5, 0.5), QTransform::fromTranslate(0.3, 0.9), QTransform::fromScale(-1.7, 0.83), QTransform().translate(3.3, 0.4).rotate(31.0),
                                               QTransform(1.1, 0.3, 0.7, -0.9, 0.2, 0.6), QTransform::fromScale(0.11, 0.13), QTransform().rotate(20.0).scale(0.09, 0.08), QTransform::fromTranslate(1.0e6 + 0.3, -1.0e6 + 0.6) };
    for (const QTransform& matrix : matrices)
    {
        const double xStep = 10.0;
        const double yStep = 7.0;
        const double determinant = std::abs(matrix.determinant());
        const double xScale = determinant / std::hypot(matrix.m21(), matrix.m22());
        const double yScale = determinant / std::hypot(matrix.m11(), matrix.m12());
        const QSizeF size(xStep + strip * std::min(xStep, 1.0 / xScale), yStep + strip * std::min(yStep, 1.0 / yScale));
        for (const QRectF& box : { QRectF(QPointF(0, 0), size), QRectF(0, 0, size.width(), yStep), QRectF(0, 0, xStep, size.height()) })
        {
            for (const double alpha : { 1.0, 0.5 })
            {
                const RasterTestTree tree = createTree(QSize(48, 40), createTiling(box, xStep, yStep, { Node::fill(box.adjusted(-5, -5, 5, 5), blue(), Mode::Normal, alpha) }));
                checkAlpha(tree.createScene(), tree.createSettings(), { matrix }, alpha);
                if (QTest::currentTestFailed())
                {
                    return;
                }
            }
        }
    }

    // The numbers of a box far from the origin are rounded too
    const QRectF farBox(1.0e8 + 0.1, 0, 10.0 + strip, 10);
    const RasterTestTree tree = createTree(QSize(48, 40), createTiling(farBox, 10, 10, { Node::fill(farBox.adjusted(-5, -5, 5, 5), blue()) }, QPointF(-1.0e8 + 0.4, 0.5)));
    checkAlpha(tree.createScene(), tree.createSettings(), { QTransform::fromTranslate(-1.0e8 + 0.4, 0.5) }, 1.0);

    // The strip is only between the rows, whose step is larger than the cells are wide
    const QRectF highBox(0, 0, 7, 10.0 + strip);
    const RasterTestTree highTree = createTree(QSize(48, 40), createTiling(highBox, 7, 10, { Node::fill(highBox.adjusted(-5, -5, 5, 5), blue(), Mode::Normal, 0.5) }));
    checkAlpha(highTree.createScene(), highTree.createSettings(), { QTransform::fromTranslate(0.5, 0.5) }, 0.5);
}

void RasterPatternTest::limitOfStrips_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QSizeF>("size");
    QTest::addColumn<bool>("isJoined");

    // The steps are 10 and 10. The limit is 1/8 of a pixel between the sides of the cells, or 1/8 of a smaller cell.
    const QTransform half = QTransform::fromTranslate(0.5, 0.5);
    QTest::newRow("columns under the limit") << half << QSizeF(10.1249, 10) << true;
    QTest::newRow("columns over the limit") << half << QSizeF(10.1251, 10) << false;
    QTest::newRow("rows under the limit") << half << QSizeF(10, 10.1249) << true;
    QTest::newRow("rows over the limit") << half << QSizeF(10, 10.1251) << false;
    QTest::newRow("one of two over the limit") << half << QSizeF(10.1249, 10.1251) << false;
    QTest::newRow("scaled, columns under the limit") << QTransform(4, 0, 0, 1, 0.5, 0.5) << QSizeF(10.0312, 10) << true;
    QTest::newRow("scaled, columns over the limit") << QTransform(4, 0, 0, 1, 0.5, 0.5) << QSizeF(10.0313, 10) << false;
    QTest::newRow("scaled, rows under the limit") << QTransform(4, 0, 0, 1, 0.5, 0.5) << QSizeF(10, 10.1249) << true;
    // The columns have the sides in the direction [3, 1]: 1 / sqrt(10) of a pixel between them for each unit. The rows have horizontal sides.
    QTest::newRow("skewed, columns under the limit") << QTransform(1, 0, 3, 1, 0.5, 0.5) << QSizeF(10.395, 10) << true;
    QTest::newRow("skewed, columns over the limit") << QTransform(1, 0, 3, 1, 0.5, 0.5) << QSizeF(10.396, 10) << false;
    QTest::newRow("skewed, rows over the limit") << QTransform(1, 0, 3, 1, 0.5, 0.5) << QSizeF(10, 10.126) << false;
    // Cells of a half of a pixel
    QTest::newRow("small, columns under the limit") << QTransform(0.05, 0, 0, 1, 0.5, 0.5) << QSizeF(11.249, 10) << true;
    QTest::newRow("small, columns over the limit") << QTransform(0.05, 0, 0, 1, 0.5, 0.5) << QSizeF(11.251, 10) << false;
}

void RasterPatternTest::limitOfStrips()
{
    QFETCH(QTransform, matrix);
    QFETCH(QSizeF, size);
    QFETCH(bool, isJoined);

    // A wider strip is a common area: the cells are painted over each other, so their coverages at the side in a pixel are united and not added
    const QRectF box(QPointF(0, 0), size);
    const RasterTestTree tree = createTree(QSize(48, 40), createTiling(box, 10, 10, { Node::fill(box, blue()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    if (isJoined)
    {
        checkAlpha(scene, tree.createSettings(), { matrix }, 1.0);
        return;
    }
    scene.tilings.front().matrix = matrix;
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY(image.errors.isEmpty());
    double minimum = 1.0;
    for (int i = 0; i < 48 * 40; ++i)
    {
        minimum = std::min(minimum, getValue(image, 48, i % 48, i / 48, 3));
    }
    // 1 - 0.5 * (0.5 - 0.125) at a side in the middle of a pixel; more in a skewed pattern, whose sides are anywhere
    QVERIFY2(minimum < 0.86, qPrintable(QString::number(minimum)));
}

void RasterPatternTest::narrowGaps()
{
    // The opposite rounding: between the cells is a gap, which has only its area
    for (const double gap : { 1e-8, 1e-6, 1e-4, 1e-3, 1e-2 })
    {
        const QRectF box(0, 0, 10.0 - gap, 7.0 - gap);
        const RasterTestTree tree = createTree(QSize(48, 40), createTiling(box, 10, 7, { Node::fill(box.adjusted(-5, -5, 5, 5), blue()) }, QPointF(0.5, 0.25)));
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            const RasterTestTree::Image image = tree.draw(settings);
            const QString failure = tree.compare(image, 1e-5);
            QVERIFY2(failure.isEmpty(), qPrintable(failure));
            QVERIFY(std::abs(getValue(image, 48, 10, 3, 3) - (1.0 - gap)) < 1e-5);
            QVERIFY(std::abs(getValue(image, 48, 10, 7, 3) - (1.0 - gap) * (1.0 - gap)) < 1e-5);
        }
    }
}

void RasterPatternTest::stripsInPages_data()
{
    QTest::addColumn<double>("size");
    QTest::addColumn<QPointF>("step");
    QTest::addColumn<QTransform>("matrix");
    const QTransform half = QTransform::fromTranslate(0.5, 0.5);
    for (const double size : { 10.0, 10.000001, 10.001, 10.01, 10.1, 9.999999 })
    {
        QTest::addRow("%.6f", size) << size << QPointF(10, 10) << half;
        QTest::addRow("%.6f, negative steps", size) << size << QPointF(-10, -10) << half;
        QTest::addRow("%.6f, mirrored", size) << size << QPointF(10, -10) << QTransform(-1, 0, 0, 1, 0.5, 0.5);
    }
}

void RasterPatternTest::stripsInPages()
{
    QFETCH(double, size);
    QFETCH(QPointF, step);
    QFETCH(QTransform, matrix);

    // The whole page is painted by the pattern: by a path, by a white pattern in a luminosity mask, and by the pattern in the cell of another one
    for (int use = 0; use < 3; ++use)
    {
        RasterTestPage page;
        const QRectF box(0, 0, size, size);
        const QByteArray content = (use == 1 ? "1 g" : "0 0 1 rg") + QByteArray(" -5 -5 30 30 re f");
        const QByteArray pattern = page.addTilingPattern(content, box, step.x(), step.y(), matrix);
        const QByteArray painted = "/Pattern cs " + pattern + " scn 0 0 200 200 re f";
        if (use == 0)
        {
            page.add(painted);
        }
        else if (use == 1)
        {
            page.add(page.addMaskState(page.createSoftMask("Luminosity", page.addGroup(painted, true, false, "/DeviceGray"))) + " gs 0 0 1 rg 0 0 200 200 re f");
        }
        else
        {
            page.add("/Pattern cs " + page.addTilingPattern(painted, QRectF(0, 0, 50.001, 50.001), 50, 50) + " scn 0 0 200 200 re f");
        }
        checkPage(page, { 0.0, 0.0, 1.0, 1.0 });
        QVERIFY2(!QTest::currentTestFailed(), qPrintable(QString::number(use)));
    }
}

void RasterPatternTest::checkPage(RasterTestPage& page, const std::vector<double>& expected, const RasterTestDrawOptions& options)
{
    const pdf::PDFDocument document = page.build();
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        const RasterTestImage image = RasterTestTileDrawer(RasterTestImage::Kind::PageGroup, shortcuts).draw(document, 0, options);
        QVERIFY2(image.errors.isEmpty(), qPrintable(image.errors.join('\n')));
        QCOMPARE(image.values.size(), size_t(200 * 200) * expected.size());
        for (size_t i = 0; i < image.values.size(); ++i)
        {
            const size_t pixel = i / expected.size();
            const size_t channel = i % expected.size();
            const double value = double(image.values[i]);
            QVERIFY2(expected[channel] < 0.0 || std::abs(value - expected[channel]) < 3e-5, qPrintable(QString("Pixel (%1, %2), channel %3: %4, expected %5").arg(pixel % 200).arg(pixel / 200).arg(channel).arg(value).arg(expected[channel])));
        }
    }
}

void RasterPatternTest::stripsInKnockoutGroup_data()
{
    QTest::addColumn<QSizeF>("size");
    QTest::newRow("narrow strips of the columns, rows overlap") << QSizeF(10.12, 14.3);
    QTest::newRow("narrow strips of the rows, columns overlap") << QSizeF(14.3, 10.12);
    QTest::newRow("narrow strips") << QSizeF(10.12, 10.07);
}

void RasterPatternTest::stripsInKnockoutGroup()
{
    QFETCH(QSizeF, size);

    // Red, over it a knockout group with a green object and with an object painted by a blue pattern with /ca 0.5. The shape of the pattern is 1 everywhere, so it
    // knocks out the green (11.4.6, 11.6.7): 0.5 of the red and 0.5 of the blue.
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("0 0 1 rg -5 -5 30 30 re f", QRectF(QPointF(0, 0), size), 10, 10, QTransform::fromTranslate(0.5, 0.4));
    const QByteArray half = page.addState("/ca 0.5");
    page.add("1 0 0 rg 0 0 200 200 re f " + page.addGroup("0 1 0 rg 0 0 200 200 re f /Pattern cs " + pattern + " scn " + half + " gs 0 0 200 200 re f", false, true) + " Do");
    checkPage(page, { 0.5, 0.0, 0.5, 1.0 });

    // The same with the opacity in the cell. Where the cells really overlap, there is more of the blue, but no green either: the shape of a row of
    // cells must not be over 1, when the next row is painted over it.
    const bool isOverlap = size.width() > 11.0 || size.height() > 11.0;
    RasterTestPage cellPage;
    const QByteArray cellPattern = cellPage.addTilingPattern(cellPage.addState("/ca 0.5") + " gs 0 0 1 rg -5 -5 30 30 re f", QRectF(QPointF(0, 0), size), 10, 10, QTransform::fromTranslate(0.5, 0.4));
    cellPage.add("1 0 0 rg 0 0 200 200 re f " + cellPage.addGroup("0 1 0 rg 0 0 200 200 re f /Pattern cs " + cellPattern + " scn 0 0 200 200 re f", false, true) + " Do");
    checkPage(cellPage, isOverlap ? std::vector<double>{ -1.0, 0.0, -1.0, 1.0 } : std::vector<double>{ 0.5, 0.0, 0.5, 1.0 });
}

void RasterPatternTest::inksInStrips_data()
{
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<QByteArray>("color");
    QTest::addColumn<std::vector<double>>("expected");

    // Cyan, magenta, yellow, black, the spot ink and the alpha. The page has 0.3 0 0.1 0 and the tint 0.2 of the spot ink under the pattern.
    const QByteArray overprint = "/op true /OP true /OPM 1";
    QTest::newRow("spot ink") << QByteArray("/op false") << QByteArray("spot") << std::vector<double>{ 0.0, 0.0, 0.0, 0.0, 0.6, 1.0 };
    QTest::newRow("spot ink, overprint") << overprint << QByteArray("spot") << std::vector<double>{ 0.3, 0.0, 0.1, 0.0, 0.6, 1.0 };
    QTest::newRow("magenta") << QByteArray("/op false") << QByteArray("0 0.5 0 0 k") << std::vector<double>{ 0.0, 0.5, 0.0, 0.0, 0.0, 1.0 };
    QTest::newRow("magenta, overprint") << overprint << QByteArray("0 0.5 0 0 k") << std::vector<double>{ 0.3, 0.5, 0.1, 0.0, 0.2, 1.0 };
}

void RasterPatternTest::inksInStrips()
{
    QFETCH(QByteArray, state);
    QFETCH(QByteArray, color);
    QFETCH(std::vector<double>, expected);

    // The object in the cell sees the page (11.6.7): with the overprint it keeps the inks that its color does not specify (11.7.4.3), also in the strips
    for (const QSizeF& size : { QSizeF(10.05, 10.12), QSizeF(10.12, 14.3), QSizeF(14.3, 10.05) })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceCMYK");
        const QByteArray space = page.addColorSpace(RasterTestPage::createSeparation("Spot", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 1, 1, 0 }));
        const QByteArray pattern = page.addTilingPattern(page.addState(state) + " gs " + (color == "spot" ? space + " cs 0.6 scn" : color) + " -5 -5 30 30 re f", QRectF(QPointF(0, 0), size), 10, 10, QTransform::fromTranslate(0.5, 0.4));
        page.add("0.3 0 0.1 0 k 0 0 200 200 re f q " + page.addState("/op true /OP true") + " gs " + space + " cs 0.2 scn 0 0 200 200 re f Q /Pattern cs " + pattern + " scn 0 0 200 200 re f");
        RasterTestDrawOptions options;
        options.spotInks = { "Spot" };
        options.pageSpace = RasterColorSpace::cmyk();
        checkPage(page, expected, options);
        QVERIFY2(!QTest::currentTestFailed(), qPrintable(QString("%1 x %2").arg(size.width()).arg(size.height())));
    }
}

void RasterPatternTest::contentsOfTouchingCells_data()
{
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<double>("alpha");

    // Everything fills the box, which can be larger than the step of 10 by the rounding of its numbers
    for (const double size : { 10.0, 10.01 })
    {
        const char* const suffix = size > 10.0 ? ", narrow strip" : "";
        const QRectF box(0, 0, size, size);
        const Node object = Node::fill(box, red());
        const auto createMask = [&box](bool isLuminosity, double value)
        {
            RasterTestTreeMask mask;
            mask.isLuminosity = isLuminosity;
            mask.group = Node::group(true, false, { Node::fill(box, RasterSourceColor::gray(isLuminosity ? value : 0.0), Mode::Normal, isLuminosity ? 1.0 : value) }).withSpace(Model::Gray);
            return mask;
        };
        QTest::addRow("luminosity mask%s", suffix) << box << object.withMask(createMask(true, 1.0)) << 1.0;
        QTest::addRow("luminosity mask with a value%s", suffix) << box << object.withMask(createMask(true, 0.6)) << 0.6;
        QTest::addRow("alpha mask%s", suffix) << box << object.withMask(createMask(false, 1.0)) << 1.0;
        QTest::addRow("alpha mask with a value%s", suffix) << box << object.withMask(createMask(false, 0.3)) << 0.3;
        QTest::addRow("group with a mask%s", suffix) << box << Node::group(true, false, { object, object.withMode(Mode::Multiply) }).withMask(createMask(true, 1.0)) << 1.0;
        QTest::addRow("object with a mask in a group%s", suffix) << box << Node::group(false, true, { object.withMask(createMask(true, 1.0)) }).withAlpha(0.5) << 0.5;
        QTest::addRow("group%s", suffix) << box << Node::group(true, false, { object, object.withMode(Mode::Multiply) }).withAlpha(0.5) << 0.5;
        QTest::addRow("two layers%s", suffix) << box << Node::group(false, false, { object.withAlpha(0.5), object.withAlpha(0.5) }) << 0.75;
        QTest::addRow("group over the box%s", suffix) << box << Node::group(true, false, { Node::fill(box.adjusted(-3, 0, 0, 2), red()), object.withMode(Mode::Multiply) }).withAlpha(0.5) << 0.5;
        QTest::addRow("group with a clip at the box%s", suffix) << box << Node::group(true, false, { Node::fill(box.adjusted(-3, 0, 0, 2), red()), object.withMode(Mode::Multiply) }).withAlpha(0.5).withClip(box) << 0.5;
        QTest::addRow("glyph%s", suffix) << box << Node::text({ box }, red()) << 1.0;
        QTest::addRow("glyphs over each other%s", suffix) << box << Node::text({ box, box }, red()).withAlpha(0.5) << 0.5;
        QTest::addRow("glyphs composited one after another%s", suffix) << box << Node::text({ box, box }, red(), false).withAlpha(0.5) << 0.75;
        QTest::addRow("glyphs with a clip at the box%s", suffix) << box << Node::text({ box, box.adjusted(-1, -1, 1, 1) }, red()).withAlpha(0.5).withClip(box) << 0.5;
        QTest::addRow("glyphs in a group%s", suffix) << box << Node::group(true, true, { Node::text({ box, box }, red()) }).withAlpha(0.5) << 0.5;
        QTest::addRow("B%s", suffix) << box << Node::fillStroke(box, 2.0, red(), blue()).withAlpha(0.5) << 0.5;
    }
}

void RasterPatternTest::contentsOfTouchingCells()
{
    QFETCH(QRectF, box);
    QFETCH(RasterTestTreeNode, node);
    QFETCH(double, alpha);

    // The cells touch each other inside of the pixels: whatever fills them, the picture has the same alpha everywhere. With all shortcuts and with none.
    const QSize size(64, 40);
    const RasterTestTree tree = createTree(size, createTiling(box, 10, 10, { node }));
    pdf::PDFRasterScene scene = tree.createScene();
    for (const QTransform& matrix : { QTransform::fromTranslate(0.5, 0.5), QTransform::fromTranslate(0.3, 0.9), QTransform::fromScale(0.37, 0.53), QTransform().rotate(31.0), QTransform::fromScale(7.3, 5.9) })
    {
        scene.tilings.front().matrix = matrix;
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            const RasterTestTree::Image image = drawScene(scene, settings);
            QVERIFY(image.errors.isEmpty());
            for (int i = 0; i < size.width() * size.height(); ++i)
            {
                const int x = i % size.width();
                const int y = i / size.width();
                QVERIFY2(std::abs(getValue(image, size.width(), x, y, 3) - alpha) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3").arg(x).arg(y).arg(getValue(image, size.width(), x, y, 3))));
            }
        }
    }
}

void RasterPatternTest::strokeOverFill_data()
{
    QTest::addColumn<bool>("isText");
    QTest::addColumn<bool>("isIsolatedKnockout");
    QTest::newRow("B") << false << false;
    QTest::newRow("B in an isolated knockout group") << false << true;
    QTest::newRow("text") << true << false;
    QTest::newRow("text in an isolated knockout group") << true << true;
}

void RasterPatternTest::strokeOverFill()
{
    QFETCH(bool, isText);
    QFETCH(bool, isIsolatedKnockout);

    // With op and OP and equal alphas, the stroke of B is painted over its fill (11.7.4.4), so the objects in the cell of its pattern see the fill:
    // 0.5 0 0 0 k under 0 0.5 0 0 k with Darken (the larger ink) is 0.5 0.5 0 0. The outer half of the stroke has nothing under it.
    RasterTestTree tree;
    tree.size = QSize(40, 24);
    tree.pageSpace = Model::CMYK;
    const Tiling tiling = createTiling(QRectF(0, 0, 8, 8), 8, 8, { Node::fill(QRectF(0, 0, 8, 8), RasterSourceColor::cmyk(0, 0.5, 0, 0), Mode::Darken) });
    Node object = Node::fillStroke(QRectF(6, 6, 28, 12), 4.0, RasterSourceColor::cmyk(0.5, 0, 0, 0), RasterSourceColor::cmyk(0, 0, 0, 1));
    object.type = isText ? Node::Type::TextFillStroke : object.type;
    // The tree has no pattern for the stroke, so the paints of the recorded object are changed
    Node patternObject = object.withTiling(tiling);
    patternObject.isFillOverprint = true;
    patternObject.isStrokeOverprint = true;
    tree.children = { patternObject };
    if (isIsolatedKnockout)
    {
        tree.children = { Node::group(true, true, { Node::fill(QRectF(0, 0, 40, 24), RasterSourceColor::cmyk(0, 0, 0.7, 0)), patternObject }) };
    }
    pdf::PDFRasterScene scene = tree.createScene();
    const pdf::PDFRasterScene plainScene = [&]() { RasterTestTree plainTree = tree; plainTree.children = { object }; return plainTree.createScene(); }();
    const auto it = std::find_if(scene.items.begin(), scene.items.end(), [](const pdf::PDFRasterItem& item) { return item.fill.type == pdf::PDFRasterPaint::Type::Tiling; });
    QVERIFY(it != scene.items.end());
    it->strokePaint = it->fill;
    it->fill = plainScene.items.front().fill;
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = tree.createSettings();
        settings.shortcuts = shortcuts;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QVERIFY(image.errors.isEmpty());
        const auto isColor = [&image](int x, int y, double cyan, double magenta) { return std::abs(getValue(image, 40, x, y, 0) - cyan) < 1e-6 && std::abs(getValue(image, 40, x, y, 1) - magenta) < 1e-6 && getValue(image, 40, x, y, 4) == 1.0; };
        // The outer half, the inner half, inside
        QVERIFY(isColor(4, 12, 0.0, 0.5));
        QVERIFY(isColor(7, 12, 0.5, 0.5));
        QVERIFY(isColor(20, 7, 0.5, 0.5));
        QVERIFY(isColor(20, 12, 0.5, 0.0));
    }

    // Without the overprint the stroke knocks out the fill
    it->state.overprint.overprintStroking = false;
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY(std::abs(getValue(image, 40, 7, 12, 0)) < 1e-6);
}

void RasterPatternTest::overlappingCells()
{
    // Cells of 8 x 4 pixels, the next one begins after 4: its left half (red) covers the right half (blue) of the one before, so everything is red.
    // The rows are painted in the order of their numbers too: of the upper and the lower half only the upper one is visible.
    for (const double part : { 0.0, 0.25 })
    {
        const RasterTestTree columns = createTree(QSize(40, 12), createTiling(QRectF(0, 0, 8, 4), 4, 4, { Node::fill(QRectF(0, 0, 4, 4), red()), Node::fill(QRectF(4, 0, 4, 4), blue()) }, QPointF(part, 0)));
        const RasterTestTree::Image image = columns.draw(columns.createSettings());
        const RasterTestTree rows = createTree(QSize(40, 12), createTiling(QRectF(0, 0, 4, 8), 4, 4, { Node::fill(QRectF(0, 0, 4, 4), red()), Node::fill(QRectF(0, 4, 4, 4), blue()) }, QPointF(0, part)));
        const RasterTestTree::Image rowImage = rows.draw(rows.createSettings());
        for (const RasterTestTree::Image* tested : { &image, &rowImage })
        {
            // In the middle of a cell
            QVERIFY(std::abs(getValue(*tested, 40, 14, 6, 0) - 0.9) < 1e-6);
            QVERIFY(std::abs(getValue(*tested, 40, 14, 6, 3) - 1.0) < 1e-6);
        }
    }

    // The last cell at the right side has only its cyan object in the picture. What the cell before it has painted by another ink must not stay under it.
    // The rows overlap too, so each cell is painted alone.
    const RasterTestTree inks = createTree(QSize(39, 8), createTiling(QRectF(0, 0, 20, 5), 10, 4, { Node::fill(QRectF(0, 0, 8, 4), RasterSourceColor::cmyk(1.0, 0.0, 0.0, 0.0)), Node::fill(QRectF(12, 0, 8, 4), RasterSourceColor::cmyk(0.0, 0.0, 1.0, 0.0)) }));
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = inks.createSettings();
        settings.shortcuts = shortcuts;
        const QString failure = inks.check(settings, 1e-6);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // They are one group: an alpha of the object is applied once. Overlapping objects of the alpha 0.5 give 0.75, the object with 0.4 then 0.3.
    RasterTestTree tree = createTree(QSize(40, 12), createTiling(QRectF(0, 0, 8, 4), 4, 4, { Node::fill(QRectF(0, 0, 8, 4), red(), Mode::Normal, 0.5) }));
    tree.children.front().fillAlpha = 0.4;
    QVERIFY(std::abs(getValue(tree.draw(tree.createSettings()), 40, 14, 6, 3) - 0.3) < 1e-6);
}

void RasterPatternTest::checkAlpha(pdf::PDFRasterScene scene, const Settings& originalSettings, const std::vector<QTransform>& matrices, double alpha)
{
    for (const QTransform& matrix : matrices)
    {
        scene.tilings.front().matrix = matrix;
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = originalSettings;
            settings.shortcuts = shortcuts;
            const RasterTestTree::Image image = drawScene(scene, settings);
            QVERIFY(image.errors.isEmpty());
            const int width = settings.size.width();
            for (int i = 0; i < width * settings.size.height(); ++i)
            {
                const double value = getValue(image, width, i % width, i / width, image.channelCount - 1);
                QVERIFY2(std::abs(value - alpha) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3, matrix %4 %5 %6 %7 %8 %9").arg(i % width).arg(i / width).arg(value).arg(matrix.m11()).arg(matrix.m12()).arg(matrix.m21()).arg(matrix.m22()).arg(matrix.dx()).arg(matrix.dy())));
            }
        }
    }
}

void RasterPatternTest::imagesInTouchingCells_data()
{
    QTest::addColumn<std::vector<RasterTestTreeNode>>("nodes");

    const QRectF box(0, 0, 10, 10);
    const auto createImage = [](const QRectF& rect) { return Node::fill(rect, red()).asImage(); };
    const Node image = createImage(box);
    QTest::newRow("one") << std::vector<Node>{ image };
    QTest::newRow("larger than the cell") << std::vector<Node>{ createImage(box.adjusted(-3, 0, 5, 1)) };
    QTest::newRow("smaller by the rounding of numbers") << std::vector<Node>{ createImage(box.adjusted(0.001, 0, 0, -0.001)) };
    QTest::newRow("clip at the box") << std::vector<Node>{ createImage(box.adjusted(-3, -3, 3, 3)).withClip(box) };
    QTest::newRow("two beside each other") << std::vector<Node>{ createImage(QRectF(0, 0, 4.7, 10)), createImage(QRectF(4.7, 0, 5.3, 10)) };
    QTest::newRow("two above each other") << std::vector<Node>{ createImage(QRectF(0, 0, 10, 3.3)), createImage(QRectF(0, 3.3, 10, 6.7)) };
    QTest::newRow("divided near the side") << std::vector<Node>{ createImage(QRectF(0, 0, 9.8, 10)), createImage(QRectF(9.8, 0, 0.2, 10)) };
    QTest::newRow("two with another alpha shape") << std::vector<Node>{ createImage(QRectF(0, 0, 6.1, 10)), createImage(QRectF(6.1, 0, 3.9, 10)).withAlpha(1.0, true) };
    std::vector<Node> strips;
    for (int i = 0; i < 40; ++i)
    {
        strips.push_back(createImage(QRectF(0, 0.25 * i, 10, 0.25)));
    }
    QTest::newRow("strips") << strips;
    RasterTestTreeMask mask;
    mask.group = Node::group(true, false, { Node::fill(box, RasterSourceColor::gray(1.0)).asImage() }).withSpace(Model::Gray);
    QTest::newRow("in a soft mask") << std::vector<Node>{ Node::fill(box, red()).withMask(mask) };
    QTest::newRow("in a group") << std::vector<Node>{ Node::group(true, true, { image, image.withMode(Mode::Multiply) }) };
}

void RasterPatternTest::imagesInTouchingCells()
{
    QFETCH(std::vector<RasterTestTreeNode>, nodes);

    // The sides of an image are rounded to whole pixels, but not at the box: there the rest of the pixel belongs to the next cell. Images dividing the
    // cell have no line between them either. The same for a box larger than the images and the steps by the rounding of its numbers.
    const QSize size(64, 40);
    for (const double boxSize : { 10.0, 10.001, 10.01 })
    {
        const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, boxSize, boxSize), 10, 10, nodes));
        checkAlpha(tree.createScene(), tree.createSettings(), { QTransform::fromTranslate(0.5, 0.5), QTransform::fromTranslate(0.3, 0.9), QTransform::fromScale(1.03, 1.03), QTransform::fromScale(0.33, 0.33), QTransform(0.0, 0.37, -0.53, 0.0, 0.2, 0.0),
                                                                QTransform::fromScale(0.07, 0.09), QTransform::fromScale(7.3, -5.9) }, 1.0);
        QVERIFY2(!QTest::currentTestFailed(), qPrintable(QString::number(boxSize)));
    }
}

pdf::PDFDecodedImagePointer RasterPatternTest::createImage(int width, int height, const QByteArray& samples, bool isInterpolated)
{
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Width"), pdf::PDFObject::createInteger(width));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Height"), pdf::PDFObject::createInteger(height));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("BitsPerComponent"), pdf::PDFObject::createInteger(8));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Interpolate"), pdf::PDFObject::createBool(isInterpolated));
    const bool isGray = samples.size() == qsizetype(width) * height;
    const pdf::PDFStream stream(std::move(dictionary), QByteArray(samples));
    const pdf::PDFDocument document;
    pdf::PDFRenderErrorReporterDummy reporter;
    return std::make_shared<const pdf::PDFDecodedImage>(pdf::PDFImage::createImage(&document, &stream, RasterTestTree::createSpace(isGray ? Model::Gray : Model::RGB), false, pdf::RenderingIntent::Perceptual, &reporter));
}

void RasterPatternTest::movedImages_data()
{
    QTest::addColumn<QList<QRectF>>("rects");
    QTest::addColumn<QSize>("samples");
    QTest::addColumn<bool>("isInterpolated");
    QTest::addColumn<bool>("isClipped");

    const QRectF whole(0, 0, 13, 11);
    const QRectF inner(2.3, 1.4, 8.1, 7.7);
    QList<QRectF> rowStrips;
    QList<QRectF> columnStrips;
    for (int i = 0; i < 22; ++i)
    {
        rowStrips << QRectF(0, 0.5 * i, 13, 0.5);
        columnStrips << QRectF(1 + 0.4 * i, 1, 0.4, 9);
    }
    QTest::newRow("enlarged") << QList<QRectF>{ inner } << QSize(3, 2) << false << false;
    QTest::newRow("enlarged and interpolated") << QList<QRectF>{ inner } << QSize(3, 4) << true << false;
    QTest::newRow("reduced") << QList<QRectF>{ inner } << QSize(41, 37) << false << false;
    QTest::newRow("over the whole cell") << QList<QRectF>{ whole } << QSize(5, 40) << false << false;
    QTest::newRow("with a clip") << QList<QRectF>{ whole } << QSize(5, 4) << false << true;
    QTest::newRow("two halves") << QList<QRectF>{ QRectF(0, 0, 6.4, 11), QRectF(6.4, 0, 6.6, 11) } << QSize(2, 2) << false << false;
    QTest::newRow("thin") << QList<QRectF>{ QRectF(3, 1, 0.6, 9) } << QSize(2, 7) << false << false;
    // It has the middle of a pixel only at some places, but it is joined with the others at all of them
    QTest::newRow("narrow between two others") << QList<QRectF>{ QRectF(0, 0, 6, 11), QRectF(6, 0, 0.8, 11), QRectF(6.8, 0, 6.2, 11) } << QSize(2, 3) << false << false;
    QTest::newRow("strips in rows") << rowStrips << QSize(6, 2) << false << false;
    QTest::newRow("strips in columns") << columnStrips << QSize(1, 5) << false << false;
}

void RasterPatternTest::movedImages()
{
    QFETCH(QList<QRectF>, rects);
    QFETCH(QSize, samples);
    QFETCH(bool, isInterpolated);
    QFETCH(bool, isClipped);

    // A cell with images is prepared once and drawn moved. With an invisible object that cannot be moved it is prepared for each place, and the picture is
    // the same: the sides of the images are rounded and their samples are chosen at the place of the drawing.
    std::vector<Node> nodes;
    for (const QRectF& rect : rects)
    {
        Node node = Node::fill(rect, red()).asImage().withAlpha(0.8);
        nodes.push_back(isClipped ? node.withClip(QRectF(1.3, 2.2, 9.6, 6.1)) : node);
    }
    nodes.push_back(Node::fill(QRectF(1, 1, 2, 2), red()).withAlpha(0.0));
    const QSize size(70, 45);
    for (const QSizeF& steps : { QSizeF(13.0, 11.0), QSizeF(13.5, 11.25), QSizeF(14.137, 11.713) })
    {
        const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 13, 11), steps.width(), steps.height(), nodes));
        pdf::PDFRasterScene scene = tree.createScene();
        const int cell = scene.tilings.front().cell;
        std::mt19937 generator(7);
        for (int i = 0; i < int(rects.size()); ++i)
        {
            QByteArray data;
            for (int j = 0; j < 3 * samples.width() * samples.height(); ++j)
            {
                data.push_back(char(generator() % 256));
            }
            setImage(scene, getItem(scene, cell, i), createImage(samples.width(), samples.height(), data, isInterpolated));
        }
        setSource(getItem(scene, cell, int(rects.size())));
        for (const QTransform& matrix : { QTransform::fromTranslate(0.3, 0.7), QTransform::fromScale(0.37, 0.43), QTransform(-1.1, 0.0, 0.0, 0.9, 0.25, 0.5), QTransform(0.0, 1.2, -0.8, 0.0, 0.1, 0.2), QTransform().rotate(31.0) })
        {
            scene.tilings.front().matrix = matrix;
            std::vector<RasterTestTree::Image> images;
            for (const bool isMovable : { false, true, true })
            {
                RasterPatternTestFactory factory;
                factory.isMovable = isMovable;
                Settings settings = tree.createSettings();
                settings.sourceFactory = &factory;
                settings.shortcuts.setFlag(Settings::RepeatCells, images.size() == 1);
                images.push_back(drawScene(scene, settings));

                // The same bits for other tiles, also where a side of a tile divides a cell
                settings.tileSize = 64;
                QVERIFY(isSame(drawScene(scene, settings).values, images.back().values));
                QVERIFY(std::any_of(factory.tilingSources.cbegin(), factory.tilingSources.cend(), [isMovable](const auto& source) { return source && source->getMemorySize(64) > 0 && source->isMovable() == isMovable; }));
            }
            for (size_t i = 1; i < images.size(); ++i)
            {
                const QString failure = compareImages(images[i], images.front(), size.width(), 2e-5);
                QVERIFY2(failure.isEmpty(), qPrintable(QString("Steps %1 %2, m11 %3, picture %4: %5").arg(steps.width()).arg(steps.height()).arg(matrix.m11()).arg(i).arg(failure)));
            }
        }
    }
}

void RasterPatternTest::manyImages()
{
    // Over a hundred thousand cells of 2.3 pixels. Each has two images without a line between them.
    const QSize size(900, 800);
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 10, 10), 10, 10, { Node::fill(QRectF(0, 0, 6, 10), red()).asImage(), Node::fill(QRectF(6, 0, 4, 10), red()).asImage() }));
    pdf::PDFRasterScene scene = tree.createScene();
    scene.tilings.front().matrix = QTransform(0.231, 0.0, 0.0, 0.227, 0.1, 0.2);
    const int cell = scene.tilings.front().cell;
    setImage(scene, getItem(scene, cell, 0), createImage(1, 1, QByteArray::fromHex("33")));
    setImage(scene, getItem(scene, cell, 1), createImage(1, 1, QByteArray::fromHex("CC")));
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY2(image.errors.isEmpty(), qPrintable(image.errors.isEmpty() ? QString() : image.errors.front().message));
    double sum = 0.0;
    for (int i = 0; i < size.width() * size.height(); ++i)
    {
        QVERIFY2(std::abs(getValue(image, size.width(), i % size.width(), i / size.width(), 3) - 1.0) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3").arg(i % size.width()).arg(i / size.width()).arg(getValue(image, size.width(), i % size.width(), i / size.width(), 3))));
        sum += getValue(image, size.width(), i % size.width(), i / size.width(), 0);
    }
    // The mean of the colors by the areas: 0.6 of 0.2 and 0.4 of 0.8. The rounding of the sides is right in the mean over all places.
    QVERIFY2(std::abs(sum / (double(size.width()) * size.height()) - 0.44) < 0.002, qPrintable(QString::number(sum / (double(size.width()) * size.height()))));
}

void RasterPatternTest::imagesInNestedCells()
{
    // Cells of 10 units with a pattern of cells of 3.3 units with two images. Both patterns fill everything, so nothing is visible between the cells.
    const QSize size(200, 200);
    const Tiling inner = createTiling(QRectF(0, 0, 3.3, 3.3), 3.3, 3.3, { Node::fill(QRectF(0, 0, 1.8, 3.3), red()).asImage(), Node::fill(QRectF(1.8, 0, 1.5, 3.3), blue()).asImage() });
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 10, 10), 10, 10, { Node::fill(QRectF(0, 0, 10, 10), red()).withTiling(inner) }));
    checkAlpha(tree.createScene(), tree.createSettings(), { QTransform(), QTransform::fromTranslate(0.3, 0.4), QTransform::fromScale(0.73, 0.61) }, 1.0);
}

void RasterPatternTest::thinStripsInCells()
{
    // Black and white strips of a half of a pixel: each pixel is their mean, wherever the cell is. One by one they would make stripes.
    for (const bool isRow : { true, false })
    {
        std::vector<Node> nodes;
        for (int i = 0; i < 20; ++i)
        {
            nodes.push_back(Node::fill(isRow ? QRectF(0, 0.5 * i, 10, 0.5) : QRectF(0.5 * i, 0, 0.5, 10), red()).asImage());
        }
        const RasterTestTree tree = createTree(QSize(40, 30), createTiling(QRectF(0, 0, 10, 10), 10, 10, nodes));
        pdf::PDFRasterScene scene = tree.createScene();
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            setImage(scene, getItem(scene, scene.tilings.front().cell, int(i)), createImage(1, 1, QByteArray::fromHex(i % 2 == 0 ? "00" : "FF")));
        }
        for (const double origin : { 0.0, 0.25, 0.5 })
        {
            scene.tilings.front().matrix = QTransform::fromTranslate(origin, origin);
            const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
            QVERIFY(image.errors.isEmpty());
            for (int i = 0; i < 40 * 30; ++i)
            {
                const int x = i % 40;
                const int y = i / 40;

                // A pixel at the side of a cell has only a part of its strips
                if (const int place = (isRow ? y : x) % 10; origin == 0.0 || (place > 0 && place < 9))
                {
                    QVERIFY2(std::abs(getValue(image, 40, x, y, 3) - 1.0) < 3e-5, qPrintable(QString("Pixel (%1, %2): alpha %3").arg(x).arg(y).arg(getValue(image, 40, x, y, 3))));
                    QVERIFY2(std::abs(getValue(image, 40, x, y, 0) - 0.5) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3").arg(x).arg(y).arg(getValue(image, 40, x, y, 0))));
                }
            }
        }
    }
}

void RasterPatternTest::stripsOverBox()
{
    // Gray images of the height 0.25 are joined to one. The two above the box are black: they are in the same pixels as the first ones in the box, but
    // nothing of their color is in the cell. The others have the gray 0.8, so it is the color of all the pixels.
    const QRectF box(0, 0, 10, 10);
    std::vector<Node> nodes;
    for (int i = -2; i < 42; ++i)
    {
        nodes.push_back(Node::fill(QRectF(0, 0.25 * i, 10, 0.25), red()).asImage());
    }
    const RasterTestTree tree = createTree(QSize(40, 30), createTiling(box, 10, 10, nodes));
    pdf::PDFRasterScene scene = tree.createScene();
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        pdf::PDFRasterItem& item = getItem(scene, scene.tilings.front().cell, int(i));
        setImage(scene, item, createImage(1, 1, QByteArray::fromHex(i < 2 || i >= 42 ? "00" : "CC")));
    }
    for (const QPointF& origin : { QPointF(0.5, 0.5), QPointF(0.0, 0.3), QPointF(0.7, 0.0) })
    {
        scene.tilings.front().matrix = QTransform::fromTranslate(origin.x(), origin.y());
        const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
        QVERIFY(image.errors.isEmpty());
        for (int i = 0; i < 40 * 30; ++i)
        {
            QVERIFY2(std::abs(getValue(image, 40, i % 40, i / 40, 3) - 1.0) < 3e-5, qPrintable(QString("Pixel (%1, %2): alpha %3").arg(i % 40).arg(i / 40).arg(getValue(image, 40, i % 40, i / 40, 3))));
            QVERIFY2(std::abs(getValue(image, 40, i % 40, i / 40, 0) - 0.8) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3").arg(i % 40).arg(i / 40).arg(getValue(image, 40, i % 40, i / 40, 0))));
        }
    }
}

void RasterPatternTest::textClipInTouchingCells()
{
    // The clip by glyphs that cover the whole cell: as large as it, three times larger, and two halves. A glyph beside the box is in the same pixels, but
    // nothing of it is in the cell.
    const QRectF box(0, 0, 10, 10);
    const std::vector<QRectF> besideBox = { QRectF(10, 0, 10, 10) };
    const std::vector<std::vector<QRectF>> texts = { { box }, { box.adjusted(-10, -10, 10, 10) }, { QRectF(0, 0, 5, 10), QRectF(5, 0, 5, 10) }, { box, box }, besideBox };
    for (const std::vector<QRectF>& text : texts)
    {
        const RasterTestTree tree = createTree(QSize(64, 40), createTiling(box, 10, 10, { Node::fill(box.adjusted(-20, -20, 20, 20), red()).withClip(box) }));
        pdf::PDFRasterScene scene = tree.createScene();
        pdf::PDFRasterClipNode& clip = scene.clips.back();
        clip.type = pdf::PDFRasterClipNode::Type::Text;
        clip.path.reset();
        for (const QRectF& glyph : text)
        {
            clip.glyphs.push_back(pdf::PDFRasterGlyph{ RasterTestTree::createGeometry({ glyph }), QTransform() });
        }
        // Halves of a glyph have their common side at whole pixels, else their coverages are united (PDFRasterClips)
        const std::vector<QTransform> halves = { QTransform::fromTranslate(0.0, 0.5), QTransform::fromScale(0.2, 0.33) };
        const std::vector<QTransform> matrices = { QTransform::fromTranslate(0.5, 0.5), QTransform::fromScale(0.07, 0.07), QTransform::fromScale(0.33, 1.03), QTransform().rotate(31.0) };
        checkAlpha(scene, tree.createSettings(), text.size() == 2 && text.front() != text.back() ? halves : matrices, text == besideBox ? 0.0 : 1.0);
        if (QTest::currentTestFailed())
        {
            return;
        }
    }
}

void RasterPatternTest::complexClipsInTouchingCells()
{
    // Two clips with so many edges together are not intersected (PDFRasterClips::MAXIMUM_INTERSECTED_EDGES), their coverages are multiplied. Both are larger
    // than the cell and cut nothing.
    const QRectF box(0, 0, 10, 10);
    const RasterTestTree tree = createTree(QSize(40, 30), createTiling(box, 10, 10, { Node::fill(box, red()).withClip(box) }));
    pdf::PDFRasterScene scene = tree.createScene();
    const auto createCircle = [](double radius)
    {
        constexpr int COUNT = 20000;
        const auto geometry = std::make_shared<pdf::PDFRasterGeometry>();
        for (int i = 0; i < COUNT; ++i)
        {
            const double angle = 2.0 * std::numbers::pi * i / COUNT;
            geometry->elements.push_back(i == 0 ? pdf::PDFRasterGeometry::Element::Move : pdf::PDFRasterGeometry::Element::Line);
            geometry->points.push_back(QPointF(5.0 + radius * std::cos(angle), 5.0 + radius * std::sin(angle)));
        }
        geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Close);
        geometry->bounds = QRectF(5.0 - radius, 5.0 - radius, 2.0 * radius, 2.0 * radius);
        geometry->fillRule = Qt::OddEvenFill;
        return geometry;
    };
    scene.clips.back().path = createCircle(9.0);
    pdf::PDFRasterClipNode inner = scene.clips.back();
    inner.parent = int(scene.clips.size()) - 1;
    inner.path = createCircle(8.0);
    scene.clips.push_back(inner);
    getItem(scene, scene.tilings.front().cell, 0).state.clip = int(scene.clips.size()) - 1;
    checkAlpha(scene, tree.createSettings(), { QTransform::fromTranslate(0.5, 0.5), QTransform::fromScale(0.73, 0.47), QTransform().rotate(31.0) }, 1.0);
}

void RasterPatternTest::boxInPixel_data()
{
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<double>("alpha");

    // The alpha of the pixel [3, 3], which has one cell
    const QRectF large(-5, -5, 30, 30);
    const Node object = Node::fill(large, red());
    const Node twice = Node::group(false, false, { object, object });
    RasterTestTreeMask mask;
    mask.group = Node::group(true, false, { Node::fill(large, RasterSourceColor::gray(0.5)) }).withSpace(Model::Gray);
    const QRectF small(3.25, 3.125, 0.5, 0.5);
    const QRectF column(3.25, 0.0, 0.5, 20.0);
    const QRectF row(0.0, 3.25, 20.0, 0.5);
    QTest::newRow("small box") << small << object << 0.25;
    QTest::newRow("small box, two objects") << small << twice << 0.25;
    QTest::newRow("small box, soft mask") << small << object.withMask(mask) << 0.125;
    QTest::newRow("small box, group with a clip") << small << twice.withClip(large) << 0.25;
    QTest::newRow("column, two objects") << column << twice << 0.5;
    QTest::newRow("column, soft mask") << column << object.withMask(mask) << 0.25;
    QTest::newRow("row, two objects") << row << twice << 0.5;
    QTest::newRow("small box, image") << small << object.asImage() << 0.25;
    QTest::newRow("image over the right side by a part of the pixel") << QRectF(-5, -5, 8.5, 30) << Node::fill(QRectF(3.3, -5, 6, 30), red()).asImage() << 0.2;
    QTest::newRow("image over the left side by a part of the pixel") << QRectF(3.5, -5, 1, 30) << Node::fill(QRectF(-5, -5, 8.7, 30), red()).asImage() << 0.2;
    QTest::newRow("box over two columns, two objects") << QRectF(2.75, 3.0, 0.5, 1.0) << twice << 0.25;
}

void RasterPatternTest::boxInPixel()
{
    QFETCH(QRectF, box);
    QFETCH(RasterTestTreeNode, node);
    QFETCH(double, alpha);

    // A coverage is rounded by 32 / 2^24 (PDFGraphicsKernelTable::runningCoverage)
    constexpr double ROUNDING = 3e-6;
    const RasterTestTree tree = createTree(QSize(20, 20), createTiling(box, 50, 50, { node }));
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = tree.createSettings();
        settings.shortcuts = shortcuts;
        const RasterTestTree::Image image = tree.draw(settings);
        QVERIFY(image.errors.isEmpty());
        QVERIFY2(std::abs(getValue(image, 20, 3, 3, 3) - alpha) < ROUNDING, qPrintable(QString::number(getValue(image, 20, 3, 3, 3))));
        QCOMPARE(getValue(image, 20, 5, 5, 3), 0.0);
        const QString failure = tree.compare(image, ROUNDING);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterPatternTest::gapsOfSmallCells()
{
    // Cells of 4 x 6 with gaps of 0.625 between the columns, scaled to about a half of a pixel. The sum of the alpha over the picture is its area without the
    // gaps, and each pixel has its part of the cells.
    const QSize size(37, 24);
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 4, 6), 4.625, 6, { Node::fill(QRectF(0, 0, 4, 6), red()), Node::fill(QRectF(0, 0, 4, 6), red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    constexpr double SCALE = 0.12;
    scene.tilings.front().matrix = QTransform::fromScale(SCALE, SCALE);
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY(image.errors.isEmpty());
    for (int x = 0; x < size.width(); ++x)
    {
        double expected = 0.0;
        for (int column = 0; column < 80; ++column)
        {
            expected += std::max(std::min((4.625 * column + 4.0) * SCALE, x + 1.0) - std::max(4.625 * column * SCALE, double(x)), 0.0);
        }
        for (int y = 0; y < size.height(); ++y)
        {
            QVERIFY2(std::abs(getValue(image, size.width(), x, y, 3) - expected) < 3e-5, qPrintable(QString("Pixel (%1, %2): %3, expected %4").arg(x).arg(y).arg(getValue(image, size.width(), x, y, 3)).arg(expected)));
        }
    }
}

void RasterPatternTest::touchingInOneDirection_data()
{
    QTest::addColumn<QRectF>("box");
    QTest::addColumn<QPointF>("origin");

    // The steps are 10 and 10
    QTest::newRow("rows overlap") << QRectF(0, 0, 10, 11) << QPointF(0.5, 0);
    QTest::newRow("rows overlap at a part of a pixel") << QRectF(0, 0, 10, 11.3) << QPointF(0.3, 0.7);
    QTest::newRow("columns overlap") << QRectF(0, 0, 11, 10) << QPointF(0, 0.5);
    QTest::newRow("columns overlap at a part of a pixel") << QRectF(0, 0, 13.4, 10) << QPointF(0.6, 0.2);
    QTest::newRow("both overlap") << QRectF(0, 0, 11.4, 12.6) << QPointF(0.6, 0.2);
    QTest::newRow("rows overlap, gaps between the columns") << QRectF(0, 0, 8.2, 11.4) << QPointF(0.6, 0.2);
    QTest::newRow("rows overlap, narrow strips of the columns") << QRectF(0, 0, 10.12, 11.4) << QPointF(0.44, 0.2);
    QTest::newRow("columns overlap, narrow strips of the rows") << QRectF(0, 0, 13.4, 10.07) << QPointF(0.6, 0.45);
    QTest::newRow("narrow strips") << QRectF(0, 0, 10.11, 10.03) << QPointF(0.4, 0.5);
}

void RasterPatternTest::touchingInOneDirection()
{
    QFETCH(QRectF, box);
    QFETCH(QPointF, origin);

    // Where the cells only touch each other, their areas are added; the rows or columns with a common area are painted over each other. Each cell is one
    // group cut by its box once, so the result does not depend on the shortcuts.
    const Node object = Node::fill(box, red());
    const Node half = object.withAlpha(0.5);
    const std::vector<std::vector<Node>> contents = { { object }, { half, half.withMode(Mode::Multiply) }, { Node::group(false, false, { half, half }) }, { Node::group(true, true, { half, object.withAlpha(0.3) }) },
                                                      { half.withMode(Mode::Darken), Node::fill(QRectF(2, 2, 5, 5), blue(), Mode::Screen, 0.7) }, { object.asImage().withAlpha(0.4) },
                                                      // Another color in the common area, or nothing else
                                                      { object, Node::fill(QRectF(10, 0, 5, 20), blue()) }, { Node::fill(QRectF(10, 0, 5, 20), blue()).withAlpha(0.7), Node::fill(QRectF(3, 10, 5, 5), blue()) } };
    for (size_t i = 0; i < contents.size(); ++i)
    {
        RasterTestTree tree = createTree(QSize(48, 40), createTiling(box, 10, 10, contents[i], origin));
        // Something under the pattern, on a part of the picture
        tree.children.insert(tree.children.begin(), Node::fill(QRectF(0, 0, 30.5, 25.25), RasterSourceColor::rgb(0.3, 0.8, 0.5), Mode::Normal, 0.8));
        std::vector<RasterTestTree::Image> images;
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            images.push_back(tree.draw(settings));
            const QString failure = tree.compare(images.back(), 1e-5);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("Content %1, shortcuts %2: %3").arg(i).arg(int(shortcuts)).arg(failure)));
        }
        if (i == 0 && box.width() == 10.0)
        {
            // The vertical sides are complete, out of the rows with the upper and the lower side of the cells
            QVERIFY(std::abs(getValue(images.front(), 48, 40, 15, 3) - 1.0) < 1e-5);
        }
        if (i == 0 && box.height() == 10.0)
        {
            QVERIFY(std::abs(getValue(images.front(), 48, 45, 30, 3) - 1.0) < 1e-5);
        }
    }
}

void RasterPatternTest::complexShapeAtTurnedBox()
{
    // A path of 60,000 edges cannot be cut by a turned box exactly (PDFRasterClips::MAXIMUM_INTERSECTED_EDGES). Beside the box it does not paint anything,
    // in it the page has an error and nothing is painted out of the box.
    const QRectF box(0, 0, 10, 10);
    const auto createPath = [](const QRectF& rect)
    {
        constexpr int COUNT = 60000;
        const auto geometry = std::make_shared<pdf::PDFRasterGeometry>();
        geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Move);
        geometry->points.push_back(rect.bottomLeft());
        for (int i = 0; i <= COUNT; ++i)
        {
            geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Line);
            geometry->points.push_back(QPointF(rect.left() + rect.width() * i / COUNT, rect.top() + (i % 2 == 0 ? 0.0 : 0.0001)));
        }
        geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Line);
        geometry->points.push_back(rect.bottomRight());
        geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Close);
        geometry->bounds = rect;
        return geometry;
    };
    const QSize size(30, 30);
    const RasterTestTree tree = createTree(size, createTiling(box, 100, 100, { Node::fill(box, red()), Node::fill(box, red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    // The corner of the box is on the left of the middle of the pixels [15, y]
    scene.tilings.front().matrix = QTransform(0.7, 0.7, -0.7, 0.7, 15.0, 10.0);
    const QTransform toCell = scene.tilings.front().matrix.inverted();
    const int cell = scene.tilings.front().cell;
    const RasterTestTree::Image empty = [&]()
    {
        // The triangle over the upper left side of the box, in the same pixels as this side
        pdf::PDFRasterScene besideScene = scene;
        for (const int index : { 0, 1 })
        {
            pdf::PDFRasterItem& item = getItem(besideScene, cell, index);
            item.path = createPath(QRectF(8.0, 10.0, 4.0, 2.9));
            item.matrix = toCell;
        }
        return drawScene(besideScene, tree.createSettings());
    }();
    QVERIFY(empty.errors.isEmpty());
    for (int i = 0; i < size.width() * size.height(); ++i)
    {
        QCOMPARE(getValue(empty, size.width(), i % size.width(), i / size.width(), 3), 0.0);
    }

    for (const int index : { 0, 1 })
    {
        pdf::PDFRasterItem& item = getItem(scene, cell, index);
        item.path = createPath(QRectF(5.0, 5.0, 20.0, 20.0));
        item.matrix = toCell;
    }
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QCOMPARE(image.errors.size(), 1);
    QVERIFY(std::abs(getValue(image, size.width(), 15, 16, 3) - 1.0) < 1e-5);
    QCOMPARE(getValue(image, size.width(), 9, 12, 3), 0.0);
    QCOMPARE(getValue(image, size.width(), 22, 21, 3), 0.0);
}

void RasterPatternTest::groupInTouchingCells()
{
    // A group in the cell, whose content ends at the box: no line between the cells, although the clip of a group is applied to it as a whole.
    // The content outside of the box is cut exactly.
    const QRectF box(0, 0, 6.5, 4.5);
    for (const double overhang : { 0.0, 2.0 })
    {
        const Node group = Node::group(true, false, { Node::fill(box.adjusted(-overhang, 0, overhang, 0), red()), Node::fill(QRectF(1, 1, 2, 2), blue(), Mode::Multiply) }).withAlpha(0.5);
        const RasterTestTree tree = createTree(QSize(60, 30), createTiling(box, box.width(), box.height(), { group }));
        const RasterTestTree::Image image = tree.draw(tree.createSettings());
        for (int y = 0; y < 30; ++y)
        {
            for (int x = 0; x < 60; ++x)
            {
                QVERIFY2(std::abs(getValue(image, 60, x, y, 3) - 0.5) < 1e-5, qPrintable(QString("%1 %2 %3").arg(x).arg(y).arg(getValue(image, 60, x, y, 3))));
            }
        }
    }
}

void RasterPatternTest::groupOutOfBox()
{
    // The elements of a dissolved group must not get out of the box: with gaps between the cells, nothing is painted there. The group is a
    // text with knockout painted glyph by glyph (without the shortcut), and a group of opaque objects.
    const QRectF box(1, 1, 4, 3);
    const std::vector<Node> contents = { Node::text({ QRectF(0, 0, 9, 9), QRectF(2, 0, 9, 9) }, red()), Node::group(false, false, { Node::fill(QRectF(0, 0, 9, 9), red()), Node::fill(QRectF(2, 0, 9, 9), blue()) }) };
    for (const Node& content : contents)
    {
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::DissolveGroups) })
        {
            const RasterTestTree tree = createTree(QSize(48, 16), createTiling(box, 12, 8, { content }));
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            const QString failure = tree.check(settings, 1e-6);
            QVERIFY2(failure.isEmpty(), qPrintable(failure));
        }
    }
}

void RasterPatternTest::backdropOfCells()
{
    // Multiply in a cell sees the page (11.6.7): 0.5 * 0.6 over the gray 0.6, and with the alpha 0.5 of the object their mean with 0.6. In a second
    // object of the same cell also the first one. The cells lie at parts of a pixel.
    const QSize size(40, 24);
    const Node page = Node::fill(QRectF(0, 0, 40, 24), RasterSourceColor::gray(0.6));
    const Node object = Node::fill(QRectF(1, 1, 6, 6), RasterSourceColor::gray(0.5), Mode::Multiply);
    for (const bool isTwice : { false, true })
    {
        for (const double step : { 8.0, 8.4 })
        {
            RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 8, 8), step, step, isTwice ? std::vector<Node>{ object, object } : std::vector<Node>{ object }));
            tree.children.front().fillAlpha = 0.5;
            tree.children.insert(tree.children.begin(), page);
            const RasterTestTree::Image image = tree.draw(tree.createSettings());
            const double product = isTwice ? 0.5 * 0.5 * 0.6 : 0.5 * 0.6;
            QVERIFY2(std::abs(getValue(image, 40, 3, 3, 0) - 0.5 * (0.6 + product)) < 1e-6, qPrintable(QString::number(getValue(image, 40, 3, 3, 0))));
            QVERIFY(std::abs(getValue(image, 40, 12, 12, 0) - 0.5 * (0.6 + product)) < 1e-6);
            // Between the cells
            QVERIFY(std::abs(getValue(image, 40, 0, 0, 0) - 0.6) < 1e-6);
        }
    }

    // The magenta under the cell is mixed with its cyan by Multiply, although no object of the cell has any magenta. The group after it does not see it.
    RasterTestTree inks;
    inks.pageSpace = Model::CMYK;
    inks.size = QSize(30, 12);
    const Node yellow = Node::fill(QRectF(3, 3, 4, 4), RasterSourceColor::cmyk(0.0, 0.0, 0.6, 0.0), Mode::Multiply, 0.7);
    const Tiling tiling = createTiling(QRectF(0, 0, 8, 8), 10, 10, { Node::fill(QRectF(0, 0, 6, 6), RasterSourceColor::cmyk(0.5, 0.0, 0.0, 0.0), Mode::Multiply), Node::group(true, true, { yellow, yellow }).withAlpha(0.5) }, QPointF(0.25, 0.5));
    inks.children = { Node::fill(QRectF(0, 0, 30, 12), RasterSourceColor::cmyk(0.0, 0.6, 0.0, 0.0)), Node::fill(QRectF(0, 0, 30, 12), red()).withTiling(tiling) };
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = inks.createSettings();
        settings.shortcuts = shortcuts;
        const QString failure = inks.check(settings, 1e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // Overlapping cells are one group too, so the second one sees the first one: three quarters of the pixels have two cells
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 8, 8), 4, 8, { Node::fill(QRectF(0, 0, 8, 8), RasterSourceColor::gray(0.5), Mode::Multiply) }));
    QVERIFY(std::abs(getValue(tree.draw(tree.createSettings()), 40, 13, 3, 0) - 0.25) < 1e-6);
}

void RasterPatternTest::backdropOfOverlappingCells()
{
    // 8.7.3, 11.4.8: the cells are larger than their step, they multiply the group under them and in the overlap each other. The group is not
    // isolated, and the objects of the page under it are opaque. The cell is multiplied once for each cell over the pixel.
    using Color = std::array<double, 3>;
    const Color cellColor = { 0.5, 0.7, 0.9 };
    const Color stripeColor = { 0.8, 0.8, 0.3 };
    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    page.add("0.2 0.4 0.6 rg 0 0 200 200 re f 0.9 0.8 0.1 rg 0 50 200 37 re f 0.1 0.9 0.3 rg 0 125 200 20 re f ");
    const QByteArray pattern = page.addTilingPattern(page.addState("/BM /Multiply") + " gs 0.5 0.7 0.9 rg -5 -5 200 200 re f 0.8 0.8 0.3 rg 20 0 30 90 re f", QRectF(0, 0, 90, 90), 80, 80);
    page.add(page.addGroup("0.9 0.5 0.2 rg 10 10 170 90 re f 0.3 0.5 1 rg 10 100 170 90 re f /Pattern cs " + pattern + " scn 0 0 200 200 re f", false, false) + " Do");
    const pdf::PDFDocument document = page.build();
    for (const int tileSize : { 64, 128, 256 })
    {
        RasterTestTileDrawer drawer(RasterTestImage::Kind::PageGroup);
        drawer.setSettingsFunction([tileSize](Settings& settings) { settings.tileSize = tileSize; });
        const RasterTestImage image = drawer.draw(document, 0, RasterTestDrawOptions());
        QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(image.errors.join("; ")));
        for (int row = 0; row < 200; ++row)
        {
            for (int x = 0; x < 200; ++x)
            {
                // The coordinates of the page
                const int y = 199 - row;
                Color color = y >= 125 && y < 145 ? Color{ 0.1, 0.9, 0.3 } : y >= 50 && y < 87 ? Color{ 0.9, 0.8, 0.1 } : Color{ 0.2, 0.4, 0.6 };
                if (x >= 10 && x < 180 && y >= 10 && y < 190)
                {
                    color = y < 100 ? Color{ 0.9, 0.5, 0.2 } : Color{ 0.3, 0.5, 1.0 };
                }
                for (int cellY = -80; cellY <= y; cellY += 80)
                {
                    for (int cellX = -80; cellX <= x; cellX += 80)
                    {
                        const bool isCell = x - cellX < 90 && y - cellY < 90;
                        const bool isStripe = isCell && x - cellX >= 20 && x - cellX < 50;
                        for (size_t i = 0; i < color.size(); ++i)
                        {
                            color[i] *= (isCell ? cellColor[i] : 1.0) * (isStripe ? stripeColor[i] : 1.0);
                        }
                    }
                }
                for (size_t i = 0; i < color.size(); ++i)
                {
                    const double value = image.getValue(x, row, qsizetype(i));
                    QVERIFY2(std::abs(value - color[i]) < 1e-5, qPrintable(QString("Tile %1, pixel %2, %3, component %4: %5, expected %6").arg(tileSize).arg(x).arg(row).arg(i).arg(value).arg(color[i])));
                }
            }
        }
    }
}

void RasterPatternTest::isolatedKnockoutGroup()
{
    // The object in an isolated knockout group has nothing under it, although another object was painted there: Multiply is Normal in the cell
    const Node background = Node::fill(QRectF(0, 0, 40, 24), RasterSourceColor::gray(0.2));
    RasterTestTree tree = createTree(QSize(40, 24), createTiling(QRectF(0, 0, 8, 8), 8, 8, { Node::fill(QRectF(0, 0, 8, 8), RasterSourceColor::gray(0.5), Mode::Multiply) }));
    tree.children = { background, Node::group(true, true, { background, tree.children.front() }) };
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        Settings settings = tree.createSettings();
        settings.shortcuts = shortcuts;
        QVERIFY(std::abs(getValue(tree.draw(settings), 40, 13, 3, 0) - 0.5) < 1e-6);
    }
}

void RasterPatternTest::movedCells_data()
{
    QTest::addColumn<bool>("isMovable");
    QTest::addColumn<double>("step");
    QTest::addColumn<bool>("isRepeated");
    for (const bool isMovable : { true, false })
    {
        QTest::addRow("%s, whole pixels", isMovable ? "moved" : "each place") << isMovable << 20.0 << true;
        QTest::addRow("%s, parts of a pixel", isMovable ? "moved" : "each place") << isMovable << 20.37 << true;
        QTest::addRow("%s, not repeated", isMovable ? "moved" : "each place") << isMovable << 20.0 << false;
    }
}

void RasterPatternTest::movedCells()
{
    QFETCH(bool, isMovable);
    QFETCH(double, step);
    QFETCH(bool, isRepeated);

    // A source of colors in the cell, which can be moved, and one which cannot: then the cell is prepared for each place. The color is that of
    // the place in the cell.
    const QSize size(100, 50);
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 18, 18), step, step, { Node::fill(QRectF(2, 2, 14, 14), red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    RasterPatternTestFactory factory;
    factory.isMovable = isMovable;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.tileSize = 64;
    settings.shortcuts.setFlag(Settings::RepeatCells, isRepeated);
    const RasterTestTree::Image image = drawScene(scene, settings);
    QVERIFY(image.errors.isEmpty());
    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            const QPointF corner(std::floor((x + 0.5) / step) * step, std::floor((y + 0.5) / step) * step);
            const QRectF object = QRectF(2, 2, 14, 14).translated(corner);
            QVERIFY(std::abs(getValue(image, size.width(), x, y, 3) - RasterTestTree::getCoverage(object, x, y)) < 1e-5);
            if (RasterTestTree::getCoverage(object, x, y) == 1.0)
            {
                const QPointF point = QPointF(x + 0.5, y + 0.5) - corner;
                QVERIFY(std::abs(getValue(image, size.width(), x, y, 0) - (1.0 - double(RasterPatternTestSource::getRed(point)))) < 1e-5);
                QVERIFY(std::abs(getValue(image, size.width(), x, y, 1) - (1.0 - double(RasterPatternTestSource::getGreen(point)))) < 1e-5);
            }
        }
    }

    // One source for a movable cell. Else the first attempt and one for each place: 5 x 3, or one place in the period
    const bool isPeriod = isRepeated && step == 20.0;
    QCOMPARE(factory.sourceCount, isMovable ? 1 : isPeriod ? 2 : 16);
    // The period is drawn once in the preparation, then only copied
    QCOMPARE(factory.drawnCount == 1, isPeriod);
    // A source that cannot be moved never gets a vector
    QVERIFY(isMovable || std::all_of(factory.offsets.cbegin(), factory.offsets.cend(), [](const QPointF& offset) { return offset == QPointF(); }));
}

void RasterPatternTest::masksOfMovedCells()
{
    // The source of colors is in the soft mask of the object in the cell. When it cannot be moved, neither the mask nor the cell can: they are prepared for
    // each place, and the picture is the same.
    RasterTestTreeMask mask;
    mask.group = Node::group(true, false, { Node::fill(QRectF(2, 2, 14, 14), red()) }).withSpace(Model::RGB);
    const RasterTestTree tree = createTree(QSize(100, 50), createTiling(QRectF(0, 0, 18, 18), 20.37, 20.37, { Node::fill(QRectF(0, 0, 18, 18), blue()).withMask(mask) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.softMasks.back().group, 0));
    std::vector<RasterTestTree::Image> images;
    for (const bool isMovable : { true, false })
    {
        RasterPatternTestFactory factory;
        factory.isMovable = isMovable;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        images.push_back(drawScene(scene, settings));
        QVERIFY(images.back().errors.isEmpty());
        QCOMPARE(factory.sourceCount, isMovable ? 1 : 16);
        QCOMPARE(std::all_of(factory.offsets.cbegin(), factory.offsets.cend(), [](const QPointF& offset) { return offset == QPointF(); }), !isMovable);
    }
    const QString failure = compareImages(images[0], images[1], 100, 1e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    QVERIFY(getValue(images[0], 100, 8, 8, 3) > 0.1);
}

void RasterPatternTest::areaInCells()
{
    // The operator sh has no shape of its own: it fills the box of the cell and nothing else, also when the box ends at a whole pixel, but not at a
    // multiple of 16, to which the drawn rows are aligned. Alone and in a group.
    const QSize size(100, 50);
    for (const bool isGroup : { false, true })
    {
        for (const double step : { 20.0, 20.37 })
        {
            const Node object = Node::fill(QRectF(0, 0, 18, 18), red());
            const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 18, 18), step, step, { isGroup ? Node::group(true, true, { object }) : object }));
            pdf::PDFRasterScene scene = tree.createScene();
            const auto it = std::find_if(scene.items.begin(), scene.items.end(), [](const pdf::PDFRasterItem& item) { return item.type == pdf::PDFRasterItem::Type::Path && item.fill.type == pdf::PDFRasterPaint::Type::Color; });
            QVERIFY(it != scene.items.end());
            setSource(*it);
            it->type = pdf::PDFRasterItem::Type::Shading;
            it->path.reset();
            for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
            {
                RasterPatternTestFactory factory;
                Settings settings = tree.createSettings();
                settings.sourceFactory = &factory;
                settings.shortcuts = shortcuts;
                const RasterTestTree::Image image = drawScene(scene, settings);
                QVERIFY(image.errors.isEmpty() && factory.drawnCount > 0);
                for (int y = 0; y < size.height(); ++y)
                {
                    for (int x = 0; x < size.width(); ++x)
                    {
                        // The gap is wider than a pixel, so a pixel has a part of one box at most, but not always of the one with its center
                        double expected = 0.0;
                        for (const int column : { int(x / step), int((x + 1) / step) })
                        {
                            for (const int row : { int(y / step), int((y + 1) / step) })
                            {
                                expected = std::max(expected, RasterTestTree::getCoverage(QRectF(0, 0, 18, 18).translated(column * step, row * step), x, y));
                            }
                        }
                        const QString place = QString("Pixel (%1, %2): %3").arg(x).arg(y).arg(getValue(image, size.width(), x, y, 3));
                        QVERIFY2(std::abs(getValue(image, size.width(), x, y, 3) - expected) < 1e-5, qPrintable(place));
                    }
                }
            }
        }
    }
}

void RasterPatternTest::cellsOverPage()
{
    // A cell larger than the picture: only its visible places are prepared, also when there are more of them
    const QSize size(60, 40);
    for (const QRectF& box : { QRectF(-30, -20, 100, 30), QRectF(-1000000, -1000000, 1999999, 2000001), QRectF(-20, -30, 50, 80) })
    {
        const RasterTestTree tree = createTree(size, createTiling(box, box.width(), box.height(), { Node::fill(QRectF(-10, -7, 25.5, 14.25), red()), Node::fill(QRectF(20, 4, 9, 5), blue()) }));
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            const QString failure = tree.check(settings, 1e-5);
            QVERIFY2(failure.isEmpty(), qPrintable(failure));
        }
    }

    // Two cells of a large pattern with different contents in the picture: one of them is opaque there and the other one is not
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 70, 40), 70, 40, { Node::fill(QRectF(50, 0, 20, 40), red()), Node::fill(QRectF(0, 0, 40, 40), blue(), Mode::Normal, 0.5) }, QPointF(-40, 0)));
    RasterTestTree knockoutTree = tree;
    knockoutTree.children = { Node::group(true, true, { Node::fill(QRectF(0, 0, 60, 40), RasterSourceColor::gray(0.3)), tree.children.front() }) };
    for (const RasterTestTree& tested : { tree, knockoutTree })
    {
        const QString failure = tested.check(tested.createSettings(), 1e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

void RasterPatternTest::movedText()
{
    // A clip by a text is a mask of its glyphs, which is not moved, and a path with thousands of edges is normalized by the cells of the page. Both
    // are prepared for each place and give the same as rectangles.
    const QSize size(90, 40);
    const RasterTestTree tree = createTree(size, createTiling(QRectF(0, 0, 21, 17), 21.4, 17.3, { Node::fill(QRectF(2, 2, 15, 12), red()).withClip(QRectF(4.5, 3, 9, 8)) }));
    const RasterTestTree::Image expected = tree.draw(tree.createSettings());

    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterClipNode& clip = scene.clips.back();
    clip.type = pdf::PDFRasterClipNode::Type::Text;
    clip.glyphs.push_back(pdf::PDFRasterGlyph{ clip.path, QTransform() });
    clip.path.reset();
    QString failure = compareImages(drawScene(scene, tree.createSettings()), expected, size.width(), 1e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // The same rectangle with a zigzag of 20,000 edges along its upper side, 0.0001 high
    const RasterTestTree plainTree = createTree(size, createTiling(QRectF(0, 0, 21, 17), 21.4, 17.3, { Node::fill(QRectF(2, 2, 15, 12), red()) }));
    scene = plainTree.createScene();
    pdf::PDFRasterItem& item = getItem(scene, scene.tilings.front().cell, 0);
    const auto geometry = std::make_shared<pdf::PDFRasterGeometry>();
    constexpr int COUNT = 20000;
    geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Move);
    geometry->points.push_back(QPointF(2, 14));
    for (int i = 0; i <= COUNT; ++i)
    {
        geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Line);
        geometry->points.push_back(QPointF(2.0 + 15.0 * i / COUNT, i % 2 == 0 ? 2.0 : 2.0001));
    }
    geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Line);
    geometry->points.push_back(QPointF(17, 14));
    geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Close);
    geometry->bounds = QRectF(2, 2, 15, 12);
    item.path = geometry;
    failure = compareImages(drawScene(scene, plainTree.createSettings()), plainTree.draw(plainTree.createSettings()), size.width(), 2e-4);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void RasterPatternTest::offsetOfSources()
{
    // The vector of a cell depends only on its number, not on the tile: a pattern in the cell of another pattern gets the sum of both
    const Tiling inner = createTiling(QRectF(0, 0, 6, 6), 7.25, 7.25, { Node::fill(QRectF(1, 1, 4, 4), red()) });
    const RasterTestTree tree = createTree(QSize(130, 60), createTiling(QRectF(0, 0, 30, 30), 31.5, 31.5, { Node::fill(QRectF(0, 0, 30, 30), red()).withTiling(inner) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    std::vector<std::vector<std::pair<double, double>>> offsets;
    for (const int tileSize : { 64, 128 })
    {
        RasterPatternTestFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        settings.tileSize = tileSize;
        settings.shortcuts.setFlag(Settings::RepeatCells, false);
        QVERIFY(drawScene(scene, settings).errors.isEmpty());
        std::vector<std::pair<double, double>>& result = offsets.emplace_back();
        for (const QPointF& offset : factory.offsets)
        {
            result.emplace_back(offset.x(), offset.y());
        }
        std::sort(result.begin(), result.end());
        result.erase(std::unique(result.begin(), result.end()), result.end());
    }
    QVERIFY(offsets[0].size() > 100);
    QVERIFY(offsets[0] == offsets[1]);
}

void RasterPatternTest::repeatedCells_data()
{
    QTest::addColumn<QTransform>("matrix");
    QTest::addColumn<QPointF>("steps");
    QTest::addColumn<bool>("isRepeated");

    QTest::newRow("whole steps") << QTransform() << QPointF(9, 7) << true;
    QTest::newRow("the same, at a part of a pixel") << QTransform::fromTranslate(0.3, 0.6) << QPointF(9, 7) << true;
    QTest::newRow("halves") << QTransform() << QPointF(9.5, 7) << true;
    QTest::newRow("thirds in both directions") << QTransform::fromScale(4.0 / 3.0, 4.0 / 3.0) << QPointF(8, 8) << true;
    QTest::newRow("sixteenths") << QTransform() << QPointF(3.0625, 7) << true;
    QTest::newRow("seventeenths") << QTransform() << QPointF(2.0 + 1.0 / 17.0, 7) << false;
    QTest::newRow("no fraction") << QTransform() << QPointF(9.1234567, 7) << false;
    QTest::newRow("no fraction of the rows") << QTransform() << QPointF(7, 9.1234567) << false;
    QTest::newRow("as wide as the limit") << QTransform() << QPointF(64, 9) << true;
    QTest::newRow("wider") << QTransform() << QPointF(65, 9) << false;
    QTest::newRow("as high as the limit") << QTransform() << QPointF(9, 64) << true;
    QTest::newRow("higher") << QTransform() << QPointF(9, 65) << false;
    QTest::newRow("halves over the limit") << QTransform() << QPointF(32.5, 9) << false;
    QTest::newRow("mirrored") << QTransform(-1.0, 0.0, 0.0, -1.0, 0.0, 0.0) << QPointF(9, 7) << true;
    QTest::newRow("turned by 90 degrees") << QTransform(0.0, 1.0, -1.0, 0.0, 0.0, 0.0) << QPointF(9, 7) << true;
    QTest::newRow("turned by 45 degrees") << QTransform(1.0, 1.0, -1.0, 1.0, 0.0, 0.0) << QPointF(4, 7) << true;
    QTest::newRow("turned by 45 degrees, wider") << QTransform(1.0, 1.0, -1.0, 1.0, 0.0, 0.0) << QPointF(5, 7) << false;
    QTest::newRow("skewed") << QTransform(1.0, 0.0, 1.0, 1.0, 0.0, 0.0) << QPointF(9, 7) << true;
    QTest::newRow("skewed to the other side") << QTransform(1.0, 2.0, -3.0, 1.0, 0.0, 0.0) << QPointF(3, 2) << true;
    QTest::newRow("skewed by a quarter") << QTransform(1.0, 0.0, 0.25, 1.0, 0.0, 0.0) << QPointF(9, 8) << true;
    QTest::newRow("skewed by a quarter and mirrored") << QTransform(1.0, 0.0, 0.25, -1.0, 0.0, 0.0) << QPointF(9, 8) << true;
    QTest::newRow("skewed by a quarter to the other side") << QTransform(1.0, 0.0, -0.25, 1.0, 0.0, 0.0) << QPointF(9, 8) << true;
    QTest::newRow("turned") << QTransform().rotate(20.0) << QPointF(9, 7) << false;
}

void RasterPatternTest::repeatedCells()
{
    QFETCH(QTransform, matrix);
    QFETCH(QPointF, steps);
    QFETCH(bool, isRepeated);

    // A pattern with a small period is drawn only in the preparation. It is the same as without the shortcut.
    const QSize size(200, 150);
    const Node object = Node::fill(QRectF(0.5, 0.25, 4, 3), red());
    const RasterTestTree tree = createTree(size, createTiling(QRectF(-1, -1, 9, 7), steps.x(), steps.y(), { Node::fill(QRectF(-1, 2, 5, 3), blue(), Mode::Normal, 0.4), object }));
    pdf::PDFRasterScene scene = tree.createScene();
    scene.tilings.front().matrix = matrix;
    Settings settings = tree.createSettings();
    const RasterTestTree::Image image = drawScene(scene, settings);
    settings.shortcuts.setFlag(Settings::RepeatCells, false);
    const RasterTestTree::Image expected = drawScene(scene, settings);
    const QString failure = compareImages(image, expected, size.width(), 1e-5);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // The number of drawings with one tile and with many of them
    setSource(getItem(scene, scene.tilings.front().cell, 1));
    for (const bool isShortcut : { true, false })
    {
        RasterPatternTestFactory factory;
        settings.sourceFactory = &factory;
        settings.shortcuts.setFlag(Settings::RepeatCells, isShortcut);
        const pdf::PDFRasterDrawList drawList(scene, settings);
        const int preparedCount = factory.drawnCount;
        pdf::PDFRasterFloatSink sink(drawList);
        QVERIFY(pdf::PDFTileRenderer(drawList, sink).draw(QRect(QPoint(0, 0), size)));
        QCOMPARE(preparedCount > 0, isShortcut && isRepeated);
        QCOMPARE(factory.drawnCount == preparedCount, isShortcut && isRepeated);
    }

    // Cells that cannot be moved are prepared only for the period, or for each place. The picture is that of one moved cell.
    std::vector<RasterTestTree::Image> images;
    for (const auto& [isMovable, isShortcut] : { std::pair(true, false), std::pair(false, true), std::pair(false, false) })
    {
        RasterPatternTestFactory factory;
        factory.isMovable = isMovable;
        settings.sourceFactory = &factory;
        settings.shortcuts.setFlag(Settings::RepeatCells, isShortcut);
        images.push_back(drawScene(scene, settings));
    }
    for (const size_t i : { size_t(1), size_t(2) })
    {
        const QString fixedFailure = compareImages(images[0], images[i], size.width(), 1e-5);
        QVERIFY2(fixedFailure.isEmpty(), qPrintable(fixedFailure));
    }
}

void RasterPatternTest::repeatedCellsInCell()
{
    // A pattern with a period in a cell: at whole pixels it is copied, at parts of a pixel it has to be drawn
    const Tiling inner = createTiling(QRectF(0, 0, 4, 4), 5, 5, { Node::fill(QRectF(0.5, 0.5, 3, 3), red()) });
    for (const auto& [step, yStep] : { std::pair(21.0, 21.0), std::pair(21.3, 21.3), std::pair(21.0, 21.3), std::pair(21.3, 21.0) })
    {
        const RasterTestTree tree = createTree(QSize(100, 60), createTiling(QRectF(0, 0, 20, 20), step, yStep, { Node::fill(QRectF(1, 1, 17, 18), red()).withTiling(inner) }));
        Settings settings = tree.createSettings();
        const RasterTestTree::Image image = tree.draw(settings);
        settings.shortcuts.setFlag(Settings::RepeatCells, false);
        QString failure = compareImages(image, tree.draw(settings), 100, 1e-5);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
        // The place of the second cell: its first inner object begins at step + 1.5 (after the shape begins at step + 1)
        const double left = step + 1.0;
        failure = std::abs(getValue(image, 100, int(left), 10, 3) - RasterTestTree::getCoverage(QRectF(left, 5.5, 2.5, 3), int(left), 7)) < 1.0 ? QString() : "Wrong place";
        QVERIFY(failure.isEmpty());
    }
}

void RasterPatternTest::longCells()
{
    // Cells much longer than the picture in one direction, or as far from each other, and near in the other direction: the object of each one is where it is with small cells
    constexpr int SIZE = 40;
    const QRectF object(2, 1, 20, 2);
    for (const bool isTransposed : { false, true })
    {
        for (const auto& [length, step] : { std::pair(1.0e4, 1.0e4), std::pair(1.0e9, 1.0e9), std::pair(1.0e12, 1.0e12), std::pair(30.0, 1.0e10), std::pair(30.0, 1.0e12) })
        {
            RasterTestTree tree = createTree(QSize(SIZE, SIZE), createTiling(QRectF(0, 0, 40, 4), 40, 5, { Node::fill(object, red()) }));
            pdf::PDFRasterScene scene = tree.createScene();
            pdf::PDFRasterTiling& tiling = scene.tilings.front();
            tiling.boundingBox = QRectF(0, 0, length, 4);
            tiling.xStep = step;
            tiling.matrix = isTransposed ? QTransform(0.0, 1.0, 1.0, 0.0, 0.0, 0.0) : QTransform();
            const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
            QVERIFY(image.errors.isEmpty());
            for (int y = 0; y < SIZE; ++y)
            {
                for (int x = 0; x < SIZE; ++x)
                {
                    const QPoint place = isTransposed ? QPoint(y, x) : QPoint(x, y);
                    const double expected = place.x() >= 2 && place.x() < 22 && place.y() % 5 >= 1 && place.y() % 5 < 3 ? 1.0 : 0.0;
                    QVERIFY2(std::abs(getValue(image, SIZE, x, y, 3) - expected) < 1e-5, qPrintable(QString("%1 %2, pixel %3 %4: %5").arg(length).arg(step).arg(x).arg(y).arg(getValue(image, SIZE, x, y, 3))));
                }
            }
        }
    }
}

void RasterPatternTest::manyObjectsInCell()
{
    // So many objects that the list of the cell has them by its tiles. A tile of the page has more tiles of the cell, a large object is in all of them and it is painted once.
    const QSize size(420, 200);
    std::vector<Node> nodes;
    for (int i = 0; i < 300; ++i)
    {
        const auto getColor = [i](int divisor) { return (i / divisor % 7) / 7.0; };
        nodes.push_back(Node::fill(QRectF(i % 25 * 15.5 + 3, i / 25 * 15.5 + 2, 20, 18), RasterSourceColor::rgb(getColor(1), getColor(7), getColor(3)), Mode::Normal, 0.5));
        if (i % 100 == 50)
        {
            nodes.push_back(Node::fill(QRectF(i / 10, i / 20, 330, 170), RasterSourceColor::rgb(getColor(2), 0.5, 1.0), Mode::Normal, 0.5));
        }
    }
    RasterTestTree direct;
    direct.size = size;
    direct.children = nodes;
    for (const int tileSize : { 64, 128 })
    {
        Settings settings = direct.createSettings();
        settings.tileSize = tileSize;
        const RasterTestTree::Image expected = direct.draw(settings);
        for (const QPointF& corner : { QPointF(0, 0), QPointF(-37, 45), QPointF(50, -23) })
        {
            // The cell is moved, the pattern moves it back to its place
            std::vector<Node> movedNodes = nodes;
            for (Node& node : movedNodes)
            {
                node.rects.front().translate(corner);
            }
            const RasterTestTree tree = createTree(size, createTiling(QRectF(corner, QSizeF(size)), 1000, 1000, movedNodes, -corner));
            const QString failure = compareImages(tree.draw(settings), expected, size.width(), TOLERANCE);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("%1 %2: %3").arg(tileSize).arg(corner.x()).arg(failure)));
        }
    }
}

void RasterPatternTest::glyphsOverEachOther()
{
    // The cell of the pattern sees the page by Multiply (11.6.7). With /TK false the second glyph sees the first one too, so their common part is not the same as in their union.
    const Tiling tiling = createTiling(QRectF(0, 0, 4, 4), 4, 4, { Node::fill(QRectF(0, 0, 4, 4), RasterSourceColor::gray(0.5), Mode::Multiply) });
    for (const bool isTextKnockout : { true, false })
    {
        RasterTestTree tree;
        tree.size = QSize(24, 10);
        tree.children = { Node::fill(QRectF(0, 0, 24, 10), RasterSourceColor::gray(0.8)), Node::text({ QRectF(2, 1, 10, 7), QRectF(8, 2, 10, 7) }, red(), isTextKnockout).withTiling(tiling) };
        const RasterTestTree::Image image = tree.draw(tree.createSettings());
        QVERIFY(image.errors.isEmpty());
        QVERIFY(std::abs(getValue(image, 24, 4, 4, 0) - 0.4) < 1e-5);
        QVERIFY(std::abs(getValue(image, 24, 15, 4, 0) - 0.4) < 1e-5);
        QVERIFY(std::abs(getValue(image, 24, 10, 4, 0) - (isTextKnockout ? 0.4 : 0.2)) < 1e-5);
        QVERIFY(std::abs(getValue(image, 24, 21, 4, 0) - 0.8) < 1e-5);
    }
}

void RasterPatternTest::stencilsWithOnePattern()
{
    // Each stencil mask has its own place and picture, although they are painted by the same pattern
    const Tiling tiling = createTiling(QRectF(0, 0, 4, 4), 4, 4, { Node::fill(QRectF(0, 0, 4, 4), red()) });
    RasterTestTree tree;
    tree.size = QSize(40, 20);
    tree.children = { Node::fill(QRectF(2, 3, 10, 6), red()).withTiling(tiling).asImage(), Node::fill(QRectF(20, 5, 14, 12), red()).withTiling(tiling).asImage(), Node::fill(QRectF(1, 12, 9, 7), red()).withTiling(tiling) };
    pdf::PDFRasterScene scene = tree.createScene();
    for (int i = 1; i < 3; ++i)
    {
        getItem(scene, 0, i).fill.pattern = getItem(scene, 0, 0).fill.pattern;
    }
    const QString failure = tree.compare(drawScene(scene, tree.createSettings()), TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // Only the left half of the second mask is painted: its samples are 0 and 1, the 0 is painted (8.9.6.2)
    pdf::PDFDictionaryBuilder dictionary;
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Width"), pdf::PDFObject::createInteger(2));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Height"), pdf::PDFObject::createInteger(1));
    dictionary.addEntry(pdf::PDFInplaceOrMemoryString("ImageMask"), pdf::PDFObject::createBool(true));
    const pdf::PDFStream stream(std::move(dictionary), QByteArray(1, char(0x40)));
    const pdf::PDFDocument document;
    pdf::PDFRenderErrorReporterDummy reporter;
    scene.images[size_t(getItem(scene, 0, 1).image)] = std::make_shared<const pdf::PDFDecodedImage>(pdf::PDFImage::createImage(&document, &stream, nullptr, false, pdf::RenderingIntent::Perceptual, &reporter));
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY(image.errors.isEmpty());
    QVERIFY(std::abs(getValue(image, 40, 6, 5, 3) - 1.0) < 1e-5 && std::abs(getValue(image, 40, 10, 5, 3) - 1.0) < 1e-5);
    QVERIFY(std::abs(getValue(image, 40, 22, 10, 3) - 1.0) < 1e-5);
    QVERIFY(std::abs(getValue(image, 40, 31, 10, 3)) < 1e-5);
}

void RasterPatternTest::imageWithComplexClip()
{
    // An image in a cell with a clip of two rectangles, and one without a clip
    const QRectF box(0, 0, 20, 20);
    const std::array<QRectF, 2> parts = { QRectF(2, 3, 5, 14), QRectF(10, 3, 8, 6) };
    for (const bool isClipped : { true, false })
    {
        const RasterTestTree tree = createTree(QSize(60, 40), createTiling(box, 20, 20, { Node::fill(QRectF(1, 1, 18, 18), red()).withClip(box).asImage() }));
        pdf::PDFRasterScene scene = tree.createScene();
        scene.clips.back().path = RasterTestTree::createGeometry({ parts[0], parts[1] });
        if (!isClipped)
        {
            getItem(scene, scene.tilings.front().cell, 0).state.clip = 0;
        }
        const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
        QVERIFY(image.errors.isEmpty());
        for (int y = 0; y < 40; ++y)
        {
            for (int x = 0; x < 60; ++x)
            {
                const QPointF point(x % 20 + 0.5, y % 20 + 0.5);
                const bool isPainted = isClipped ? parts[0].contains(point) || parts[1].contains(point) : QRectF(1, 1, 18, 18).contains(point);
                QVERIFY2(std::abs(getValue(image, 60, x, y, 3) - (isPainted ? 1.0 : 0.0)) < 1e-5, qPrintable(QString("%1 %2").arg(x).arg(y)));
            }
        }
    }
}

void RasterPatternTest::drawingsOfCells_data()
{
    QTest::addColumn<QPointF>("steps");
    QTest::addColumn<bool>("isMovable");
    QTest::addColumn<bool>("isRepeated");
    QTest::addColumn<double>("pixelCount");

    // The pixels of all visible parts of the objects, which have the size 40 x 30, in the picture of 200 x 150
    QTest::newRow("a few cells") << QPointF(110.5, 200.3) << true << false << 40.0 * 30 + 40.0 * 30;
    QTest::newRow("a few cells, some of them cut") << QPointF(180.5, 130.3) << true << false << 40.0 * 30 + 19.5 * 30 + 40.0 * 19.7 + 19.5 * 19.7;
    QTest::newRow("many cells") << QPointF(41.3, 31.7) << true << false << 200.0 * 150 * 40 * 30 / (41.3 * 31.7);
    QTest::newRow("cells at their places") << QPointF(180.5, 130.3) << false << false << 40.0 * 30 + 19.5 * 30 + 40.0 * 19.7 + 19.5 * 19.7;
    QTest::newRow("a period") << QPointF(42.0, 64.0) << true << true << 40.0 * 30;
    QTest::newRow("a period of cells at their places") << QPointF(42.0, 64.0) << false << true << 40.0 * 30;
    QTest::newRow("a high and narrow period") << QPointF(64.0, 32.0) << true << true << 40.0 * 30;
}

void RasterPatternTest::drawingsOfCells()
{
    // A source in the cell learns how many pixels are painted by it, so that it can prepare what makes the drawing faster. It is an estimate.
    QFETCH(QPointF, steps);
    QFETCH(bool, isMovable);
    QFETCH(bool, isRepeated);
    QFETCH(double, pixelCount);
    const RasterTestTree tree = createTree(QSize(200, 150), createTiling(QRectF(0, 0, 40, 30), steps.x(), steps.y(), { Node::fill(QRectF(0, 0, 40, 30), red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    RasterPatternTestFactory factory;
    factory.isMovable = isMovable;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.shortcuts.setFlag(Settings::RepeatCells, isRepeated);
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(drawList.isValid() && !factory.drawings.empty());
    double sum = 0.0;
    for (const pdf::PDFRasterDrawing& drawing : factory.drawings)
    {
        QCOMPARE(drawing.isMoved, isMovable);
        sum += drawing.count * drawing.area.width() * drawing.area.height();
    }
    QVERIFY2(sum > 0.9 * pixelCount && sum < 1.2 * pixelCount, qPrintable(QString("%1, expected %2").arg(sum).arg(pixelCount)));
}

void RasterPatternTest::emptyPatterns()
{
    // Cells with nothing visible paint nothing, also as the fill of B; in a knockout group they do not erase either
    const QRectF rect(0, 0, 20, 12);
    const Tiling empty = createTiling(QRectF(0, 0, 4, 4), 6, 6, { Node::fill(QRectF(10, 10, 3, 3), red()) });
    RasterTestTree tree;
    tree.size = QSize(20, 12);
    const Node background = Node::fill(rect, blue());
    tree.children = { Node::group(true, true, { background, Node::fill(rect, red()).withTiling(empty), Node::fillStroke(QRectF(6, 4, 8, 4), 2.0, red(), red()).withTiling(empty) }) };
    const QString failure = tree.check(tree.createSettings(), 1e-6);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    // Nothing is asked for it
    RasterPatternTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterScene scene = tree.createScene();
    const pdf::PDFRasterDrawList drawList(scene, settings);
    const std::shared_ptr<const pdf::PDFRasterSource> source = factory.tilingSources.front();
    QVERIFY(source->getBounds().isEmpty());
    QVERIFY(source->isMovable());
    QCOMPARE(source->getWork(QRect(0, 0, 1000, 1000)), qint64(0));
    QCOMPARE(source->getMemorySize(128), qint64(0));
    QCOMPARE(source->getComponents(), pdf::PDFRasterComponents::Mask(0));
}

void RasterPatternTest::invalidPatterns()
{
    // Patterns, which the recorder never creates, paint nothing. The number out of the array is an error.
    const RasterTestTree tree = createTree(QSize(20, 12), createTiling(QRectF(0, 0, 4, 4), 6, 6, { Node::fill(QRectF(0, 0, 3, 3), red()) }));
    const pdf::PDFRasterScene scene = tree.createScene();
    const auto isNothingPainted = [&](const std::function<void(pdf::PDFRasterTiling&)>& change)
    {
        pdf::PDFRasterScene changedScene = scene;
        change(changedScene.tilings.front());
        const RasterTestTree::Image image = drawScene(changedScene, tree.createSettings());
        return image.errors.isEmpty() && std::all_of(image.values.cbegin() + 3, image.values.cend(), [](float value) { return value == 0.0f || value == 1.0f; }) && getValue(image, 20, 1, 1, 3) == 0.0;
    };
    QVERIFY(!isNothingPainted([](pdf::PDFRasterTiling&) { }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.cell = -1; }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.cell = 100; }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.xStep = 0.0; }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.yStep = 0.0; }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.boundingBox.setWidth(0.0); }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.boundingBox.setHeight(0.0); }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.matrix = QTransform(1, 1, 1, 1, 0, 0); }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.matrix = QTransform::fromTranslate(std::numeric_limits<double>::infinity(), 0.0); }));
    QVERIFY(isNothingPainted([](pdf::PDFRasterTiling& tiling) { tiling.matrix = QTransform::fromScale(1e-200, 1e-200); }));

    for (const int index : { -1, 1 })
    {
        pdf::PDFRasterScene changedScene = scene;
        getItem(changedScene, 0, 0).fill.pattern = index;
        const RasterTestTree::Image image = drawScene(changedScene, tree.createSettings());
        QCOMPARE(image.errors.size(), 1);
        QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
        QCOMPARE(getValue(image, 20, 1, 1, 3), 0.0);
    }
}

void RasterPatternTest::depthLimit()
{
    // Patterns in patterns: the cell of the first one has the depth 1
    Tiling tiling = createTiling(QRectF(0, 0, 20, 12), 20, 12, { Node::fill(QRectF(0, 0, 20, 12), red()) });
    for (int i = 0; i < 2; ++i)
    {
        tiling = createTiling(QRectF(0, 0, 20, 12), 20, 12, { Node::fill(QRectF(0, 0, 20, 12), red()).withTiling(tiling) });
    }
    const RasterTestTree tree = createTree(QSize(20, 12), tiling);
    Settings settings = tree.createSettings();
    settings.maximumDepth = 3;
    RasterTestTree::Image image = tree.draw(settings);
    QVERIFY(image.errors.isEmpty());
    QCOMPARE(getValue(image, 20, 5, 5, 3), 1.0);
    settings.maximumDepth = 2;
    image = tree.draw(settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
    QCOMPARE(getValue(image, 20, 5, 5, 3), 0.0);
}

void RasterPatternTest::cycle()
{
    // A cell painted by itself two times: it ends by the depth, or by the number of the lists
    const Node object = Node::fill(QRectF(0, 0, 20, 12), red());
    const RasterTestTree tree = createTree(QSize(20, 12), createTiling(QRectF(0, 0, 20, 12), 20, 12, { object, object }));
    pdf::PDFRasterScene scene = tree.createScene();
    scene.tilings.push_back(scene.tilings.front());
    for (const int index : { 0, 1 })
    {
        pdf::PDFRasterItem& item = getItem(scene, scene.tilings.front().cell, index);
        item.fill.type = pdf::PDFRasterPaint::Type::Tiling;
        item.fill.pattern = index;
    }
    Settings settings = tree.createSettings();
    settings.maximumDepth = 6;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(getValue(image, 20, 5, 5, 3), 0.0);

    settings.maximumDepth = 64;
    RasterPatternTestFactory factory;
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(!drawList.isValid());
    QVERIFY(!drawList.getErrors().isEmpty());
    // Each list costs 32 elements of 5 millions and asks for two sources
    QVERIFY2(factory.tilingSources.size() <= size_t(2 * (5000000 / 32 + 64)), qPrintable(QString::number(factory.tilingSources.size())));
}

void RasterPatternTest::workLimit()
{
    // The number of the cells in the bounds of the object times the time of a cell. An area of 100 x 100 pixels has
    // (100 / 1.7 + 1) * (100 / 1.3 + 1) = 4661.7 cells of 1.7 x 1.3 on the average. Without the period of 17 x 13 pixels, which costs nothing.
    const Tiling tiling = createTiling(QRectF(0, 0, 1.7, 1.3), 1.7, 1.3, { Node::fill(QRectF(0, 0, 1, 1), red()) });
    RasterTestTree tree = createTree(QSize(100, 100), tiling);
    RasterPatternTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterScene scene = tree.createScene();
    QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
    QCOMPARE(factory.tilingSources.front()->getWork(QRect(0, 0, 100, 100)), qint64(0));
    factory.tilingSources.clear();
    settings.shortcuts.setFlag(Settings::RepeatCells, false);
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(drawList.isValid());
    const qint64 work = factory.tilingSources.front()->getWork(QRect(0, 0, 100, 100));
    // A cell has one path with one part over one pixel, and it counts itself and its pixels
    const double elementWork = double(pdf::PDFRasterPreparation::ELEMENT_WORK);
    const double cellWork = 3.0 * elementWork + 1.0 + 1.7 * 1.3;
    QVERIFY2(std::abs(double(work) - 4661.7 * cellWork) < 2.0 * cellWork, qPrintable(QString::number(work)));
    // One of the cells is not limited
    const qint64 limitedWork = factory.tilingSources.front()->getLimitedWork(QRect(0, 0, 100, 100));
    QVERIFY2(std::abs(double(work - limitedWork) - cellWork) < 2.0, qPrintable(QString::number(limitedWork)));
    QCOMPARE(drawList.getLimitedWork(), limitedWork);
    // The object is one path over the picture
    QCOMPARE(drawList.getWork(), work + 2 * pdf::PDFRasterPreparation::ELEMENT_WORK + 100 * 100);
    // It grows with the area of the object, not of the picture
    QVERIFY(factory.tilingSources.front()->getWork(QRect(0, 0, 10, 10)) < work / 50);

    settings.maximumWork = limitedWork;
    QVERIFY(drawScene(scene, settings).errors.isEmpty());
    settings.maximumWork = limitedWork - 1;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
    QCOMPARE(getValue(image, 100, 50, 50, 3), 0.0);

    // The objects are limited together, those before the limit are painted
    tree.children = { Node::fill(QRectF(0, 0, 50, 100), red()).withTiling(tiling), Node::fill(QRectF(50, 0, 50, 100), red()).withTiling(tiling) };
    settings.maximumWork = limitedWork - 100;
    const RasterTestTree::Image halfImage = tree.draw(settings);
    QCOMPARE(halfImage.errors.size(), 1);
    QVERIFY(getValue(halfImage, 100, 20, 50, 3) > 0.0);
    QCOMPARE(getValue(halfImage, 100, 80, 50, 3), 0.0);

    // Steps near to zero: billions of cells are refused at once, a pattern with no real size too
    tree.children = { Node::fill(QRectF(0, 0, 100, 100), red()).withTiling(createTiling(QRectF(0, 0, 1e-5, 1e-5), 1e-5, 1e-5, { Node::fill(QRectF(0, 0, 1e-5, 1e-5), red()) })) };
    QCOMPARE(tree.draw(tree.createSettings()).errors.size(), 1);
    tree.children = { Node::fill(QRectF(0, 0, 100, 100), red()).withTiling(createTiling(QRectF(0, 0, 90, 90), 1e-6, 1e-6, { Node::fill(QRectF(0, 0, 80, 80), red()) })) };
    QCOMPARE(tree.draw(tree.createSettings()).errors.size(), 1);
    // A period of one pixel with a million of overlapping cells: it is not drawn for the period either
    tree.children = { Node::fill(QRectF(0, 0, 100, 100), red()).withTiling(createTiling(QRectF(0, 0, 99, 99), 0.0625, 0.0625, { Node::fill(QRectF(0, 0, 99, 99), red()) })) };
    settings = tree.createSettings();
    settings.maximumWork = qint64(1) << 29;
    QCOMPARE(tree.draw(settings).errors.size(), 1);
}

void RasterPatternTest::workOfPixels()
{
    // Cells of 200 x 200 pixels with the steps 7.3 (no period): (300 / 7.3 + 200 / 7.3) ^ 2 of them, each has its pixels, those of its element, and the time of a path
    // with one part and of itself.
    // A small file must not paint each pixel thousands of times without a limit.
    const RasterTestTree tree = createTree(QSize(300, 300), createTiling(QRectF(0, 0, 200, 200), 7.3, 7.3, { Node::fill(QRectF(0, 0, 200, 200), red()) }));
    RasterPatternTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.shortcuts.setFlag(Settings::RepeatCells, false);
    const pdf::PDFRasterScene scene = tree.createScene();
    QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
    const double elementWork = 3.0 * double(pdf::PDFRasterPreparation::ELEMENT_WORK);
    const auto isNear = [](qint64 value, double expected) { return std::abs(double(value) - expected) <= 1.0 + 1e-9 * expected; };
    QVERIFY(isNear(factory.tilingSources.front()->getWork(QRect(0, 0, 300, 300)), (std::pow(500.0 / 7.3, 2.0) + 1.0) * (elementWork + 200 * 200 + 200 * 200)));
    // Only the pixels of the object count
    QVERIFY(isNear(factory.tilingSources.front()->getWork(QRect(0, 0, 100, 100)), (std::pow(300.0 / 7.3, 2.0) + 1.0) * (elementWork + 200 * 200 + 100 * 100)));

    // The cells larger than the picture too: 4 visible places, the largest is 200 x 200 pixels
    const RasterTestTree largeTree = createTree(QSize(300, 300), createTiling(QRectF(0, 0, 1000, 1000), 1000, 1000, { Node::fill(QRectF(0, 0, 1000, 1000), red()) }, QPointF(100, 100)));
    factory.tilingSources.clear();
    QVERIFY(pdf::PDFRasterDrawList(largeTree.createScene(), settings).isValid());
    const double placeCount = std::pow(1300.0 / 1000.0, 2.0) + 1.0;
    QVERIFY(isNear(factory.tilingSources.front()->getWork(QRect(0, 0, 300, 300)), placeCount * (elementWork + 200 * 200 + 300 * 300)));

    // An hour of the drawing is refused at once
    const RasterTestTree hostileTree = createTree(QSize(3000, 3000), createTiling(QRectF(0, 0, 2990, 2990), 11.3, 11.3, { Node::fill(QRectF(0, 0, 2990, 2990), red()) }));
    settings = hostileTree.createSettings();
    const pdf::PDFRasterDrawList drawList(hostileTree.createScene(), settings);
    QCOMPARE(drawList.getElementCount(), 0);
    QCOMPARE(drawList.getErrors().size(), 1);
}

void RasterPatternTest::nestedWork()
{
    // The work of patterns in patterns is multiplied: 10 x 10 cells of 10 x 10 cells of 10 x 10 cells are a million
    Tiling tiling = createTiling(QRectF(0, 0, 1.01, 1.01), 1.01, 1.01, { Node::fill(QRectF(0, 0, 1, 1), red()) });
    tiling = createTiling(QRectF(0, 0, 10.1, 10.1), 10.1, 10.1, { Node::fill(QRectF(0, 0, 10, 10), red()).withTiling(tiling) });
    const RasterTestTree tree = createTree(QSize(100, 100), tiling);
    RasterPatternTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    QVERIFY(drawList.isValid());
    QCOMPARE(factory.tilingSources.size(), size_t(2));
    // The inner one is created first by the list of the outer one, but it is stored when it is finished: the last one is the outer one
    const qint64 innerWork = factory.tilingSources.front()->getWork(QRect(0, 0, 10, 10));
    const qint64 work = factory.tilingSources.back()->getWork(QRect(0, 0, 100, 100));
    QVERIFY2(innerWork >= 100 * 3 * pdf::PDFRasterPreparation::ELEMENT_WORK, qPrintable(QString::number(innerWork)));
    QVERIFY2(work >= 100 * innerWork && work <= 125 * innerWork, qPrintable(QString("%1 %2").arg(work).arg(innerWork)));
    QVERIFY(drawList.getWork() > work);
    // Also the limited work: one drawing of the outer cell has the inner ones
    const qint64 limitedWork = factory.tilingSources.back()->getLimitedWork(QRect(0, 0, 100, 100));
    QVERIFY(limitedWork < work && limitedWork > work - innerWork);

    // A pattern whose cell is as large as the page is not limited, but the pattern in it is
    const RasterTestTree pageTree = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 200, 200), 1000, 1000, { Node::fill(QRectF(0, 0, 200, 200), red()).withTiling(createTiling(QRectF(0, 0, 1.01, 1.01), 1.01, 1.01, { Node::fill(QRectF(0, 0, 1, 1), red()) })) }));
    factory.tilingSources.clear();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList pageList(pageTree.createScene(), settings);
    QVERIFY(pageList.isValid());
    const qint64 repeatedWork = factory.tilingSources.front()->getLimitedWork(QRect(0, 0, 100, 100));
    QVERIFY(repeatedWork > 0);
    QCOMPARE(pageList.getLimitedWork(), repeatedWork);
}

void RasterPatternTest::preparationBudget()
{
    // The work and the memory are taken together, or nothing
    Settings settings;
    settings.maximumPreparationWork = 100;
    settings.maximumPreparationMemory = 1000;
    pdf::PDFRasterPreparation preparation(settings);
    QVERIFY(preparation.takeBudget(60, 400));
    QVERIFY(!preparation.takeBudget(41, 100));
    QVERIFY(!preparation.takeBudget(10, 601));
    QCOMPARE(preparation.remainingWork, qint64(40));
    QCOMPARE(preparation.remainingMemory, qint64(600));
    QVERIFY(preparation.takeBudget(40, 600));
    QVERIFY(preparation.takeBudget(0, 0));
    QVERIFY(!preparation.takeBudget(1, 0));

    // A source over the budget reports it, the error is there once. The cells have the budget of the page.
    struct Factory : public pdf::PDFRasterContentFactory
    {
        virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
        {
            if (request.item->fill.type == pdf::PDFRasterPaint::Type::Shading)
            {
                takenCount += request.takeBudget(0, 1000) ? 1 : 0;
                ++requestCount;
            }
            return PDFRasterContentFactory::createSource(request);
        }
        mutable int takenCount = 0;
        mutable int requestCount = 0;
    };
    RasterTestTree tree = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 11, 11), 11.3, 11.3, { Node::fill(QRectF(1, 1, 7, 7), red()) }));
    Node shaded = Node::fill(QRectF(0, 0, 5, 5), red());
    tree.children = { shaded, tree.children.front(), shaded, shaded };
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, 0, 0));
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    setSource(getItem(scene, 0, 2));
    setSource(getItem(scene, 0, 3));
    // Different shadings, else they would have one source. The memory is enough for three of them.
    scene.shadings.resize(4);
    getItem(scene, scene.tilings.front().cell, 0).fill.pattern = 1;
    getItem(scene, 0, 2).fill.pattern = 2;
    getItem(scene, 0, 3).fill.pattern = 3;
    Factory factory;
    settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.maximumPreparationMemory = 3999;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(factory.requestCount >= 4);
    QCOMPARE(factory.takenCount, 3);
    const QList<pdf::PDFRenderError> errors = drawList.getErrors();
    QCOMPARE(std::count_if(errors.cbegin(), errors.cend(), [](const pdf::PDFRenderError& error) { return error.message.contains("too complex"); }), qsizetype(1));

    // Without the memory for the period, the cells are drawn and nothing is reported. The period of 9 x 7 pixels has rows of 9 + 64, five planes of
    // the colors in RGB with the shape and the alpha.
    const RasterTestTree periodTree = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 9, 7), 9, 7, { Node::fill(QRectF(1, 1, 5, 5), red(), Mode::Normal, 0.5) }));
    settings = periodTree.createSettings();
    settings.tileSize = 64;
    const RasterTestTree::Image expected = periodTree.draw(settings);
    for (const qint64 memory : { qint64(5 * 4 * 7 * 73), qint64(5 * 4 * 7 * 73 - 1) })
    {
        RasterPatternTestFactory tilingFactory;
        settings.sourceFactory = &tilingFactory;
        settings.maximumPreparationMemory = memory;
        const pdf::PDFRasterDrawList periodList(periodTree.createScene(), settings);
        QVERIFY(periodList.isValid() && periodList.getErrors().isEmpty());
        QCOMPARE(tilingFactory.tilingSources.front()->getWork(QRect(0, 0, 100, 100)) == 0, memory == qint64(5 * 4 * 7 * 73));
        const QString failure = compareImages(periodTree.draw(settings), expected, 100, 1e-6);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }

    // The same with cells that cannot be moved: those prepared for the period are replaced by those of the whole picture, each one is painted once
    pdf::PDFRasterScene fixedScene = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 9, 7), 9, 7, { Node::fill(QRectF(1, 1, 5, 5), red(), Mode::Normal, 0.5), Node::fill(QRectF(6, 1, 2, 2), red()) })).createScene();
    setSource(getItem(fixedScene, fixedScene.tilings.front().cell, 1));
    std::vector<RasterTestTree::Image> images;
    for (const qint64 memory : { qint64(1) << 28, qint64(5 * 4 * 7 * 73 - 1) })
    {
        RasterPatternTestFactory fixedFactory;
        fixedFactory.isMovable = false;
        settings.sourceFactory = &fixedFactory;
        settings.maximumPreparationMemory = memory;
        images.push_back(drawScene(fixedScene, settings));
        QVERIFY(std::abs(getValue(images.back(), 100, 3, 3, 3) - 0.5) < 1e-5 && std::abs(getValue(images.back(), 100, 84, 73, 3) - 0.5) < 1e-5);
    }
    const QString fixedFailure = compareImages(images[0], images[1], 100, 1e-5);
    QVERIFY2(fixedFailure.isEmpty(), qPrintable(fixedFailure));
}

void RasterPatternTest::placeLimit()
{
    // A cell prepared for each place: half of the elements of the page can be used for it
    const RasterTestTree tree = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 4, 4), 5.1, 5.1, { Node::fill(QRectF(0, 0, 4, 4), red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    RasterPatternTestFactory factory;
    factory.isMovable = false;
    Settings settings = tree.createSettings();
    settings.shortcuts.setFlag(Settings::RepeatCells, false);
    settings.sourceFactory = &factory;
    // 20 x 20 places with 32 for the list and 1 for its item, twice; the estimate is a little larger
    settings.maximumElementCount = 2 * 400 * 33 * 2;
    QVERIFY(drawScene(scene, settings).errors.isEmpty());
    QCOMPARE(factory.sourceCount, 401);

    factory.sourceCount = 0;
    settings.maximumElementCount = 2 * 400 * 33;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(factory.sourceCount, 1);
    QCOMPARE(getValue(image, 100, 1, 1, 3), 0.0);
}

void RasterPatternTest::canceledPreparation()
{
    const RasterTestTree tree = createTree(QSize(100, 100), createTiling(QRectF(0, 0, 14, 14), 15.1, 15.1, std::vector<Node>(5, Node::fill(QRectF(0, 0, 4, 4), red()))));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    for (const bool isMovable : { true, false })
    {
        RasterPatternTestFactory factory;
        factory.isMovable = isMovable;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const RasterPatternTestControl never(1 << 30);
        settings.operationControl = &never;
        QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
        QVERIFY(never.count > (isMovable ? 5 : 200));
        for (int question = 1; question <= never.count; question += isMovable ? 1 : 37)
        {
            const RasterPatternTestControl control(question);
            settings.operationControl = &control;
            const pdf::PDFRasterDrawList drawList(scene, settings);
            QVERIFY(!drawList.isValid());
            QVERIFY(drawList.getErrors().isEmpty());
            QVERIFY(control.count <= question + 4);
        }
    }
}

void RasterPatternTest::canceledDrawing()
{
    // The cells of one tile ask for the cancellation, the tile is not given to the sink then
    struct CountingSink : public pdf::PDFRasterSink
    {
        virtual qint64 getMemorySize(int tileSize) const override { Q_UNUSED(tileSize); return 0; }
        virtual void addTile(const pdf::PDFRasterTile& tile) override { Q_UNUSED(tile); ++count; }
        int count = 0;
    };

    const RasterTestTree tree = createTree(QSize(64, 64), createTiling(QRectF(0, 0, 4, 4), 4.13, 4.13, { Node::fill(QRectF(0, 0, 3, 3), red()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    setSource(getItem(scene, scene.tilings.front().cell, 0));
    for (const bool isMovable : { true, false })
    {
        RasterPatternTestFactory factory;
        factory.isMovable = isMovable;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        settings.tileSize = 64;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        CountingSink sink;
        pdf::PDFTileRenderer renderer(drawList, sink);
        const RasterPatternTestControl never(1 << 30);
        QVERIFY(renderer.drawTile(0, &never));
        QCOMPARE(sink.count, 1);
        // 16 x 16 cells, a question for 16 of them at least
        QVERIFY2(never.count >= 16, qPrintable(QString::number(never.count)));
        const int cellCount = factory.drawnCount;
        QCOMPARE(cellCount, 256);

        factory.drawnCount = 0;
        const RasterPatternTestControl control(2);
        QVERIFY(!renderer.drawTile(0, &control));
        QCOMPARE(sink.count, 1);
        QVERIFY2(factory.drawnCount <= 32, qPrintable(QString::number(factory.drawnCount)));

        // The renderer can draw again
        QVERIFY(renderer.drawTile(0));
        QCOMPARE(sink.count, 2);
    }
}

void RasterPatternTest::memoryOfOverlappingCells()
{
    // The sum of the cells and one cell. Rows of cells painted over each other need the planes of a row, and cells that see what is under them those of
    // the backdrop: three colors, the alpha and the shape.
    constexpr int TILE_SIZE = 64;
    constexpr qint64 GROUP_SIZE = 5 * TILE_SIZE * TILE_SIZE * qint64(sizeof(float));
    for (const Mode mode : { Mode::Normal, Mode::Multiply })
    {
        std::vector<qint64> sizes;
        for (const QSizeF& box : { QSizeF(8, 8), QSizeF(8, 11), QSizeF(11, 8), QSizeF(11, 11) })
        {
            RasterTestTree tree = createTree(QSize(100, 100), createTiling(QRectF(QPointF(0, 0), box), 8.3, 8.3, { Node::fill(QRectF(1, 1, 5, 5), red(), mode, 0.5) }));
            tree.children.insert(tree.children.begin(), Node::fill(QRectF(0, 0, 50, 50), blue()));
            const RasterPatternTestFactory factory;
            Settings settings = tree.createSettings();
            settings.sourceFactory = &factory;
            QVERIFY(pdf::PDFRasterDrawList(tree.createScene(), settings).isValid());
            QCOMPARE(factory.tilingSources.size(), size_t(1));
            sizes.push_back(factory.tilingSources.front()->getMemorySize(TILE_SIZE));
        }
        const qint64 backdropSize = mode == Mode::Normal ? 0 : GROUP_SIZE;
        QCOMPARE(sizes[1] - sizes[0], GROUP_SIZE + backdropSize);
        QCOMPARE(sizes[2] - sizes[0], GROUP_SIZE + backdropSize);
        QCOMPARE(sizes[3] - sizes[0], backdropSize);
    }
}

void RasterPatternTest::memory()
{
    // The memory of a pattern depends on the tile, not on the size of the picture, of the cell or on the number of the cells
    std::vector<qint64> sizes;
    for (const int size : { 300, 5000 })
    {
        for (const double step : { 3.3, 200.7 })
        {
            const RasterTestTree tree = createTree(QSize(size, size), createTiling(QRectF(0, 0, step, step), step, step, { Node::fill(QRectF(0, 0, step / 2, step / 2), red(), Mode::Multiply, 0.5) }));
            sizes.push_back(pdf::PDFRasterDrawList(tree.createScene(), tree.createSettings()).getMemorySize());
        }
    }
    QCOMPARE(sizes[0], sizes[1]);
    QCOMPARE(sizes[0], sizes[2]);
    QCOMPARE(sizes[0], sizes[3]);
    QVERIFY2(sizes[0] < 8 * 1024 * 1024, qPrintable(QString::number(sizes[0])));
}

void RasterPatternTest::sameBits()
{
    // The same bits for every size of the tiles and for a part of the picture; the patterns have different matrices, also with a part of a pixel, with a
    // rotation and a skew, so all ways of the drawing are here
    const std::vector<QTransform> matrices = { QTransform(), QTransform(1.0, 0.0, 0.0, 1.0, 0.3, 0.7), QTransform(1.31, 0.0, 0.0, 0.87, -3.3, 2.1), QTransform(0.8, 0.6, -0.6, 0.8, 5.0, 1.0),
                                               QTransform(1.0, 0.4, 0.3, -1.2, 0.0, 0.0), QTransform(0.0, 1.0, 1.0, 0.0, 0.0, 0.0), QTransform(1.5, 0.0, 0.0, 1.25, 0.0, 0.0), QTransform(9.0, 0.5, 0.2, 8.0, 3.0, 4.0) };
    for (size_t i = 0; i < 3 * matrices.size(); ++i)
    {
        RasterTestTreeGenerator generator(700 + quint64(i));
        generator.setNested(i % 2 == 0, true);
        const QSize size(300, 150);
        RasterTestTree tree = generator.create(Model(i % 3), size, 2, 4);
        pdf::PDFRasterScene scene = tree.createScene();
        for (pdf::PDFRasterTiling& tiling : scene.tilings)
        {
            tiling.matrix = matrices[i % matrices.size()] * tiling.matrix;
        }
        Settings settings = tree.createSettings();
        settings.tileSize = 256;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QVERIFY2(image.errors.isEmpty(), qPrintable(image.errors.isEmpty() ? QString() : image.errors.front().message));
        for (const int tileSize : { 64, 128 })
        {
            settings.tileSize = tileSize;
            QVERIFY2(isSame(drawScene(scene, settings).values, image.values), qPrintable(QString("Tree %1, tile %2").arg(i).arg(tileSize)));
        }

        const pdf::PDFRasterDrawList drawList(scene, settings);
        pdf::PDFRasterFloatSink sink(drawList);
        pdf::PDFTileRenderer renderer(drawList, sink);
        const QRect part(128, 0, 128, 128);
        QVERIFY(renderer.draw(part));
        for (int y = part.top(); y <= part.bottom(); ++y)
        {
            const size_t offset = size_t(y * size.width() + part.left()) * size_t(image.channelCount);
            QVERIFY(std::memcmp(sink.getValues().data() + offset, image.values.data() + offset, size_t(part.width()) * size_t(image.channelCount) * sizeof(float)) == 0);
        }
    }
}

QTEST_MAIN(RasterPatternTest)

#include "tst_rasterpatterntest.moc"
