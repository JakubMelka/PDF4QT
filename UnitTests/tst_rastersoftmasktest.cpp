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
#include "pdfgraphicskernelmemory.h"
#include "pdfoperationcontrol.h"
#include "pdfparser.h"
#include "pdfrasterdrawlist.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"
#include "rastertestdrawer.h"
#include "rastertestpages.h"
#include "rastertestscene.h"
#include "rastertesttree.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <utility>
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

/// A red source that counts, how many times it is drawn
class RasterSoftMaskTestSource : public pdf::PDFRasterSource
{
public:
    explicit RasterSoftMaskTestSource(int* count) : m_count(count) { }

    virtual pdf::PDFRasterComponents::Mask getComponents() const override { return 7; }
    virtual bool hasShape() const override { return false; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        ++*m_count;
        for (int y = 0; y < rows.area.height(); ++y)
        {
            for (int x = 0; x < (rows.area.width() + 15) / 16 * 16; ++x)
            {
                const qsizetype index = qsizetype(y) * rows.rowLength + x;
                rows.colors[0][index] = 0.0f;
                rows.colors[1][index] = 1.0f;
                rows.colors[2][index] = 1.0f;
            }
        }
    }

private:
    int* m_count;
};

/// The content factory with this source in place of the shadings
class RasterSoftMaskTestFactory : public pdf::PDFRasterContentFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        return request.item->fill.type == pdf::PDFRasterPaint::Type::Shading ? std::make_shared<RasterSoftMaskTestSource>(&drawnCount) : PDFRasterContentFactory::createSource(request);
    }

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        ++maskCount;
        return PDFRasterContentFactory::createMask(request);
    }

    mutable int drawnCount = 0;
    mutable int maskCount = 0;
};

/// The mask of the content factory, which is asked for every tile and remembers its answers
class RasterSoftMaskTestWatchFactory : public pdf::PDFRasterContentFactory
{
public:
    class ValueMask : public pdf::PDFRasterMask
    {
    public:
        explicit ValueMask(std::shared_ptr<const pdf::PDFRasterMask> mask) : m_mask(std::move(mask)) { }

        virtual qint64 getMemorySize(int tileSize) const override { return m_mask->getMemorySize(tileSize); }
        virtual bool isMovable() const override { return m_mask->isMovable(); }
        virtual qint64 getWork() const override { return m_mask->getWork(); }
        virtual pdf::PDFRasterFill getValues(const pdf::PDFRasterPlane& plane, const QPointF& offset, pdf::PDFTileRenderer& renderer) const override
        {
            // The memory has other numbers from the drawing before
            pdf::PDFGraphicsKernelMemory& memory = renderer.getMemory();
            const pdf::PDFGraphicsKernelMemory::Mark mark = memory.getMark();
            const size_t count = size_t(getMemorySize(plane.rowLength)) / sizeof(float);
            std::fill_n(memory.takeFloats(count), count, 7.0f);
            memory.release(mark);

            if (isWholeTile)
            {
                checkWholeTile(plane.rowLength, offset, renderer);
                std::fill_n(memory.takeFloats(count), count, 7.0f);
                memory.release(mark);
            }

            fills.push_back(m_mask->getValues(plane, offset, renderer));
            areas.push_back(plane.area);
            for (int y = plane.area.top(); y <= plane.area.bottom() && fills.back() == pdf::PDFRasterFill::Partial; ++y)
            {
                const float* row = plane.getRow(y);
                isInRange = isInRange && std::all_of(row, row + plane.area.width(), [](float value) { return value >= 0.0f && value <= 1.0f; });
                if (offset.x() != 0.0 || offset.y() != 0.0)
                {
                    values.insert(values.end(), row, row + plane.area.width());
                }
            }
            return fills.back();
        }

        mutable std::vector<pdf::PDFRasterFill> fills;
        mutable std::vector<QRect> areas;
        mutable std::vector<float> values;      ///< Of the moved masks
        mutable bool isInRange = true;
        bool isWholeTile = false;               ///< The mask is asked for a whole tile too

    private:
        void checkWholeTile(int tileSize, const QPointF& offset, pdf::PDFTileRenderer& renderer) const
        {
            pdf::PDFGraphicsKernelMemory& memory = renderer.getMemory();
            const pdf::PDFGraphicsKernelMemory::Mark mark = memory.getMark();
            pdf::PDFRasterPlane plane;
            plane.area = QRect(0, 0, tileSize, tileSize);
            plane.rowLength = tileSize;
            plane.data = memory.takeFloats(size_t(tileSize) * size_t(tileSize));
            if (m_mask->getValues(plane, offset, renderer) == pdf::PDFRasterFill::Partial)
            {
                values.insert(values.end(), plane.data, plane.data + tileSize * tileSize);
            }
            memory.release(mark);
        }

        std::shared_ptr<const pdf::PDFRasterMask> m_mask;
    };

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        clips.push_back(request.clips);
        contents.push_back(PDFRasterContentFactory::createMask(request));
        mask = std::make_shared<ValueMask>(contents.back());
        mask->isWholeTile = isWholeTile;
        return mask;
    }

    mutable std::vector<std::shared_ptr<const pdf::PDFRasterClips>> clips;
    mutable std::vector<std::shared_ptr<const pdf::PDFRasterMask>> contents;    ///< The inner ones first
    mutable std::shared_ptr<ValueMask> mask;                                    ///< The last created one
    bool isWholeTile = false;
};

