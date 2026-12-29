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

// The tiles of the new transparency renderer (PDFTileRenderer), its draw list and its sinks: the same bits for every division of the
// picture, the items that cannot be drawn yet, the sources of colors, the limits against hostile scenes, rounding of the sinks, and the
// synthetic pages of the test base.
//
//     PDF4QT_RASTER_RANDOM_COUNT=<n>, PDF4QT_RASTER_RANDOM_SEED=<n>|time      a longer run of the random pages

#include <QtTest>

#include <QPolygonF>

#include "pdfoperationcontrol.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"
#include "rastertestcatalog.h"
#include "rastertestdrawer.h"
#include "rastertesttree.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <latch>
#include <limits>
#include <memory>
#include <thread>

using namespace pdftest;

/// Color that changes with the pixel: the red is x / 64, the green y / 64 and the blue 0.5
class TileRendererTestSource : public pdf::PDFRasterSource
{
public:
    explicit TileRendererTestSource(bool isShape, bool isOpacity, int* rowCounter = nullptr) : m_isShape(isShape), m_isOpacity(isOpacity), m_rowCounter(rowCounter) { }

    virtual pdf::PDFRasterComponents::Mask getComponents() const override { return 7; }
    virtual bool hasShape() const override { return m_isShape; }
    virtual bool hasOpacity() const override { return m_isOpacity; }
    virtual bool hasAlpha() const override { return false; }

    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        if (m_rowCounter)
        {
            ++*m_rowCounter;
        }
        for (int y = 0; y < rows.area.height(); ++y)
        {
            // Up to the next multiple of 16
            for (int x = 0; x < (rows.area.width() + 15) / 16 * 16; ++x)
            {
                const qsizetype index = qsizetype(y) * rows.rowLength + x;
                const int pixelX = rows.area.left() + x;
                rows.colors[0][index] = 1.0f - float(pixelX) / 64.0f;
                rows.colors[1][index] = 1.0f - float(rows.area.top() + y) / 64.0f;
                rows.colors[2][index] = 0.5f;
                if (rows.shape)
                {
                    rows.shape[index] = getShape(pixelX);
                }
                if (rows.opacity)
                {
                    rows.opacity[index] = getOpacity(pixelX);
                }
            }
        }
    }

    /// Every fourth column is missing, the next one is a half
    static float getShape(int x) { return x % 4 == 0 ? 0.0f : x % 4 == 1 ? 0.5f : 1.0f; }
    static float getOpacity(int x) { return x % 2 == 0 ? 0.25f : 0.75f; }

private:
    bool m_isShape;
    bool m_isOpacity;
    int* m_rowCounter;
};

/// A mask with the value x / 64, or zero, or one
class TileRendererTestMask : public pdf::PDFRasterMask
{
public:
    explicit TileRendererTestMask(pdf::PDFRasterFill fill, int* counter = nullptr) : m_fill(fill), m_counter(counter) { }

    virtual qint64 getMemorySize(int tileSize) const override { return 500 * tileSize; }

    virtual pdf::PDFRasterFill getValues(const pdf::PDFRasterPlane& plane, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        if (m_counter)
        {
            ++*m_counter;
        }
        for (int y = plane.area.top(); y <= plane.area.bottom() && m_fill == pdf::PDFRasterFill::Partial; ++y)
        {
            for (int x = 0; x < plane.area.width(); ++x)
            {
                plane.getRow(y)[x] = float(plane.area.left() + x) / 64.0f;
            }
        }
        return m_fill;
    }

private:
    pdf::PDFRasterFill m_fill;
    int* m_counter;
};

class TileRendererTestFactory : public pdf::PDFRasterSourceFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        lastRequest = request;
        return std::make_shared<TileRendererTestSource>(isShape, isOpacity, &rowCount);
    }

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        lastMaskRequest = request;
        ++maskCount;
        return std::make_shared<TileRendererTestMask>(maskFill, &maskTileCount);
    }

    bool isShape = false;
    bool isOpacity = false;
    pdf::PDFRasterFill maskFill = pdf::PDFRasterFill::Partial;
    mutable Request lastRequest;
    mutable MaskRequest lastMaskRequest;
    mutable int maskCount = 0;
    mutable int maskTileCount = 0;
    mutable int rowCount = 0;
};

/// Cancels after some questions
class TileRendererTestControl : public pdf::PDFOperationControl
{
public:
    explicit TileRendererTestControl(int allowedCount) : m_allowedCount(allowedCount) { }

    virtual bool isOperationCanceled() const override { return ++m_count > m_allowedCount; }

private:
    int m_allowedCount;
    mutable int m_count = 0;
};

class TileRendererTest : public QObject
{
    Q_OBJECT

private slots:
    void sameBitsForAllTiles_data();
    void sameBitsForAllTiles();
    void sameBitsInMoreThreads();
    void partOfPicture();
    void tilesOfList();
    void manyElements_data();
    void manyElements();
    void fewElementsOfManyTiles();
    void shapesBesideTile();
    void groupsWithoutElementsInTile();
    void clipOfLargeGroup();
    void coveredElementsAreSkipped();
    void unfinishedItems_data();
    void unfinishedItems();
    void unfinishedPartsOfItems();
    void overprintWithoutEffect();
    void sourceOfColors_data();
    void sourceOfColors();
    void softMask_data();
    void softMask();
    void processColorants();
    void colorantNone();
    void grayIsBlackInk();
    void deviceSpaceOfNearestProfile();
    void intentOfPage();
    void colorsWithoutProfiles();
    void visibleBox();
    void limits();
    void invalidParameters();
    void hostileScene();
    void spaceLimit();
    void memoryOfSources();
    void canceledPreparation();
    void cyclicGroup();
    void cancellation();
    void imageSinkRounding();
    void imageSinkPaper();
    void imageSinkTiles();
    void imageSinkConversion();
    void imageSinkOfInvalidList();

    // Pages: the recorder, the rasterizer and the compositor together
    void catalog_data();
    void catalog();
    void catalogPairs_data();
    void catalogPairs();
    void catalogIsDrawn();
    void randomPages_data();
    void randomPages();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Settings = pdf::PDFRasterDrawListSettings;

    static RasterSourceColor red() { return RasterSourceColor::rgb(1.0, 0.0, 0.0); }

    static bool isSame(const std::vector<float>& left, const std::vector<float>& right)
    {
        return left.size() == right.size() && std::memcmp(left.data(), right.data(), left.size() * sizeof(float)) == 0;
    }

    static std::array<float, 4> getPixel(const RasterTestTree::Image& image, int width, int x, int y)
    {
        std::array<float, 4> pixel = { };
        std::copy_n(image.values.cbegin() + (qsizetype(y) * width + x) * 4, 4, pixel.begin());
        return pixel;
    }

    static RasterTestTree::Image drawScene(const pdf::PDFRasterScene& scene, const Settings& settings)
    {
        const pdf::PDFRasterDrawList drawList(scene, settings);
        pdf::PDFRasterFloatSink sink(drawList);
        pdf::PDFTileRenderer renderer(drawList, sink);
        renderer.draw(QRect(QPoint(0, 0), settings.size));
        return RasterTestTree::Image{ sink.getChannelCount(), sink.getValues(), drawList.getErrors() };
    }

    static const RasterTestTileDrawer& getDrawer(int kind)
    {
        static const RasterTestTileDrawer paper(RasterTestImage::Kind::Paper);
        static const RasterTestTileDrawer pageGroup(RasterTestImage::Kind::PageGroup);
        return kind == int(RasterTestImage::Kind::Paper) ? paper : pageGroup;
    }
};

void TileRendererTest::sameBitsForAllTiles_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("shortcuts");
    QTest::newRow("gray") << 0 << int(Settings::AllShortcuts);
    QTest::newRow("RGB") << 1 << int(Settings::AllShortcuts);
    QTest::newRow("CMYK") << 2 << int(Settings::AllShortcuts);
    QTest::newRow("CMYK, no shortcut") << 2 << int(Settings::NoShortcut);
}

void TileRendererTest::sameBitsForAllTiles()
{
    QFETCH(int, space);
    QFETCH(int, shortcuts);

    // The width is not a multiple of the tiles, nor of 16
    for (quint64 seed = 1; seed <= 12; ++seed)
    {
        const RasterTestTree tree = RasterTestTreeGenerator(seed).create(RasterColorSpace::Model(space), QSize(333, 181), 4, 5);
        Settings settings = tree.createSettings();
        settings.shortcuts = Settings::Shortcuts(shortcuts);
        settings.tileSize = 256;
        const RasterTestTree::Image image = tree.draw(settings);
        QVERIFY(std::all_of(image.values.cbegin(), image.values.cend(), [](float value) { return value >= -1e-5f && value <= 1.0f + 1e-5f; }));
        for (const int tileSize : { 64, 128 })
        {
            settings.tileSize = tileSize;
            QVERIFY2(isSame(tree.draw(settings).values, image.values), qPrintable(QString("Seed %1, tiles %2\n%3").arg(seed).arg(tileSize).arg(tree.toString())));
        }
    }
}

