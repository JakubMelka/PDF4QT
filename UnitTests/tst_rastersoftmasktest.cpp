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

// Tests of the soft masks of the graphic state in the new transparency renderer (pdfrastersoftmask.h, ISO 32000-2, 11.5, 11.6.5.1). The
// expected values are computed from the formulas of the specification in the test, or by the reference compositor.

#include <QtTest>

#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdffunction.h"
#include "pdfoperationcontrol.h"
#include "pdfparser.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"
#include "rastertestpages.h"
#include "rastertestscene.h"
#include "rastertesttree.h"

#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

using namespace pdftest;

/// A transfer function that counts its calls
class RasterSoftMaskTestFunction : public pdf::PDFFunction
{
public:
    explicit RasterSoftMaskTestFunction(std::function<std::optional<double>(double)> function) :
        PDFFunction(1, 1, { 0.0, 1.0 }, { }),
        m_function(std::move(function))
    {

    }

    virtual FunctionResult apply(const_iterator x_1, const_iterator x_m, iterator y_1, iterator y_n) const override
    {
        Q_UNUSED(x_m);
        Q_UNUSED(y_n);
        inputs.push_back(*x_1);
        const std::optional<double> result = m_function(*x_1);
        if (!result)
        {
            return QString("no result");
        }
        *y_1 = *result;
        return true;
    }

    mutable std::vector<double> inputs;

private:
    std::function<std::optional<double>(double)> m_function;
};

class RasterSoftMaskTest : public QObject
{
    Q_OBJECT

private slots:
    void randomTrees_data();
    void randomTrees();
    void randomPages_data();
    void randomPages();
    void sameBits();

    void luminosityOfDeviceSpaces_data();
    void luminosityOfDeviceSpaces();
    void luminosityOfCalibratedSpaces();
    void luminosityOfProfile();
    void backdropColor();
    void backdropOfGroup();
    void alphaIgnoresColors();
    void transferFunction();
    void transferFunctionOnce();
    void failedTransferFunction();
    void outsideOfGroup();
    void maskInMask();
    void sharedMask();

    void exactZeroAndOne();
    void skippedElements();
    void skippedGroup();
    void onlyTouchedTiles();

    void depthLimit();
    void cycle();
    void countLimit();
    void workLimit();
    void invalidMasks();
    void canceled();
    void memory();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Mask = RasterTestTreeMask;
    using Settings = pdf::PDFRasterDrawListSettings;
    using Model = RasterColorSpace::Model;

    static constexpr double TOLERANCE = 2e-5;

    static RasterSourceColor red() { return RasterSourceColor::rgb(0.9, 0.2, 0.1); }
    static RasterSourceColor white() { return RasterSourceColor::gray(1.0); }

    /// A mask by the luminosity of an isolated group
    static Mask createMask(std::vector<Node> children, Model space = Model::Gray);

    /// An opaque black object over the whole picture with the mask: the alpha of the picture is the mask
    static RasterTestTree createMasked(const Mask& mask);

    static RasterTestTree::Image drawScene(const pdf::PDFRasterScene& scene, const Settings& settings);

    static pdf::PDFColorSpacePointer createSpace(const QByteArray& text)
    {
        const pdf::PDFDocument document;
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    }

    /// An ICCBased space
    static pdf::PDFColorSpacePointer createProfileSpace(const QByteArray& profile, int componentCount)
    {
        pdf::PDFDictionaryBuilder dictionary;
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("N"), pdf::PDFObject::createInteger(componentCount));
        pdf::PDFArrayBuilder array;
        array.appendItem(pdf::PDFObject::createName("ICCBased"));
        array.appendItem(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), QByteArray(profile))));
        const pdf::PDFDocument document;
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, pdf::PDFObject::createArray(std::move(array)));
    }

    /// The alpha of a pixel
    static double getAlpha(const RasterTestTree::Image& image, int width, int x, int y);

    /// The alpha of the first pixel, when the mask is a group with one color over the whole picture
    /// \param space Space of the group of the mask
    /// \param color Color of the object in the space
    static double getMaskedAlpha(pdf::PDFColorSpacePointer space, const std::vector<float>& color, const pdf::PDFCMSPointer& cms, const std::vector<float>& backdrop = { }, double alpha = 1.0);

    static bool isSame(const std::vector<float>& first, const std::vector<float>& second)
    {
        return first.size() == second.size() && !first.empty() && std::memcmp(first.data(), second.data(), first.size() * sizeof(float)) == 0;
    }
};

