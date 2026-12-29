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

// The compositor of the new transparency renderer (PDFRasterDrawList, PDFTileRenderer): trees of groups against the reference
// compositor, all blend modes, and the shortcuts of the chapter 4 of roadmap/transparency-renderer-speed.md, each used exactly when
// its condition holds. The expected values come from RasterReferenceCompositor, or are computed in the test.
//
//     PDF4QT_RASTER_RANDOM_COUNT=<n>, PDF4QT_RASTER_RANDOM_SEED=<n>|time      a longer run of the random trees

#include <QtTest>

#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"
#include "rastertestreference.h"
#include "rastertestscene.h"
#include "rastertesttree.h"

using namespace pdftest;

class CompositorTest : public QObject
{
    Q_OBJECT

private slots:
    void randomTrees_data();
    void randomTrees();
    void blendModes_data();
    void blendModes();
    void fillStrokeWithAlpha();
    void knockoutErasesByShape();
    void nonIsolatedGroupReadsBackdropOnce();
    void colorSpaceOfGroupIsConverted();
    void nonIsolatedGroupIgnoresItsSpace();
    void shortcuts_data();
    void shortcuts();
    void backdropIsReadOnlyWhenNeeded_data();
    void backdropIsReadOnlyWhenNeeded();
    void shapeIsComputedOnlyWhenNeeded();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Settings = pdf::PDFRasterDrawListSettings;

    /// A color times its alpha: single operations have the error of floats, the longest trees add up some of them
    static constexpr double TOLERANCE = 2e-5;

    static RasterSourceColor red() { return RasterSourceColor::rgb(0.9, 0.2, 0.1); }
    static RasterSourceColor blue() { return RasterSourceColor::rgb(0.1, 0.3, 0.8); }
    static RasterSourceColor green() { return RasterSourceColor::rgb(0.2, 0.7, 0.4); }

    /// The first pixel of the picture
    static std::vector<float> getPixel(const RasterTestTree& tree, Settings::Shortcuts shortcuts);

    /// Compares the first pixel drawn with and without the shortcuts
    static void comparePixel(const RasterTestTree& tree, const std::vector<double>& expected);
};

void CompositorTest::randomTrees_data()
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

void CompositorTest::randomTrees()
{
    QFETCH(int, space);
    QFETCH(int, shortcuts);
    QFETCH(int, count);

    const quint64 firstSeed = RasterRandomPages::getFirstSeed(1);
    const int treeCount = RasterRandomPages::getCount(count);
    for (int i = 0; i < treeCount; ++i)
    {
        // Every third tree is deep and narrow
        const quint64 seed = firstSeed + quint64(i);
        const bool isDeep = i % 3 == 0;
        const RasterTestTree tree = RasterTestTreeGenerator(seed).create(RasterColorSpace::Model(space), QSize(20, 4), isDeep ? 6 : 3, isDeep ? 2 : 4);
        Settings settings = tree.createSettings();
        settings.shortcuts = Settings::Shortcuts(shortcuts);
        if (!tree.check(settings, TOLERANCE).isEmpty())
        {
            const RasterTestTree reduced = tree.reduce(settings, TOLERANCE);
            QFAIL(qPrintable(QString("Seed %1: %2\n%3").arg(seed).arg(reduced.check(settings, TOLERANCE), reduced.toString())));
        }
    }
}

void CompositorTest::blendModes_data()
{
    QTest::addColumn<int>("space");
    QTest::addColumn<int>("mode");

    static const char* const spaces[] = { "gray", "RGB", "CMYK" };
    const std::vector<Mode>& modes = RasterReferenceBlend::getAllModes();
    for (int space = 0; space < 3; ++space)
    {
        for (size_t i = 0; i < modes.size(); ++i)
        {
            QTest::addRow("%s, %s", spaces[space], RasterReferenceBlend::getName(modes[i]).constData()) << space << int(i);
        }
    }
}