void TileRendererTest::sameBitsInMoreThreads()
{
    // Enough work for each tile that the threads really run at once
    RasterTestTree tree = RasterTestTreeGenerator(1).create(RasterColorSpace::Model::CMYK, QSize(400, 300), 4, 6);
    for (quint64 seed = 2; seed <= 20; ++seed)
    {
        const RasterTestTree other = RasterTestTreeGenerator(seed).create(RasterColorSpace::Model::CMYK, tree.size, 4, 6);
        tree.children.insert(tree.children.end(), other.children.cbegin(), other.children.cend());
    }
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    pdf::PDFRasterFloatSink expected(drawList);
    pdf::PDFTileRenderer(drawList, expected).draw(QRect(QPoint(0, 0), settings.size));

    // Each thread has its own renderer. All of them draw the whole picture at once, each in another order of the tiles.
    constexpr int THREADS = 4;
    constexpr int ROUNDS = 5;
    std::vector<std::unique_ptr<pdf::PDFRasterFloatSink>> sinks;
    for (int thread = 0; thread < THREADS; ++thread)
    {
        sinks.push_back(std::make_unique<pdf::PDFRasterFloatSink>(drawList));
    }
    std::latch start(THREADS);
    std::vector<std::thread> threads;
    for (int thread = 0; thread < THREADS; ++thread)
    {
        threads.emplace_back([&drawList, &start, &sink = *sinks[size_t(thread)], thread]()
        {
            pdf::PDFTileRenderer renderer(drawList, sink);
            start.arrive_and_wait();
            const int tileCount = drawList.getTileCount();
            for (int i = 0; i < ROUNDS * tileCount; ++i)
            {
                renderer.drawTile((thread % 2 == 0 ? i + thread * 5 : ROUNDS * tileCount - 1 - i) % tileCount);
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

void TileRendererTest::partOfPicture()
{
    RasterTestTree tree = RasterTestTreeGenerator(3).create(RasterColorSpace::Model::RGB, QSize(300, 200), 3, 6);
    tree.children.insert(tree.children.begin(), Node::fill(QRectF(0, 0, 300, 200), RasterSourceColor::gray(0.5)));
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    const RasterTestTree::Image whole = tree.draw(settings);

    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    QVERIFY(renderer.draw(QRect(70, 60, 100, 70)));

    // The part lies in the columns 64 - 191 and the rows 0 - 191 of the tiles
    const std::vector<float>& values = sink.getValues();
    const std::vector<float> zeros(300 * 4, 0.0f);
    for (int y = 0; y < 200; ++y)
    {
        const size_t row = size_t(y) * 300 * 4;
        const bool isRowDrawn = y < 192;
        QCOMPARE(std::memcmp(values.data() + row, zeros.data(), 64 * 4 * sizeof(float)), 0);
        QCOMPARE(std::memcmp(values.data() + row + 64 * 4, isRowDrawn ? whole.values.data() + row + 64 * 4 : zeros.data(), 128 * 4 * sizeof(float)), 0);
        QCOMPARE(std::memcmp(values.data() + row + 192 * 4, zeros.data(), 108 * 4 * sizeof(float)), 0);
    }
}

void TileRendererTest::tilesOfList()
{
    RasterTestTree tree;
    tree.size = QSize(300, 129);
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
    QVERIFY(drawList.isValid());
    QCOMPARE(drawList.getTileCount(), 6);
    QCOMPARE(drawList.getTileRect(0), QRect(0, 0, 128, 128));
    QCOMPARE(drawList.getTileRect(5), QRect(256, 128, 44, 1));
    QCOMPARE(drawList.getTiles(QRect(127, 0, 2, 128)), (std::vector<int>{ 0, 1 }));
    QCOMPARE(drawList.getTiles(QRect(-50, 128, 1000, 1000)), (std::vector<int>{ 3, 4, 5 }));
    QVERIFY(drawList.getTiles(QRect(300, 0, 10, 10)).empty());

    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    QVERIFY(renderer.drawTile(5));
    QVERIFY(!renderer.drawTile(6));
    QVERIFY(!renderer.drawTile(-1));
}

void TileRendererTest::manyElements_data()
{
    QTest::addColumn<bool>("isGroup");
    QTest::addColumn<QRect>("box");
    QTest::newRow("page") << false << QRect(0, 0, 640, 240);
    QTest::newRow("group") << true << QRect(0, 0, 640, 240);
    QTest::newRow("visible box") << false << QRect(150, 70, 200, 100);
}

void TileRendererTest::manyElements()
{
    QFETCH(bool, isGroup);
    QFETCH(QRect, box);

    // 40 x 30 squares, over them large rectangles between every 300 squares. The elements of a tile come from its list and from
    // the list of the large ones, in the right order.
    RasterTestTree tree;
    tree.size = QSize(640, 240);
    std::vector<int> expected(640 * 240, -1);
    std::vector<Node> nodes;
    const auto getColor = [](int index) { return std::array<double, 3>{ (index % 10) / 10.0, (index / 10 % 10) / 10.0, (index / 100 % 10) / 10.0 }; };
    const auto addRect = [&nodes, &expected, &getColor, &box](const QRect& rect)
    {
        const int index = int(nodes.size());
        const std::array<double, 3> color = getColor(index);
        nodes.push_back(Node::fill(QRectF(rect), RasterSourceColor::rgb(color[0], color[1], color[2])));
        const QRect visibleRect = rect.intersected(box);
        for (int y = visibleRect.top(); y <= visibleRect.bottom(); ++y)
        {
            std::fill_n(expected.begin() + qsizetype(y) * 640 + visibleRect.left(), visibleRect.width(), index);
        }
    };
    for (int i = 0; i < 1200; ++i)
    {
        addRect(QRect(i % 40 * 8 + 1, i / 40 * 8 + 1, 6, 6));
        if (i % 300 == 150)
        {
            addRect(QRect(i / 10, i / 20, 480 - i / 10, 200 - i / 20));
        }
    }
    tree.children = isGroup ? std::vector<Node>{ Node::group(true, false, nodes).withAlpha(0.5) } : nodes;
    pdf::PDFRasterScene scene = tree.createScene();
    scene.pageBox = QRectF(box);

    for (const int tileSize : { 64, 128 })
    {
        Settings settings = tree.createSettings();
        settings.tileSize = tileSize;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        QVERIFY(drawList.getGroup(isGroup ? 1 : 0).firstBin >= 0);
        const RasterTestTree::Image image = drawScene(scene, settings);
        for (int y = 0; y < 240; ++y)
        {
            for (int x = 0; x < 640; ++x)
            {
                const std::array<float, 4> pixel = getPixel(image, 640, x, y);
                const int index = expected[size_t(y) * 640 + size_t(x)];
                QCOMPARE(pixel[3], index < 0 ? 0.0f : isGroup ? 0.5f : 1.0f);
                for (size_t i = 0; i < 3 && index >= 0; ++i)
                {
                    QVERIFY(std::abs(double(pixel[i]) - getColor(index)[i]) < 1e-6);
                }
            }
        }
    }
}

void TileRendererTest::fewElementsOfManyTiles()
{
    // 40 elements in 441 tiles: they are searched for each tile, the bins would need more memory than the elements
    RasterTestTree tree;
    tree.size = QSize(1300, 1300);
    for (int i = 0; i < 40; ++i)
    {
        tree.children.push_back(Node::fill(QRectF(i * 32, i * 32, 8, 8), red()));
    }
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    QCOMPARE(pdf::PDFRasterDrawList(tree.createScene(), settings).getGroup(0).firstBin, -1);
    const RasterTestTree::Image image = tree.draw(settings);
    for (int i = 0; i < 40; ++i)
    {
        QCOMPARE(getPixel(image, 1300, i * 32 + 4, i * 32 + 4)[3], 1.0f);
        QCOMPARE(getPixel(image, 1300, i * 32 + 12, i * 32 + 4)[3], 0.0f);
    }
}

void TileRendererTest::shapesBesideTile()
{
    // The bounds of an L of two rectangles contain the last one of four tiles, but nothing is in it. The L is a clip of a text and
    // of a group, and a glyph (filled, and filled and stroked).
    const auto createGeometry = []()
    {
        return RasterTestTree::createGeometry({ QRectF(0, 0, 128, 20), QRectF(0, 20, 20, 108) });
    };
    const auto isInside = [](int x, int y) { return x < 128 && y < 128 && (x < 20 || y < 20); };
    const QRectF rect(0, 0, 140, 140);
    for (int variant = 0; variant < 4; ++variant)
    {
        RasterTestTree tree;
        tree.size = QSize(140, 140);
        const Node text = Node::text({ rect, rect }, red()).withAlpha(0.5);
        Node strokedText = Node::text({ rect }, red());
        strokedText.type = Node::Type::TextFillStroke;
        strokedText.strokeColor = red();
        strokedText.lineWidth = 0.01;
        tree.children = { variant == 1 ? Node::group(true, false, { text, text }).withAlpha(0.5) : variant == 3 ? strokedText : text };
        pdf::PDFRasterScene scene = tree.createScene();
        pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[0].items[0])];
        if (variant <= 1)
        {
            pdf::PDFRasterClipNode clip;
            clip.type = pdf::PDFRasterClipNode::Type::Path;
            clip.path = createGeometry();
            scene.clips.push_back(std::move(clip));
            item.state.clip = 1;
        }
        else
        {
            for (pdf::PDFRasterGlyph& glyph : item.glyphs)
            {
                glyph.outline = createGeometry();
            }
        }

        Settings settings = tree.createSettings();
        settings.tileSize = 64;
        const RasterTestTree::Image image = drawScene(scene, settings);
        const float alpha = variant == 1 ? 0.375f : variant == 3 ? 1.0f : 0.5f;     // Two times 0.5 over each other are 0.75, half of it
        for (int y = 0; y < 140; ++y)
        {
            for (int x = 0; x < 140; ++x)
            {
                // The thin stroke reaches to the next pixel
                const bool isEdge = variant == 3 && (isInside(x - 1, y) != isInside(x, y) || isInside(x, y - 1) != isInside(x, y) || isInside(x - 1, y - 1) != isInside(x, y));
                QVERIFY2(isEdge || std::abs(getPixel(image, 140, x, y)[3] - (isInside(x, y) ? alpha : 0.0f)) < 1e-6f, qPrintable(QString("Variant %1, pixel (%2, %3): %4").arg(variant).arg(x).arg(y).arg(double(getPixel(image, 140, x, y)[3]))));
            }
        }
    }
}

void TileRendererTest::groupsWithoutElementsInTile()
{
    // A group with two objects in opposite corners: its mask is needed only in their two tiles of 100. The same for a group inside of
    // another one, whose bounds are large too, and for all kinds of groups.
    const Node first = Node::fill(QRectF(10, 10, 3, 3), red(), Mode::Multiply, 0.5);
    const Node last = Node::fill(QRectF(620, 620, 3, 3), red(), Mode::Multiply, 0.5);
    for (int kind = 0; kind < 16; ++kind)
    {
        const bool isIsolated = kind & 1;
        const bool isKnockout = kind & 2;
        const bool isNested = kind & 4;
        RasterTestTree tree;
        tree.size = QSize(640, 640);
        tree.isPageKnockout = kind & 8;
        const Node group = Node::group(isIsolated, isKnockout, { first, last }).withAlpha(0.5).withMask();
        const Node background = Node::fill(QRectF(0, 0, 640, 640), RasterSourceColor::rgb(0.2, 0.4, 0.6), Mode::Normal, 0.75);
        tree.children = { background, isNested ? Node::group(isIsolated, isKnockout, { group, first, last }).withAlpha(0.5) : group };

        TileRendererTestFactory factory;
        Settings settings = tree.createSettings();
        settings.tileSize = 64;
        settings.sourceFactory = &factory;
        const pdf::PDFRasterScene scene = tree.createScene();
        const RasterTestTree::Image image = drawScene(scene, settings);
        QCOMPARE(factory.maskTileCount, 2);

        // The tiles with nothing of the group have the background as it was
        for (const QPoint& pixel : { QPoint(100, 100), QPoint(620, 10), QPoint(300, 639) })
        {
            QVERIFY(std::abs(getPixel(image, 640, pixel.x(), pixel.y())[3] - 0.75f) < 1e-6f && std::abs(getPixel(image, 640, pixel.x(), pixel.y())[0] - 0.2f) < 1e-6f);
        }
    }
}

void TileRendererTest::clipOfLargeGroup()
{
    // A group is dissolved only if its clip covers it everywhere: a part of a pixel at one side of a large picture decides. Two objects
    // over each other have the alpha 0.75.
    struct Case
    {
        const char* name;
        std::vector<QPointF> clip;
        bool isFull;
        QPoint pixel;               ///< The clip covers 3/4 of it, or it is outside
        double coverage;
    };
    const auto createRect = [](double left, double top, double right, double bottom) { return std::vector<QPointF>{ { left, top }, { right, top }, { right, bottom }, { left, bottom } }; };
    const std::vector<Case> cases = {
        { "around", createRect(-1, -1, 601, 301), true, QPoint(0, 0), 1.0 },
        { "exact", createRect(0, 0, 600, 300), true, QPoint(599, 299), 1.0 },
        { "left", createRect(0.25, -1, 601, 301), false, QPoint(0, 299), 0.75 },
        { "top", createRect(-1, 0.25, 601, 301), false, QPoint(599, 0), 0.75 },
        { "right", createRect(-1, -1, 599.75, 301), false, QPoint(599, 0), 0.75 },
        { "bottom", createRect(-1, -1, 601, 299.75), false, QPoint(0, 299), 0.75 },
        { "less by a row", createRect(-1, -1, 601, 299), false, QPoint(5, 299), 0.0 },
        { "polygon around", { { -10, -10 }, { 300, -400 }, { 610, -10 }, { 700, 400 }, { -100, 400 } }, true, QPoint(0, 0), 1.0 },
        { "polygon that cuts a corner", { { 100, 0 }, { 700, 0 }, { 700, 400 }, { 0, 400 }, { 0, 100 } }, false, QPoint(10, 10), 0.0 },
        { "polygon that cuts the middle", { { 0, 0 }, { 300, 200 }, { 600, 0 }, { 600, 300 }, { 0, 300 } }, false, QPoint(300, 50), 0.0 } };

    for (const Case& testCase : cases)
    {
        for (const bool isText : { false, true })
        {
            RasterTestTree tree;
            tree.size = QSize(600, 300);
            const Node object = Node::fill(QRectF(0, 0, 600, 300), red(), Mode::Normal, 0.5);
            tree.children = { Node::group(true, false, { object, object }) };
            pdf::PDFRasterScene scene = tree.createScene();
            auto geometry = std::make_shared<pdf::PDFRasterGeometry>();
            geometry->points = testCase.clip;
            geometry->elements.assign(testCase.clip.size(), pdf::PDFRasterGeometry::Element::Line);
            geometry->elements.front() = pdf::PDFRasterGeometry::Element::Move;
            geometry->elements.push_back(pdf::PDFRasterGeometry::Element::Close);
            geometry->bounds = QPolygonF(QList<QPointF>(testCase.clip.cbegin(), testCase.clip.cend())).boundingRect();
            pdf::PDFRasterClipNode clip;
            clip.type = isText ? pdf::PDFRasterClipNode::Type::Text : pdf::PDFRasterClipNode::Type::Path;
            clip.path = isText ? nullptr : geometry;
            if (isText)
            {
                clip.glyphs.push_back(pdf::PDFRasterGlyph{ geometry, QTransform() });
            }
            scene.clips.push_back(clip);
            scene.items[size_t(scene.groups[0].items[0])].state.clip = 1;

            // The clip by a text is a mask, it is never simple
            const pdf::PDFRasterDrawList drawList(scene, tree.createSettings());
            QVERIFY2(drawList.getGroupCount() == (testCase.isFull && !isText ? 1 : 2), testCase.name);
            const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
            QVERIFY2(std::abs(double(getPixel(image, 600, testCase.pixel.x(), testCase.pixel.y())[3]) - 0.75 * testCase.coverage) < 1e-6, testCase.name);
            QVERIFY2(std::abs(double(getPixel(image, 600, 200, 250)[3]) - 0.75) < 1e-6, testCase.name);
        }
    }
}

void TileRendererTest::coveredElementsAreSkipped()
{
    // The source under the opaque rectangle is asked for its colors only when it can be visible
    const QRectF page(0, 0, 64, 64);
    const Node opaque = Node::fill(page, red());
    struct Case
    {
        Node cover;
        int count;
        bool isTextClip = false;
    };
    const std::vector<Case> cases = {
        { opaque, 0 },
        { opaque.withClip(QRectF(-5, -5, 100, 100)), 0 },
        { opaque.withClip(QRectF(0, 0, 64, 63.5)), 1 },
        { opaque, 1, true },
        { opaque.withAlpha(0.99), 1 },
        { opaque.withMode(Mode::Multiply), 1 },
        { Node::fill(QRectF(0, 0, 64, 63.75), red()), 1 },
        { Node::fill(QRectF(0, 0.25, 64, 63.75), red()), 1 },
        { Node::group(true, false, { opaque }), 0 } };

    for (size_t i = 0; i < cases.size(); ++i)
    {
        RasterTestTree tree;
        tree.size = QSize(64, 64);
        tree.children = { opaque, cases[i].cover, Node::fill(QRectF(3, 3, 5, 5), RasterSourceColor::gray(0.0)) };
        pdf::PDFRasterScene scene = tree.createScene();
        scene.items[size_t(scene.groups[0].items[0])].fill.type = pdf::PDFRasterPaint::Type::Shading;
        if (cases[i].isTextClip)
        {
            // Such a clip is a mask, it is not intersected with the rectangle
            pdf::PDFRasterClipNode clip;
            clip.type = pdf::PDFRasterClipNode::Type::Text;
            clip.glyphs.push_back(pdf::PDFRasterGlyph{ RasterTestTree::createGeometry({ QRectF(0, 0, 32, 64) }), QTransform() });
            scene.clips.push_back(clip);
            scene.items[size_t(scene.groups[0].items[1])].state.clip = 1;
        }

        TileRendererTestFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QVERIFY2(factory.rowCount == cases[i].count, qPrintable(QString("Case %1").arg(i)));

        settings.shortcuts.setFlag(Settings::SkipCovered, false);
        factory.rowCount = 0;
        QVERIFY(isSame(drawScene(scene, settings).values, image.values));
        QCOMPARE(factory.rowCount, 1);
    }
}

void TileRendererTest::unfinishedItems_data()
{
    QTest::addColumn<int>("feature");
    QTest::newRow("image") << int(pdf::PDFRasterDrawList::FeatureImage);
    QTest::newRow("shading") << int(pdf::PDFRasterDrawList::FeatureShading);
    QTest::newRow("tiling") << int(pdf::PDFRasterDrawList::FeatureTiling);
    QTest::newRow("soft mask") << int(pdf::PDFRasterDrawList::FeatureSoftMask);
    QTest::newRow("overprint") << int(pdf::PDFRasterDrawList::FeatureOverprint);
}

void TileRendererTest::unfinishedItems()
{
    QFETCH(int, feature);

    // Two such items are left out with one error, the others are painted
    RasterTestTree tree;
    tree.pageSpace = RasterColorSpace::Model::CMYK;
    const Node item = Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::cmyk(0.0, 1.0, 0.0, 0.0));
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::cmyk(0.5, 0.0, 0.0, 0.0)), item, item, Node::fill(QRectF(4, 0, 2, 6), RasterSourceColor::cmyk(0.0, 0.0, 0.0, 1.0)) };
    pdf::PDFRasterScene scene = tree.createScene();
    scene.softMasks.emplace_back();
    for (const size_t index : { 1, 2 })
    {
        const bool isFirst = index == 1;
        pdf::PDFRasterItem& changedItem = scene.items[size_t(scene.groups[0].items[index])];
        switch (feature)
        {
            case pdf::PDFRasterDrawList::FeatureImage:
                changedItem.type = isFirst ? pdf::PDFRasterItem::Type::Image : pdf::PDFRasterItem::Type::StencilMask;
                break;
            case pdf::PDFRasterDrawList::FeatureShading:
                changedItem.type = isFirst ? pdf::PDFRasterItem::Type::Shading : pdf::PDFRasterItem::Type::Path;
                changedItem.fill.type = pdf::PDFRasterPaint::Type::Shading;
                break;
            case pdf::PDFRasterDrawList::FeatureTiling:
                (isFirst ? changedItem.fill : changedItem.strokePaint).type = pdf::PDFRasterPaint::Type::Tiling;
                break;
            case pdf::PDFRasterDrawList::FeatureSoftMask:
                changedItem.state.softMask = 0;
                break;
            default:
                changedItem.state.overprint.overprintFilling = true;
                changedItem.state.overprint.overprintMode = 1;
                break;
        }
    }

    Settings settings = tree.createSettings();
    settings.sourceFactory = nullptr;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(drawList.isValid());
    QCOMPARE(int(drawList.getMissingFeatures()), feature);
    QCOMPARE(drawList.getErrors().size(), 1);
    QCOMPARE(int(drawList.getErrors().front().type), int(pdf::RenderErrorType::NotImplemented));

    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(std::vector<float>(image.values.cbegin(), image.values.cbegin() + 5), (std::vector<float>{ 0.5f, 0.0f, 0.0f, 0.0f, 1.0f }));
    QCOMPARE(std::vector<float>(image.values.cbegin() + 4 * 5, image.values.cbegin() + 5 * 5), (std::vector<float>{ 0.0f, 0.0f, 0.0f, 1.0f, 1.0f }));
}