RasterTestTreeMask RasterSoftMaskTest::createMask(std::vector<Node> children, Model space)
{
    Mask mask;
    mask.group = Node::group(true, false, std::move(children)).withSpace(space);
    return mask;
}

RasterTestTree RasterSoftMaskTest::createMasked(const Mask& mask)
{
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::gray(0.0)).withMask(mask) };
    return tree;
}

RasterTestTree::Image RasterSoftMaskTest::drawScene(const pdf::PDFRasterScene& scene, const Settings& settings)
{
    const pdf::PDFRasterDrawList drawList(scene, settings);
    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    renderer.draw(QRect(QPoint(0, 0), settings.size));
    return RasterTestTree::Image{ sink.getChannelCount(), sink.getValues(), drawList.getErrors() + renderer.getErrors() };
}

double RasterSoftMaskTest::getAlpha(const RasterTestTree::Image& image, int width, int x, int y)
{
    return double(image.values[(size_t(y) * size_t(width) + size_t(x) + 1) * size_t(image.channelCount) - 1]);
}

double RasterSoftMaskTest::getMaskedAlpha(pdf::PDFColorSpacePointer space, const std::vector<float>& color, const pdf::PDFCMSPointer& cms, const std::vector<float>& backdrop, double alpha)
{
    const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 16, 6), white()).withAlpha(alpha) }));
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterSoftMask& mask = scene.softMasks.back();
    scene.groups[size_t(mask.group)].colorSpace = space;
    for (const float value : backdrop)
    {
        mask.backdrop.push_back(value);
    }
    pdf::PDFRasterPaint& paint = scene.items[size_t(scene.groups[size_t(mask.group)].items.front())].fill;
    paint.colorSpace = space;
    paint.color = pdf::PDFRasterColor();
    for (const float value : color)
    {
        paint.color.push_back(value);
    }
    Settings settings = tree.createSettings();
    settings.cms = cms;
    const RasterTestTree::Image image = drawScene(scene, settings);
    return image.errors.isEmpty() ? getAlpha(image, 16, 3, 2) : -1.0;
}

void RasterSoftMaskTest::randomTrees_data()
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

void RasterSoftMaskTest::randomTrees()
{
    QFETCH(int, space);
    QFETCH(int, shortcuts);
    QFETCH(int, count);

    // Masks by the alpha and by the luminosity, isolated, non-isolated and knockout groups in all spaces, with /BC and /TR, masks of objects and
    // of groups, masks inside of masks
    const quint64 firstSeed = RasterRandomPages::getFirstSeed(1000);
    const int treeCount = RasterRandomPages::getCount(count);
    for (int i = 0; i < treeCount; ++i)
    {
        const quint64 seed = firstSeed + quint64(i);
        RasterTestTreeGenerator generator(seed);
        generator.setNested(true, false);
        const RasterTestTree tree = generator.create(Model(space), QSize(20, 4), 2, 3);
        Settings settings = tree.createSettings();
        settings.shortcuts = Settings::Shortcuts(shortcuts);
        if (!tree.check(settings, TOLERANCE).isEmpty())
        {
            const RasterTestTree reduced = tree.reduce(settings, TOLERANCE);
            QFAIL(qPrintable(QString("Seed %1: %2\n%3").arg(seed).arg(reduced.check(settings, TOLERANCE), reduced.toString())));
        }
    }
}