void CompositorTest::blendModes()
{
    QFETCH(int, space);
    QFETCH(int, mode);

    // Each column has a color of the backdrop, each row one of the source. The components have all pairs of the values 0 ... 1.
    const std::vector<double> values = { 0.0, 0.1, 0.25, 0.4, 0.5, 0.6, 0.8, 1.0 };
    const int count = int(values.size());
    const RasterColorSpace::Model model = RasterColorSpace::Model(space);
    const auto getColor = [&values, count, model](int index)
    {
        const auto get = [&values, count, index](int shift) { return values[size_t((index + shift) % count)]; };
        switch (model)
        {
            case RasterColorSpace::Model::Gray:
                return RasterSourceColor::gray(get(0));
            case RasterColorSpace::Model::RGB:
                return RasterSourceColor::rgb(get(0), get(3), get(5));
            default:
                return RasterSourceColor::cmyk(get(0), get(3), get(5), get(6));
        }
    };

    for (const double backdropAlpha : { 0.0, 0.3, 1.0 })
    {
        for (const double alpha : { 0.6, 1.0 })
        {
            RasterTestTree tree;
            tree.pageSpace = model;
            tree.size = QSize(count, count);
            for (int i = 0; i < count; ++i)
            {
                tree.children.push_back(Node::fill(QRectF(i, 0, 1, count), getColor(i), Mode::Normal, backdropAlpha));
            }
            for (int i = 0; i < count; ++i)
            {
                // The fraction of the pixel is a shape
                tree.children.push_back(Node::fill(QRectF(0, i, count, i % 2 == 0 ? 1.0 : 0.75), getColor(i), RasterReferenceBlend::getAllModes()[size_t(mode)], alpha));
            }
            const QString failure = tree.check(tree.createSettings(), TOLERANCE);
            QVERIFY2(failure.isEmpty(), qPrintable(QString("Backdrop %1, alpha %2: %3").arg(backdropAlpha).arg(alpha).arg(failure)));
        }
    }
}

std::vector<float> CompositorTest::getPixel(const RasterTestTree& tree, Settings::Shortcuts shortcuts)
{
    Settings settings = tree.createSettings();
    settings.shortcuts = shortcuts;
    const RasterTestTree::Image image = tree.draw(settings);
    return std::vector<float>(image.values.cbegin(), image.values.cbegin() + image.channelCount);
}

void CompositorTest::comparePixel(const RasterTestTree& tree, const std::vector<double>& expected)
{
    for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
    {
        const std::vector<float> pixel = getPixel(tree, shortcuts);
        QCOMPARE(pixel.size(), expected.size());
        for (size_t i = 0; i < expected.size(); ++i)
        {
            QVERIFY2(std::abs(double(pixel[i]) - expected[i]) < 1e-6, qPrintable(QString("Channel %1: %2, expected %3").arg(i).arg(double(pixel[i])).arg(expected[i])));
        }
    }
}

void CompositorTest::fillStrokeWithAlpha()
{
    // B with the alpha 0.5 over opaque white: the pixel is inside of the fill and the stroke covers it whole. The fill is knocked
    // out (11.7.4.4), so only the stroke is composited: 0.5 * white + 0.5 * stroke.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::rgb(1, 1, 1)),
                      Node::fillStroke(QRectF(0, 0, 10, 6), 4.0, RasterSourceColor::rgb(1, 0, 0), RasterSourceColor::rgb(0, 0, 1)).withAlpha(0.5) };
    comparePixel(tree, { 0.5, 0.5, 1.0, 1.0 });

    // The stroke covers a half of the pixel: a = (1 - 0.5) * 0.4 + 0.5 * 0.4 with the alpha 0.4 of both, the color is the mean of
    // both colors: (0.5, 0, 0.5)
    tree.children = { Node::fillStroke(QRectF(0, 0, 10, 20), 1.0, RasterSourceColor::rgb(1, 0, 0), RasterSourceColor::rgb(0, 0, 1)).withAlpha(0.4) };
    tree.children.front().rects.front().setTop(-10.0);
    comparePixel(tree, { 0.5, 0.0, 0.5, 0.4 });
}