void TileRendererTest::unfinishedPartsOfItems()
{
    // Each kind of an item is left out as a whole, when one of its parts is not implemented: the stroke, the mask. Every feature is
    // reported once.
    const QRectF rect(0, 0, 8, 6);
    const Node text = Node::text({ rect, rect }, red());
    Node filledText = text;
    filledText.type = Node::Type::TextFillStroke;
    RasterTestTree tree;
    tree.children = { Node::fillStroke(rect, 2.0, red(), red()), filledText, text, Node::group(true, false, { text, text }), text };
    pdf::PDFRasterScene scene = tree.createScene();
    const auto getItem = [&scene](size_t index) -> pdf::PDFRasterItem& { return scene.items[size_t(scene.groups[0].items[index])]; };
    getItem(0).strokePaint.type = pdf::PDFRasterPaint::Type::Tiling;
    getItem(1).strokePaint.type = pdf::PDFRasterPaint::Type::Shading;
    getItem(2).state.softMask = 0;
    getItem(3).state.softMask = 0;
    getItem(4).fill.type = pdf::PDFRasterPaint::Type::Tiling;

    using DrawList = pdf::PDFRasterDrawList;
    Settings settings = tree.createSettings();
    settings.sourceFactory = nullptr;
    const DrawList drawList(scene, settings);
    QCOMPARE(drawList.getMissingFeatures(), DrawList::Features(DrawList::FeatureTiling | DrawList::FeatureShading | DrawList::FeatureSoftMask));
    QCOMPARE(drawList.getErrors().size(), 3);
    QCOMPARE(drawList.getElementCount(), 0);
    const RasterTestTree::Image image = drawScene(scene, settings);
    QVERIFY(std::all_of(image.values.cbegin(), image.values.cend(), [](float value) { return value == 0.0f || value == 1.0f; }));
    QCOMPARE(getPixel(image, 16, 4, 3)[3], 0.0f);
}