void RasterSoftMaskTest::randomPages_data()
{
    QTest::addColumn<int>("set");
    for (int i = 0; i < int(RasterSceneOptions::getRandomSets().size()); ++i)
    {
        if (RasterSceneOptions::getRandomSets()[size_t(i)].inkCount == 0)
        {
            QTest::addRow("set %d", i) << i;
        }
    }
}

void RasterSoftMaskTest::randomPages()
{
    QFETCH(int, set);
    Q_UNUSED(set);
}

void RasterSoftMaskTest::sameBits()
{
    // The same bits for every size of the tiles and for a part of the picture, also of masks nested in masks
    for (int i = 0; i < 12; ++i)
    {
        RasterTestTreeGenerator generator(500 + quint64(i));
        generator.setNested(true, false);
        const QSize size(300, 150);
        const RasterTestTree tree = generator.create(Model(i % 3), size, 2, 4);
        const pdf::PDFRasterScene scene = tree.createScene();
        Settings settings = tree.createSettings();
        settings.tileSize = 256;
        const RasterTestTree::Image image = drawScene(scene, settings);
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

void RasterSoftMaskTest::luminosityOfDeviceSpaces_data()
{
    QTest::addColumn<QByteArray>("name");
    QTest::addColumn<std::vector<float>>("color");
    QTest::addColumn<double>("expected");

    // The formulas of 11.5.3, EXAMPLE 2
    QTest::newRow("gray") << QByteArray("DeviceGray") << std::vector<float>{ 0.3f } << 0.3;
    QTest::newRow("red") << QByteArray("DeviceRGB") << std::vector<float>{ 1.0f, 0.0f, 0.0f } << 0.30;
    QTest::newRow("green") << QByteArray("DeviceRGB") << std::vector<float>{ 0.0f, 1.0f, 0.0f } << 0.59;
    QTest::newRow("blue") << QByteArray("DeviceRGB") << std::vector<float>{ 0.0f, 0.0f, 1.0f } << 0.11;
    QTest::newRow("RGB") << QByteArray("DeviceRGB") << std::vector<float>{ 0.5f, 0.25f, 0.75f } << 0.30 * 0.5 + 0.59 * 0.25 + 0.11 * 0.75;
    QTest::newRow("cyan") << QByteArray("DeviceCMYK") << std::vector<float>{ 1.0f, 0.0f, 0.0f, 0.0f } << 0.70;
    QTest::newRow("magenta") << QByteArray("DeviceCMYK") << std::vector<float>{ 0.0f, 1.0f, 0.0f, 0.0f } << 0.41;
    QTest::newRow("yellow") << QByteArray("DeviceCMYK") << std::vector<float>{ 0.0f, 0.0f, 1.0f, 0.0f } << 0.89;
    QTest::newRow("black") << QByteArray("DeviceCMYK") << std::vector<float>{ 0.0f, 0.0f, 0.0f, 0.4f } << 0.6;
    QTest::newRow("CMYK") << QByteArray("DeviceCMYK") << std::vector<float>{ 0.5f, 0.25f, 0.75f, 0.125f } << 1.0 - (0.30 * 0.5 + 0.59 * 0.25 + 0.11 * 0.75 + 0.125);
    QTest::newRow("CMYK, over all inks") << QByteArray("DeviceCMYK") << std::vector<float>{ 0.5f, 0.75f, 0.75f, 0.5f } << 0.0;
}

void RasterSoftMaskTest::luminosityOfDeviceSpaces()
{
    QFETCH(QByteArray, name);
    QFETCH(std::vector<float>, color);
    QFETCH(double, expected);

    const pdf::PDFDocument document;
    const pdf::PDFColorSpacePointer space = pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, nullptr, name);
    const pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
    const double alpha = getMaskedAlpha(space, color, cms);
    QVERIFY2(std::abs(alpha - expected) < 1e-6, qPrintable(QString::number(alpha)));
}

void RasterSoftMaskTest::luminosityOfCalibratedSpaces()
{
    // Y of CIE XYZ (11.5.3, EXAMPLE 1; Table 62, 63): CalGray Y = A ^ G; CalRGB Y = YA * A ^ GR + YB * B ^ GG + YC * C ^ GB. The color management
    // must not be asked: the generic one does not know these spaces.
    const pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
    const pdf::PDFColorSpacePointer gray = createSpace("[/CalGray << /WhitePoint [0.9505 1 1.089] /Gamma 2.2 >>]");
    double alpha = getMaskedAlpha(gray, { 0.6f }, cms);
    QVERIFY2(std::abs(alpha - std::pow(0.6, 2.2)) < 1e-6, qPrintable(QString::number(alpha)));

    // /Matrix has XA YA ZA XB ...: these are the colors of the components; the luminosities 0.2, 0.7, 0.1 are not those of RGB
    const pdf::PDFColorSpacePointer rgb = createSpace("[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [1.8 2 2.2] /Matrix [0.4 0.2 0.05 0.3 0.7 0.1 0.2505 0.1 0.939] >>]");
    alpha = getMaskedAlpha(rgb, { 0.5f, 0.8f, 0.3f }, cms);
    const double expected = 0.2 * std::pow(0.5, 1.8) + 0.7 * std::pow(0.8, 2.0) + 0.1 * std::pow(0.3, 2.2);
    QVERIFY2(std::abs(alpha - expected) < 1e-6, qPrintable(QString::number(alpha)));

    // The backdrop has the same formula, and the colors are composited before it: a half of white over 0.25 of the space
    alpha = getMaskedAlpha(gray, { 1.0f }, cms, { 0.25f }, 0.5);
    QVERIFY2(std::abs(alpha - std::pow(0.5 * 1.0 + 0.5 * 0.25, 2.2)) < 1e-6, qPrintable(QString::number(alpha)));
}

void RasterSoftMaskTest::luminosityOfProfile()
{
    // ICCBased: Y by the profile. Gray with the gamma 2: 0.5 ^ 2. RGB with the primaries of sRGB and the gamma 1: the weights are near to 0.2126,
    // 0.7152, 0.0722 (the profile has them adapted to D50), far from 0.30, 0.59, 0.11 of the device space.
    const pdf::PDFCMSPointer cms = RasterTestDrawer::createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    double alpha = getMaskedAlpha(createProfileSpace(RasterTestProfiles::createGray(2.0), 1), { 0.5f }, cms);
    QVERIFY2(std::abs(alpha - 0.25) < 1e-3, qPrintable(QString::number(alpha)));

    const pdf::PDFColorSpacePointer rgb = createProfileSpace(RasterTestProfiles::createRgb(1.0), 3);
    for (const std::array<float, 3>& color : { std::array<float, 3>{ 1.0f, 0.0f, 0.0f }, std::array<float, 3>{ 0.0f, 1.0f, 0.0f }, std::array<float, 3>{ 0.0f, 0.0f, 1.0f }, std::array<float, 3>{ 0.2f, 0.5f, 0.7f } })
    {
        alpha = getMaskedAlpha(rgb, { color[0], color[1], color[2] }, cms);
        QVERIFY2(std::abs(alpha - RasterTestProfiles::getSrgbLuminosity(double(color[0]), double(color[1]), double(color[2]))) < 0.015, qPrintable(QString::number(alpha)));
    }

    // White is 1 and black 0; without a profile manager it is the device space with the same components
    QVERIFY(std::abs(getMaskedAlpha(rgb, { 1.0f, 1.0f, 1.0f }, cms) - 1.0) < 1e-4);
    QVERIFY(std::abs(getMaskedAlpha(rgb, { 0.0f, 0.0f, 0.0f }, cms)) < 1e-4);
    QVERIFY(std::abs(getMaskedAlpha(rgb, { 0.0f, 0.0f, 1.0f }, pdf::PDFCMSPointer(new pdf::PDFCMSGeneric())) - 0.11) < 1e-6);
}

void RasterSoftMaskTest::backdropColor()
{
    // The group is composited with /BC, so 0.25 of white over gray 0.4 is 0.25 + 0.75 * 0.4 = 0.55; the default is black in every space
    const pdf::PDFDocument document;
    const pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
    const auto getSpace = [&document](const char* name) { return pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, nullptr, name); };
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceGray"), { 1.0f }, cms, { 0.4f }, 0.25) - 0.55) < 1e-6);
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceGray"), { 1.0f }, cms, { }, 0.25) - 0.25) < 1e-6);
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceRGB"), { 1.0f, 1.0f, 1.0f }, cms, { }, 0.25) - 0.25) < 1e-6);
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceCMYK"), { 0.0f, 0.0f, 0.0f, 0.0f }, cms, { }, 0.25) - 0.25) < 1e-6);
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceCMYK"), { 0.0f, 0.0f, 0.0f, 0.0f }, cms, { 0.0f, 0.0f, 1.0f, 0.5f }, 0.25) - (1.0 - 0.75 * (0.11 + 0.5))) < 1e-6);
    // Each component has its own one
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceRGB"), { 0.0f, 0.0f, 0.0f }, cms, { 1.0f, 0.5f, 0.25f }, 0.0) - (0.30 + 0.59 * 0.5 + 0.11 * 0.25)) < 1e-6);
    // Values out of the range are limited, a color with another number of components is not used
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceGray"), { 0.0f }, cms, { 7.0f }, 0.25) - 0.75) < 1e-6);
    QVERIFY(std::abs(getMaskedAlpha(getSpace("DeviceGray"), { 1.0f }, cms, { 1.0f, 1.0f }, 0.25) - 0.25) < 1e-6);
}