/// Is canceled from a question on
class RasterSoftMaskTestControl : public pdf::PDFOperationControl
{
public:
    explicit RasterSoftMaskTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++count >= m_canceledQuestion; }

    mutable int count = 0;

private:
    int m_canceledQuestion;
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
    void alternatingCalibratedMasks();

    void exactZeroAndOne();
    void constantTiles();
    void sharedClips();
    void masksInCells();
    void manyCalibratedColors();
    void backdropOfProfile();
    void blackOfProfile();
    void memoryOfKinds();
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

    /// The results of the reference compositor for the random trees by the space and the seed. The rows of the shortcuts have the same trees.
    std::map<std::pair<int, quint64>, std::vector<std::optional<RasterReferenceCompositor::Result>>> m_expected;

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
    // The mask is the same for all pixels
    for (int i = 0; i < 16 * 6; ++i)
    {
        if (!image.errors.isEmpty() || getAlpha(image, 16, i % 16, i / 16) != getAlpha(image, 16, 3, 2))
        {
            return -1.0;
        }
    }
    return getAlpha(image, 16, 3, 2);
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
        settings.tileSize = 64;     // Still one tile over the picture; the memory of a tile of the usual size takes most of the time
        if (!tree.check(settings, TOLERANCE, m_expected[{ space, seed }]).isEmpty())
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
        QTest::addRow("set %d", i) << i;
    }
}