void TileRendererTest::overprintWithoutEffect()
{
    // Table 146: the overprint keeps only the components with 0 of a color given directly in DeviceCMYK with OPM 1, in a space of the
    // CMYK kind. All the others are painted as without it.
    struct Case
    {
        RasterColorSpace::Model space;
        RasterSourceColor color;
        int mode;
        bool isDrawn;
    };
    const std::vector<Case> cases = {
        { RasterColorSpace::Model::CMYK, RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.4), 1, true },
        { RasterColorSpace::Model::CMYK, RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.0), 1, false },
        { RasterColorSpace::Model::CMYK, RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.0), 0, true },
        { RasterColorSpace::Model::CMYK, RasterSourceColor::rgb(0.0, 0.2, 0.3), 1, true },
        { RasterColorSpace::Model::RGB, RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.0), 1, true } };
    for (const Case& testCase : cases)
    {
        for (const bool isStroke : { false, true })
        {
            RasterTestTree tree;
            tree.pageSpace = testCase.space;
            Node node = Node::fill(QRectF(0, 0, 8, 6), testCase.color);
            node.type = isStroke ? Node::Type::Stroke : Node::Type::Fill;
            tree.children = { node.withOverprint() };
            pdf::PDFRasterScene scene = tree.createScene();
            scene.items.front().state.overprint.overprintMode = testCase.mode;
            const pdf::PDFRasterDrawList drawList(scene, tree.createSettings());
            QCOMPARE(drawList.getElementCount(), testCase.isDrawn ? 1 : 0);
            QCOMPARE(drawList.getMissingFeatures().testFlag(pdf::PDFRasterDrawList::FeatureOverprint), !testCase.isDrawn);
        }
    }
}

void TileRendererTest::sourceOfColors_data()
{
    QTest::addColumn<bool>("isShape");
    QTest::addColumn<bool>("isOpacity");
    QTest::addColumn<bool>("isAlphaShape");
    QTest::addColumn<bool>("isKnockout");
    for (int i = 0; i < 16; ++i)
    {
        QTest::addRow("shape %d, opacity %d, AIS %d, knockout %d", i & 1, i >> 1 & 1, i >> 2 & 1, i >> 3 & 1) << bool(i & 1) << bool(i & 2) << bool(i & 4) << bool(i & 8);
    }
}

void TileRendererTest::sourceOfColors()
{
    QFETCH(bool, isShape);
    QFETCH(bool, isOpacity);
    QFETCH(bool, isAlphaShape);
    QFETCH(bool, isKnockout);

    // Objects with the alpha 0.8 over an opaque blue rectangle: a path, an image, the operator sh, B whose stroke covers everything, and two glyphs
    // over each other
    constexpr double ALPHA = 0.8;
    enum Object { Path, Image, Operator, FillStroke, Glyphs, ObjectCount };
    for (int object = 0; object < ObjectCount; ++object)
    {
        for (const Mode mode : { Mode::Normal, Mode::Multiply, Mode::Color })
        {
            RasterTestTree tree;
            tree.size = QSize(64, 32);
            tree.isPageKnockout = isKnockout;
            const QRectF rect(0, 0, 64, 32);
            const Node node = object == FillStroke ? Node::fillStroke(rect, 200.0, red(), red()) : object == Glyphs ? Node::text({ rect, rect }, red()) : Node::fill(rect, red());
            tree.children = { Node::fill(rect, RasterSourceColor::rgb(0, 0, 1)), node.withMode(mode).withAlpha(ALPHA, isAlphaShape) };

            pdf::PDFRasterScene scene = tree.createScene();
            pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[0].items[1])];
            item.fill.type = pdf::PDFRasterPaint::Type::Shading;
            item.strokePaint.type = object == FillStroke ? pdf::PDFRasterPaint::Type::Tiling : pdf::PDFRasterPaint::Type::None;
            if (object == Image)
            {
                item.type = pdf::PDFRasterItem::Type::Image;
                item.matrix = QTransform::fromScale(64, 32);
            }
            else if (object == Operator)
            {
                item.type = pdf::PDFRasterItem::Type::Shading;
            }

            TileRendererTestFactory factory;
            factory.isShape = isShape;
            factory.isOpacity = isOpacity;
            Settings settings = tree.createSettings();
            settings.sourceFactory = &factory;
            const RasterTestTree::Image image = drawScene(scene, settings);
            QVERIFY(image.errors.empty());
            QVERIFY(factory.lastRequest.scene == &scene && factory.lastRequest.item == &item);
            QCOMPARE(factory.lastRequest.isStroke, object == FillStroke);
            QVERIFY(factory.lastRequest.settings == &settings && factory.lastRequest.clips);
            QVERIFY(factory.lastRequest.colorSpace->equals(scene.groups.front().colorSpace.data()));

            for (int y = 0; y < 32; y += 5)
            {
                for (int x = 0; x < 64; ++x)
                {
                    // The reference compositor for the values of the source: its shape is the object shape, its opacity the mask of
                    // an image, which takes part as the soft mask does (11.6.4.3)
                    const double shape = isShape ? double(TileRendererTestSource::getShape(x)) : 1.0;
                    const double opacity = isOpacity ? double(TileRendererTestSource::getOpacity(x)) : 1.0;
                    RasterReferenceState state;
                    state.isAlphaShape = isAlphaShape;
                    state.fillAlpha = ALPHA;
                    state.blendMode = mode;
                    const RasterReferenceElement element = RasterReferenceElement::image(state, shape, RasterSourceColor::rgb(x / 64.0, y / 64.0, 0.5), opacity);
                    std::vector<RasterReferenceElement> elements = { RasterReferenceElement::fill(RasterReferenceState(), 1.0, RasterSourceColor::rgb(0, 0, 1)) };
                    elements.push_back(object == FillStroke || object == Glyphs ? RasterReferenceElement::textKnockout({ element, element }) : element);

                    RasterReferenceCompositor::Settings compositorSettings;
                    compositorSettings.pageSpace = RasterColorSpace::rgb();
                    const RasterReferenceCompositor::Result expected = RasterReferenceCompositor(compositorSettings).compositePage(elements, isKnockout);
                    const std::array<float, 4> pixel = getPixel(image, 64, x, y);
                    QVERIFY(std::abs(double(pixel[3]) - expected.alpha) < 1e-6);
                    for (size_t i = 0; i < 3; ++i)
                    {
                        QVERIFY2(std::abs(double(pixel[i]) - expected.process[i]) * expected.alpha < 1e-6,
                                 qPrintable(QString("Object %1, pixel (%2, %3), component %4: %5, expected %6").arg(object).arg(x).arg(y).arg(i).arg(double(pixel[i])).arg(expected.process[i])));
                    }
                }
            }
        }
    }
}

void TileRendererTest::softMask_data()
{
    QTest::addColumn<int>("fill");
    QTest::addColumn<bool>("isAlphaShape");
    for (const bool isAlphaShape : { false, true })
    {
        QTest::addRow("values, AIS %d", isAlphaShape) << int(pdf::PDFRasterFill::Partial) << isAlphaShape;
        QTest::addRow("zero, AIS %d", isAlphaShape) << int(pdf::PDFRasterFill::Empty) << isAlphaShape;
        QTest::addRow("one, AIS %d", isAlphaShape) << int(pdf::PDFRasterFill::Full) << isAlphaShape;
    }
}