void CompositorTest::knockoutErasesByShape()
{
    // A knockout group: the second object has the alpha 0.25. It replaces the first one where its shape is 1, so of the
    // opaque red object nothing remains, a = 0.25. With AIS the alpha is the shape: a = (1 - 0.25) * 1 + 0.25 = 1 and the
    // color is 0.75 * red + 0.25 * blue.
    const Node first = Node::fill(QRectF(0, 0, 4, 4), RasterSourceColor::rgb(1, 0, 0));
    const Node second = Node::fill(QRectF(0, 0, 4, 4), RasterSourceColor::rgb(0, 0, 1));
    RasterTestTree tree;
    tree.children = { Node::group(false, true, { first, second.withAlpha(0.25) }) };
    comparePixel(tree, { 0.0, 0.0, 1.0, 0.25 });
    tree.children = { Node::group(false, true, { first, second.withAlpha(0.25, true) }) };
    comparePixel(tree, { 0.75, 0.0, 0.25, 1.0 });
}

void CompositorTest::nonIsolatedGroupReadsBackdropOnce()
{
    // The backdrop is an opaque gray 0.5. A non-isolated group painted with the alpha 0.5 has an object 0.5 with Multiply:
    // Cs = 0.5 * 0.5 = 0.25, a = 1. The backdrop is not a part of the result of the group, so the pixel is
    // 0.5 * 0.5 + 0.5 * 0.25 = 0.375. In an isolated group Multiply has no backdrop: 0.5 * 0.5 + 0.5 * 0.5 = 0.5.
    const QRectF rect(0, 0, 4, 4);
    const std::vector<Node> objects = { Node::fill(rect, RasterSourceColor::gray(0.5), Mode::Multiply), Node::fill(QRectF(2, 2, 2, 2), RasterSourceColor::gray(0.1)) };
    RasterTestTree tree;
    tree.pageSpace = RasterColorSpace::Model::Gray;
    tree.children = { Node::fill(rect, RasterSourceColor::gray(0.5)), Node::group(false, false, objects).withAlpha(0.5) };
    comparePixel(tree, { 0.375, 1.0 });
    tree.children.back() = Node::group(true, false, objects).withAlpha(0.5);
    comparePixel(tree, { 0.5, 1.0 });
}