void RasterSoftMaskTest::randomPages()
{
    QFETCH(int, set);

    // Pages with masks in forms, under matrices and in text objects, recorded from their content streams
    RasterSceneOptions options = RasterSceneOptions::getRandomSets()[size_t(set)];
    options.isPattern = false;
    for (const RasterTestImage::Kind kind : { RasterTestImage::Kind::Paper, RasterTestImage::Kind::PageGroup })
    {
        const RasterTestTileDrawer drawer(kind);
        const double tolerance = RasterTestComparison::getTolerance(kind);
        const QString failure = RasterRandomPages::run(RasterRandomPages::getFirstSeed(3000), RasterRandomPages::getCount(25), options,
                                                       [&drawer, tolerance](const RasterScene& scene) { return RasterRandomPages::checkScene(scene, drawer, tolerance); });
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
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
    // 0.7152, 0.0722 (the profile has them adapted to D50), far from 0.30, 0.59, 0.11 of the device space. LittleCMS gives them exactly.
    const pdf::PDFCMSPointer cms = RasterTestDrawer::createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    double alpha = getMaskedAlpha(createProfileSpace(RasterTestProfiles::createGray(2.0), 1), { 0.5f }, cms);
    QVERIFY2(std::abs(alpha - 0.25) < 1e-3, qPrintable(QString::number(alpha)));

    const pdf::PDFColorSpacePointer rgb = createProfileSpace(RasterTestProfiles::createRgb(1.0), 3);
    for (const std::array<float, 3>& color : { std::array<float, 3>{ 1.0f, 0.0f, 0.0f }, std::array<float, 3>{ 0.0f, 1.0f, 0.0f }, std::array<float, 3>{ 0.0f, 0.0f, 1.0f }, std::array<float, 3>{ 0.2f, 0.5f, 0.7f } })
    {
        alpha = getMaskedAlpha(rgb, { color[0], color[1], color[2] }, cms);
        QVERIFY2(std::abs(alpha - RasterTestProfiles::getSrgbLuminosity(double(color[0]), double(color[1]), double(color[2]))) < 0.015, qPrintable(QString::number(alpha)));
        const double expected = RasterScene::getProfileLuminosity({ double(color[0]), double(color[1]), double(color[2]) }, RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb"));
        QVERIFY2(std::abs(alpha - expected) < 1e-5, qPrintable(QString("%1 %2").arg(alpha).arg(expected)));
    }

    const pdf::PDFColorSpacePointer cmyk = createProfileSpace(RasterTestProfiles::createCmyk(), 4);
    for (const std::array<float, 4>& color : { std::array<float, 4>{ 0.0f, 0.0f, 0.0f, 0.0f }, std::array<float, 4>{ 0.9f, 0.1f, 0.3f, 0.0f }, std::array<float, 4>{ 0.0f, 0.6f, 0.2f, 0.97f } })
    {
        alpha = getMaskedAlpha(cmyk, { color[0], color[1], color[2], color[3] }, cms);
        const double expected = RasterScene::getProfileLuminosity({ double(color[0]), double(color[1]), double(color[2]), double(color[3]) }, RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "cmyk"));
        QVERIFY2(std::abs(alpha - expected) < 1e-5, qPrintable(QString("%1 %2").arg(alpha).arg(expected)));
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

void RasterSoftMaskTest::alternatingCalibratedMasks()
{
    // Masks used alternately in one tile do not change each other. The luminosity of a color of CalRGB is its Y (11.5.3, 8.6.5.3): with the gamma 1
    // it is the sum of the components times the Y of the matrix.
    struct Mask
    {
        std::array<double, 3> outside;
        std::array<double, 3> inside;
        QRect area;                     ///< In pixels
    };
    const std::array<Mask, 3> masks = { { { { 0.3, 0.3, 0.6 }, { 0.9, 0.7, 0.2 }, QRect(0, 10, 200, 180) },
                                          { { 1.0, 1.0, 1.0 }, { 0.2, 0.5, 0.8 }, QRect(0, 30, 200, 90) },
                                          { { 0.1, 0.8, 0.4 }, { 0.6, 0.1, 0.1 }, QRect(50, 0, 100, 128) } } };
    const auto getY = [](const std::array<double, 3>& color) { return 0.2126 * color[0] + 0.7151 * color[1] + 0.0722 * color[2]; };
    const std::array<int, 4> order = { 0, 1, 0, 2 };

    RasterTestPage page;
    page.setGroup("/CS /DeviceRGB");
    std::vector<QByteArray> states;
    for (const Mask& mask : masks)
    {
        const auto getColor = [](const std::array<double, 3>& color) { return RasterTestPage::numbers({ color[0], color[1], color[2] }) + " rg "; };
        const QRectF area(mask.area.left(), 200 - mask.area.top() - mask.area.height(), mask.area.width(), mask.area.height());
        const QByteArray content = getColor(mask.outside) + "0 0 200 200 re f " + getColor(mask.inside) + RasterTestPage::rect(area) + "f";
        const QByteArray space = "[/CalRGB << /WhitePoint [0.9505 1 1.089] /Matrix [0.4124 0.2126 0.0193 0.3576 0.7151 0.1192 0.1805 0.0722 0.9505] >>]";
        states.push_back(page.addMaskState(page.createSoftMask("Luminosity", page.addGroup(content, true, false, space))));
    }

    // Four objects, each in white, so the alpha is the union of the masks
    for (const int index : order)
    {
        page.add("q " + states[size_t(index)] + " gs 1 1 1 rg 0 0 200 200 re f Q ");
    }
    RasterTestTileDrawer drawer(RasterTestImage::Kind::PageGroup);
    drawer.setSettingsFunction([](pdf::PDFRasterDrawListSettings& settings) { settings.tileSize = 64; });
    const RasterTestImage image = drawer.draw(page.build(), 0, RasterTestDrawOptions());
    QVERIFY2(image.isValid() && image.errors.empty(), qPrintable(image.errors.join("; ")));
    for (int y = 0; y < 200; ++y)
    {
        for (int x = 0; x < 200; ++x)
        {
            double transparency = 1.0;
            for (const int index : order)
            {
                const Mask& mask = masks[size_t(index)];
                transparency *= 1.0 - getY(mask.area.contains(x, y) ? mask.inside : mask.outside);
            }
            const double alpha = image.getValue(x, y, 3);
            QVERIFY2(std::abs(alpha - (1.0 - transparency)) < 1e-5, qPrintable(QString("Pixel %1, %2: %3, expected %4").arg(x).arg(y).arg(alpha).arg(1.0 - transparency)));
        }
    }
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

    // The object has to be in all tiles
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups.front().items.front())];
    item.path = RasterTestTree::createGeometry({ QRectF(0, 0, 200, 64) });
    const RasterSoftMaskTestWatchFactory factory;
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList watchedList(scene, settings);
    pdf::PDFRasterFloatSink watchedSink(watchedList);
    QVERIFY(pdf::PDFTileRenderer(watchedList, watchedSink).draw(QRect(0, 0, 200, 64)));
    QCOMPARE(factory.mask->fills, (std::vector<pdf::PDFRasterFill>{ pdf::PDFRasterFill::Full, pdf::PDFRasterFill::Empty, pdf::PDFRasterFill::Partial, pdf::PDFRasterFill::Empty }));
}

void RasterSoftMaskTest::constantTiles()
{
    // A small object of the mask in the first tile of three. The others have the value of /BC (after /TR): 0 is empty, 1 is full, another value is in
    // all their pixels.
    struct Case
    {
        double backdrop;
        std::optional<std::pair<double, double>> transfer;
        pdf::PDFRasterFill fill;
        double alpha;
    };
    const std::vector<Case> cases = { { 0.0, std::nullopt, pdf::PDFRasterFill::Empty, 0.0 }, { 1.0, std::nullopt, pdf::PDFRasterFill::Full, 1.0 }, { 0.25, std::nullopt, pdf::PDFRasterFill::Partial, 0.25 },
                                      { 0.0, std::make_pair(1.0, 0.0), pdf::PDFRasterFill::Full, 1.0 } };
    for (const Case& testCase : cases)
    {
        Mask mask = createMask({ Node::fill(QRectF(5, 5, 20, 20), RasterSourceColor::gray(0.5)) });
        mask.backdrop = { testCase.backdrop };
        mask.transfer = testCase.transfer;
        RasterTestTree tree;
        tree.size = QSize(192, 64);
        tree.children = { Node::fill(QRectF(0, 0, 192, 64), RasterSourceColor::gray(0.0)).withMask(mask) };
        const RasterSoftMaskTestWatchFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        settings.tileSize = 64;
        const RasterTestTree::Image image = tree.draw(settings);
        QCOMPARE(factory.mask->fills, (std::vector<pdf::PDFRasterFill>{ pdf::PDFRasterFill::Partial, testCase.fill, testCase.fill }));
        QCOMPARE(getAlpha(image, 192, 10, 10), 0.5);
        for (int y = 0; y < 64; ++y)
        {
            for (int x = 64; x < 192; ++x)
            {
                QCOMPARE(getAlpha(image, 192, x, y), testCase.alpha);
            }
        }
        QVERIFY(tree.check(tree.createSettings(), 1e-6).isEmpty());
    }
}

void RasterSoftMaskTest::sharedClips()
{
    // The masks have the prepared clips of the page, also a mask in a mask
    const Mask inner = createMask({ Node::fill(QRectF(0, 0, 16, 6), white()) });
    const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 16, 6), white()).withMask(inner).withClip(QRectF(1, 1, 9, 4)) }));
    const RasterSoftMaskTestWatchFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    QCOMPARE(factory.clips.size(), size_t(2));
    QVERIFY(factory.clips[0] && factory.clips[0] == factory.clips[1]);
}