void TileRendererTest::softMask()
{
    QFETCH(int, fill);
    QFETCH(bool, isAlphaShape);

    // A knockout page with an opaque gray 0 and a gray 1 with the mask m: a = (1 - fs) + m, where fs = 1 without AIS, so also the
    // mask 0 removes the first object, and fs = m with AIS; the color is m / a. Once the mask belongs to the object, once to a
    // group of two objects.
    for (const bool isGroup : { false, true })
    {
        RasterTestTree tree;
        tree.pageSpace = RasterColorSpace::Model::Gray;
        tree.size = QSize(64, 16);
        tree.isPageKnockout = true;
        const QRectF rect(0, 0, 64, 16);
        const Node node = Node::fill(rect, RasterSourceColor::gray(1.0));
        tree.children = { Node::fill(rect, RasterSourceColor::gray(0.0)), isGroup ? Node::group(true, false, { node, node }) : node };
        pdf::PDFRasterScene scene = tree.createScene();
        scene.softMasks.emplace_back();
        pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[0].items[1])];
        item.state.softMask = 0;
        item.state.alphaIsShape = isAlphaShape;

        TileRendererTestFactory factory;
        factory.maskFill = pdf::PDFRasterFill(fill);
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QVERIFY(image.errors.empty());
        QCOMPARE(factory.maskCount, 1);
        QVERIFY(factory.lastMaskRequest.scene == &scene && factory.lastMaskRequest.softMask == 0);
        QVERIFY(factory.lastMaskRequest.settings == &settings && factory.lastMaskRequest.clips);
        for (int x = 0; x < 64; ++x)
        {
            const double mask = factory.maskFill == pdf::PDFRasterFill::Partial ? x / 64.0 : factory.maskFill == pdf::PDFRasterFill::Full ? 1.0 : 0.0;
            const double alpha = isAlphaShape ? 1.0 : mask;
            QVERIFY(std::abs(double(image.values[size_t(x) * 2 + 1]) - alpha) < 1e-6);
            QVERIFY(alpha == 0.0 || std::abs(double(image.values[size_t(x) * 2]) - mask / alpha) < 1e-6);
        }
    }
}

void TileRendererTest::processColorants()
{
    // DeviceN colors of the process colorants are the components of a CMYK page (11.7.2). In an RGB page, and with a colorant that is
    // not available, the color goes through the alternate space: each colorant has 0.4 of the black there.
    struct Case
    {
        QByteArrayList names;
        std::vector<double> tints;
        RasterColorValues cmyk;
        double alternateBlack;
    };
    const std::vector<Case> cases = {
        { { "Magenta" }, { 0.5 }, { 0.0, 0.5, 0.0, 0.0 }, 0.2 },
        { { "Black", "Cyan", "None" }, { 0.5, 0.75, 1.0 }, { 0.75, 0.0, 0.0, 0.5 }, 0.9 },
        { { "Black", "Orange" }, { 0.5, 0.75 }, { 0.0, 0.0, 0.0, 0.5 }, 0.5 },
        { { "None", "None" }, { 0.5, 0.75 }, { }, 0.0 } };

    for (const Case& testCase : cases)
    {
        for (const bool isCmyk : { true, false })
        {
            RasterTestPage page;
            page.setGroup(isCmyk ? "/CS /DeviceCMYK" : "/CS /DeviceRGB");
            const std::vector<std::vector<double>> inks(size_t(testCase.names.size()), { 0.0, 0.0, 0.0, 0.4 });
            page.add(page.addColorSpace(page.createDeviceN(testCase.names, inks)) + " cs " + RasterTestPage::numbers(testCase.tints) + " scn 0 0 200 200 re f");

            RasterTestDrawOptions options;
            const RasterTestImage image = getDrawer(int(RasterTestImage::Kind::PageGroup)).draw(page.build(), 0, options);
            QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(image.errors.join("; ")));
            QCOMPARE(image.channels.size(), isCmyk ? 5 : 4);
            const double alpha = testCase.cmyk.empty() ? 0.0 : 1.0;
            QCOMPARE(double(image.getValue(100, 100, image.channels.size() - 1)), alpha);
            for (qsizetype i = 0; i + 1 < image.channels.size() && alpha > 0.0; ++i)
            {
                const double expected = isCmyk ? testCase.cmyk[size_t(i)] : 1.0 - testCase.alternateBlack;
                QVERIFY2(std::abs(double(image.getValue(100, 100, i)) - expected) < 1e-6, qPrintable(QString("%1, component %2: %3, expected %4").arg(QString::fromLatin1(testCase.names.join(' '))).arg(i).arg(double(image.getValue(100, 100, i))).arg(expected)));
            }
        }
    }
}

void TileRendererTest::colorantNone()
{
    // The colorant None paints nothing (8.6.6.4), it is no error
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()) };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterPaint& paint = scene.items.front().fill;
    paint.colorSpace.reset(new pdf::PDFSeparationColorSpace("None", RasterTestTree::createSpace(RasterColorSpace::Model::Gray), nullptr));
    paint.color = pdf::PDFColor(0.5f);
    const pdf::PDFRasterDrawList drawList(scene, tree.createSettings());
    QCOMPARE(drawList.getElementCount(), 0);
    QVERIFY(drawList.getErrors().empty());
}

void TileRendererTest::grayIsBlackInk()
{
    // 10.4.2.3: DeviceGray is only the black ink K = 1 - gray in DeviceCMYK, also with the profiles of the color management. The same for
    // a group in DeviceGray on a CMYK page.
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    for (const bool isGroup : { false, true })
    {
        RasterTestPage page;
        page.setGroup("/CS /DeviceCMYK");
        const QByteArray content = "0.3 g 0 0 200 200 re f ";
        page.add(isGroup ? page.addGroup(content + "0.3 g 0 0 100 100 re f", true, false, "/DeviceGray") + " Do" : content);
        const RasterTestImage image = getDrawer(int(RasterTestImage::Kind::PageGroup)).draw(page.build(), 0, options);
        QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(image.errors.join("; ")));
        const std::array<double, 5> expected = { 0.0, 0.0, 0.0, 0.7, 1.0 };
        for (size_t i = 0; i < expected.size(); ++i)
        {
            QVERIFY(std::abs(double(image.getValue(100, 100, qsizetype(i))) - expected[i]) < 1e-6);
        }
    }
}

void TileRendererTest::deviceSpaceOfNearestProfile()
{
    // 11.7.2: a device space means the CIE-based space of the nearest group with the same number of components. A page and a group have
    // two different CMYK profiles; a DeviceCMYK color in the group is one of its profile, not of the page. The same in a group of
    // another kind inside of it, whose own space does not matter.
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    const auto getColor = [&options](int space, bool isInner)
    {
        RasterTestPage page;
        const QByteArray outer = page.createIccBased(RasterTestProfiles::createCmyk(), 4);
        const QByteArray inner = page.createIccBased(RasterTestProfiles::createCmyk(false, true), 4);
        page.setGroup("/CS " + outer);
        const QByteArray color = space == 0 ? QByteArray("/DeviceCMYK cs ") : page.addColorSpace(space == 1 ? inner : outer) + " cs ";
        QByteArray content = color + "0.1 0.7 0.3 0.1 sc 0 0 200 200 re f 0 0 100 100 re f ";
        content = isInner ? page.addGroup(content, true, false, "/DeviceGray") + " Do " : content;
        page.add(page.addGroup(content, true, false, inner) + " Do");
        const RasterTestImage image = getDrawer(int(RasterTestImage::Kind::PageGroup)).draw(page.build(), 0, options);
        std::vector<float> pixel;
        for (qsizetype i = 0; i < image.channels.size() && image.isValid() && image.errors.empty(); ++i)
        {
            pixel.push_back(image.getValue(50, 150, i));
        }
        return pixel;
    };
    for (const bool isInner : { false, true })
    {
        const std::vector<float> nearest = getColor(1, isInner);
        const std::vector<float> farthest = getColor(2, isInner);
        QCOMPARE(nearest.size(), size_t(5));
        QCOMPARE(getColor(0, isInner), nearest);

        // The two profiles really give another color
        double difference = 0.0;
        for (size_t i = 0; i < nearest.size(); ++i)
        {
            difference = std::max(difference, std::abs(double(nearest[i]) - farthest[i]));
        }
        QVERIFY(difference > 0.01);
    }
}

void TileRendererTest::intentOfPage()
{
    // The page group is converted to the picture by the intent of the page (11.7.5): the profile shows it, white is red for Perceptual,
    // green for RelativeColorimetric and blue for Saturation
    RasterTestPage page;
    page.setGroup("/CS " + page.createIccBased(RasterTestProfiles::createIntentRgb(), 3));
    page.add("1 1 1 rg 0 0 200 200 re f");
    const pdf::PDFDocument document = page.build();
    RasterTestDrawOptions options;
    options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    const std::vector<std::pair<pdf::RenderingIntent, qsizetype>> intents = { { pdf::RenderingIntent::Perceptual, 0 }, { pdf::RenderingIntent::RelativeColorimetric, 1 }, { pdf::RenderingIntent::Saturation, 2 } };
    for (const auto& [intent, channel] : intents)
    {
        const RasterTestImage image = RasterTestTileDrawer(RasterTestImage::Kind::Paper, Settings::AllShortcuts, intent).draw(document, 0, options);
        QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(image.errors.join("; ")));
        for (qsizetype i = 0; i < 3; ++i)
        {
            QVERIFY2(i == channel ? image.getValue(100, 100, i) > 0.9f : image.getValue(100, 100, i) < 0.3f, qPrintable(QString("Intent %1, channel %2: %3").arg(int(intent)).arg(i).arg(double(image.getValue(100, 100, i)))));
        }
    }
}