void RasterSoftMaskTest::backdropOfGroup()
{
    // 11.5.3: a non-isolated group blends with /BC, an isolated one does not. Gray 0.5 with Multiply over 0.6: 0.3 and 0.5. In a knockout group each of
    // two objects does it alone, else the second one multiplies the first.
    const QRectF rect(0, 0, 16, 6);
    const Node object = Node::fill(rect, RasterSourceColor::gray(0.5), Mode::Multiply);
    struct Case
    {
        bool isIsolated;
        bool isKnockout;
        double expected;
    };
    for (const Case& testCase : { Case{ false, false, 0.15 }, Case{ false, true, 0.3 }, Case{ true, false, 0.25 }, Case{ true, true, 0.5 } })
    {
        Mask mask = createMask({ object, object });
        mask.group.isIsolated = testCase.isIsolated;
        mask.group.isKnockout = testCase.isKnockout;
        mask.backdrop = { 0.6 };
        const RasterTestTree tree = createMasked(mask);
        for (const Settings::Shortcuts shortcuts : { Settings::Shortcuts(Settings::AllShortcuts), Settings::Shortcuts(Settings::NoShortcut) })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = shortcuts;
            QVERIFY(std::abs(getAlpha(tree.draw(settings), 16, 5, 3) - testCase.expected) < 1e-6);
        }
    }
}