void RasterSoftMaskTest::masksInCells()
{
    // Small cells drawn moved: the mask is computed only for the pixels of the cell, not for the tile, and what is outside of its group is 0, not a
    // number left in the memory. The object is gray 0.5 of the luminosity or alpha.
    const QRectF box(0, 0, 3, 3);
    for (const bool isLuminosity : { true, false })
    {
        Mask mask = createMask({ Node::fill(box, RasterSourceColor::gray(isLuminosity ? 0.5 : 1.0)).withAlpha(isLuminosity ? 1.0 : 0.5) });
        mask.isLuminosity = isLuminosity;
        RasterTestTreeTiling tiling;
        tiling.box = box;
        tiling.xStep = 3.3;
        tiling.yStep = 3.7;
        tiling.children = { Node::fill(box, white()).withMask(mask) };
        RasterTestTree tree;
        tree.size = QSize(128, 64);
        tree.children = { Node::fill(QRectF(0, 0, 128, 64), white()).withTiling(tiling) };
        RasterSoftMaskTestWatchFactory factory;
        // The interface says nothing of the size of the group: the pixels around it have to be 0 too
        factory.isWholeTile = true;
        Settings settings = tree.createSettings();
        settings.tileSize = 64;
        settings.sourceFactory = &factory;
        settings.shortcuts.setFlag(Settings::RepeatCells, false);
        const RasterTestTree::Image image = tree.draw(settings);
        QVERIFY(image.errors.isEmpty());
        // Whole pixels of the first cell and of the second one
        QVERIFY(std::abs(getAlpha(image, 128, 1, 1) - 0.5) < 1e-6);
        QVERIFY(std::abs(getAlpha(image, 128, 5, 1) - 0.5) < 1e-6);

        const RasterSoftMaskTestWatchFactory::ValueMask& watched = *factory.mask;
        QVERIFY(watched.isInRange);
        QVERIFY(watched.fills.size() >= size_t(128 / 3.3 * 64 / 3.7));
        for (const QRect& area : watched.areas)
        {
            // The rows begin and end at a multiple of 16
            QVERIFY2(area.width() <= 32 && area.height() <= 5, qPrintable(QString("%1 x %2").arg(area.width()).arg(area.height())));
        }
        QVERIFY(!watched.values.empty());
        QVERIFY(std::all_of(watched.values.cbegin(), watched.values.cend(), [](float value) { return value == 0.0f || std::abs(value - 0.5f) < 1e-3f; }));
        // Most of the pixels in the aligned rows are outside of the cell
        QVERIFY(std::count(watched.values.cbegin(), watched.values.cend(), 0.0f) > std::ptrdiff_t(watched.values.size() / 2));

        // The list of the cell: its object, the list of the mask with its object, and two times the pixels of the mask, which has the size of the cell with
        // one free pixel around (5 x 5)
        const qint64 objectWork = 2 * pdf::PDFRasterPreparation::ELEMENT_WORK + 3 * 3;
        QCOMPARE(factory.contents.back()->getWork(), objectWork + 2 * 5 * 5);
    }
}

void RasterSoftMaskTest::manyCalibratedColors()
{
    // 512 colors in a mask with the space CalRGB, each over 16 pixels in four rows, so the computed values are remembered and found again
    const double steps = 511.0;
    std::vector<Node> objects;
    for (int i = 0; i < 512; ++i)
    {
        objects.push_back(Node::fill(QRectF(4 * (i % 32), 4 * (i / 32), 4, 4), white()));
    }
    RasterTestTree tree;
    tree.size = QSize(128, 64);
    tree.children = { Node::fill(QRectF(0, 0, 128, 64), RasterSourceColor::gray(0.0)).withMask(createMask(objects, Model::RGB)) };
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterGroup& group = scene.groups[size_t(scene.softMasks.back().group)];
    group.colorSpace = createSpace("[/CalRGB << /WhitePoint [0.9505 1 1.089] /Gamma [1.8 2 2.2] /Matrix [0.4 0.2 0.05 0.3 0.7 0.1 0.2505 0.1 0.939] >>]");
    const auto getColor = [steps](int i) { return std::array<double, 3>{ i / steps, (511 - i) / steps, ((i * 37) % 512) / steps }; };
    for (int i = 0; i < 512; ++i)
    {
        pdf::PDFRasterPaint& paint = scene.items[size_t(group.items[size_t(i)])].fill;
        paint.colorSpace = group.colorSpace;
        paint.color = pdf::PDFRasterColor();
        for (const double component : getColor(i))
        {
            paint.color.push_back(float(component));
        }
    }
    const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
    QVERIFY(image.errors.isEmpty());
    for (int y = 0; y < 64; ++y)
    {
        for (int x = 0; x < 128; ++x)
        {
            const std::array<double, 3> color = getColor(y / 4 * 32 + x / 4);
            const double expected = 0.2 * std::pow(color[0], 1.8) + 0.7 * std::pow(color[1], 2.0) + 0.1 * std::pow(color[2], 2.2);
            QVERIFY2(std::abs(getAlpha(image, 128, x, y) - expected) < 2e-6, qPrintable(QString("Pixel (%1, %2): %3, expected %4").arg(x).arg(y).arg(getAlpha(image, 128, x, y)).arg(expected)));
        }
    }
}

