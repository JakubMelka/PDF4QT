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
#include "pdfoperationcontrol.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"
#include "rastertestpages.h"
#include "rastertestscene.h"
#include "rastertesttree.h"

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace pdftest;

class RasterPatternTest : public QObject
{
    Q_OBJECT

private slots:
    void randomTrees_data();
    void randomTrees();
    void sameBits();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Tiling = RasterTestTreeTiling;
    using Settings = pdf::PDFRasterDrawListSettings;
    using Model = RasterColorSpace::Model;

    static constexpr double TOLERANCE = 2e-5;

    static RasterTestTree::Image drawScene(const pdf::PDFRasterScene& scene, const Settings& settings);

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

void RasterPatternTest::randomTrees_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("shortcuts");
    QTest::addColumn<int>("count");

    static const char* const spaces[] = { "gray", "RGB", "CMYK" };
    for (int space = 0; space < 3; ++space)
    {
        QTest::addRow("%s, all shortcuts", spaces[space]) << space << int(Settings::AllShortcuts) << 200;
        QTest::addRow("%s, no shortcut", spaces[space]) << space << int(Settings::NoShortcut) << 100;
    }
    for (int shortcut = 1; shortcut <= int(Settings::AllShortcuts); shortcut *= 2)
    {
        QTest::addRow("RGB, without the shortcut 0x%x", shortcut) << 1 << (int(Settings::AllShortcuts) & ~shortcut) << 50;
        QTest::addRow("RGB, only the shortcut 0x%x", shortcut) << 1 << shortcut << 50;
    }
}

void RasterPatternTest::randomTrees()
{
    QFETCH(int, space);
    QFETCH(int, shortcuts);
    QFETCH(int, count);

    // Fills, strokes, texts and B painted by patterns with gaps, touching and overlapping cells, with everything in the cells: blend modes, groups,
    // masks, other patterns
    const quint64 firstSeed = RasterRandomPages::getFirstSeed(2000);
    const int treeCount = RasterRandomPages::getCount(count);
    for (int i = 0; i < treeCount; ++i)
    {
        const quint64 seed = firstSeed + quint64(i);
        RasterTestTreeGenerator generator(seed);
        generator.setNested(i % 2 == 0, true);
        const RasterTestTree tree = generator.create(Model(space), QSize(20, 6), 2, 3);
        Settings settings = tree.createSettings();
        settings.shortcuts = Settings::Shortcuts(shortcuts);
        if (!tree.check(settings, TOLERANCE).isEmpty())
        {
            const RasterTestTree reduced = tree.reduce(settings, TOLERANCE);
            QFAIL(qPrintable(QString("Seed %1: %2\n%3").arg(seed).arg(reduced.check(settings, TOLERANCE), reduced.toString())));
        }
    }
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