void RasterSoftMaskTest::alphaIgnoresColors()
{
    // 11.5.2: the alpha of the group with two objects of the alphas 0.5 and 0.6 is 0.8, whatever their colors, blend modes, spaces of nested groups
    // and /BC are. Nothing of the colors is prepared: no component, no conversion, all groups are dissolved.
    const QRectF rect(0, 0, 16, 6);
    Mask mask = createMask({ Node::group(true, false, { Node::fill(rect, red(), Mode::Difference, 0.5) }).withSpace(Model::CMYK), Node::fill(rect, RasterSourceColor::cmyk(0.1, 0.2, 0.3, 0.4), Mode::Hue, 0.6) });
    mask.isLuminosity = false;
    mask.backdrop = { 0.7 };
    const RasterTestTree tree = createMasked(mask);
    QVERIFY(std::abs(getAlpha(tree.draw(tree.createSettings()), 16, 5, 3) - 0.8) < 1e-6);

    const pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterDrawListRoot root;
    root.kind = pdf::PDFRasterDrawListRoot::Kind::SoftMask;
    root.group = scene.softMasks.back().group;
    root.isAlphaOnly = true;
    const pdf::PDFRasterDrawList drawList(scene, tree.createSettings(), root);
    QVERIFY(drawList.isValid());
    QCOMPARE(drawList.getGroup(0).components, pdf::PDFRasterComponents::Mask(0));
    QCOMPARE(drawList.getGroupCount(), 1);
    QCOMPARE(drawList.getElementCount(), 2);
    root.isAlphaOnly = false;
    QCOMPARE(pdf::PDFRasterDrawList(scene, tree.createSettings(), root).getGroupCount(), 2);
}