void RasterSoftMaskTest::backdropOfProfile()
{
    // /BC in a space with a profile: its luminosity around the group, also in a tile that the group does not touch, and under the group the color
    // composited before the conversion (11.5.3)
    const pdf::PDFCMSPointer cms = RasterTestDrawer::createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    const RasterColorSpace space = RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb");
    Mask mask = createMask({ Node::fill(QRectF(0, 0, 8, 6), RasterSourceColor::rgb(1.0, 1.0, 1.0)).withAlpha(0.5) }, Model::RGB);
    mask.backdrop = { 0.2, 0.6, 0.9 };
    RasterTestTree tree = createMasked(mask);
    tree.size = QSize(200, 6);
    tree.children.front().rects.front() = QRectF(0, 0, 200, 6);
    pdf::PDFRasterScene scene = tree.createScene();
    scene.groups[size_t(scene.softMasks.back().group)].colorSpace = createProfileSpace(RasterTestProfiles::createRgb(1.0), 3);
    Settings settings = tree.createSettings();
    settings.cms = cms;
    settings.tileSize = 64;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QVERIFY(image.errors.isEmpty());
    QVERIFY(std::abs(getAlpha(image, 200, 12, 3) - RasterScene::getProfileLuminosity({ 0.2, 0.6, 0.9 }, space)) < 1e-5);
    QVERIFY(std::abs(getAlpha(image, 200, 190, 3) - RasterScene::getProfileLuminosity({ 0.2, 0.6, 0.9 }, space)) < 1e-5);
    QVERIFY(std::abs(getAlpha(image, 200, 3, 3) - RasterScene::getProfileLuminosity({ 0.6, 0.8, 0.95 }, space)) < 1e-4);
}

void RasterSoftMaskTest::blackOfProfile()
{
    // The luminosity is Y of the color as the profile gives it (11.5.3). The black of this profile has Y = 0.05, a black point compensation would make 0
    // of it. The color management has it on by default.
    const pdf::PDFCMSPointer cms = RasterTestDrawer::createColorManagement(pdf::PDFDocument(), RasterTestDrawOptions::ColorManagement::LittleCms);
    const pdf::PDFColorSpacePointer gray = createProfileSpace(RasterTestProfiles::createGray(1.0, 0.05), 1);
    for (const float value : { 0.0f, 0.4f, 1.0f })
    {
        const double alpha = getMaskedAlpha(gray, { value }, cms);
        QVERIFY2(std::abs(alpha - (0.05 + 0.95 * double(value))) < 1e-4, qPrintable(QString::number(alpha)));
    }
}

void RasterSoftMaskTest::memoryOfKinds()
{
    // The memory of a tile with 64 x 64 pixels by the kinds of the masks. One object over the group needs the alpha and the coverage, a color for each
    // component; the luminosity two times (the backdrop of the group, the colors over /BC) the planes of four components and of ones.
    constexpr int TILE_SIZE = 64;
    constexpr qint64 PLANE_SIZE = TILE_SIZE * TILE_SIZE * 4;
    // The table of the computed values: 1024 colors and their results
    const auto getTableSize = [](int componentCount) { return qint64(1024) * (componentCount + 1) * 4; };
    const auto getSize = [](bool isLuminosity, pdf::PDFColorSpacePointer space)
    {
        Mask mask = createMask({ Node::fill(QRectF(0, 0, 16, 6), white()) });
        mask.isLuminosity = isLuminosity;
        const RasterTestTree tree = createMasked(mask);
        pdf::PDFRasterScene scene = tree.createScene();
        pdf::PDFRasterGroup& group = scene.groups[size_t(scene.softMasks.back().group)];
        group.colorSpace = space;
        pdf::PDFRasterPaint& paint = scene.items[size_t(group.items.front())].fill;
        paint.colorSpace = space;
        paint.color = pdf::PDFRasterColor();
        for (size_t i = 0; i < space->getColorComponentCount(); ++i)
        {
            paint.color.push_back(0.5f);
        }
        const RasterSoftMaskTestWatchFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        settings.tileSize = TILE_SIZE;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        return factory.contents.back()->getMemorySize(TILE_SIZE);
    };
    const pdf::PDFColorSpacePointer gray = RasterTestTree::createSpace(Model::Gray);
    const pdf::PDFColorSpacePointer rgb = RasterTestTree::createSpace(Model::RGB);
    QCOMPARE(getSize(false, gray), 2 * PLANE_SIZE + getTableSize(1));
    // The colors are not computed for the alpha
    QCOMPARE(getSize(false, rgb), getSize(false, gray));
    QCOMPARE(getSize(true, gray), getSize(false, gray) + PLANE_SIZE + 2 * 5 * PLANE_SIZE);
    QCOMPARE(getSize(true, rgb), getSize(false, gray) + 3 * PLANE_SIZE + 2 * 5 * PLANE_SIZE);
    QCOMPARE(getSize(true, createSpace("[/CalGray << /WhitePoint [0.9505 1 1.089] >>]")), getSize(true, gray) + 2 * getTableSize(1));
    QCOMPARE(getSize(true, createSpace("[/CalRGB << /WhitePoint [0.9505 1 1.089] >>]")), getSize(true, rgb) + 2 * getTableSize(3));

    // Nothing for a mask without a group
    const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 16, 6), white()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    scene.softMasks.back().group = -1;
    const RasterSoftMaskTestWatchFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QCOMPARE(factory.contents.back()->getMemorySize(TILE_SIZE), qint64(0));
    QCOMPARE(factory.contents.back()->getWork(), qint64(0));
    QCOMPARE(factory.contents.back()->getLimitedWork(), qint64(0));
}