void TileRendererTest::colorsWithoutProfiles()
{
    // The color management without profiles takes a CIE-based space of a group for the device space with the same number of components.
    // A device color of the same kind is then the same color, gray is K = 1 - gray in the CMYK space (10.4.2.3), and 10.4.2.5 converts
    // the result of the page to RGB.
    const auto draw = [](RasterTestImage::Kind kind, const QByteArray& profile, int componentCount, const std::function<void(RasterTestPage&)>& write)
    {
        RasterTestPage page;
        page.setGroup("/CS " + page.createIccBased(profile, componentCount));
        write(page);
        const RasterTestImage image = getDrawer(int(kind)).draw(page.build(), 0, RasterTestDrawOptions());
        std::vector<float> pixel;
        for (qsizetype i = 0; i < image.channels.size() && image.isValid() && image.errors.empty(); ++i)
        {
            pixel.push_back(image.getValue(100, 100, i));
        }
        return pixel;
    };
    const auto isNear = [](const std::vector<float>& pixel, const std::vector<double>& expected, double tolerance = 2e-5)
    {
        return std::equal(pixel.cbegin(), pixel.cend(), expected.cbegin(), expected.cend(), [tolerance](float value, double expectedValue) { return std::abs(double(value) - expectedValue) <= tolerance; });
    };
    using Kind = RasterTestImage::Kind;
    const QByteArray rect = "0 0 200 200 re f ";
    const QByteArray cmyk = RasterTestProfiles::createCmyk();
    const QByteArray rgb = RasterTestProfiles::createRgb(1.0);

    QVERIFY(isNear(draw(Kind::PageGroup, cmyk, 4, [&rect](RasterTestPage& page) { page.add("0.1 0.2 0.3 0.4 k " + rect); }), { 0.1, 0.2, 0.3, 0.4, 1.0 }));
    QVERIFY(isNear(draw(Kind::PageGroup, cmyk, 4, [&rect](RasterTestPage& page) { page.add("0.3 g " + rect); }), { 0.0, 0.0, 0.0, 0.7, 1.0 }));
    QVERIFY(isNear(draw(Kind::Paper, cmyk, 4, [&rect](RasterTestPage& page) { page.add("0.1 0.2 0.3 0.4 k " + rect); }), { 0.5, 0.4, 0.3 }));
    QVERIFY(isNear(draw(Kind::Paper, RasterTestProfiles::createGray(1.0), 1, [&rect](RasterTestPage& page) { page.add("0.3 g " + rect); }), { 0.3, 0.3, 0.3 }));
    QVERIFY(isNear(draw(Kind::Paper, rgb, 3, [&rect](RasterTestPage& page) { page.add("0.1 0.2 0.3 rg " + rect); }), { 0.1, 0.2, 0.3 }));

    // An Indexed color is one of its base space, here the second one of the table
    QVERIFY(isNear(draw(Kind::PageGroup, rgb, 3, [&rect](RasterTestPage& page) { page.add(page.addColorSpace(RasterTestPage::createIndexed("/DeviceRGB", { 255, 0, 0, 0, 255, 51 }, 3)) + " cs 1 sc " + rect); }), { 0.0, 1.0, 0.2, 1.0 }));

    // Lab has no device space, it goes through the color of the normal view: L = 50 is Y = ((50 + 16) / 116)^3 = 0.1842, which is
    // 1.055 * 0.1842^(1 / 2.4) - 0.055 = 0.4663 in sRGB (IEC 61966-2-1). The color of the normal view has 8 bits at least.
    QVERIFY(isNear(draw(Kind::PageGroup, rgb, 3, [&rect](RasterTestPage& page) { page.add(page.addColorSpace("[/Lab << /WhitePoint [0.9505 1 1.089] >>]") + " cs 50 0 0 sc " + rect); }), { 0.4663, 0.4663, 0.4663, 1.0 }, 0.005));
}

void TileRendererTest::visibleBox()
{
    // The object covers the whole picture, the visible box of the page only its part. No pixel outside of it is painted, also in
    // the rest of a row that a kernel computes at once.
    RasterTestTree tree;
    tree.size = QSize(100, 50);
    tree.children = { Node::fill(QRectF(0, 0, 100, 50), red()), Node::fill(QRectF(0, 0, 90, 50), RasterSourceColor::gray(0.5), Mode::Multiply, 0.5), Node::fill(QRectF(0, 0, 10, 10), red()) };
    pdf::PDFRasterScene scene = tree.createScene();
    scene.pageBox = QRectF(21, 7, 60, 30);
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    QCOMPARE(pdf::PDFRasterDrawList(scene, settings).getElementCount(), 2);
    const RasterTestTree::Image image = drawScene(scene, settings);
    for (int y = 0; y < 50; ++y)
    {
        for (int x = 0; x < 100; ++x)
        {
            const bool isInside = x >= 21 && x < 81 && y >= 7 && y < 37;
            QCOMPARE(getPixel(image, 100, x, y)[3], isInside ? 1.0f : 0.0f);
            QCOMPARE(getPixel(image, 100, x, y)[0], isInside ? 0.75f : 1.0f);
        }
    }

    // A rounding of the matrix does not add a row of pixels
    scene.pageBox = QRectF(20.9999999, 7.0, 60.0000002, 30.0);
    QCOMPARE(getPixel(drawScene(scene, tree.createSettings()), 100, 20, 10)[3], 0.0f);
}

void TileRendererTest::limits()
{
    // The nesting: the groups cannot be dissolved, because they have an alpha and two elements
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red(), Mode::Normal, 0.5);
    Node nested = object;
    for (int i = 0; i < 10; ++i)
    {
        nested = Node::group(true, false, { object, nested }).withAlpha(0.5);
    }
    RasterTestTree tree;
    tree.children = { nested };
    pdf::PDFRasterScene scene = tree.createScene();
    Settings settings = tree.createSettings();
    settings.maximumDepth = 10;
    const pdf::PDFRasterDrawList allowed(scene, settings);
    QVERIFY(allowed.isValid() && allowed.getErrors().empty());
    QCOMPARE(allowed.getGroupCount(), 11);
    settings.maximumDepth = 9;
    const pdf::PDFRasterDrawList tooDeep(scene, settings);
    QVERIFY(tooDeep.isValid());
    QCOMPARE(tooDeep.getErrors().size(), 1);

    // Memory: the list says what one thread needs, one byte less is an error
    settings = tree.createSettings();
    settings.maximumMemory = allowed.getMemorySize();
    QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
    settings.maximumMemory = allowed.getMemorySize() - 1;
    const pdf::PDFRasterDrawList tooLarge(scene, settings);
    QVERIFY(!tooLarge.isValid());
    QCOMPARE(tooLarge.getErrors().size(), 1);

    // Number of the elements: 11 objects
    settings = tree.createSettings();
    settings.maximumElementCount = 11;
    QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
    settings.maximumElementCount = 10;
    const pdf::PDFRasterDrawList tooMany(scene, settings);
    QVERIFY(!tooMany.isValid());
    QCOMPARE(tooMany.getErrors().size(), 1);

    // The rest of the page is not prepared any more: its wrong item is not reported
    pdf::PDFRasterItem invalidItem;
    invalidItem.type = pdf::PDFRasterItem::Type::Group;
    scene.groups.front().items.push_back(int(scene.items.size()));
    scene.items.push_back(invalidItem);
    QCOMPARE(pdf::PDFRasterDrawList(scene, settings).getErrors().size(), 1);
    settings.maximumElementCount = 11;
    QCOMPARE(pdf::PDFRasterDrawList(scene, settings).getErrors().size(), 1);

    // Nothing is drawn from an invalid list
    pdf::PDFRasterFloatSink sink(tooMany);
    pdf::PDFTileRenderer renderer(tooMany, sink);
    QVERIFY(!renderer.draw(QRect(0, 0, 16, 6)));
    QVERIFY(!renderer.drawTile(0));
}

void TileRendererTest::invalidParameters()
{
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()) };
    const pdf::PDFRasterScene scene = tree.createScene();
    const auto isRefused = [](const pdf::PDFRasterScene& testedScene, const Settings& settings)
    {
        const pdf::PDFRasterDrawList drawList(testedScene, settings);
        return !drawList.isValid() && drawList.getErrors().size() == 1 && drawList.getErrors().front().type == pdf::RenderErrorType::Error && drawList.getTiles(QRect(0, 0, 10, 10)).empty();
    };

    Settings settings = tree.createSettings();
    QVERIFY(!isRefused(scene, settings));
    settings.tileSize = 100;
    QVERIFY(isRefused(scene, settings));
    settings = tree.createSettings();
    settings.size = QSize(0, 10);
    QVERIFY(isRefused(scene, settings));
    settings.size = QSize(10, std::numeric_limits<int>::max());
    QVERIFY(isRefused(scene, settings));
    settings.size = QSize(std::numeric_limits<int>::max(), 10);
    QVERIFY(isRefused(scene, settings));
    settings = tree.createSettings();
    settings.cms.reset();
    QVERIFY(isRefused(scene, settings));

    pdf::PDFRasterScene changed = scene;
    changed.groups.clear();
    QVERIFY(isRefused(changed, tree.createSettings()));
    changed = scene;
    changed.clips.clear();
    QVERIFY(isRefused(changed, tree.createSettings()));

    // A page without a space, or with a space that is not allowed (11.3.4), gets the one of the settings, else DeviceRGB
    using ColorSpace = pdf::PDFAbstractColorSpace::ColorSpace;
    changed = scene;
    changed.groups.front().colorSpace.reset();
    QCOMPARE(pdf::PDFRasterDrawList(changed, tree.createSettings()).getPageColorSpace()->getColorSpace(), ColorSpace::DeviceRGB);
    const pdf::PDFColorSpacePointer gray = RasterTestTree::createSpace(RasterColorSpace::Model::Gray);
    changed.groups.front().colorSpace = pdf::PDFColorSpacePointer(new pdf::PDFSeparationColorSpace("Orange", gray, nullptr));
    settings = tree.createSettings();
    settings.pageColorSpace = RasterTestTree::createSpace(RasterColorSpace::Model::CMYK);
    QCOMPARE(pdf::PDFRasterDrawList(changed, settings).getPageColorSpace()->getColorSpace(), ColorSpace::DeviceCMYK);
}