void RasterSoftMaskTest::transferFunction()
{
    // The function gets the luminosity, or the alpha, also outside of the group; its result is limited to 0 ... 1 (Table 142)
    const QRectF left(0, 0, 8, 6);
    for (const bool isLuminosity : { true, false })
    {
        Mask mask = createMask({ Node::fill(left, white(), Mode::Normal, 0.25) });
        mask.isLuminosity = isLuminosity;
        const auto getValues = [&](std::function<double(double)> function)
        {
            const RasterTestTree tree = createMasked(mask);
            pdf::PDFRasterScene scene = tree.createScene();
            scene.softMasks.back().transferFunction = std::make_shared<RasterSoftMaskTestFunction>(function);
            const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
            return std::make_pair(getAlpha(image, 16, 3, 3), getAlpha(image, 16, 12, 3));
        };
        const auto isNear = [](const std::pair<double, double>& values, double inside, double outside) { return std::abs(values.first - inside) < 1e-6 && std::abs(values.second - outside) < 1e-6; };
        QVERIFY(isNear(getValues([](double value) { return 1.0 - value; }), 0.75, 1.0));
        QVERIFY(isNear(getValues([](double value) { return 0.2 + value * value; }), 0.2625, 0.2));
        QVERIFY(isNear(getValues([](double value) { return 6.0 * value; }), 1.0, 0.0));
        QVERIFY(isNear(getValues([](double value) { return 0.1 - value; }), 0.0, 0.1));
        QVERIFY(isNear(getValues([](double value) { return value > 0.2 ? std::numeric_limits<double>::quiet_NaN() : 0.5; }), 0.0, 0.5));
    }
}

void RasterSoftMaskTest::transferFunctionOnce()
{
    // An equal value is computed once for a tile, never a table for all values: two values and that of the outside
    Mask mask = createMask({ Node::fill(QRectF(0, 0, 60, 60), RasterSourceColor::gray(0.3)), Node::fill(QRectF(20, 10, 20, 20), RasterSourceColor::gray(0.7)) });
    RasterTestTree tree = createMasked(mask);
    tree.size = QSize(64, 64);
    tree.children.front().rects.front() = QRectF(0, 0, 64, 64);
    pdf::PDFRasterScene scene = tree.createScene();
    const auto function = std::make_shared<RasterSoftMaskTestFunction>([](double value) { return value * value; });
    scene.softMasks.back().transferFunction = function;
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    function->inputs.clear();
    pdf::PDFRasterFloatSink sink(drawList);
    QVERIFY(pdf::PDFTileRenderer(drawList, sink).draw(QRect(0, 0, 64, 64)));
    std::sort(function->inputs.begin(), function->inputs.end());
    QCOMPARE(function->inputs.size(), size_t(3));
    QCOMPARE(function->inputs[0], 0.0);
    QVERIFY(std::abs(function->inputs[1] - 0.3) < 1e-6);
    QVERIFY(std::abs(function->inputs[2] - 0.7) < 1e-6);

    // Exactly the value of the function in floats, without any interpolation
    const RasterTestTree::Image image{ sink.getChannelCount(), sink.getValues(), { } };
    QCOMPARE(float(getAlpha(image, 64, 30, 20)), float(function->inputs[2] * function->inputs[2]));
}