void RasterSoftMaskTest::skippedElements()
{
    // The source of an object under the mask 0 is not asked. Without AIS, the object still erases in a knockout group: there it is drawn.
    const QRectF rect(0, 0, 16, 6);
    const Node background = Node::fill(rect, RasterSourceColor::rgb(0.0, 1.0, 0.0));
    Node object = Node::fill(rect, red()).withMask(createMask({ Node::fill(rect, RasterSourceColor::gray(0.0)) }));
    Node shapeObject = object;
    shapeObject.isAlphaShape = true;
    struct Case
    {
        Node node;
        int drawnCount;
        double alpha;
    };
    const std::vector<Case> cases = { { Node::group(false, false, { background, object }), 0, 1.0 },
                                      { Node::group(false, true, { background, object }), 1, 0.0 },
                                      { Node::group(false, true, { background, shapeObject }), 0, 1.0 },
                                      { Node::group(false, true, { background, Node::group(false, false, { background, object }) }), 1, 1.0 } };
    for (size_t i = 0; i < cases.size(); ++i)
    {
        RasterTestTree tree;
        tree.children = { cases[i].node };
        pdf::PDFRasterScene scene = tree.createScene();
        for (pdf::PDFRasterItem& item : scene.items)
        {
            if (item.state.softMask > 0)
            {
                item.fill.type = pdf::PDFRasterPaint::Type::Shading;
                item.fill.pattern = 0;
            }
        }
        RasterSoftMaskTestFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QCOMPARE(factory.drawnCount, cases[i].drawnCount);
        QCOMPARE(getAlpha(image, 16, 3, 3), cases[i].alpha);

        settings.shortcuts.setFlag(Settings::SkipMasked, false);
        factory.drawnCount = 0;
        QVERIFY(isSame(drawScene(scene, settings).values, image.values));
        QCOMPARE(factory.drawnCount, 1);
    }
}

void RasterSoftMaskTest::skippedGroup()
{
    // A group in the tiles, which its mask does not touch, is not drawn at all. With /BC other than black it is.
    const QRectF rect(0, 0, 200, 64);
    for (const bool isBlack : { true, false })
    {
        Mask mask = createMask({ Node::fill(QRectF(70, 5, 20, 20), white()) });
        mask.backdrop = { isBlack ? 0.0 : 0.5 };
        RasterTestTree tree;
        tree.size = QSize(200, 64);
        tree.children = { Node::group(true, false, { Node::fill(rect, red()), Node::fill(rect, red(), Mode::Multiply, 0.5) }).withMask(mask) };
        pdf::PDFRasterScene scene = tree.createScene();
        pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[size_t(scene.items[size_t(scene.groups[0].items[0])].group)].items[0])];
        item.fill.type = pdf::PDFRasterPaint::Type::Shading;
        item.fill.pattern = 0;
        RasterSoftMaskTestFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        settings.tileSize = 64;
        const RasterTestTree::Image image = drawScene(scene, settings);
        QCOMPARE(factory.drawnCount, isBlack ? 1 : 4);
        QCOMPARE(getAlpha(image, 200, 75, 10), 1.0);
        QCOMPARE(getAlpha(image, 200, 10, 10), isBlack ? 0.0 : 0.5);

        settings.shortcuts.setFlag(Settings::SkipMasked, false);
        factory.drawnCount = 0;
        QVERIFY(isSame(drawScene(scene, settings).values, image.values));
        QCOMPARE(factory.drawnCount, 4);
    }
}