void CompositorTest::colorSpaceOfGroupIsConverted()
{
    // Multiply in an isolated group of DeviceCMYK on an RGB page. The complements are multiplied: C = 1 - 0.8 * 1 = 0.2,
    // M = 1 - 1 * 0.9 = 0.1, Y = 0, K = 1 - 0.5 * 0.5 = 0.75. The result is converted (10.4.2.5): R = 1 - (C + K) = 0.05,
    // G = 1 - (M + K) = 0.15, B = 1 - (Y + K) = 0.25.
    const QRectF rect(0, 0, 4, 4);
    RasterTestTree tree;
    tree.children = { Node::group(true, false, { Node::fill(rect, RasterSourceColor::cmyk(0.2, 0.0, 0.0, 0.5)), Node::fill(rect, RasterSourceColor::cmyk(0.0, 0.1, 0.0, 0.5), Mode::Multiply) }).withSpace(RasterColorSpace::Model::CMYK) };
    comparePixel(tree, { 0.05, 0.15, 0.25, 1.0 });

    // One tile with more different colors than one call of the color management gets, with uncovered pixels between them
    RasterTestTree large;
    large.size = QSize(256, 40);
    std::vector<Node> columns;
    for (int i = 0; i < 250; ++i)
    {
        columns.push_back(Node::fill(QRectF(i, i % 7, 1, 30), RasterSourceColor::cmyk(i / 250.0, 0.3, 0.1, 0.2)));
    }
    for (int i = 0; i < 40; ++i)
    {
        columns.push_back(Node::fill(QRectF(0, i, 256, 1), RasterSourceColor::cmyk(0.1, i / 40.0, 0.7, 0.0), Mode::Multiply, i % 5 == 0 ? 0.0 : 0.5));
    }
    large.children = { Node::fill(QRectF(0, 0, 100, 40), blue()), Node::group(true, false, columns).withSpace(RasterColorSpace::Model::CMYK).withAlpha(0.7) };
    Settings settings = large.createSettings();
    settings.tileSize = 256;
    const QString failure = large.check(settings, TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void CompositorTest::nonIsolatedGroupIgnoresItsSpace()
{
    // 11.6.6: only an isolated group has a space of its own. The colors of the test above are
    // converted first and multiplied in the RGB of the page: 0.3 * 0.5, 0.5 * 0.4, 0.5 * 0.5.
    const QRectF rect(0, 0, 4, 4);
    RasterTestTree tree;
    tree.children = { Node::group(false, false, { Node::fill(rect, RasterSourceColor::cmyk(0.2, 0.0, 0.0, 0.5)), Node::fill(rect, RasterSourceColor::cmyk(0.0, 0.1, 0.0, 0.5), Mode::Multiply) }).withSpace(RasterColorSpace::Model::CMYK) };
    comparePixel(tree, { 0.15, 0.2, 0.25, 1.0 });
}

void CompositorTest::shortcuts_data()
{
    // The number of the groups (with the page) and of all elements that remain
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<int>("groupCount");
    QTest::addColumn<int>("elementCount");

    const QRectF left(0, 0, 10, 6);
    const QRectF right(5.5, 0, 9, 6);
    const QRectF cut(2.5, 0, 6, 6);
    const Node opaque1 = Node::fill(left, red());
    const Node opaque2 = Node::fill(right, blue());
    const Node half1 = opaque1.withAlpha(0.5);
    const Node half2 = opaque2.withAlpha(0.4);
    const Node multiply = opaque2.withMode(Mode::Multiply);
    const Node both = Node::fillStroke(left, 2.0, red(), blue());

    // Text
    QTest::newRow("text, one paint") << Node::text({ left, right }, red()).withAlpha(0.5).withMode(Mode::Multiply) << 1 << 1;
    QTest::newRow("text, one paint, AIS") << Node::text({ left, right }, red()).withAlpha(0.5, true) << 1 << 1;
    QTest::newRow("text, no knockout, opaque") << Node::text({ left, right }, red(), false) << 1 << 1;
    QTest::newRow("text, no knockout, opaque, clip around") << Node::text({ left, right }, red(), false).withClip(QRectF(0, 0, 16, 6)) << 1 << 1;
    QTest::newRow("text, no knockout, opaque, clip cuts") << Node::text({ left, right }, red(), false).withClip(cut) << 1 << 2;
    QTest::newRow("text, no knockout, alpha") << Node::text({ left, right }, red(), false).withAlpha(0.5) << 1 << 2;
    QTest::newRow("text, no knockout, Multiply") << Node::text({ left, right }, red(), false).withMode(Mode::Multiply) << 1 << 2;
    QTest::newRow("text, more paints, opaque") << Node::group(false, true, { Node::text({ left }, red()), Node::text({ right }, blue()) }) << 1 << 2;
    QTest::newRow("text, more paints, opaque, clip cuts") << Node::group(false, true, { Node::text({ left }, red()), Node::text({ right }, blue()) }).withClip(cut) << 2 << 3;
    QTest::newRow("text, more paints, alpha") << Node::group(false, true, { Node::text({ left }, red()).withAlpha(0.5), Node::text({ right }, blue()) }) << 2 << 3;

    Node filledText = Node::text({ left, QRectF(-4, 0, 3, 6), QRectF(100, 0, 3, 6), QRectF(-10, -10, 40, 40) }, red()).withAlpha(0.5);
    filledText.type = Node::Type::TextFillStroke;
    filledText.lineWidth = 4.0;
    QTest::newRow("text, fill and stroke, parts outside of the picture") << filledText << 1 << 1;

    // B
    const Node overprint = both.withAlpha(0.5).withOverprint();
    Node fillOverprint = overprint.withMode(Mode::Screen);
    fillOverprint.isStrokeOverprint = false;
    Node otherAlphas = overprint.withMode(Mode::Screen);
    otherAlphas.strokeAlpha = 0.7;
    QTest::newRow("B") << both.withAlpha(0.5).withMode(Mode::Screen) << 1 << 1;
    QTest::newRow("B, overprint, Normal") << overprint << 1 << 1;
    QTest::newRow("B, overprint, AIS") << overprint.withAlpha(0.5, true) << 2 << 3;
    const Node overprintOpaque = both.withOverprint();
    Node fillOpacity = overprint.withSource(true, true, true);
    fillOpacity.isStrokeSource = false;
    QTest::newRow("B, overprint, opacity of the source") << overprint.withSource(false, true) << 2 << 3;
    QTest::newRow("B, overprint, alpha 1, opacity of the source") << overprintOpaque.withSource(false, true) << 1 << 2;
    QTest::newRow("B, overprint, alpha of the source") << overprint.withSource(false, false, true) << 2 << 3;
    QTest::newRow("B, overprint, alpha 1, alpha of the source") << overprintOpaque.withSource(false, false, true) << 1 << 2;
    QTest::newRow("B, overprint, shape of the source") << overprint.withSource(true, false) << 1 << 1;
    QTest::newRow("B, overprint, opacity of the source of the fill") << fillOpacity << 1 << 1;
    QTest::newRow("B, no overprint, opacity of the source") << both.withAlpha(0.5).withSource(false, true, true) << 1 << 1;
    QTest::newRow("B, overprint of the fill, Screen") << fillOverprint << 1 << 1;
    QTest::newRow("B, overprint, other alphas, Screen") << otherAlphas << 1 << 1;
    QTest::newRow("B, only the stroke is in the picture") << Node::fillStroke(QRectF(-4, 0, 3, 6), 4.0, red(), blue()).withAlpha(0.5).withMode(Mode::Screen).withClip(QRectF(0, 0, 0.5, 6)) << 1 << 1;
    QTest::newRow("B, only the fill is in the picture") << Node::fillStroke(QRectF(-10, -10, 40, 40), 4.0, red(), blue()).withAlpha(0.5).withMode(Mode::Screen).withClip(cut) << 1 << 1;
    QTest::newRow("B, overprint, Screen") << overprint.withMode(Mode::Screen) << 2 << 3;

    // Groups that have no effect
    QTest::newRow("non-isolated, Multiply") << Node::group(false, false, { opaque1, multiply }) << 1 << 2;
    QTest::newRow("isolated, Multiply") << Node::group(true, false, { opaque1, multiply }) << 2 << 3;
    QTest::newRow("isolated, Normal, alphas") << Node::group(true, false, { half1, half2 }) << 1 << 2;
    QTest::newRow("isolated, Normal, nested Multiply") << Node::group(true, false, { half1, Node::group(false, false, { opaque1, multiply }).withAlpha(0.5) }) << 3 << 5;
    QTest::newRow("isolated, Normal, nested isolated Multiply") << Node::group(true, false, { half1, Node::group(true, false, { opaque1, multiply }).withAlpha(0.5) }) << 2 << 4;
    QTest::newRow("knockout, opaque") << Node::group(false, true, { opaque1, opaque2 }) << 1 << 2;
    QTest::newRow("knockout, shapes by AIS") << Node::group(false, true, { opaque1.withAlpha(0.5, true), opaque2.withAlpha(0.4, true) }) << 1 << 2;
    QTest::newRow("knockout, mask") << Node::group(false, true, { opaque1, opaque2.withMask() }) << 2 << 3;
    QTest::newRow("knockout, mask by AIS") << Node::group(false, true, { opaque1, opaque2.withAlpha(1.0, true).withMask() }) << 1 << 2;
    QTest::newRow("knockout, opacity of the source") << Node::group(false, true, { opaque1, opaque2.withSource(true, true) }) << 2 << 3;
    QTest::newRow("knockout, opacity of the source by AIS") << Node::group(false, true, { opaque1, opaque2.withAlpha(0.5, true).withSource(false, true) }) << 1 << 2;
    QTest::newRow("knockout, alpha of the source with AIS") << Node::group(false, true, { opaque1, opaque2.withAlpha(0.5, true).withSource(false, false, true) }) << 2 << 3;
    QTest::newRow("knockout, shape of the source") << Node::group(false, true, { opaque1, opaque2.withSource(true, false) }) << 1 << 2;
    QTest::newRow("mask of the group") << Node::group(false, false, { half1, half2 }).withMask() << 2 << 3;
    QTest::newRow("knockout, alphas") << Node::group(false, true, { half1, half2 }) << 2 << 3;
    QTest::newRow("knockout, Multiply") << Node::group(false, true, { opaque1, multiply }) << 2 << 3;
    QTest::newRow("knockout in knockout, Multiply") << Node::group(false, true, { half1, Node::group(false, true, { half2, multiply }) }) << 2 << 4;
    QTest::newRow("non-knockout in knockout, alphas") << Node::group(false, true, { half1, Node::group(false, false, { half1, half2 }) }) << 3 << 5;
    QTest::newRow("alpha of the group") << Node::group(false, false, { half1, half2 }).withAlpha(0.5) << 2 << 3;
    QTest::newRow("mode of the group") << Node::group(false, false, { half1, half2 }).withMode(Mode::Darken) << 2 << 3;
    QTest::newRow("clip around the group") << Node::group(false, false, { half1, half2 }).withClip(QRectF(0, 0, 16, 6)) << 1 << 2;
    QTest::newRow("clip cuts the group") << Node::group(false, false, { half1, half2 }).withClip(cut) << 2 << 3;
    QTest::newRow("other space") << Node::group(true, false, { half1, half2 }).withSpace(RasterColorSpace::Model::CMYK) << 2 << 3;
    QTest::newRow("same space") << Node::group(true, false, { half1, half2 }).withSpace(RasterColorSpace::Model::RGB) << 1 << 2;

    // Groups with one element
    QTest::newRow("single, alphas and mode") << Node::group(true, false, { half1 }).withAlpha(0.5).withMode(Mode::Multiply) << 1 << 1;
    QTest::newRow("single, both AIS") << Node::group(true, false, { opaque1.withAlpha(0.5, true) }).withAlpha(0.5, true) << 1 << 1;
    QTest::newRow("single, one AIS") << Node::group(true, false, { opaque1.withAlpha(0.5, true) }).withAlpha(0.5) << 2 << 2;
    QTest::newRow("single, AIS and the alpha 1") << Node::group(true, false, { opaque1.withAlpha(1.0, true) }).withAlpha(0.5) << 1 << 1;
    QTest::newRow("single, Multiply") << Node::group(true, false, { multiply }).withAlpha(0.5) << 2 << 2;
    QTest::newRow("single, other space") << Node::group(true, false, { half1 }).withAlpha(0.5).withSpace(RasterColorSpace::Model::Gray) << 2 << 2;
    QTest::newRow("single, two clips") << Node::group(true, false, { both.withClip(cut) }).withAlpha(0.5).withClip(QRectF(1.5, 0, 9, 6)) << 1 << 1;
    QTest::newRow("single, B, alpha") << Node::group(true, false, { both.withAlpha(0.6) }).withAlpha(0.5) << 1 << 1;
    QTest::newRow("single, B, AIS") << Node::group(true, false, { both.withAlpha(0.6, true) }).withAlpha(0.5, true) << 2 << 2;
    QTest::newRow("single, B, Multiply") << Node::group(true, false, { both.withAlpha(0.6) }).withMode(Mode::Multiply) << 2 << 2;
    QTest::newRow("single, text, alpha") << Node::group(true, false, { Node::text({ left, right }, red()) }).withAlpha(0.5) << 1 << 1;
    QTest::newRow("single, text, AIS") << Node::group(true, false, { Node::text({ left, right }, red()) }).withAlpha(0.5, true) << 2 << 2;
    QTest::newRow("single, mask of the element") << Node::group(true, false, { half1.withMask() }).withAlpha(0.5) << 1 << 1;
    QTest::newRow("single, mask of the group") << Node::group(true, false, { half1 }).withAlpha(0.5).withMask() << 1 << 1;
    QTest::newRow("single, two masks") << Node::group(true, false, { half1.withMask() }).withMask() << 2 << 2;
    QTest::newRow("single, mask of the element, one AIS") << Node::group(true, false, { opaque1.withMask() }).withAlpha(0.5, true) << 2 << 2;
    QTest::newRow("single, mask of the group, one AIS") << Node::group(true, false, { half1 }).withAlpha(1.0, true).withMask() << 2 << 2;
    QTest::newRow("single, opacity of the source, one AIS") << Node::group(true, false, { opaque1.withSource(false, true) }).withAlpha(0.5, true) << 2 << 2;
    QTest::newRow("single, alpha of the source, one AIS") << Node::group(true, false, { opaque1.withSource(true, false, true) }).withAlpha(0.5, true) << 1 << 1;
    QTest::newRow("single, source, one AIS") << Node::group(true, false, { opaque1.withSource(true, false) }).withAlpha(0.5, true) << 1 << 1;
    QTest::newRow("single, group") << Node::group(true, false, { Node::group(false, false, { opaque1, multiply }).withAlpha(0.5) }).withAlpha(0.5).withMode(Mode::Screen) << 2 << 3;
}

void CompositorTest::shortcuts()
{
    QFETCH(RasterTestTreeNode, node);
    QFETCH(int, groupCount);
    QFETCH(int, elementCount);

    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 12, 4), green()).withAlpha(0.7), node };
    const pdf::PDFRasterScene scene = tree.createScene();
    Settings settings = tree.createSettings();
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QCOMPARE(drawList.getGroupCount(), groupCount);
    QCOMPARE(drawList.getElementCount(), elementCount + 1);

    // The same picture with and without the shortcuts
    QString failure = tree.check(settings, TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    settings.shortcuts = Settings::NoShortcut;
    failure = tree.check(settings, TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void CompositorTest::backdropIsReadOnlyWhenNeeded_data()
{
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<bool>("isUsed");

    const Node normal = Node::fill(QRectF(0, 0, 10, 6), red(), Mode::Normal, 0.5);
    const Node multiply = Node::fill(QRectF(5, 0, 10, 6), blue(), Mode::Multiply, 0.5);
    QTest::newRow("Normal") << Node::group(false, false, { normal, normal }).withAlpha(0.5) << false;
    QTest::newRow("Multiply") << Node::group(false, false, { normal, multiply }).withAlpha(0.5) << true;
    QTest::newRow("isolated, Multiply") << Node::group(true, false, { normal, multiply }).withAlpha(0.5) << false;
    QTest::newRow("Multiply in a nested group") << Node::group(false, false, { normal, Node::group(false, true, { normal, multiply }) }).withAlpha(0.5) << true;
    QTest::newRow("Multiply in a nested isolated group") << Node::group(false, false, { normal, Node::group(true, true, { normal, Node::group(false, false, { normal, multiply }).withAlpha(0.3) }) }).withAlpha(0.5) << false;
}

void CompositorTest::backdropIsReadOnlyWhenNeeded()
{
    QFETCH(RasterTestTreeNode, node);
    QFETCH(bool, isUsed);

    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 12, 4), green()), node };
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());
    QCOMPARE(drawList.getGroup(drawList.getElement(1).group).isBackdropUsed, isUsed);
    const QString failure = tree.check(tree.createSettings(), TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

void CompositorTest::shapeIsComputedOnlyWhenNeeded()
{
    // The outer group is not knockout, the middle one is, so only the two groups inside of it need the shape
    const Node normal = Node::fill(QRectF(0, 0, 10, 6), red(), Mode::Normal, 0.5);
    const Node multiply = Node::fill(QRectF(5, 0, 10, 6), blue(), Mode::Multiply, 0.5);
    const Node innermost = Node::group(true, false, { normal, multiply }).withAlpha(0.5);
    const Node inner = Node::group(true, false, { multiply, innermost }).withAlpha(0.5);
    const Node knockout = Node::group(true, true, { normal, inner }).withAlpha(0.5);
    RasterTestTree tree;
    tree.children = { normal, Node::group(true, false, { multiply, knockout }).withAlpha(0.5) };
    const pdf::PDFRasterDrawList drawList(tree.createScene(), tree.createSettings());

    std::vector<bool> isShapeUsed;
    for (int i = 0; i < drawList.getGroupCount(); ++i)
    {
        isShapeUsed.push_back(drawList.getGroup(i).isShapeUsed);
    }
    QCOMPARE(isShapeUsed, (std::vector<bool>{ false, false, false, true, true }));
    const QString failure = tree.check(tree.createSettings(), TOLERANCE);
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
}

QTEST_MAIN(CompositorTest)

#include "tst_compositortest.moc"