void RasterSoftMaskTest::failedTransferFunction()
{
    // A function without a result for the outside is reported and not used; without a result for one value, the value stays
    Mask mask = createMask({ Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.25)) });
    const RasterTestTree tree = createMasked(mask);
    pdf::PDFRasterScene scene = tree.createScene();
    scene.softMasks.back().transferFunction = std::make_shared<RasterSoftMaskTestFunction>([](double value) { return value == 0.0 ? std::nullopt : std::optional<double>(1.0); });
    RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
    QVERIFY(image.errors.front().message.contains("no result"));
    QCOMPARE(getAlpha(image, 16, 3, 3), 0.25);
    QCOMPARE(getAlpha(image, 16, 12, 3), 0.0);

    scene.softMasks.back().transferFunction = std::make_shared<RasterSoftMaskTestFunction>([](double value) { return value != 0.0 ? std::nullopt : std::optional<double>(1.0); });
    image = drawScene(scene, tree.createSettings());
    QVERIFY(image.errors.isEmpty());
    QCOMPARE(getAlpha(image, 16, 3, 3), 0.25);
    QCOMPARE(getAlpha(image, 16, 12, 3), 1.0);
}

void RasterSoftMaskTest::outsideOfGroup()
{
    // Outside of the group is /BC through /TR in every tile, also in those which the group does not touch: 0.2 + 0.5 * 0.6 = 0.5
    Mask mask = createMask({ Node::fill(QRectF(0, 0, 8, 6), white()) });
    mask.backdrop = { 0.6 };
    mask.transfer = std::make_pair(0.2, 0.7);
    RasterTestTree tree = createMasked(mask);
    tree.size = QSize(200, 80);
    tree.children.front().rects.front() = QRectF(0, 0, 200, 80);
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const RasterTestTree::Image image = tree.draw(settings);
    QVERIFY(tree.compare(image, 1e-6).isEmpty());
    QVERIFY(std::abs(getAlpha(image, 200, 3, 3) - 0.7) < 1e-6);
    QVERIFY(std::abs(getAlpha(image, 200, 20, 3) - 0.5) < 1e-6);
    QVERIFY(std::abs(getAlpha(image, 200, 190, 75) - 0.5) < 1e-6);

    // A group without any object
    pdf::PDFRasterScene scene = tree.createScene();
    scene.groups[size_t(scene.softMasks.back().group)].items.clear();
    const RasterTestTree::Image emptyImage = drawScene(scene, settings);
    QVERIFY(emptyImage.errors.isEmpty());
    QVERIFY(std::abs(getAlpha(emptyImage, 200, 3, 3) - 0.5) < 1e-6);
}

void RasterSoftMaskTest::maskInMask()
{
    // An object of the mask has a mask itself: 0.8 * 0.5 in the middle, 0.8 * 0.25 around
    Mask inner = createMask({ Node::fill(QRectF(4, 0, 8, 6), RasterSourceColor::gray(0.5)) });
    inner.backdrop = { 0.25 };
    const Mask outer = createMask({ Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::gray(0.8)).withMask(inner) });
    const RasterTestTree tree = createMasked(outer);
    const RasterTestTree::Image image = tree.draw(tree.createSettings());
    QVERIFY(std::abs(getAlpha(image, 16, 6, 3) - 0.4) < 1e-6);
    QVERIFY(std::abs(getAlpha(image, 16, 1, 3) - 0.2) < 1e-6);
}