void RasterSoftMaskTest::onlyTouchedTiles()
{
    // The group of a mask is drawn only in the tiles with its objects. The luminosity of the red source is 0.30.
    RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(70, 5, 20, 20), white()) }, Model::RGB));
    tree.size = QSize(200, 64);
    tree.children.front().rects.front() = QRectF(0, 0, 200, 64);
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[size_t(scene.softMasks.back().group)].items[0])];
    item.fill.type = pdf::PDFRasterPaint::Type::Shading;
    item.fill.pattern = 0;
    RasterSoftMaskTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.tileSize = 64;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(factory.drawnCount, 1);
    QVERIFY(std::abs(getAlpha(image, 200, 75, 10) - 0.30) < 1e-6);
}

void RasterSoftMaskTest::depthLimit()
{
    // Masks in masks, each with a group. The depth counts the groups and the masks together: the group of the first mask has the depth 1, a
    // mask of an object in it 2 and so on.
    Mask mask = createMask({ Node::fill(QRectF(0, 0, 16, 6), white()) });
    for (int i = 0; i < 3; ++i)
    {
        mask = createMask({ Node::fill(QRectF(0, 0, 16, 6), white()).withMask(mask) });
    }
    const RasterTestTree tree = createMasked(mask);
    Settings settings = tree.createSettings();
    settings.maximumDepth = 4;
    RasterTestTree::Image image = tree.draw(settings);
    QVERIFY(image.errors.isEmpty());
    QCOMPARE(getAlpha(image, 16, 3, 3), 1.0);

    // Over the limit nothing is visible through the innermost mask, so all the others are 0
    settings.maximumDepth = 3;
    image = tree.draw(settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
    QCOMPARE(getAlpha(image, 16, 3, 3), 0.0);

    // A group in a mask has the depth of the mask and its own one
    const RasterTestTree groupTree = createMasked(createMask({ Node::group(true, false, { Node::fill(QRectF(0, 0, 16, 6), white()) }) }));
    settings.maximumDepth = 2;
    QVERIFY(groupTree.draw(settings).errors.isEmpty());
    settings.maximumDepth = 1;
    QCOMPARE(groupTree.draw(settings).errors.size(), 1);
}

void RasterSoftMaskTest::cycle()
{
    // A mask that uses itself two times in each group: the recorder never creates it. It ends by the depth, or by the number of the lists.
    const Node object = Node::fill(QRectF(0, 0, 16, 6), white());
    const RasterTestTree tree = createMasked(createMask({ object, object }));
    pdf::PDFRasterScene scene = tree.createScene();
    pdf::PDFRasterItem& first = scene.items[size_t(scene.groups[size_t(scene.softMasks[1].group)].items[0])];
    pdf::PDFRasterItem& second = scene.items[size_t(scene.groups[size_t(scene.softMasks[1].group)].items[1])];
    first.state.softMask = 1;
    scene.softMasks.push_back(scene.softMasks[1]);
    second.state.softMask = 2;
    Settings settings = tree.createSettings();
    settings.maximumDepth = 8;
    const RasterTestTree::Image image = drawScene(scene, settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(getAlpha(image, 16, 3, 3), 0.0);

    settings.maximumDepth = 64;
    QElapsedTimer timer;
    timer.start();
    const pdf::PDFRasterDrawList drawList(scene, settings);
    QVERIFY(!drawList.isValid());
    QVERIFY(!drawList.getErrors().isEmpty());
    // Each list costs 32 elements of 5 millions and asks for two masks
    RasterSoftMaskTestFactory factory;
    settings.sourceFactory = &factory;
    QVERIFY(!pdf::PDFRasterDrawList(scene, settings).isValid());
    QVERIFY2(factory.maskCount <= 2 * (5000000 / 32 + 64), qPrintable(QString::number(factory.maskCount)));
}

void RasterSoftMaskTest::countLimit()
{
    // The elements of the masks count to those of the page: 1 of the page, 32 of the list of the mask, 10 of its group
    const RasterTestTree tree = createMasked(createMask(std::vector<Node>(10, Node::fill(QRectF(0, 0, 16, 6), white()))));
    Settings settings = tree.createSettings();
    settings.maximumElementCount = 43;
    QVERIFY(tree.draw(settings).errors.isEmpty());
    settings.maximumElementCount = 42;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    QVERIFY(!drawList.isValid());
    QCOMPARE(drawList.getErrors().size(), 1);
}

void RasterSoftMaskTest::workLimit()
{
    // The work of a mask is that of its list, ten paths with one part over the picture, and two times the pixels of the picture for its values. Then the
    // object with it. Nothing of it is limited.
    const Node object = Node::fill(QRectF(0, 0, 4, 6), RasterSourceColor::gray(0.0));
    RasterTestTree tree;
    tree.children = { object.withMask(createMask(std::vector<Node>(10, Node::fill(QRectF(0, 0, 16, 6), white())))) };
    Settings settings = tree.createSettings();
    settings.maximumWork = 0;
    const pdf::PDFRasterDrawList plainList(tree.createScene(), settings);
    QVERIFY(plainList.isValid() && plainList.getErrors().isEmpty());
    QCOMPARE(plainList.getWork(), 12 * 16 * 6 + 22 * pdf::PDFRasterPreparation::ELEMENT_WORK + 4 * 6);
    QCOMPARE(plainList.getLimitedWork(), qint64(0));

    // Two masks with the repeated cells of a pattern are limited together. A mask over the limit is refused with the objects under it, the others stay.
    RasterTestTreeTiling tiling;
    tiling.box = QRectF(0, 0, 1.2, 1.2);
    tiling.xStep = 1.2;
    tiling.yStep = 1.2;
    tiling.children = { Node::fill(QRectF(-1, -1, 4, 4), white()) };
    const Mask mask = createMask({ Node::fill(QRectF(0, 0, 16, 6), white()).withTiling(tiling) });
    tree.children = { object.withMask(mask) };
    settings = tree.createSettings();
    settings.shortcuts.setFlag(Settings::RepeatCells, false);
    const qint64 work = pdf::PDFRasterDrawList(tree.createScene(), settings).getLimitedWork();
    QVERIFY(work > 0);

    tree.children.push_back(Node::fill(QRectF(4, 0, 4, 6), RasterSourceColor::gray(0.0)).withMask(mask));
    tree.children.push_back(Node::fill(QRectF(8, 0, 8, 6), red()));
    const pdf::PDFRasterScene scene = tree.createScene();
    settings.maximumWork = 2 * work;
    RasterTestTree::Image image = drawScene(scene, settings);
    QVERIFY(image.errors.isEmpty());
    QVERIFY(std::abs(getAlpha(image, 16, 2, 3) - 1.0) < 1e-5);
    QVERIFY(std::abs(getAlpha(image, 16, 6, 3) - 1.0) < 1e-5);
    settings.maximumWork = 2 * work - 1;
    image = drawScene(scene, settings);
    QCOMPARE(image.errors.size(), 1);
    QCOMPARE(int(image.errors.front().type), int(pdf::RenderErrorType::Error));
    QVERIFY(std::abs(getAlpha(image, 16, 2, 3) - 1.0) < 1e-5);
    QCOMPARE(getAlpha(image, 16, 6, 3), 0.0);
    QCOMPARE(getAlpha(image, 16, 12, 3), 1.0);
}

void RasterSoftMaskTest::invalidMasks()
{
    // A mask without its group: an error, and nothing is visible through it
    const RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 16, 6), white()) }));
    pdf::PDFRasterScene scene = tree.createScene();
    for (const int group : { -1, int(scene.groups.size()) })
    {
        scene.softMasks[1].group = group;
        const RasterTestTree::Image image = drawScene(scene, tree.createSettings());
        QCOMPARE(image.errors.size(), 1);
        QVERIFY2(image.errors.front().message.contains("soft mask"), qPrintable(image.errors.front().message));
        QCOMPARE(getAlpha(image, 16, 3, 3), 0.0);
    }

    // The errors and the missing features inside of the group of a mask are those of the page
    scene = tree.createScene();
    pdf::PDFRasterItem& item = scene.items[size_t(scene.groups[size_t(scene.softMasks[1].group)].items[0])];
    item.fill.colorSpace.reset();
    const pdf::PDFRasterDrawList drawList(scene, tree.createSettings());
    QCOMPARE(drawList.getErrors().size(), 1);
}