void TileRendererTest::hostileScene()
{
    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red());
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(8, 0, 8, 6), RasterSourceColor::gray(0.25)), object, Node::group(true, false, { object, object }).withAlpha(0.5) };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterClipNode clip;
    clip.type = pdf::PDFRasterClipNode::Type::Path;
    clip.path = RasterTestTree::createGeometry({ QRectF(0, 0, 8, 6) });
    scene.clips.push_back(clip);
    const int changedIndex = scene.groups[0].items[1];
    const int groupIndex = scene.groups[0].items[2];

    using Scene = pdf::PDFRasterScene;
    using Item = pdf::PDFRasterItem;
    const std::vector<std::function<void(Scene&, Item&)>> changes = {
        [nan](Scene&, Item& item) { item.state.fillAlpha = nan; },
        [infinity](Scene&, Item& item) { item.state.fillAlpha = infinity; },
        [](Scene&, Item& item) { item.state.fillAlpha = -5.0; },
        [nan](Scene&, Item& item) { item.fill.color[0] = float(nan); },
        [](Scene&, Item& item) { item.fill.color[0] = 1e30f; },
        [](Scene&, Item& item) { item.fill.color = pdf::PDFColor(0.5f); },
        [](Scene&, Item& item) { item.fill.colorSpace.reset(); },
        [](Scene&, Item& item) { const pdf::PDFDocument document; item.fill.colorSpace = pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, pdf::PDFObject::createName("Pattern")); item.fill.color = pdf::PDFColor(); },
        [](Scene&, Item& item) { item.fill.colorSpace.reset(new pdf::PDFSeparationColorSpace("None", RasterTestTree::createSpace(RasterColorSpace::Model::Gray), nullptr)); item.fill.color = pdf::PDFColor(0.5f); },
        [](Scene&, Item& item) { item.path.reset(); },
        [](Scene&, Item& item) { item.path = std::make_shared<pdf::PDFRasterGeometry>(); },
        [](Scene&, Item& item) { item.state.clip = 1000; },
        [](Scene&, Item& item) { item.state.clip = -7; },
        [](Scene&, Item& item) { item.state.softMask = 1000; },
        [](Scene&, Item& item) { item.state.blendMode = pdf::BlendMode::Invalid; },
        [](Scene&, Item& item) { item.state.blendMode = pdf::BlendMode::Compatible; },
        [](Scene&, Item& item) { item.type = Item::Type::Glyphs; item.glyphs.emplace_back(); },
        [](Scene&, Item& item) { item.type = Item::Type::Group; },
        [](Scene&, Item& item) { item.type = Item::Type::Group; item.group = 1000; },
        [](Scene&, Item& item) { item.type = Item::Type::Group; item.group = 0; },
        [](Scene& changed, Item&) { changed.groups[1].items = { 1000, -3 }; },
        [groupIndex](Scene& changed, Item&) { changed.groups[1].items.push_back(groupIndex); },
        [nan](Scene& changed, Item&) { changed.pageBox = QRectF(nan, nan, nan, nan); },
        [infinity](Scene& changed, Item&) { changed.pageBox = QRectF(0.0, 0.0, infinity, 6.0); },
        [nan](Scene&, Item& item) { item.matrix = QTransform(nan, 0, 0, nan, 0, 0); },
        [nan](Scene&, Item& item) { item.type = Item::Type::Image; item.matrix = QTransform(nan, 0, 0, nan, 0, 0); },
        [](Scene&, Item& item) { item.type = Item::Type::Image; item.matrix = QTransform(1e300, 0, 0, 1e300, -1e299, -1e299); item.state.clip = 1; },
        [](Scene&, Item& item) { item.type = Item::Type::Image; item.matrix = QTransform(5, 0, 0, 5, 100, 100); },
        [](Scene&, Item& item) { item.type = Item::Type::Image; item.matrix = QTransform(5, 0, 0, 5, 0, 0); item.state.softMask = 1000; } };

    for (size_t i = 0; i < changes.size(); ++i)
    {
        Scene changed = scene;
        changes[i](changed, changed.items[size_t(changedIndex)]);
        const RasterTestTree::Image image = drawScene(changed, tree.createSettings());

        // The object beside it is painted, and every number is a color
        QVERIFY2((getPixel(image, 16, 12, 3) == std::array<float, 4>{ 0.25f, 0.25f, 0.25f, 1.0f }), qPrintable(QString("Change %1").arg(i)));
        QVERIFY2(std::all_of(image.values.cbegin(), image.values.cend(), [](float value) { return value >= 0.0f && value <= 1.0f; }), qPrintable(QString("Change %1").arg(i)));
    }
}

void TileRendererTest::spaceLimit()
{
    // Three different spaces: DeviceRGB of the page and two groups. Over the limit the group is composited in the space of its parent:
    // Multiply of (0.2, 0, 0, 0.5) and (0, 0.1, 0, 0.5) gives (0.05, 0.15, 0.25) in DeviceCMYK and (0.15, 0.2, 0.25) in DeviceRGB.
    const QRectF rect(0, 0, 8, 6);
    const std::vector<Node> objects = { Node::fill(rect, RasterSourceColor::cmyk(0.2, 0.0, 0.0, 0.5)), Node::fill(rect, RasterSourceColor::cmyk(0.0, 0.1, 0.0, 0.5), Mode::Multiply) };
    RasterTestTree tree;
    tree.children = { Node::group(true, false, objects).withSpace(RasterColorSpace::Model::Gray), Node::group(true, false, objects).withSpace(RasterColorSpace::Model::CMYK) };
    for (const int maximum : { 3, 2 })
    {
        Settings settings = tree.createSettings();
        settings.maximumSpaceCount = maximum;
        const RasterTestTree::Image image = tree.draw(settings);
        QCOMPARE(image.errors.size(), 3 - maximum);
        const std::array<double, 3> expected = maximum == 3 ? std::array<double, 3>{ 0.05, 0.15, 0.25 } : std::array<double, 3>{ 0.15, 0.2, 0.25 };
        for (size_t i = 0; i < expected.size(); ++i)
        {
            QVERIFY(std::abs(double(image.values[i]) - expected[i]) < 1e-6);
        }
    }
}

void TileRendererTest::memoryOfSources()
{
    // The memory of the sources and of the masks is a part of that of the list: one of the sources of an object at a time, and one mask
    class Source : public TileRendererTestSource
    {
    public:
        explicit Source(qint64 size) : TileRendererTestSource(false, false), m_size(size) { }
        virtual qint64 getMemorySize(int tileSize) const override { return m_size * tileSize; }

    private:
        qint64 m_size;
    };

    class Factory : public TileRendererTestFactory
    {
    public:
        virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override { return std::make_shared<Source>(request.isStroke ? strokeSize : fillSize); }

        qint64 fillSize = 0;
        qint64 strokeSize = 0;
    };

    const Node node = Node::fillStroke(QRectF(2, 2, 8, 3), 1.0, red(), red()).withSource(false, false);
    const auto getSize = [&node](qint64 fillSize, qint64 strokeSize, bool isMasked)
    {
        RasterTestTree tree;
        tree.children = { isMasked ? node.withMask() : node };
        Factory factory;
        factory.fillSize = fillSize;
        factory.strokeSize = strokeSize;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        return pdf::PDFRasterDrawList(tree.createScene(), settings).getMemorySize();
    };
    const qint64 size = getSize(0, 0, false);
    QCOMPARE(getSize(1000, 0, false), size + 1000 * 128);
    QCOMPARE(getSize(1000, 3000, false), size + 3000 * 128);
    QCOMPARE(getSize(1000, 3000, true), size + 3500 * 128);
}

void TileRendererTest::canceledPreparation()
{
    // The control is asked for each item and in a long run of glyphs. A canceled list is not valid, it has no error and draws nothing.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()), Node::text(std::vector<QRectF>(1000, QRectF(8, 0, 3, 3)), red()) };
    const pdf::PDFRasterScene scene = tree.createScene();
    for (const int allowedCount : { 0, 1, 2, 3, 100 })
    {
        const TileRendererTestControl control(allowedCount);
        Settings settings = tree.createSettings();
        settings.operationControl = &control;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        QCOMPARE(drawList.isValid(), allowedCount == 100);
        QVERIFY(drawList.getErrors().empty());
        pdf::PDFRasterFloatSink sink(drawList);
        QCOMPARE(pdf::PDFTileRenderer(drawList, sink).draw(QRect(0, 0, 16, 6)), allowedCount == 100);
    }
}

void TileRendererTest::cyclicGroup()
{
    // A group that contains itself twice, and the page: each group is prepared once
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red(), Mode::Normal, 0.5);
    RasterTestTree tree;
    tree.children = { Node::group(true, false, { object, object }).withAlpha(0.5) };
    pdf::PDFRasterScene scene = tree.createScene();
    const int groupItem = scene.groups[0].items[0];
    pdf::PDFRasterItem pageItem = scene.items[size_t(groupItem)];
    pageItem.group = 0;
    scene.groups[1].items.insert(scene.groups[1].items.end(), { groupItem, groupItem, int(scene.items.size()) });
    scene.items.push_back(pageItem);

    const pdf::PDFRasterDrawList drawList(scene, tree.createSettings());
    QVERIFY(drawList.isValid());
    QCOMPARE(drawList.getErrors().size(), 1);
    QCOMPARE(drawList.getGroupCount(), 2);
    QCOMPARE(drawList.getElementCount(), 3);
}

void TileRendererTest::cancellation()
{
    RasterTestTree tree;
    tree.size = QSize(256, 64);
    tree.children = { Node::fill(QRectF(0, 0, 256, 64), red()) };
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    const TileRendererTestControl control(2);
    QVERIFY(!renderer.draw(QRect(0, 0, 256, 64), &control));

    // Two of the four tiles
    QCOMPARE(sink.getValues()[127 * 4 + 3], 1.0f);
    QCOMPARE(sink.getValues()[128 * 4 + 3], 0.0f);
}

void TileRendererTest::imageSinkRounding()
{
    // Steps of 8 bits and values around their middle: v * 255 is rounded to the nearest number. In 16 bits v * 65535.
    RasterTestTree tree;
    tree.size = QSize(256, 1);
    std::vector<double> values;
    for (int i = 0; i < 256; ++i)
    {
        const double value = std::clamp((i + (i % 3 - 1) * 0.45) / 255.0, 0.0, 1.0);
        values.push_back(value);
        tree.children.push_back(Node::fill(QRectF(i, 0, 1, 1), RasterSourceColor::rgb(value, 0.0, 1.0)));
    }
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
    const pdf::PDFRGB white = { 1.0f, 1.0f, 1.0f };
    pdf::PDFRasterImageSink sink8(drawList, pdf::PDFRasterImageSink::Depth::Bits8, white);
    pdf::PDFRasterImageSink sink16(drawList, pdf::PDFRasterImageSink::Depth::Bits16, white);
    pdf::PDFTileRenderer(drawList, sink8).draw(QRect(0, 0, 256, 1));
    pdf::PDFTileRenderer(drawList, sink16).draw(QRect(0, 0, 256, 1));
    for (int i = 0; i < 256; ++i)
    {
        QCOMPARE(sink8.getImage().pixel(i, 0), qRgb(i, 0, 255));
        const QRgba64 color = reinterpret_cast<const QRgba64*>(sink16.getImage().constScanLine(0))[i];
        QVERIFY(std::abs(int(color.red()) - values[size_t(i)] * 65535.0) <= 0.51);
        QCOMPARE(int(color.blue()), 65535);
        QCOMPARE(int(color.green()), 0);
        QCOMPARE(int(color.alpha()), 65535);
    }
}