void RasterSoftMaskTest::sharedMask()
{
    // A mask of many objects is prepared once and computed once for a tile: the transfer function is asked once for each value
    RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::gray(0.3)) }));
    tree.children = std::vector<Node>(20, Node(tree.children.front()));
    pdf::PDFRasterScene scene = tree.createScene();
    const auto function = std::make_shared<RasterSoftMaskTestFunction>([](double value) { return value; });
    scene.softMasks[1].transferFunction = function;
    for (const int index : scene.groups.front().items)
    {
        scene.items[size_t(index)].state.softMask = 1;
    }
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY2(std::abs(getAlpha(image, 16, 3, 3) - (1.0 - std::pow(0.7, 20.0))) < 1e-5, qPrintable(QString::number(getAlpha(image, 16, 3, 3))));
    // Twice in the preparation for the outside, then for 0.3 and the outside
    QCOMPARE(function->inputs.size(), size_t(4));
}

void RasterSoftMaskTest::exactZeroAndOne()
{
    // White is exactly 1 and black exactly 0 in every space, so such tiles are found and the objects are painted as without a mask
    for (const Model space : { Model::Gray, Model::RGB, Model::CMYK })
    {
        const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 16, 6), RasterSourceColor::gray(0.0)), Node::fill(QRectF(0, 0, 8, 6), white()) }, space));
        const RasterTestTree::Image image = tree.draw(tree.createSettings());
        QCOMPARE(getAlpha(image, 16, 3, 3), 1.0);
        QCOMPARE(getAlpha(image, 16, 12, 3), 0.0);
    }

    // The values say, what a tile has: a tile with only ones is full, with only zeros empty
    const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 200, 64), RasterSourceColor::gray(0.0)), Node::fill(QRectF(0, 0, 64, 64), white()), Node::fill(QRectF(130, 5, 2, 2), white()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    Settings settings = tree.createSettings();
    settings.size = QSize(200, 64);
    settings.tileSize = 64;
    scene.pageBox = QRectF(0, 0, 200, 64);
    const pdf::PDFRasterDrawList drawList(scene, settings);
    pdf::PDFRasterFloatSink sink(drawList);

    struct ValueMask : public pdf::PDFRasterMask
    {
        explicit ValueMask(const pdf::PDFRasterMask* mask) : mask(mask) { }
        virtual qint64 getMemorySize(int tileSize) const override { return mask->getMemorySize(tileSize); }
        virtual pdf::PDFRasterFill getValues(const pdf::PDFRasterPlane& plane, const QPointF& offset, pdf::PDFTileRenderer& renderer) const override
        {
            fills.push_back(mask->getValues(plane, offset, renderer));
            return fills.back();
        }
        const pdf::PDFRasterMask* mask;
        mutable std::vector<pdf::PDFRasterFill> fills;
    };
    struct Factory : public pdf::PDFRasterContentFactory
    {
        virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
        {
            content = PDFRasterContentFactory::createMask(request);
            mask = std::make_shared<ValueMask>(content.get());
            return mask;
        }
        mutable std::shared_ptr<const pdf::PDFRasterMask> content;
        mutable std::shared_ptr<ValueMask> mask;
    };
    // The object has to be in all tiles
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups.front().items.front())];
    item.path = RasterTestTree::createGeometry({ QRectF(0, 0, 200, 64) });
    const Factory factory;
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList watchedList(scene, settings);
    pdf::PDFRasterFloatSink watchedSink(watchedList);
    QVERIFY(pdf::PDFTileRenderer(watchedList, watchedSink).draw(QRect(0, 0, 200, 64)));
    QCOMPARE(factory.mask->fills, (std::vector<pdf::PDFRasterFill>{ pdf::PDFRasterFill::Full, pdf::PDFRasterFill::Empty, pdf::PDFRasterFill::Partial, pdf::PDFRasterFill::Empty }));
}

void RasterSoftMaskTest::skippedElements()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::skippedGroup()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::onlyTouchedTiles()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::depthLimit()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::cycle()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::countLimit()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::workLimit()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::invalidMasks()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::canceled()
{
    QSKIP("To be written");
}

void RasterSoftMaskTest::memory()
{
    QSKIP("To be written");
}

QTEST_MAIN(RasterSoftMaskTest)

#include "tst_rastersoftmasktest.moc"