void RasterSoftMaskTest::canceled()
{
    // Canceled in the preparation of the mask and while it is drawn
    const Node object = Node::fill(QRectF(0, 0, 16, 6), white());
    const RasterTestTree tree = createMasked(createMask(std::vector<Node>(20, object)));
    const pdf::PDFRasterScene scene = tree.createScene();
    Settings settings = tree.createSettings();
    const RasterSoftMaskTestControl never(1 << 30);
    settings.operationControl = &never;
    QVERIFY(pdf::PDFRasterDrawList(scene, settings).isValid());
    const int questionCount = never.count;
    QVERIFY(questionCount > 20);
    for (int question = 1; question <= questionCount; ++question)
    {
        const RasterSoftMaskTestControl control(question);
        settings.operationControl = &control;
        const pdf::PDFRasterDrawList drawList(scene, settings);
        QVERIFY(!drawList.isValid());
        QVERIFY(drawList.getErrors().isEmpty());
        // The preparation ends soon
        QVERIFY(control.count <= question + 3);
    }
}

void RasterSoftMaskTest::memory()
{
    // The memory of a mask depends on the tile, never on the size of the picture
    Mask inner = createMask({ Node::fill(QRectF(0, 0, 100, 100), RasterSourceColor::gray(0.5), Mode::Multiply) }, Model::CMYK);
    inner.group.isIsolated = false;
    RasterTestTree tree = createMasked(createMask({ Node::fill(QRectF(0, 0, 4000, 4000), white()).withMask(inner) }, Model::RGB));
    Settings settings = tree.createSettings();
    std::vector<qint64> sizes;
    for (const int size : { 100, 4000 })
    {
        tree.size = QSize(size, size);
        settings.size = tree.size;
        sizes.push_back(pdf::PDFRasterDrawList(tree.createScene(), settings).getMemorySize());
    }
    QCOMPARE(sizes[0], sizes[1]);
    QVERIFY2(sizes[0] < 16 * 1024 * 1024, qPrintable(QString::number(sizes[0])));

    // Masks over the limit of the memory
    settings.maximumMemory = sizes[1] - 1;
    const pdf::PDFRasterDrawList drawList(tree.createScene(), settings);
    QVERIFY(!drawList.isValid());
    QVERIFY(!drawList.getErrors().isEmpty());
}

QTEST_MAIN(RasterSoftMaskTest)

#include "tst_rastersoftmasktest.moc"