void TileRendererTest::imageSinkPaper()
{
    // The color with the alpha 0.4 on a yellow paper is 0.6 * paper + 0.4 * color. Without a paper the color is not mixed.
    RasterTestTree tree;
    tree.size = QSize(100, 20);
    tree.children = { Node::fill(QRectF(0, 0, 50, 20), RasterSourceColor::rgb(0.8, 0.0, 0.2), Mode::Normal, 0.4) };
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
    pdf::PDFRasterImageSink paperSink(drawList, pdf::PDFRasterImageSink::Depth::Bits8, pdf::PDFRGB{ 1.0f, 1.0f, 0.0f });
    pdf::PDFTileRenderer(drawList, paperSink).draw(QRect(0, 0, 100, 20));
    QCOMPARE(paperSink.getImage().pixel(10, 10), qRgb(235, 153, 20));       // 0.6 + 0.32, 0.6, 0.08
    QCOMPARE(paperSink.getImage().pixel(70, 10), qRgb(255, 255, 0));

    pdf::PDFRasterImageSink sink(drawList, pdf::PDFRasterImageSink::Depth::Bits8, std::nullopt);
    QCOMPARE(sink.getImage().pixel(10, 10), qRgba(255, 255, 255, 0));
    pdf::PDFTileRenderer(drawList, sink).draw(QRect(0, 0, 100, 20));
    QCOMPARE(sink.getImage().pixel(10, 10), qRgba(204, 0, 51, 102));
    QCOMPARE(sink.getImage().pixel(70, 10), qRgba(255, 255, 255, 0));

    // The part that was not drawn has the color of the paper
    const pdf::PDFRasterImageSink emptySink(drawList, pdf::PDFRasterImageSink::Depth::Bits16, pdf::PDFRGB{ 1.0f, 1.0f, 0.0f });
    QCOMPARE(emptySink.getImage().pixel(10, 10), qRgb(255, 255, 0));
}

void TileRendererTest::imageSinkTiles()
{
    // Tiles without any element are not computed, so their pixels have to be rounded to the same paper as the others
    RasterTestTree tree;
    tree.size = QSize(300, 130);
    tree.children = { Node::fill(QRectF(30.5, 10.5, 60, 50), RasterSourceColor::rgb(0.3, 0.6, 0.9), Mode::Normal, 0.4) };
    for (const pdf::PDFRasterImageSink::Depth depth : { pdf::PDFRasterImageSink::Depth::Bits8, pdf::PDFRasterImageSink::Depth::Bits16 })
    {
        // 0.494995028 is just at a limit of the rounding to 16 bits: 1 - (1 - p) is another number than p
        for (const std::optional<pdf::PDFRGB>& paper : { std::optional<pdf::PDFRGB>(pdf::PDFRGB{ 0.5f, 0.3f, 1.5f }), std::optional<pdf::PDFRGB>(pdf::PDFRGB{ 0.494995028f, 0.494995028f, 0.494995028f }), std::optional<pdf::PDFRGB>() })
        {
            std::vector<QImage> images;
            for (const int tileSize : { 64, 256 })
            {
                Settings settings = tree.createSettings();
                settings.tileSize = tileSize;
                const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
                pdf::PDFRasterImageSink sink(drawList, depth, paper);
                pdf::PDFTileRenderer(drawList, sink).draw(QRect(QPoint(0, 0), tree.size));
                images.push_back(sink.getImage());
            }
            QCOMPARE(images[0], images[1]);
            QCOMPARE(images[0].pixel(250, 100), !paper ? qRgba(255, 255, 255, 0) : (*paper)[0] == 0.5f ? qRgb(128, 77, 255) : qRgb(126, 126, 126));
        }
    }
}

void TileRendererTest::imageSinkConversion()
{
    // A CMYK page is converted first, then composited with the paper (11.4.7): (0.2, 0.4, 0, 0.1) is (0.7, 0.5, 0.9) by 10.4.2.5;
    // with the alpha 0.5 on white (0.85, 0.75, 0.95). A gray page: 0.2 with the alpha 0.5 is 0.6.
    RasterTestTree tree;
    tree.pageSpace = RasterColorSpace::Model::CMYK;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::cmyk(0.2, 0.4, 0.0, 0.1), Mode::Normal, 0.5) };
    const auto getColor = [&tree](int x)
    {
        const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
        pdf::PDFRasterImageSink sink(drawList, pdf::PDFRasterImageSink::Depth::Bits8, pdf::PDFRGB{ 1.0f, 1.0f, 1.0f });
        pdf::PDFTileRenderer(drawList, sink).draw(QRect(0, 0, 16, 6));
        return sink.getImage().pixel(x, 2);
    };
    QCOMPARE(getColor(3), qRgb(217, 191, 242));
    QCOMPARE(getColor(12), qRgb(255, 255, 255));

    tree.pageSpace = RasterColorSpace::Model::Gray;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.2), Mode::Normal, 0.5) };
    QCOMPARE(getColor(3), qRgb(153, 153, 153));
}

void TileRendererTest::imageSinkOfInvalidList()
{
    RasterTestTree tree;
    Settings settings = tree.createSettings();
    settings.size = QSize();
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    pdf::PDFRasterImageSink sink(drawList, pdf::PDFRasterImageSink::Depth::Bits8, std::nullopt);
    QVERIFY(sink.getImage().isNull());
    QVERIFY(!pdf::PDFTileRenderer(drawList, sink).draw(QRect(0, 0, 10, 10)));

    // A picture that cannot be allocated: 2^20 x 2^20 pixels
    tree.size = QSize(1 << 20, 1 << 20);
    tree.children = { Node::fill(QRectF(0, 0, 10, 10), red()) };
    const pdf::PDFRasterDrawList largeList(tree.createScene(), tree.createSettings());
    pdf::PDFRasterImageSink largeSink(largeList, pdf::PDFRasterImageSink::Depth::Bits8, std::nullopt);
    QVERIFY(largeSink.getImage().isNull());
    QVERIFY(pdf::PDFTileRenderer(largeList, largeSink).drawTile(0));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Pages
// ---------------------------------------------------------------------------------------------------------------------

void TileRendererTest::catalog_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QByteArray>("name");
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
    {
        QTest::addRow("%s, paper", testCase.name.constData()) << int(RasterTestImage::Kind::Paper) << testCase.name;
        QTest::addRow("%s, page group", testCase.name.constData()) << int(RasterTestImage::Kind::PageGroup) << testCase.name;
    }
}

void TileRendererTest::catalog()
{
    QFETCH(int, kind);
    QFETCH(QByteArray, name);

    const RasterTestCase& testCase = RasterTestCatalog::getCase(name);
    const RasterTestTileDrawer& drawer = getDrawer(kind);
    const QStringList features = drawer.getMissingFeatures(testCase.createDocument(), 0, testCase.options);
    if (!features.empty())
    {
        QSKIP(qPrintable("Not implemented yet: " + features.join(", ")));
    }
    const QString failure = testCase.check(drawer);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void TileRendererTest::catalogPairs_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("index");
    const std::vector<RasterTestPair>& pairs = RasterTestCatalog::getPairs();
    for (size_t i = 0; i < pairs.size(); ++i)
    {
        QTest::addRow("%s, paper", pairs[i].name.constData()) << int(RasterTestImage::Kind::Paper) << int(i);
        QTest::addRow("%s, page group", pairs[i].name.constData()) << int(RasterTestImage::Kind::PageGroup) << int(i);
    }
}

void TileRendererTest::catalogPairs()
{
    QFETCH(int, kind);
    QFETCH(int, index);

    const RasterTestPair& pair = RasterTestCatalog::getPairs()[size_t(index)];
    const RasterTestTileDrawer& drawer = getDrawer(kind);
    QStringList features = drawer.getMissingFeatures(pair.createFirst(), 0, pair.options) + drawer.getMissingFeatures(pair.createSecond(), 0, pair.options);
    features.removeDuplicates();
    if (!features.empty())
    {
        QSKIP(qPrintable("Not implemented yet: " + features.join(", ")));
    }
    const QString failure = pair.check(drawer);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void TileRendererTest::catalogIsDrawn()
{
    // The cases that wait are skipped, so a fault that would make all of them wait has to be seen here
    int drawnCount = 0;
    for (const RasterTestCase& testCase : RasterTestCatalog::getCases())
    {
        drawnCount += getDrawer(int(RasterTestImage::Kind::Paper)).getMissingFeatures(testCase.createDocument(), 0, testCase.options).empty() ? 1 : 0;
    }
    QVERIFY2(drawnCount >= 60, qPrintable(QString("Only %1 cases are drawn").arg(drawnCount)));
}

void TileRendererTest::randomPages_data()
{
    QTest::addColumn<int>("set");
    QTest::addColumn<int>("kind");
    for (int i = 0; i < int(RasterSceneOptions::getRandomSets().size()); ++i)
    {
        QTest::addRow("set %d, paper", i) << i << int(RasterTestImage::Kind::Paper);
        QTest::addRow("set %d, page group", i) << i << int(RasterTestImage::Kind::PageGroup);
    }
}

void TileRendererTest::randomPages()
{
    QFETCH(int, set);
    QFETCH(int, kind);

    // Without the content that waits: images, patterns and shadings, soft masks, overprint, spot inks
    RasterSceneOptions options = RasterSceneOptions::getRandomSets()[size_t(set)];
    options.isImage = false;
    options.isPattern = false;
    options.isSoftMask = false;
    options.isOverprint = false;
    options.inkCount = 0;
    const RasterTestTileDrawer& drawer = getDrawer(kind);
    const double tolerance = RasterTestComparison::getTolerance(drawer.getKind());
    const QString failure = RasterRandomPages::run(RasterRandomPages::getFirstSeed(1), RasterRandomPages::getCount(15), options,
                                                   [&drawer, tolerance](const RasterScene& scene) { return RasterRandomPages::checkScene(scene, drawer, tolerance); });
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

QTEST_MAIN(TileRendererTest)

#include "tst_tilerenderertest.moc"
