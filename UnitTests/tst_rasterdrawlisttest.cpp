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

// Tests of the preparation of the new transparency renderer (PDFRasterDrawList): what is in the list, without drawing. Many conditions of
// the preparation decide only how much is drawn, so no picture shows that they are wrong: the shortcuts each alone, the components that a
// group paints, the bounds, the elements of a tile, what is shared and what is left out.

#include <QtTest>

#include "pdfcolorspaces.h"
#include "pdfdocument.h"
#include "pdfoperationcontrol.h"
#include "pdfparser.h"
#include "pdfrasterdrawlist.h"
#include "rastertesttree.h"

#include <array>
#include <bit>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

using namespace pdftest;

class RasterDrawListTestSource : public pdf::PDFRasterSource
{
public:
    explicit RasterDrawListTestSource(pdf::PDFRasterComponents::Mask components) : m_components(components) { }

    virtual pdf::PDFRasterComponents::Mask getComponents() const override { return m_components; }
    virtual pdf::PDFRasterComponents::Mask getPaintedComponents() const override { return painted; }
    virtual bool hasShape() const override { return isShape; }
    virtual bool hasOpacity() const override { return isOpacity; }
    virtual bool hasAlpha() const override { return isAlpha; }
    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override { Q_UNUSED(rows); Q_UNUSED(renderer); }

    pdf::PDFRasterComponents::Mask painted = ~pdf::PDFRasterComponents::Mask(0);
    bool isShape = false;
    bool isOpacity = false;
    bool isAlpha = false;

private:
    pdf::PDFRasterComponents::Mask m_components;
};

/// Paints only a part of the page
class RasterDrawListTestBoundedSource : public RasterDrawListTestSource
{
public:
    explicit RasterDrawListTestBoundedSource(const QRect& bounds) : RasterDrawListTestSource(7), m_bounds(bounds) { }

    virtual QRect getBounds() const override { return m_bounds; }

private:
    QRect m_bounds;
};

class RasterDrawListTestMask : public pdf::PDFRasterMask
{
public:
    virtual pdf::PDFRasterFill getValues(const pdf::PDFRasterPlane& plane, const QPointF& offset, pdf::PDFTileRenderer& renderer) const override { Q_UNUSED(plane); Q_UNUSED(offset); Q_UNUSED(renderer); return pdf::PDFRasterFill::Full; }
};

/// Counts what is asked for
class RasterDrawListTestFactory : public pdf::PDFRasterSourceFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        Q_UNUSED(request);
        ++sourceCount;
        const std::shared_ptr<RasterDrawListTestSource> source = std::make_shared<RasterDrawListTestSource>(components);
        source->painted = painted;
        source->isShape = hasShape;
        source->isOpacity = hasOpacity;
        source->isAlpha = hasAlpha;
        return source;
    }

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        maskIndices.push_back(request.softMask);
        return isMaskAvailable ? std::make_shared<RasterDrawListTestMask>() : nullptr;
    }

    pdf::PDFRasterComponents::Mask components = 7;
    pdf::PDFRasterComponents::Mask painted = ~pdf::PDFRasterComponents::Mask(0);
    bool hasShape = false;
    bool hasOpacity = false;
    bool hasAlpha = false;
    bool isMaskAvailable = true;
    mutable int sourceCount = 0;
    mutable std::vector<int> maskIndices;
};

/// Creates sources with a work that is limited
class RasterDrawListTestWorkFactory : public pdf::PDFRasterSourceFactory
{
public:
    static constexpr qint64 WORK = 1000;

    class Source : public RasterDrawListTestSource
    {
    public:
        explicit Source() : RasterDrawListTestSource(7) { }
        virtual qint64 getLimitedWork(const QRect& bounds) const override { Q_UNUSED(bounds); return WORK; }
    };

    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override { Q_UNUSED(request); return std::make_shared<Source>(); }
    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override { Q_UNUSED(request); return nullptr; }
};

/// Creates sources of the given bounds for the patterns of the paints (none for the others) and remembers what is asked for. It reports an error for
/// each source and mask.
class RasterDrawListTestPatternFactory : public pdf::PDFRasterSourceFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        const int pattern = (request.isStroke ? request.item->strokePaint : request.item->fill).pattern;
        patterns.push_back(pattern);
        request.reportError(pdf::RenderErrorType::Warning, "A source");
        return size_t(pattern) < bounds.size() ? std::make_shared<RasterDrawListTestBoundedSource>(bounds[size_t(pattern)]) : nullptr;
    }

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        request.reportError(pdf::RenderErrorType::Error, "A mask");
        return std::make_shared<RasterDrawListTestMask>();
    }

    std::vector<QRect> bounds;
    mutable std::vector<int> patterns;
};

/// Is canceled only for one question
class RasterDrawListTestControl : public pdf::PDFOperationControl
{
public:
    explicit RasterDrawListTestControl(int canceledQuestion) : m_canceledQuestion(canceledQuestion) { }

    virtual bool isOperationCanceled() const override { return ++m_count == m_canceledQuestion; }

private:
    int m_canceledQuestion;
    mutable int m_count = 0;
};

class RasterDrawListTest : public QObject
{
    Q_OBJECT

private slots:
    // Groups
    void eachShortcutAlone_data();
    void eachShortcutAlone();
    void partsOfText();
    void nestedGroups();
    void internalBlendModes();
    void pageGroupInItself();

    // Objects
    void invisibleParts();
    void boundsOfObjects();
    void boundsOfAreas();
    void covers_data();
    void covers();
    void coversOfSources();
    void invisibleItems();
    void invalidItems();
    void canceledOnce();
    void canceledGlyphs();
    void refusedFillAndStroke();
    void preparedClips();
    void simplifiedClips();

    // Colors
    void colorsOfSpaces();
    void sharedColors();
    void overprintedComponents();
    void components_data();
    void components();
    void componentsOfNestedGroups();
    void sharedConversions();
    void sharedMasks();
    void sharedShadings();
    void errorsOfSources();
    void boundsOfSources();

    // Tiles
    void visibleBounds();
    void tileCounts();
    void elementsOfTile();
    void limitsOfBins();
    void sizeOfBins();
    void elementsOfMoreGroups();
    void flagsAreSingleBits();

private:
    using Node = RasterTestTreeNode;
    using Mode = RasterBlendMode;
    using Settings = pdf::PDFRasterDrawListSettings;
    using DrawList = pdf::PDFRasterDrawList;
    using Element = pdf::PDFRasterDrawElement;
    using Scene = pdf::PDFRasterScene;
    using Item = pdf::PDFRasterItem;

    static RasterSourceColor red() { return RasterSourceColor::rgb(1.0, 0.0, 0.0); }
    static RasterSourceColor blue() { return RasterSourceColor::rgb(0.0, 0.0, 1.0); }

    static const Element& getElement(const DrawList& drawList, int index, int group = 0)
    {
        return drawList.getElement(drawList.getGroup(group).firstElement + index);
    }

    static Item& getItem(Scene& scene, size_t index) { return scene.items[size_t(scene.groups.front().items[index])]; }

    static pdf::PDFColorSpacePointer createSpace(const QByteArray& text)
    {
        const pdf::PDFDocument document;
        pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
        return pdf::PDFAbstractColorSpace::createColorSpace(nullptr, &document, nullptr, parser.getObject());
    }

    /// The items of the page are clipped by a text with the rectangle as its glyph. Such a clip is never intersected with a shape.
    static void addTextClip(Scene& scene, const QRectF& rect)
    {
        pdf::PDFRasterClipNode clip;
        clip.type = pdf::PDFRasterClipNode::Type::Text;
        clip.glyphs.push_back(pdf::PDFRasterGlyph{ RasterTestTree::createGeometry({ rect }), QTransform() });
        scene.clips.push_back(std::move(clip));
        for (size_t i = 0; i < scene.groups.front().items.size(); ++i)
        {
            getItem(scene, i).state.clip = int(scene.clips.size()) - 1;
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Groups
// ---------------------------------------------------------------------------------------------------------------------

void RasterDrawListTest::eachShortcutAlone_data()
{
    // The number of the groups (with the page) and of the elements with the shortcut and without it, whatever the others are
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<int>("shortcut");
    QTest::addColumn<int>("groupCount");
    QTest::addColumn<int>("elementCount");
    QTest::addColumn<int>("fullGroupCount");
    QTest::addColumn<int>("fullElementCount");

    const QRectF left(0, 0, 10, 6);
    const QRectF right(5.5, 0, 9, 6);
    const Node half1 = Node::fill(left, red(), Mode::Normal, 0.5);
    const Node half2 = Node::fill(right, blue(), Mode::Normal, 0.4);
    QTest::newRow("text") << Node::text({ left, right }, red()).withAlpha(0.5) << int(Settings::TextUnion) << 1 << 1 << 2 << 3;
    QTest::newRow("text, one glyph") << Node::text({ left }, red()).withAlpha(0.5) << int(Settings::TextUnion) << 1 << 1 << 1 << 1;
    QTest::newRow("text, no knockout") << Node::text({ left, right }, red(), false) << int(Settings::TextUnion) << 1 << 1 << 1 << 2;
    QTest::newRow("B") << Node::fillStroke(left, 2.0, red(), blue()).withAlpha(0.5) << int(Settings::FillStroke) << 1 << 1 << 2 << 3;
    Node stroke = half1;
    stroke.type = Node::Type::Stroke;
    QTest::newRow("only filled") << half1 << int(Settings::FillStroke) << 1 << 1 << 1 << 1;
    QTest::newRow("only stroked") << stroke << int(Settings::FillStroke) << 1 << 1 << 1 << 1;
    QTest::newRow("dissolved group") << Node::group(true, false, { half1, half2 }) << int(Settings::DissolveGroups) << 1 << 2 << 2 << 3;
    QTest::newRow("single element") << Node::group(true, false, { half1 }).withAlpha(0.5) << int(Settings::SingleElement) << 1 << 1 << 2 << 2;
}

void RasterDrawListTest::eachShortcutAlone()
{
    QFETCH(RasterTestTreeNode, node);
    QFETCH(int, shortcut);
    QFETCH(int, groupCount);
    QFETCH(int, elementCount);
    QFETCH(int, fullGroupCount);
    QFETCH(int, fullElementCount);

    RasterTestTree tree;
    tree.children = { node };
    const Scene scene = tree.createScene();
    Settings settings = tree.createSettings();
    for (const bool isAlone : { false, true })
    {
        for (const bool isUsed : { false, true })
        {
            settings.shortcuts = isAlone ? Settings::NoShortcut : Settings::AllShortcuts;
            settings.shortcuts.setFlag(Settings::Shortcut(shortcut), isUsed);
            const DrawList drawList(scene, settings);
            QVERIFY(drawList.isValid());
            QCOMPARE(drawList.getShortcuts(), settings.shortcuts);
            QCOMPARE(drawList.getGroupCount(), isUsed ? groupCount : fullGroupCount);
            QCOMPARE(drawList.getElementCount(), isUsed ? elementCount : fullElementCount);
        }
    }
}

void RasterDrawListTest::partsOfText()
{
    // Without the formula for the fill and the stroke, two glyphs knock each other out by one group with their parts
    Node text = Node::text({ QRectF(1, 1, 4, 4), QRectF(3, 1, 4, 4) }, red()).withAlpha(0.5);
    text.type = Node::Type::TextFillStroke;
    RasterTestTree tree;
    tree.children = { text };
    Settings settings = tree.createSettings();
    settings.shortcuts.setFlag(Settings::FillStroke, false);
    const DrawList parts(tree.createScene(), settings);
    QCOMPARE(parts.getGroupCount(), 2);
    QCOMPARE(parts.getElementCount(), 5);
    QVERIFY(parts.getGroup(1).isKnockout);

    // Without the union, they are elements of such a group with their own bounds
    text.type = Node::Type::Text;
    tree.children = { text.withClip(QRectF(0, 0, 6.5, 6)) };
    settings.shortcuts = Settings::NoShortcut;
    const DrawList glyphs(tree.createScene(), settings);
    QCOMPARE(glyphs.getGroupCount(), 2);
    QVERIFY(glyphs.getGroup(1).isKnockout);
    QCOMPARE(getElement(glyphs, 0).clips[0], 1);
    QCOMPARE(getElement(glyphs, 0, 1).clips[0], 0);
    QCOMPARE(getElement(glyphs, 0, 1).bounds, QRect(1, 1, 4, 4));
    QCOMPARE(getElement(glyphs, 1, 1).bounds, QRect(3, 1, 4, 4));
}

void RasterDrawListTest::nestedGroups()
{
    // An object with Multiply in the page, in a group and in a group inside of it, for all kinds of these three. By 11.4.6, the elements of a
    // knockout group are composited with its initial backdrop: that of an isolated group (also of the page) is empty, that of the others is the
    // backdrop of the group as an element. So Multiply is Normal, where this backdrop is empty. The shape is needed under a knockout group.
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red(), Mode::Multiply, 0.5);
    for (int kind = 0; kind < 32; ++kind)
    {
        const std::array<bool, 3> isIsolated = { true, bool(kind & 1), bool(kind & 2) };
        const std::array<bool, 3> isKnockout = { bool(kind & 4), bool(kind & 8), bool(kind & 16) };
        const Node inner = Node::group(isIsolated[2], isKnockout[2], { object, object }).withMode(Mode::Multiply);
        RasterTestTree tree;
        tree.isPageKnockout = isKnockout[0];
        tree.children = { object, Node::group(isIsolated[1], isKnockout[1], { object, inner }).withMode(Mode::Multiply) };

        // Has the group a backdrop that can have a color? Its parent has painted something, or has such a backdrop itself.
        std::array<bool, 3> isBackdrop = { };
        std::array<bool, 3> isShape = { };
        for (size_t i = 1; i < 3; ++i)
        {
            isBackdrop[i] = !isIsolated[i] && (isKnockout[i - 1] ? isBackdrop[i - 1] : true);
            isShape[i] = isKnockout[i - 1] || isShape[i - 1];
        }

        for (const bool isUsed : { false, true })
        {
            Settings settings = tree.createSettings();
            settings.shortcuts = isUsed ? Settings::KnockoutNormal | Settings::ShapeWhenNeeded : Settings::NoShortcut;
            const DrawList drawList(tree.createScene(), settings);
            QCOMPARE(drawList.getGroupCount(), 3);
            for (int i = 0; i < 3; ++i)
            {
                const pdf::PDFRasterDrawGroup& group = drawList.getGroup(i);
                QCOMPARE(group.isKnockout, isKnockout[size_t(i)]);
                QCOMPARE(group.isBackdropUsed, isBackdrop[size_t(i)]);
                QCOMPARE(group.isShapeUsed, i > 0 && (isShape[size_t(i)] || !isUsed));
                QCOMPARE(group.elementCount, 2);
                const pdf::BlendMode expected = isUsed && isKnockout[size_t(i)] && !isBackdrop[size_t(i)] ? pdf::BlendMode::Normal : pdf::BlendMode::Multiply;
                QVERIFY2(getElement(drawList, 0, i).blendMode == expected && getElement(drawList, 1, i).blendMode == expected, qPrintable(QString("Kind %1, group %2, shortcuts %3").arg(kind).arg(i).arg(isUsed)));
            }
        }
    }
}

void RasterDrawListTest::internalBlendModes()
{
    // The modes of PDF stay. Compatible is Normal (11.3.5.1), and the internal and wrong ones are taken so too.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()) };
    Scene scene = tree.createScene();
    for (int mode = 0; mode <= int(pdf::BlendMode::Invalid); ++mode)
    {
        getItem(scene, 0).state.blendMode = pdf::BlendMode(mode);
        const DrawList drawList(scene, tree.createSettings());
        QCOMPARE(drawList.getElementCount(), 1);
        QCOMPARE(int(getElement(drawList, 0).blendMode), mode <= int(pdf::BlendMode::Luminosity) ? mode : int(pdf::BlendMode::Normal));
    }
}

void RasterDrawListTest::pageGroupInItself()
{
    // The page group as an item of a group is an error, its content is not prepared for the second time
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red(), Mode::Normal, 0.5);
    RasterTestTree tree;
    tree.children = { object, Node::group(true, false, { object, object }).withAlpha(0.5) };
    Scene scene = tree.createScene();
    Item item = getItem(scene, 1);
    item.group = 0;
    scene.groups[1].items.push_back(int(scene.items.size()));
    scene.items.push_back(item);
    const DrawList drawList(scene, tree.createSettings());
    QCOMPARE(drawList.getErrors().size(), 1);
    QCOMPARE(drawList.getGroupCount(), 2);
    QCOMPARE(drawList.getElementCount(), 4);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Objects
// ---------------------------------------------------------------------------------------------------------------------

void RasterDrawListTest::invisibleParts()
{
    // The parts outside of the picture 16 x 6 are not in the list
    struct Case
    {
        const char* name;
        Node node;
        int elementCount;
        int partCount;
        bool isFilled;
        bool isStroked;
        int clip;
    };
    const QRectF inside(2, 1, 4, 3);
    const QRectF outside(100, 0, 4, 6);
    Node strokedText = Node::text({ inside, outside, inside }, red());
    strokedText.type = Node::Type::TextStroke;
    Node filledText = strokedText;
    filledText.type = Node::Type::TextFillStroke;
    Node stroke = Node::fill(inside, red());
    stroke.type = Node::Type::Stroke;
    const std::vector<Case> cases = {
        { "fill", Node::fill(inside, red()).withClip(QRectF(0, 0, 5, 5)), 1, 1, true, false, 0 },
        { "stroke", stroke, 1, 1, false, true, 0 },
        { "B", Node::fillStroke(inside, 1.0, red(), blue()).withClip(QRectF(0, 0, 5, 5)), 1, 1, true, true, 1 },
        { "B, only the stroke", Node::fillStroke(QRectF(-4, 0, 3, 6), 4.0, red(), blue()).withClip(QRectF(-5, -5, 5.5, 20)), 1, 1, false, true, 0 },
        { "B, the stroke is around the picture", Node::fillStroke(QRectF(-10, -10, 40, 40), 4.0, red(), blue()).withClip(QRectF(0, 0, 5.5, 20)), 1, 1, true, true, 1 },
        { "B, nothing", Node::fillStroke(outside, 4.0, red(), blue()), 0, 0, false, false, 0 },
        { "fill, nothing", Node::fill(outside, red()), 0, 0, false, false, 0 },
        { "text", Node::text({ inside, outside, inside }, red()), 1, 2, true, false, 0 },
        { "stroked text", strokedText, 1, 2, false, true, 0 },
        { "filled and stroked text", filledText, 1, 2, true, true, 0 },
        { "text, nothing", Node::text({ outside, outside }, red()), 0, 0, false, false, 0 } };
    for (const Case& testCase : cases)
    {
        RasterTestTree tree;
        tree.children = { testCase.node };
        const DrawList drawList(tree.createScene(), tree.createSettings());
        QVERIFY2(drawList.getElementCount() == testCase.elementCount, testCase.name);
        if (testCase.elementCount == 0)
        {
            continue;
        }
        const Element& element = getElement(drawList, 0);
        QVERIFY2(element.partCount == testCase.partCount, testCase.name);
        QVERIFY2(element.fill.isPainted == testCase.isFilled && element.stroke.isPainted == testCase.isStroked, testCase.name);
        QVERIFY2((element.fill.color >= 0) == testCase.isFilled && (element.stroke.color >= 0) == testCase.isStroked, testCase.name);
        QVERIFY2(element.clips == (std::array<int, 2>{ testCase.clip, 0 }), testCase.name);
        for (int i = 0; i < element.partCount; ++i)
        {
            const pdf::PDFRasterDrawPart& part = drawList.getPart(element.firstPart + i);
            QVERIFY2((part.fill >= 0) == testCase.isFilled && (part.stroke >= 0) == testCase.isStroked, testCase.name);

            // The stroke is around the fill
            QVERIFY2(part.bounds == drawList.getShape(testCase.isStroked ? part.stroke : part.fill).getBounds(), testCase.name);
        }
    }

    // The fill is in the picture, but not in the visible box of the page
    RasterTestTree boxTree;
    boxTree.children = { Node::fillStroke(QRectF(9, 1, 4, 4), 4.0, red(), blue()) };
    Scene boxScene = boxTree.createScene();
    boxScene.pageBox = QRectF(0, 0, 8, 6);
    const DrawList boxList(boxScene, boxTree.createSettings());
    QCOMPARE(boxList.getElementCount(), 1);
    QVERIFY(!getElement(boxList, 0).fill.isPainted && getElement(boxList, 0).stroke.isPainted);

    // The full computation has groups with separate parts: the fill and the stroke, and a group for every glyph
    RasterTestTree tree;
    filledText.rects = { QRectF(2, 1, 4, 3), QRectF(100, 0, 4, 6), QRectF(9, 1, 3, 3) };
    tree.children = { filledText };
    Settings settings = tree.createSettings();
    settings.shortcuts = Settings::NoShortcut;
    const DrawList drawList(tree.createScene(), settings);
    std::vector<QRect> fills;
    std::vector<QRect> strokes;
    for (int i = 0; i < drawList.getElementCount(); ++i)
    {
        const Element& element = drawList.getElement(i);
        if (element.group >= 0)
        {
            QCOMPARE(element.bounds, drawList.getGroup(element.group).bounds);
            continue;
        }
        QCOMPARE(element.partCount, 1);
        QVERIFY(element.fill.isPainted != element.stroke.isPainted);
        const pdf::PDFRasterDrawPart& part = drawList.getPart(element.firstPart);
        QCOMPARE(part.fill >= 0, element.fill.isPainted);
        QCOMPARE(part.stroke >= 0, element.stroke.isPainted);
        QCOMPARE(element.bounds, part.bounds);
        (element.fill.isPainted ? fills : strokes).push_back(element.bounds);
    }
    QCOMPARE(fills, (std::vector<QRect>{ QRect(2, 1, 4, 3), QRect(9, 1, 3, 3) }));
    QCOMPARE(strokes, (std::vector<QRect>{ QRect(1, 0, 6, 5), QRect(8, 0, 5, 5) }));
}

void RasterDrawListTest::boundsOfObjects()
{
    const Node object = Node::fill(QRectF(2, 1, 7, 3), red(), Mode::Normal, 0.5);
    const Node other = Node::fill(QRectF(5, 2, 6, 3), blue(), Mode::Normal, 0.5);

    // A clip that stays a clip, the visible box of the page and the picture cut the bounds
    RasterTestTree tree;
    tree.children = { object, Node::fill(QRectF(-5, -5, 50, 50), red()) };
    Scene scene = tree.createScene();
    const DrawList whole(scene, tree.createSettings());
    QCOMPARE(getElement(whole, 0).bounds, QRect(2, 1, 7, 3));
    QCOMPARE(getElement(whole, 1).bounds, QRect(0, 0, 16, 6));
    addTextClip(scene, QRectF(0, 0, 4.5, 6));
    scene.pageBox = QRectF(3, 2, 20, 20);
    const DrawList cut(scene, tree.createSettings());
    QCOMPARE(getElement(cut, 0).bounds, QRect(3, 2, 2, 2));
    QCOMPARE(getElement(cut, 1).bounds, QRect(3, 2, 2, 4));

    // A group has the bounds of its elements, cut by its clips; the elements know nothing about the clip of the group
    tree.children = { Node::group(true, false, { object, other }).withAlpha(0.5).withClip(QRectF(3.5, 0, 5, 3.5)) };
    const DrawList groups(tree.createScene(), tree.createSettings());
    QCOMPARE(getElement(groups, 0).bounds, QRect(3, 1, 6, 3));
    QCOMPARE(groups.getGroup(1).bounds, QRect(3, 1, 6, 3));
    QCOMPARE(getElement(groups, 0, 1).bounds, QRect(2, 1, 7, 3));
    QCOMPARE(getElement(groups, 1, 1).bounds, QRect(5, 2, 6, 3));

    // The only element of a group has the smaller one of both bounds. Here the clip of the group is not a part of the shape.
    tree.children = { Node::group(true, false, { Node::text({ QRectF(2, 1, 7, 3), QRectF(5, 2, 6, 3) }, red()) }).withAlpha(0.5).withClip(QRectF(3.5, 0, 5, 3.5)) };
    const DrawList single(tree.createScene(), tree.createSettings());
    QCOMPARE(single.getGroupCount(), 1);
    QCOMPARE(getElement(single, 0).bounds, QRect(3, 1, 6, 3));

    // Glyphs composited one after another have their own bounds
    tree.children = { Node::text({ QRectF(2, 1, 7, 3), QRectF(5, 2, 6, 3) }, red(), false).withAlpha(0.5) };
    const DrawList glyphs(tree.createScene(), tree.createSettings());
    QCOMPARE(glyphs.getElementCount(), 2);
    QCOMPARE(getElement(glyphs, 0).bounds, QRect(2, 1, 7, 3));
    QCOMPARE(getElement(glyphs, 1).bounds, QRect(5, 2, 6, 3));

    // Nothing of a group is under its clip, and a group without elements
    tree.children = { Node::group(true, false, { object, object }).withAlpha(0.5).withClip(QRectF(12, 0, 3, 3)), Node::group(true, false, { }).withAlpha(0.5), Node::group(true, false, { Node::group(false, true, { }) }).withAlpha(0.5) };
    const DrawList empty(tree.createScene(), tree.createSettings());
    QVERIFY(empty.isValid() && empty.getErrors().empty());
    QCOMPARE(empty.getElementCount(), 0);
    QCOMPARE(empty.getGroupCount(), 1);
}

void RasterDrawListTest::boundsOfAreas()
{
    // An image has the whole pixels of the unit square of its matrix; a shading fills the whole visible box
    RasterTestTree tree;
    tree.size = QSize(100, 80);
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()) };
    Scene scene = tree.createScene();
    scene.pageBox = QRectF(10, 5, 80, 70);
    RasterDrawListTestFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const double infinity = std::numeric_limits<double>::infinity();
    struct Case
    {
        QTransform matrix;
        QRect bounds;
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();

    // The image paints the pixels, whose middles are inside of its rectangle (10.7.4), a middle on the left and on the upper side is not
    // (the rule of the normal view: floor(side + 0.5)). The visible box is x from 10 to 90, y from 5 to 75.
    const std::vector<Case> cases = {
        { QTransform(10, 0, 0, -5, 20.25, 35.5), QRect(20, 31, 10, 5) },        // 20.25 ... 30.25, 30.5 ... 35.5
        { QTransform(-10, 0, 0, 5, 30.25, 20.5), QRect(20, 21, 10, 5) },        // Mirrored: 20.25 ... 30.25, 20.5 ... 25.5
        { QTransform(0, 10, -8, 0, 40.3, 20.6), QRect(32, 21, 8, 10) },         // Turned by 90 degrees: 32.3 ... 40.3, 20.6 ... 30.6
        { QTransform(10, 0, 0, 5, 20.4999, 20.4999), QRect(20, 20, 10, 5) },
        { QTransform(20, 0, 0, 20, 5, 0), QRect(10, 5, 15, 15) },
        { QTransform(20, 0, 0, 20, 80, 65), QRect(80, 65, 10, 10) },
        { QTransform(1e300, 0, 0, 1e300, -1e299, -1e299), QRect(10, 5, 80, 70) },

        // Beside the visible box, and with its last pixel inside
        { QTransform(5, 0, 0, 5, 5.4, 20), QRect() },                           // To 10.4
        { QTransform(5, 0, 0, 5, 5.5, 20), QRect(10, 20, 1, 5) },               // To 10.5
        { QTransform(5, 0, 0, 5, 89.5, 20), QRect() },
        { QTransform(5, 0, 0, 5, 89.4, 20), QRect(89, 20, 1, 5) },
        { QTransform(5, 0, 0, 5, 20, 0.4), QRect() },
        { QTransform(5, 0, 0, 5, 20, 0.5), QRect(20, 5, 5, 1) },
        { QTransform(5, 0, 0, 5, 20, 74.5), QRect() },
        { QTransform(5, 0, 0, 5, 20, 74.4), QRect(20, 74, 5, 1) },
        { QTransform(5, 0, 0, 5, 200, 20), QRect() },
        { QTransform(5, 0, 0, 5, 20, -200), QRect() },

        // Thinner than a pixel: the pixel with its middle inside, else all the pixels that it touches
        { QTransform(0.3, 0, 0, 10, 20.4, 20), QRect(20, 20, 1, 10) },
        { QTransform(0.3, 0, 0, 10, 20.55, 20), QRect(20, 20, 1, 10) },
        { QTransform(0.4, 0, 0, 10, 20.8, 20), QRect(20, 20, 2, 10) },
        { QTransform(10, 0, 0, 0.001, 20, 30.7), QRect(20, 30, 10, 1) },

        // Another matrix: the pixels touched by the parallelogram
        { QTransform(10, 10, -10, 10, 40, 20), QRect(30, 20, 20, 20) },
        { QTransform(10, 10, -10, 10, 40.5, 20), QRect(30, 20, 21, 20) },

        // No area, no numbers
        { QTransform(0, 0, 0, 10, 20, 20), QRect() },
        { QTransform(10, 0, 0, 0, 20, 20), QRect() },
        { QTransform(10, 10, 10, 10, 20, 20), QRect() },
        { QTransform(0, 0, 0, 0, 20, 20), QRect() },
        { QTransform(infinity, 0, 0, infinity, -infinity, -infinity), QRect() },
        { QTransform(10, 0, 0, 10, infinity, 20), QRect() },
        { QTransform(nan, 0, 0, 10, 20, 20), QRect() },
        { QTransform(10, nan, 0, 10, 20, 20), QRect() },
        { QTransform(10, 0, 0, 10, 20, nan), QRect() } };
    for (const pdf::PDFRasterItem::Type type : { Item::Type::Image, Item::Type::StencilMask, Item::Type::Shading })
    {
        for (const Case& testCase : cases)
        {
            getItem(scene, 0).type = type;
            getItem(scene, 0).matrix = testCase.matrix;
            getItem(scene, 0).state.fillAlpha = 0.25;
            factory.sourceCount = 0;
            const DrawList drawList(scene, settings);
            QVERIFY(drawList.isValid() && drawList.getErrors().empty());
            const QRect bounds = type == Item::Type::Shading ? QRect(10, 5, 80, 70) : testCase.bounds;

            // No source is created for an image that is not visible
            QCOMPARE(drawList.getElementCount(), bounds.isEmpty() ? 0 : 1);
            QCOMPARE(factory.sourceCount, bounds.isEmpty() ? 0 : 1);
            if (!bounds.isEmpty())
            {
                QCOMPARE(getElement(drawList, 0).bounds, bounds);
                QCOMPARE(getElement(drawList, 0).partCount, type == Item::Type::Shading ? 0 : 1);
                QCOMPARE(getElement(drawList, 0).fill.alpha, 0.25f);
                QVERIFY(getElement(drawList, 0).fill.isPainted && getElement(drawList, 0).fill.source >= 0);
                // The color of a stencil mask belongs to the list, its source gives only the shape
                QCOMPARE(getElement(drawList, 0).fill.color >= 0, type == Item::Type::StencilMask);
            }
        }
    }
}

void RasterDrawListTest::covers_data()
{
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<bool>("isTextClip");
    QTest::addColumn<bool>("isCover");

    const QRectF rect(0, 0, 16, 6);
    const Node opaque = Node::fill(rect, red());
    Node stroke = opaque;
    stroke.type = Node::Type::Stroke;
    QTest::newRow("opaque") << opaque << false << true;
    QTest::newRow("clip") << opaque.withClip(QRectF(1, 1, 5, 5)) << false << true;
    QTest::newRow("clip by a text") << opaque << true << false;
    QTest::newRow("alpha") << opaque.withAlpha(0.5) << false << false;
    QTest::newRow("alpha of the other paint") << [&opaque]() { Node node = opaque; node.strokeAlpha = 0.5; return node; }() << false << true;
    QTest::newRow("mode") << opaque.withMode(Mode::Darken) << false << false;
    QTest::newRow("mask") << opaque.withMask() << false << false;
    QTest::newRow("source") << opaque.withSource(false, false) << false << true;
    QTest::newRow("frame") << stroke << false << false;
    QTest::newRow("B") << Node::fillStroke(rect, 1.0, red(), red()) << false << false;
    QTest::newRow("text") << Node::text({ rect }, red()) << false << false;

    // The only element of a group, which has something of its own
    const Node group = Node::group(true, false, { opaque });
    QTest::newRow("group") << group << false << true;
    QTest::newRow("group, clip by a text") << group << true << false;
    QTest::newRow("group, alpha") << group.withAlpha(0.5) << false << false;
    QTest::newRow("group, mode") << group.withMode(Mode::Darken) << false << false;
    QTest::newRow("group, mask") << group.withMask() << false << false;
    QTest::newRow("group, alpha of the object") << Node::group(true, false, { opaque.withAlpha(0.5) }) << false << false;
}

void RasterDrawListTest::covers()
{
    QFETCH(RasterTestTreeNode, node);
    QFETCH(bool, isTextClip);
    QFETCH(bool, isCover);

    RasterTestTree tree;
    tree.children = { node };
    Scene scene = tree.createScene();
    if (isTextClip)
    {
        addTextClip(scene, QRectF(0, 0, 10, 6));
    }

    // The groups are not dissolved, so the only element replaces them
    Settings settings = tree.createSettings();
    settings.shortcuts.setFlag(Settings::DissolveGroups, false);
    const DrawList drawList(scene, settings);
    QCOMPARE(drawList.getElementCount(), 1);
    QCOMPARE(getElement(drawList, 0).group, -1);
    QCOMPARE(getElement(drawList, 0).isCover, isCover);
}

void RasterDrawListTest::coversOfSources()
{
    // What a source can leave visible under it: its shape, the opacity of its mask, the alpha of a pattern, the components kept by the
    // overprint, the smoothed edges of a rotated image
    struct Case
    {
        const char* name;
        Item::Type type;
        bool hasShape;
        bool hasOpacity;
        bool hasAlpha;
        QTransform matrix;
        pdf::PDFRasterComponents::Mask painted;
        bool isCover;
    };
    const QTransform matrix(16, 0, 0, 6, 0, 0);
    constexpr pdf::PDFRasterComponents::Mask ALL = ~pdf::PDFRasterComponents::Mask(0);
    const std::vector<Case> cases = {
        { "image", Item::Type::Image, false, false, false, matrix, ALL, true },
        { "smaller image", Item::Type::Image, false, false, false, QTransform(5, 0, 0, 3, 1, 1), ALL, true },
        { "turned image", Item::Type::Image, false, false, false, QTransform(0, 6, 16, 0, 0, 0), ALL, true },
        { "shape", Item::Type::Image, true, false, false, matrix, ALL, false },
        { "opacity", Item::Type::Image, false, true, false, matrix, ALL, false },
        { "alpha", Item::Type::Image, false, false, true, matrix, ALL, false },
        { "stencil mask", Item::Type::StencilMask, true, false, false, matrix, ALL, false },
        { "overprint", Item::Type::Image, false, false, false, matrix, 3, false },
        { "rotated image", Item::Type::Image, false, false, false, QTransform(10, 10, -10, 10, 5, -5), ALL, false } };
    for (const Case& testCase : cases)
    {
        RasterTestTree tree;
        tree.children = { Node::fill(QRectF(0, 0, 16, 6), red()) };
        Scene scene = tree.createScene();
        Item& item = getItem(scene, 0);
        item.type = testCase.type;
        item.matrix = testCase.matrix;
        item.state.overprint.overprintFilling = testCase.painted != ALL;
        RasterDrawListTestFactory factory;
        factory.hasShape = testCase.hasShape;
        factory.hasOpacity = testCase.hasOpacity;
        factory.hasAlpha = testCase.hasAlpha;
        factory.painted = testCase.painted;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const DrawList drawList(scene, settings);
        QVERIFY2(drawList.getElementCount() == 1 && drawList.getErrors().empty(), testCase.name);
        QVERIFY2(getElement(drawList, 0).isCover == testCase.isCover, testCase.name);
    }
}

void RasterDrawListTest::invisibleItems()
{
    // Items whose clip is outside of the visible box are not prepared at all: no source is asked for, no group is entered. The objects are
    // painted by one shading in one space, so they have one source.
    const Node object = Node::fill(QRectF(0, 0, 16, 6), red()).withSource(false, false);
    struct Case
    {
        QRectF clip;
        int sourceCount;
    };
    for (const Case& testCase : { Case{ QRectF(12, 0, 3, 6), 0 }, Case{ QRectF(2, 0, 3, 6), 1 }, Case{ QRectF(20, 0, 3, 6), 0 } })
    {
        RasterTestTree tree;
        tree.children = { object.withClip(testCase.clip), Node::group(true, false, { object, object }).withAlpha(0.5).withClip(testCase.clip) };
        Scene scene = tree.createScene();
        scene.pageBox = QRectF(0, 0, 10, 6);
        RasterDrawListTestFactory factory;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const DrawList drawList(scene, settings);
        QCOMPARE(factory.sourceCount, testCase.sourceCount);
        QCOMPARE(drawList.getElementCount(), testCase.sourceCount == 0 ? 0 : 4);
    }
}

void RasterDrawListTest::invalidItems()
{
    // One of two objects is changed. Something wrong is left out and reported once, an index just behind the end too.
    const Node object = Node::fillStroke(QRectF(1, 1, 6, 4), 1.0, red(), blue());
    RasterTestTree tree;
    tree.children = { object, object };
    const Scene scene = tree.createScene();
    struct Case
    {
        const char* name;
        std::function<void(Scene&, Item&)> change;
        int errorCount;
        int elementCount;
    };
    const pdf::PDFColorSpacePointer gray = RasterTestTree::createSpace(RasterColorSpace::Model::Gray);
    const std::vector<Case> cases = {
        { "nothing", [](Scene&, Item&) { }, 0, 2 },
        { "components of the fill", [](Scene&, Item& item) { item.fill.color = pdf::PDFRasterColor(0.5f); }, 1, 1 },
        { "components of the stroke", [](Scene&, Item& item) { item.strokePaint.color = pdf::PDFRasterColor(0.5f, 0.5f, 0.5f, 0.5f); }, 1, 1 },
        { "no space", [](Scene&, Item& item) { item.fill.colorSpace.reset(); }, 1, 1 },
        { "pattern", [](Scene&, Item& item) { item.fill.colorSpace = createSpace("/Pattern"); item.fill.color = pdf::PDFRasterColor(); }, 1, 1 },
        { "colorant None", [&gray](Scene&, Item& item) { item.fill.colorSpace.reset(new pdf::PDFSeparationColorSpace("None", gray, nullptr)); item.fill.color = pdf::PDFRasterColor(0.5f); }, 0, 2 },
        { "path", [](Scene&, Item& item) { item.path.reset(); }, 0, 1 },
        { "clip behind the end", [](Scene& changed, Item& item) { item.state.clip = int(changed.clips.size()); }, 0, 2 },
        { "negative clip", [](Scene&, Item& item) { item.state.clip = -7; }, 0, 2 },
        { "mask behind the end", [](Scene& changed, Item& item) { item.state.softMask = int(changed.softMasks.size()); }, 1, 1 },
        { "group behind the end", [](Scene& changed, Item& item) { item.type = Item::Type::Group; item.group = int(changed.groups.size()); }, 1, 1 },
        { "negative group", [](Scene&, Item& item) { item.type = Item::Type::Group; item.group = -1; }, 1, 1 },
        { "item behind the end", [](Scene& changed, Item&) { changed.groups[0].items[0] = int(changed.items.size()); }, 0, 1 },
        { "negative item", [](Scene& changed, Item&) { changed.groups[0].items[0] = -1; }, 0, 1 } };
    for (const Case& testCase : cases)
    {
        Scene changed = scene;
        testCase.change(changed, getItem(changed, 0));
        const DrawList drawList(changed, tree.createSettings());
        QVERIFY2(drawList.isValid(), testCase.name);
        QVERIFY2(drawList.getErrors().size() == testCase.errorCount, testCase.name);
        QVERIFY2(drawList.getElementCount() == testCase.elementCount, testCase.name);
        const Element& last = getElement(drawList, testCase.elementCount - 1);
        QVERIFY2(last.fill.isPainted && last.stroke.isPainted && last.clips[0] == 0, testCase.name);
        QVERIFY2(testCase.elementCount == 1 || getElement(drawList, 0).stroke.isPainted, testCase.name);
        QVERIFY2(testCase.elementCount == 1 || getElement(drawList, 0).clips[0] == 0, testCase.name);
    }

    // The colorant None as the fill leaves the stroke
    Scene changed = scene;
    getItem(changed, 0).fill.colorSpace.reset(new pdf::PDFSeparationColorSpace("None", gray, nullptr));
    getItem(changed, 0).fill.color = pdf::PDFRasterColor(0.5f);
    QVERIFY(!getElement(DrawList(changed, tree.createSettings()), 0).fill.isPainted);
}

void RasterDrawListTest::canceledOnce()
{
    // A cancellation is final, also when the control forgets it. The control is asked for every item, and in a run of glyphs for every 256.
    RasterTestTree tree;
    const Node object = Node::fill(QRectF(0, 0, 8, 6), red());
    tree.children = { object, Node::text(std::vector<QRectF>(1000, QRectF(8, 0, 3, 3)), red()), object };
    const Scene scene = tree.createScene();
    for (int question = 1; question <= 7; ++question)
    {
        const RasterDrawListTestControl control(question);
        Settings settings = tree.createSettings();
        settings.operationControl = &control;
        const DrawList drawList(scene, settings);
        QCOMPARE(drawList.isValid(), question == 7);
        QVERIFY(drawList.getErrors().empty());
    }
}

void RasterDrawListTest::canceledGlyphs()
{
    // A canceled run of glyphs is left at once, its other shapes are not computed. The control is asked after each 256 glyphs.
    RasterTestTree tree;
    tree.children = { Node::text(std::vector<QRectF>(10000, QRectF(1, 0, 3, 3)), red()) };
    const RasterDrawListTestControl control(2);
    Settings settings = tree.createSettings();
    settings.operationControl = &control;
    const DrawList drawList(tree.createScene(), settings);
    QVERIFY(!drawList.isValid());
    QVERIFY2(drawList.getShapeCount() <= 512, qPrintable(QString::number(drawList.getShapeCount())));
}

void RasterDrawListTest::refusedFillAndStroke()
{
    // The pattern of the stroke needs too much work, so the object is left out. Its fill alone would be another object than that of the page.
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(1, 1, 6, 4), red()) };
    Scene scene = tree.createScene();
    Item& item = getItem(scene, 0);
    item.strokePaint.type = pdf::PDFRasterPaint::Type::Shading;
    item.strokePaint.pattern = 0;
    item.stroke.width = 1.0;
    RasterDrawListTestWorkFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    settings.maximumWork = RasterDrawListTestWorkFactory::WORK;
    const DrawList allowed(scene, settings);
    QVERIFY(allowed.isValid() && allowed.getErrors().empty());
    QCOMPARE(allowed.getElementCount(), 1);
    settings.maximumWork = RasterDrawListTestWorkFactory::WORK - 1;
    const DrawList refused(scene, settings);
    QVERIFY(refused.isValid());
    QCOMPARE(refused.getErrors().size(), 1);
    QCOMPARE(refused.getElementCount(), 0);
}

void RasterDrawListTest::preparedClips()
{
    // Only the clips of the objects, which can be visible, are prepared. The page has 16 x 12 pixels. A filled path or an image two pixels out of it is not
    // visible; nothing is known about a stroke.
    struct Case
    {
        const char* name;
        Node node;
        bool isPrepared;
    };
    const QRectF clip(1, 1, 10, 9);
    const std::vector<Case> cases = {
        { "inside", Node::fill(QRectF(2, 2, 3, 3), red()), true },
        { "at the left side", Node::fill(QRectF(-5, 2, 3.5, 3), red()), true },
        { "left", Node::fill(QRectF(-5, 2, 2.5, 3), red()), false },
        { "at the right side", Node::fill(QRectF(17.5, 2, 5, 3), red()), true },
        { "right", Node::fill(QRectF(18.5, 2, 5, 3), red()), false },
        { "at the top", Node::fill(QRectF(2, -5, 3, 3.5), red()), true },
        { "top", Node::fill(QRectF(2, -5, 3, 2.5), red()), false },
        { "at the bottom", Node::fill(QRectF(2, 13.5, 3, 5), red()), true },
        { "bottom", Node::fill(QRectF(2, 14.5, 3, 5), red()), false },
        { "text", Node::text({ QRectF(100, 2, 3, 3) }, red()), true } };
    for (const Case& testCase : cases)
    {
        RasterTestTree tree;
        tree.size = QSize(16, 12);
        tree.children = { testCase.node.withClip(clip), Node::fill(QRectF(0, 0, 16, 12), red()) };
        const Scene scene = tree.createScene();
        const DrawList drawList(scene, tree.createSettings());
        QVERIFY(drawList.isValid());
        // The root is always there
        QVERIFY2(drawList.getClips().getPreparedCount() == size_t(testCase.isPrepared ? 2 : 1), testCase.name);

        // The same item with a stroke, and as an image
        Scene changed = scene;
        Item& item = getItem(changed, 0);
        if (item.type == Item::Type::Path)
        {
            item.strokePaint = item.fill;
            QCOMPARE(DrawList(changed, tree.createSettings()).getClips().getPreparedCount(), size_t(2));
            changed = scene;
            Item& image = getItem(changed, 0);
            const QRectF box = image.path->bounds;
            image.matrix = QTransform(box.width(), 0, 0, box.height(), box.left(), box.top());
            for (const Item::Type type : { Item::Type::Image, Item::Type::StencilMask })
            {
                image.type = type;
                QVERIFY2(DrawList(changed, tree.createSettings()).getClips().getPreparedCount() == size_t(testCase.isPrepared ? 2 : 1), testCase.name);
            }
        }
    }

    // A box of large or wrong numbers is not used: its sides are rounded
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(2, 2, 3, 3), red()).withClip(clip) };
    Scene scene = tree.createScene();
    std::shared_ptr<pdf::PDFRasterGeometry> geometry = std::make_shared<pdf::PDFRasterGeometry>(*getItem(scene, 0).path);
    geometry->points[0].setX(-1e100);
    geometry->bounds = QRectF(QPointF(-1e100, 2), QPointF(5, 5));
    getItem(scene, 0).path = geometry;
    QCOMPARE(DrawList(scene, tree.createSettings()).getClips().getPreparedCount(), size_t(2));

    // The right side of such a box is 0 by the rounding, that is out of the visible box, but the path is in it. The same for the bottom.
    tree.size = QSize(16, 16);
    for (const bool isVertical : { false, true })
    {
        geometry = std::make_shared<pdf::PDFRasterGeometry>(*geometry);
        geometry->points = { QPointF(-1e100, 9), QPointF(14, 9), QPointF(14, 14), QPointF(-1e100, 14) };
        geometry->bounds = QRectF(QPointF(-1e100, 9), QPointF(14, 14));
        if (isVertical)
        {
            for (QPointF& point : geometry->points)
            {
                point = point.transposed();
            }
            geometry->bounds = QRectF(QPointF(9, -1e100), QPointF(14, 14));
        }
        scene.pageBox = QRectF(8, 8, 8, 8);
        getItem(scene, 0).path = geometry;
        QCOMPARE(DrawList(scene, tree.createSettings()).getClips().getPreparedCount(), size_t(2));
    }

    // The nodes of the scene are not needed after the creation: a clip, which nobody has used, is missing (an assertion fails in the debug build)
    tree.children = { Node::fill(QRectF(2, 2, 3, 3), red()).withClip(clip), Node::fill(QRectF(100, 2, 3, 3), red()).withClip(clip) };
    const DrawList drawList(tree.createScene(), tree.createSettings());
    QVERIFY(!drawList.getClips().getBounds(1).isEmpty());
    QVERIFY(!drawList.getClips().hasMissing());
#ifdef QT_NO_DEBUG
    QVERIFY(drawList.getClips().getBounds(2).isEmpty());
    QVERIFY(drawList.getClips().hasMissing());
#endif

    // A canceled clip of the last object: 1 = the object, 2 = its clip
    tree.children = { Node::fill(QRectF(2, 2, 3, 3), red()).withClip(clip) };
    for (int question = 1; question < 4; ++question)
    {
        const RasterDrawListTestControl control(question);
        Settings settings = tree.createSettings();
        settings.operationControl = &control;
        QCOMPARE(DrawList(tree.createScene(), settings).isValid(), question == 3);
    }
}

void RasterDrawListTest::simplifiedClips()
{
    // 32 nested texts as clips are drawn exactly, the next one is replaced by its box and it is said
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(0, 0, 8, 6), red()) };
    Scene scene = tree.createScene();
    for (int i = 0; i < 33; ++i)
    {
        pdf::PDFRasterClipNode clip;
        clip.type = pdf::PDFRasterClipNode::Type::Text;
        clip.parent = int(scene.clips.size()) - 1;
        clip.glyphs = { pdf::PDFRasterGlyph{ getItem(scene, 0).path, QTransform() } };
        scene.clips.push_back(clip);
    }
    for (const int depth : { 32, 33 })
    {
        getItem(scene, 0).state.clip = depth;
        const DrawList drawList(scene, tree.createSettings());
        QVERIFY(drawList.isValid());
        QCOMPARE(drawList.getErrors().size(), depth == 33 ? 1 : 0);
        QCOMPARE(getElement(drawList, 0).clips[0], depth);
        QVERIFY(depth == 32 || drawList.getErrors().front().type == pdf::RenderErrorType::Error);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Colors
// ---------------------------------------------------------------------------------------------------------------------

void RasterDrawListTest::colorsOfSpaces()
{
    // The tints of an object in a CMYK page
    struct Case
    {
        QByteArray space;
        pdf::PDFRasterColor color;
        std::vector<double> cmyk;       ///< Empty: nothing is painted
    };
    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto createFunction = [](const QByteArray& cmyk) { return "<< /FunctionType 2 /Domain [0 1] /N 1 /C0 [0 0 0 0] /C1 [" + cmyk + "] >>"; };
    const QByteArray orange = "[/Separation /Orange /DeviceCMYK " + createFunction("0 0.5 1 0") + "]";
    const std::vector<Case> cases = {
        { "/DeviceCMYK", pdf::PDFRasterColor(0.1f, 0.2f, 0.3f, 0.4f), { 0.1, 0.2, 0.3, 0.4 } },
        { "/DeviceCMYK", pdf::PDFRasterColor(2.0f, -1.0f, 0.5f, 0.0f), { 1.0, 0.0, 0.5, 0.0 } },
        { "/DeviceCMYK", pdf::PDFRasterColor(nan, infinity, -infinity, 0.5f), { 0.0, 0.0, 0.0, 0.5 } },
        { "/DeviceGray", pdf::PDFRasterColor(0.25f), { 0.0, 0.0, 0.0, 0.75 } },
        { "/DeviceRGB", pdf::PDFRasterColor(1.0f, 0.0f, 0.0f), { 0.0, 1.0, 1.0, 0.0 } },
        { orange, pdf::PDFRasterColor(0.5f), { 0.0, 0.25, 0.5, 0.0 } },
        { "[/Separation /Cyan /DeviceCMYK " + createFunction("0 0 0 1") + "]", pdf::PDFRasterColor(0.5f), { 0.5, 0.0, 0.0, 0.0 } },
        { "[/Separation /Black /DeviceCMYK " + createFunction("1 0 0 0") + "]", pdf::PDFRasterColor(0.5f), { 0.0, 0.0, 0.0, 0.5 } },
        { "[/Separation /All /DeviceCMYK " + createFunction("0 0 0 1") + "]", pdf::PDFRasterColor(0.5f), { 0.5, 0.5, 0.5, 0.5 } },
        { "[/Separation /None /DeviceCMYK " + createFunction("0 0 0 1") + "]", pdf::PDFRasterColor(0.5f), { } },
        { "[/DeviceN [/Yellow] /DeviceCMYK " + createFunction("0 0 0 1") + "]", pdf::PDFRasterColor(0.5f), { 0.0, 0.0, 0.5, 0.0 } },
        { "[/DeviceN [/Orange] /DeviceCMYK " + createFunction("0 0.5 1 0") + "]", pdf::PDFRasterColor(0.5f), { 0.0, 0.25, 0.5, 0.0 } },
        { "[/DeviceN [/None] /DeviceCMYK " + createFunction("0 0 0 1") + "]", pdf::PDFRasterColor(0.5f), { } },
        { "[/Indexed /DeviceCMYK 1 <00000000FF330033>]", pdf::PDFRasterColor(1.0f), { 1.0, 0.2, 0.0, 0.2 } },
        { "[/Indexed " + orange + " 1 <0033>]", pdf::PDFRasterColor(1.0f), { 0.0, 0.1, 0.2, 0.0 } } };
    for (const Case& testCase : cases)
    {
        for (const bool isStroke : { false, true })
        {
            RasterTestTree tree;
            tree.pageSpace = RasterColorSpace::Model::CMYK;
            Node node = Node::fill(QRectF(1, 1, 6, 4), red());
            node.type = isStroke ? Node::Type::Stroke : Node::Type::Fill;
            tree.children = { node };
            Scene scene = tree.createScene();
            pdf::PDFRasterPaint& paint = isStroke ? getItem(scene, 0).strokePaint : getItem(scene, 0).fill;
            paint.colorSpace = createSpace(testCase.space);
            paint.color = testCase.color;
            QVERIFY2(paint.colorSpace, testCase.space.constData());

            const DrawList drawList(scene, tree.createSettings());
            QVERIFY2(drawList.getErrors().empty(), testCase.space.constData());
            QCOMPARE(drawList.getElementCount(), testCase.cmyk.empty() ? 0 : 1);
            for (size_t i = 0; i < testCase.cmyk.size(); ++i)
            {
                const Element& element = getElement(drawList, 0);
                const float* color = drawList.getColor(isStroke ? element.stroke.color : element.fill.color);
                QVERIFY2(std::abs(double(color[i]) - testCase.cmyk[i]) < 1e-6, qPrintable(QString("%1, component %2: %3, expected %4").arg(QString::fromLatin1(testCase.space)).arg(i).arg(double(color[i])).arg(testCase.cmyk[i])));
            }
        }
    }
}

void RasterDrawListTest::sharedColors()
{
    // Objects after each other with the same color share it. The tints of an RGB color are its complements.
    const Node first = Node::fill(QRectF(1, 1, 6, 4), RasterSourceColor::rgb(0.25, 0.5, 1.0));
    const Node second = Node::fill(QRectF(1, 1, 6, 4), RasterSourceColor::rgb(0.25, 0.5, 0.0));
    RasterTestTree tree;
    tree.children = { first, first, second, second, first };
    const DrawList drawList(tree.createScene(), tree.createSettings());
    std::vector<int> colors;
    for (int i = 0; i < 5; ++i)
    {
        colors.push_back(getElement(drawList, i).fill.color);
        const float* color = drawList.getColor(colors.back());
        QCOMPARE((std::array<float, 3>{ color[0], color[1], color[2] }), (std::array<float, 3>{ 0.75f, 0.5f, i == 2 || i == 3 ? 1.0f : 0.0f }));
    }
    QCOMPARE(colors, (std::vector<int>{ 0, 0, 3, 3, 6 }));
}

void RasterDrawListTest::overprintedComponents()
{
    // Table 146: the components of the backdrop kept by the overprint, for a group in DeviceCMYK with one spot ink. In an RGB group a process
    // colorant goes through the alternate space, so only the spot ink is kept. Fill and stroke have their own parameter.
    const QByteArray function = "<< /FunctionType 2 /Domain [0 1] /N 1 /C0 [0 0 0 0] /C1 [0 0 0 1] >>";
    struct Case
    {
        QByteArray space;
        pdf::PDFRasterColor color;
        int mode;
        quint64 keptCmyk;
        quint64 keptRgb;
    };
    const std::vector<Case> cases = {
        { "[/Separation /Cyan /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f), 0, 0x1E, 0x10 },
        { "[/Separation /Cyan /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f), 1, 0x1E, 0x10 },
        { "[/DeviceN [/Black] /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f), 0, 0x17, 0x10 },
        { "[/Separation /Orange /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f), 1, 0x10, 0x10 },
        { "[/Separation /All /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f), 1, 0x00, 0x00 },
        { "/DeviceCMYK", pdf::PDFRasterColor(0.5f, 0.0f, 0.5f, 0.5f), 1, 0x12, 0x10 },
        { "/DeviceCMYK", pdf::PDFRasterColor(0.5f, 0.0f, 0.5f, 0.5f), 0, 0x10, 0x10 },
        { "/DeviceCMYK", pdf::PDFRasterColor(0.5f, 0.1f, 0.5f, 0.5f), 1, 0x10, 0x10 },
        { "/DeviceGray", pdf::PDFRasterColor(0.5f), 1, 0x10, 0x10 },
        { "[/Separation /Lime /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.0f), 1, 0x0F, 0x07 },
        { "[/DeviceN [/Lime /Magenta] /DeviceCMYK " + function + "]", pdf::PDFRasterColor(0.5f, 0.0f), 1, 0x0D, 0x10 } };
    for (const Case& testCase : cases)
    {
        for (int kind = 0; kind < 16; ++kind)
        {
            const bool isStroke = kind & 1;
            const bool isFillOverprint = kind & 2;
            const bool isStrokeOverprint = kind & 4;
            const bool isCmyk = kind & 8;
            RasterTestTree tree;
            tree.pageSpace = isCmyk ? RasterColorSpace::Model::CMYK : RasterColorSpace::Model::RGB;
            Node node = Node::fill(QRectF(1, 1, 6, 4), red());
            node.type = isStroke ? Node::Type::Stroke : Node::Type::Fill;
            tree.spotInks = { "Lime" };
            tree.children = { node };
            Scene scene = tree.createScene();
            Item& item = getItem(scene, 0);
            (isStroke ? item.strokePaint : item.fill).colorSpace = createSpace(testCase.space);
            (isStroke ? item.strokePaint : item.fill).color = testCase.color;
            item.state.overprint.overprintMode = testCase.mode;
            item.state.overprint.overprintFilling = isFillOverprint;
            item.state.overprint.overprintStroking = isStrokeOverprint;

            const DrawList drawList(scene, tree.createSettings());
            const quint64 kept = (isStroke ? isStrokeOverprint : isFillOverprint) ? (isCmyk ? testCase.keptCmyk : testCase.keptRgb) : 0;
            const pdf::PDFRasterDrawElement& element = getElement(drawList, 0);
            QVERIFY2((isStroke ? element.stroke : element.fill).kept == kept, qPrintable(QString("%1, kind %2").arg(QString::fromLatin1(testCase.space)).arg(kind)));
            QCOMPARE((isStroke ? element.fill : element.stroke).kept, quint64(0));
            QVERIFY(drawList.getErrors().isEmpty());
        }
    }
}

void RasterDrawListTest::components_data()
{
    // The components that can be painted in the page group, as bits. The other planes do not exist, so a forgotten one is a lost ink.
    QTest::addColumn<int>("space");
    QTest::addColumn<RasterTestTreeNode>("node");
    QTest::addColumn<int>("components");

    const QRectF rect(1, 1, 6, 4);
    const auto add = [&rect](const char* name, RasterColorSpace::Model space, const RasterSourceColor& color, Mode mode, int components)
    {
        QTest::addRow("%s, %s", name, RasterReferenceBlend::getName(mode).constData()) << int(space) << Node::fill(rect, color, mode) << components;
    };
    using Model = RasterColorSpace::Model;
    const RasterSourceColor magenta = RasterSourceColor::cmyk(0, 1, 0, 0);
    const RasterSourceColor black = RasterSourceColor::cmyk(0, 0, 0, 1);
    const RasterSourceColor purple = RasterSourceColor::rgb(1, 0, 1);
    for (const Mode mode : { Mode::Normal, Mode::Multiply, Mode::Screen, Mode::Overlay, Mode::Darken, Mode::Lighten, Mode::ColorDodge, Mode::ColorBurn, Mode::HardLight, Mode::SoftLight })
    {
        add("magenta", Model::CMYK, magenta, mode, 2);
        add("black", Model::CMYK, black, mode, 8);
        add("purple", Model::RGB, purple, mode, 2);
        add("white", Model::Gray, RasterSourceColor::gray(1.0), mode, 0);
        add("gray", Model::Gray, RasterSourceColor::gray(0.5), mode, 1);
    }

    // White minus white is black: 1 - |1 - 1| in the tints
    for (const Mode mode : { Mode::Difference, Mode::Exclusion })
    {
        add("magenta", Model::CMYK, magenta, mode, 15);
        add("purple", Model::RGB, purple, mode, 7);
        add("white", Model::Gray, RasterSourceColor::gray(1.0), mode, 1);
    }

    // The three components are mixed, the black and a gray are not (11.3.5.3)
    for (const Mode mode : { Mode::Hue, Mode::Saturation, Mode::Color, Mode::Luminosity })
    {
        add("magenta", Model::CMYK, magenta, mode, 7);
        add("black", Model::CMYK, black, mode, 15);
        add("purple", Model::RGB, purple, mode, 7);
        add("white", Model::Gray, RasterSourceColor::gray(1.0), mode, 0);
    }
    QTest::newRow("B") << int(Model::CMYK) << Node::fillStroke(rect, 1.0, magenta, black) << 10;
}

void RasterDrawListTest::components()
{
    QFETCH(int, space);
    QFETCH(RasterTestTreeNode, node);
    QFETCH(int, components);

    RasterTestTree tree;
    tree.pageSpace = RasterColorSpace::Model(space);
    tree.children = { node };
    QCOMPARE(int(DrawList(tree.createScene(), tree.createSettings()).getGroup(0).components), components);
}

void RasterDrawListTest::componentsOfNestedGroups()
{
    const QRectF rect(1, 1, 6, 4);
    const Node cyan = Node::fill(rect, RasterSourceColor::cmyk(1, 0, 0, 0), Mode::Normal, 0.5);
    const Node magenta = Node::fill(rect, RasterSourceColor::cmyk(0, 1, 0, 0), Mode::Normal, 0.5);
    const Node yellow = Node::fill(rect, RasterSourceColor::cmyk(0, 0, 1, 0), Mode::Multiply, 0.5);
    const auto getComponents = [](const std::vector<Node>& nodes)
    {
        RasterTestTree tree;
        tree.pageSpace = RasterColorSpace::Model::CMYK;
        tree.children = nodes;
        const DrawList drawList(tree.createScene(), tree.createSettings());
        std::vector<int> components;
        for (int i = 0; i < drawList.getGroupCount(); ++i)
        {
            components.push_back(int(drawList.getGroup(i).components));
        }
        return components;
    };

    // The components of a group are those of its parent too
    const Node isolated = Node::group(true, false, { magenta, yellow }).withAlpha(0.5);
    QCOMPARE(getComponents({ cyan, isolated }), (std::vector<int>{ 7, 6 }));
    QCOMPARE(getComponents({ cyan, Node::group(true, false, { magenta, Node::group(true, false, { yellow, yellow }).withAlpha(0.5) }).withAlpha(0.5) }), (std::vector<int>{ 7, 6, 4 }));

    // The mode of the group itself
    QCOMPARE(getComponents({ isolated.withMode(Mode::Difference) }), (std::vector<int>{ 15, 6 }));
    QCOMPARE(getComponents({ isolated.withMode(Mode::Color) }), (std::vector<int>{ 7, 6 }));

    // The conversion of a gray group gives all inks
    const Node gray = Node::fill(rect, RasterSourceColor::gray(0.5), Mode::Normal, 0.5);
    QCOMPARE(getComponents({ cyan, Node::group(true, false, { gray, gray }).withAlpha(0.5).withSpace(RasterColorSpace::Model::Gray) }), (std::vector<int>{ 15, 1 }));

    // By Multiply, the backdrop comes into a non-isolated group with all of its components, also into a group inside of it
    const Node group = Node::group(false, false, { magenta, yellow }).withAlpha(0.5);
    QCOMPARE(getComponents({ cyan, group }), (std::vector<int>{ 7, 7 }));
    QCOMPARE(getComponents({ cyan, Node::group(false, false, { yellow, group }).withAlpha(0.5) }), (std::vector<int>{ 7, 7, 7 }));
    QCOMPARE(getComponents({ cyan, Node::group(false, false, { magenta, magenta }).withAlpha(0.5) }), (std::vector<int>{ 3, 2 }));

    // A source of colors says which components it paints; those behind the space do not exist
    RasterTestTree tree;
    tree.pageSpace = RasterColorSpace::Model::CMYK;
    tree.children = { cyan.withSource(false, false) };
    RasterDrawListTestFactory factory;
    factory.components = 0b110010;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    QCOMPARE(int(DrawList(tree.createScene(), settings).getGroup(0).components), 2);
}

void RasterDrawListTest::sharedConversions()
{
    // Groups with the same space, parent and intent have one conversion
    const Node object = Node::fill(QRectF(1, 1, 6, 4), red(), Mode::Normal, 0.5);
    const Node cmyk = Node::group(true, false, { object, object }).withSpace(RasterColorSpace::Model::CMYK);
    const Node gray = Node::group(true, false, { object, cmyk }).withSpace(RasterColorSpace::Model::Gray);
    RasterTestTree tree;
    tree.children = { cmyk, cmyk, cmyk, gray, object };
    Scene scene = tree.createScene();
    getItem(scene, 1).state.renderingIntent = pdf::RenderingIntent::Saturation;
    const DrawList drawList(scene, tree.createSettings());
    std::vector<int> spaces;
    std::vector<int> conversions;
    for (int i = 0; i < drawList.getGroupCount(); ++i)
    {
        spaces.push_back(drawList.getGroup(i).space);
        conversions.push_back(drawList.getGroup(i).conversion);
    }
    QCOMPARE(spaces, (std::vector<int>{ 0, 1, 1, 1, 2, 1 }));
    QCOMPARE(conversions, (std::vector<int>{ -1, 0, 1, 0, 2, 3 }));
    QCOMPARE(drawList.getSpaceComponentCount(0), 3);
    QCOMPARE(drawList.getSpaceComponentCount(1), 4);
    QCOMPARE(drawList.getSpaceComponentCount(2), 1);
    QCOMPARE(drawList.getConversion(2).getSourceCount(), 1);
    QCOMPARE(drawList.getConversion(2).getTargetCount(), 3);
    QCOMPARE(drawList.getConversion(3).getSourceCount(), 4);
    QCOMPARE(drawList.getConversion(3).getTargetCount(), 1);

    // The space of the page in a group with another one
    tree.children = { Node::group(true, false, { object, Node::group(true, false, { object, object }).withAlpha(0.5).withSpace(RasterColorSpace::Model::RGB) }).withSpace(RasterColorSpace::Model::CMYK) };
    const DrawList pageSpace(tree.createScene(), tree.createSettings());
    QCOMPARE(pageSpace.getGroupCount(), 3);
    QCOMPARE(pageSpace.getGroup(2).space, 0);
    QCOMPARE(pageSpace.getConversion(pageSpace.getGroup(2).conversion).getSourceCount(), 3);

    // Over the limit a group has the space of its parent, not that of the page. The space of the page is always there.
    Settings settings = tree.createSettings();
    settings.maximumSpaceCount = 2;
    tree.children = { Node::group(true, false, { object, Node::group(true, false, { object, object }).withAlpha(0.5).withSpace(RasterColorSpace::Model::Gray) }).withSpace(RasterColorSpace::Model::CMYK) };
    const DrawList limited(tree.createScene(), settings);
    QVERIFY(limited.isValid());
    QCOMPARE(limited.getErrors().size(), 1);
    QCOMPARE(limited.getGroupCount(), 3);
    QCOMPARE(limited.getGroup(2).space, limited.getGroup(1).space);
    QCOMPARE(limited.getGroup(2).conversion, -1);
    settings.maximumSpaceCount = 0;
    const DrawList onlyPage(tree.createScene(), settings);
    QVERIFY(onlyPage.isValid());
    QCOMPARE(onlyPage.getPageColorSpace()->getColorSpace(), pdf::PDFAbstractColorSpace::ColorSpace::DeviceRGB);
}

void RasterDrawListTest::sharedMasks()
{
    // Every mask is created once for all of its objects, also when it is not available
    const Node object = Node::fill(QRectF(1, 1, 6, 4), red(), Mode::Normal, 0.5);
    RasterTestTree tree;
    tree.children = { object, object, object, object };
    Scene scene = tree.createScene();
    scene.softMasks.resize(3);
    const std::array<int, 4> masks = { 2, 0, 2, -1 };
    for (size_t i = 0; i < masks.size(); ++i)
    {
        getItem(scene, i).state.softMask = masks[i];
    }
    for (const bool isAvailable : { true, false })
    {
        RasterDrawListTestFactory factory;
        factory.isMaskAvailable = isAvailable;
        Settings settings = tree.createSettings();
        settings.sourceFactory = &factory;
        const DrawList drawList(scene, settings);
        QCOMPARE(factory.maskIndices, (std::vector<int>{ 2, 0 }));
        QCOMPARE(drawList.getErrors().size(), isAvailable ? 0 : 1);
        QCOMPARE(drawList.getElementCount(), isAvailable ? 4 : 1);
        const std::vector<int> expected = isAvailable ? std::vector<int>{ 0, 1, 0, -1 } : std::vector<int>{ -1 };
        for (int i = 0; i < drawList.getElementCount(); ++i)
        {
            QCOMPARE(getElement(drawList, i).mask, expected[size_t(i)]);
        }
    }
}

void RasterDrawListTest::sharedShadings()
{
    // A shading is prepared once for all fills, strokes and operators sh in groups of the same spaces. By 11.7.2 a device space can mean the space
    // of any enclosing group, so the way to a group counts, not only its own space.
    const Node object = Node::fill(QRectF(1, 1, 6, 4), red(), Mode::Normal, 0.5);
    const Node gray = Node::group(true, false, { object }).withSpace(RasterColorSpace::Model::Gray);
    const Node cmyk = Node::group(true, false, { object, gray }).withSpace(RasterColorSpace::Model::CMYK);
    RasterTestTree tree;
    tree.children = { object, object, object, object, object, gray, cmyk, gray, Node::group(true, true, { object, object }).withAlpha(0.5) };
    Scene scene = tree.createScene();
    scene.shadings.resize(3);
    const auto setShading = [](Item& item, int index, bool isStroke, pdf::PDFRasterPaint::Type type)
    {
        item.fill = pdf::PDFRasterPaint();
        item.strokePaint = pdf::PDFRasterPaint();
        pdf::PDFRasterPaint& paint = isStroke ? item.strokePaint : item.fill;
        paint.type = type;
        paint.pattern = index;
    };
    for (Item& item : scene.items)
    {
        if (item.type == Item::Type::Path)
        {
            setShading(item, 0, false, pdf::PDFRasterPaint::Type::Shading);
        }
    }
    setShading(getItem(scene, 1), 1, false, pdf::PDFRasterPaint::Type::Shading);
    setShading(getItem(scene, 2), 0, true, pdf::PDFRasterPaint::Type::Shading);
    getItem(scene, 3).type = Item::Type::Shading;
    getItem(scene, 4).type = Item::Type::Shading;
    setShading(getItem(scene, 4), 2, false, pdf::PDFRasterPaint::Type::Shading);

    RasterDrawListTestPatternFactory factory;
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const QRect everything(0, 0, 16, 6);
    for (const bool isAvailable : { true, false })
    {
        // In the page 0, 1 and 2; in the first gray group, in CMYK and in the gray group inside of it. The last gray group is as the first one, the
        // group without a space of its own as the page.
        factory.patterns.clear();
        factory.bounds = isAvailable ? std::vector<QRect>{ everything, everything, everything } : std::vector<QRect>();
        const DrawList drawList(scene, settings);
        QCOMPARE(factory.patterns, (std::vector<int>{ 0, 1, 2, 0, 0, 0 }));
        QCOMPARE(drawList.getGroup(0).elementCount, isAvailable ? 9 : 0);
        if (!isAvailable)
        {
            continue;
        }
        const std::array<int, 5> sources = { 0, 1, 0, 0, 2 };
        for (size_t i = 0; i < sources.size(); ++i)
        {
            const Element& element = getElement(drawList, int(i));
            QCOMPARE((i == 2 ? element.stroke : element.fill).source, sources[i]);
        }
        QCOMPARE(getElement(drawList, 0, getElement(drawList, 5).group).fill.source, 3);
        const int cmykGroup = getElement(drawList, 6).group;
        QCOMPARE(getElement(drawList, 0, cmykGroup).fill.source, 4);
        QCOMPARE(getElement(drawList, 0, getElement(drawList, 1, cmykGroup).group).fill.source, 5);
        QCOMPARE(getElement(drawList, 0, getElement(drawList, 7).group).fill.source, 3);
        QCOMPARE(getElement(drawList, 1, getElement(drawList, 8).group).fill.source, 0);
    }

    // The same holds for the tiling patterns, but the cells of one, which has nothing under it (in an isolated knockout group), are other ones
    tree.children = { object, object, Node::group(true, true, { object, object }).withAlpha(0.5), Node::group(false, true, { object, object }).withAlpha(0.5) };
    scene = tree.createScene();
    scene.tilings.resize(1);
    for (Item& item : scene.items)
    {
        if (item.type == Item::Type::Path)
        {
            setShading(item, 0, false, pdf::PDFRasterPaint::Type::Tiling);
        }
    }
    factory.patterns.clear();
    factory.bounds = { everything };
    const DrawList tilings(scene, settings);
    QCOMPARE(factory.patterns, (std::vector<int>{ 0, 0 }));
    QCOMPARE(getElement(tilings, 0).fill.source, 0);
    QCOMPARE(getElement(tilings, 1).fill.source, 0);
    QCOMPARE(getElement(tilings, 1, getElement(tilings, 2).group).fill.source, 1);
    QCOMPARE(getElement(tilings, 1, getElement(tilings, 3).group).fill.source, 0);
}

void RasterDrawListTest::errorsOfSources()
{
    // Errors of the sources and of the masks are errors of the list, equal messages once
    RasterTestTree tree;
    const Node object = Node::fill(QRectF(1, 1, 6, 4), red());
    tree.children = { object.withSource(false, false), object.withSource(false, false), object };
    Scene scene = tree.createScene();
    scene.softMasks.resize(2);
    getItem(scene, 1).state.softMask = 0;
    getItem(scene, 2).state.softMask = 1;
    RasterDrawListTestPatternFactory factory;
    factory.bounds.assign(8, QRect(0, 0, 16, 6));
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const DrawList drawList(scene, settings);
    QVERIFY(drawList.isValid());
    QCOMPARE(drawList.getElementCount(), 3);
    QCOMPARE(drawList.getErrors().size(), 2);
    QCOMPARE(drawList.getErrors()[0].message, QString("A source"));
    QCOMPARE(drawList.getErrors()[0].type, pdf::RenderErrorType::Warning);
    QCOMPARE(drawList.getErrors()[1].message, QString("A mask"));
    QCOMPARE(drawList.getErrors()[1].type, pdf::RenderErrorType::Error);
}

void RasterDrawListTest::boundsOfSources()
{
    // An object is cut by the pixels that its source paints; without a limit of the source, nothing is cut
    QVERIFY(RasterDrawListTestSource(7).getBounds().contains(QRect(-(1 << 20), -(1 << 20), 1 << 21, 1 << 21)));

    RasterTestTree tree;
    const Node object = Node::fill(QRectF(1, 1, 8, 4), red());
    tree.children = { object, object, object, object, object, object };
    Scene scene = tree.createScene();
    const auto createPaint = [](int pattern)
    {
        pdf::PDFRasterPaint paint;
        paint.type = pdf::PDFRasterPaint::Type::Tiling;
        paint.pattern = pattern;
        return paint;
    };
    const pdf::PDFRasterPaint color = getItem(scene, 0).fill;
    getItem(scene, 0).fill = createPaint(0);
    // The union of the fill and of the stroke
    getItem(scene, 1).fill = createPaint(0);
    getItem(scene, 1).strokePaint = createPaint(1);
    getItem(scene, 2).fill = color;
    getItem(scene, 2).strokePaint = createPaint(1);
    getItem(scene, 3).type = Item::Type::Shading;
    getItem(scene, 3).fill = createPaint(1);
    getItem(scene, 3).fill.type = pdf::PDFRasterPaint::Type::Shading;
    getItem(scene, 4).type = Item::Type::Image;
    getItem(scene, 4).matrix = QTransform::fromScale(16, 6);
    getItem(scene, 4).fill = createPaint(0);
    // Nothing is painted
    getItem(scene, 5).fill = createPaint(2);

    RasterDrawListTestPatternFactory factory;
    factory.bounds = { QRect(3, 2, 2, 2), QRect(4, 3, 20, 20), QRect() };
    Settings settings = tree.createSettings();
    settings.sourceFactory = &factory;
    const DrawList drawList(scene, settings);
    QVERIFY(drawList.isValid() && drawList.getErrors().size() == 1);
    QCOMPARE(drawList.getElementCount(), 5);
    QCOMPARE(getElement(drawList, 0).bounds, QRect(3, 2, 2, 2));
    QCOMPARE(getElement(drawList, 1).bounds, QRect(QPoint(3, 2), QPoint(9, 5)));
    QCOMPARE(getElement(drawList, 2).bounds, QRect(QPoint(0, 0), QPoint(9, 5)));
    QCOMPARE(getElement(drawList, 3).bounds, QRect(QPoint(4, 3), QPoint(15, 5)));
    QCOMPARE(getElement(drawList, 4).bounds, QRect(3, 2, 2, 2));
}

// ---------------------------------------------------------------------------------------------------------------------
//  Tiles
// ---------------------------------------------------------------------------------------------------------------------

void RasterDrawListTest::visibleBounds()
{
    // The pixels touched by the visible box of the page. A box without a size, or with a wrong one, is not used.
    const double infinity = std::numeric_limits<double>::infinity();
    const std::vector<std::pair<QRectF, QRect>> cases = {
        { QRectF(2.25, 1.5, 5.0, 2.0), QRect(2, 1, 6, 3) },
        { QRectF(3.0, 2.0, 4.0, 1.0), QRect(3, 2, 4, 1) },
        { QRectF(2.9999999, 1.9999999, 4.0000002, 1.0000002), QRect(3, 2, 4, 1) },
        { QRectF(-5.0, -5.0, 10.0, 100.0), QRect(0, 0, 5, 6) },
        { QRectF(12.5, 5.5, 100.0, 100.0), QRect(12, 5, 4, 1) },
        { QRectF(), QRect(0, 0, 16, 6) },
        { QRectF(2.0, 1.0, 0.0, 3.0), QRect(0, 0, 16, 6) },
        { QRectF(-infinity, -infinity, infinity, infinity), QRect(0, 0, 16, 6) },
        { QRectF(0.0, 0.0, infinity, 5.0), QRect(0, 0, 16, 6) },
        { QRectF(0.0, 0.0, 5.0, infinity), QRect(0, 0, 16, 6) } };
    RasterTestTree tree;
    tree.children = { Node::fill(QRectF(-100, -100, 300, 300), red()) };
    Scene scene = tree.createScene();
    for (const auto& [box, bounds] : cases)
    {
        scene.pageBox = box;
        const DrawList drawList(scene, tree.createSettings());
        QVERIFY(drawList.isValid());
        QCOMPARE(drawList.getGroup(0).bounds, bounds);
        QCOMPARE(getElement(drawList, 0).bounds, bounds);
    }

    // The page is beside the picture
    scene.pageBox = QRectF(20.0, 0.0, 10.0, 10.0);
    const DrawList drawList(scene, tree.createSettings());
    QVERIFY(drawList.isValid());
    QCOMPARE(drawList.getElementCount(), 0);
}

void RasterDrawListTest::tileCounts()
{
    const std::vector<std::pair<int, int>> cases = { { 1, 1 }, { 63, 1 }, { 64, 1 }, { 65, 2 }, { 127, 2 }, { 128, 2 }, { 129, 3 } };
    for (const auto& [length, count] : cases)
    {
        RasterTestTree tree;
        Settings settings = tree.createSettings();
        settings.tileSize = 64;
        settings.size = QSize(length, 200);
        QCOMPARE(DrawList(tree.createScene(), settings).getTileCount(), 4 * count);
        settings.size = QSize(200, length);
        const DrawList drawList(tree.createScene(), settings);
        QCOMPARE(drawList.getTileCount(), 4 * count);
        QCOMPARE(drawList.getTileRect(4 * count - 1), QRect(192, (count - 1) * 64, 8, length - (count - 1) * 64));
        QCOMPARE(drawList.getTileSize(), 64);
        QCOMPARE(drawList.getSize(), settings.size);
    }
}

void RasterDrawListTest::elementsOfTile()
{
    // The elements of each tile are those that touch it, in their order, whatever way they are found: a few are searched, many are in
    // the bins of the tiles, and the large ones apart
    for (const int count : { 10, 31, 32, 300 })
    {
        for (const bool isGroup : { false, true })
        {
            // The tiles of the group do not begin in the corner of the picture
            const QPointF corner = isGroup ? QPointF(200, 70) : QPointF(0, 0);
            std::vector<Node> nodes;
            for (int i = 0; i < count; ++i)
            {
                // Every seventh one is large, some of them cover exactly 16 tiles; the bounds end at the edges of the tiles
                const QRectF large = i % 14 == 0 ? QRectF(64, 64, 256, 256) : QRectF(30 + i, 100, 400, 250);
                const QRectF small(i * 37 % 480 + 16, i * 53 % 300, i % 3 == 0 ? 64 - (i * 37 + 16) % 64 : 8, 11);
                nodes.push_back(Node::fill((i % 7 == 0 ? large : small).translated(corner), red(), Mode::Normal, 0.5));
            }
            RasterTestTree tree;
            tree.size = QSize(800, 470);
            tree.children = isGroup ? std::vector<Node>{ nodes.front(), Node::group(true, false, nodes).withAlpha(0.5) } : nodes;
            Settings settings = tree.createSettings();
            settings.tileSize = 64;
            const DrawList drawList(tree.createScene(), settings);
            const int groupIndex = isGroup ? 1 : 0;
            const pdf::PDFRasterDrawGroup& group = drawList.getGroup(groupIndex);
            QCOMPARE(group.elementCount, count);
            QCOMPARE(group.firstBin >= 0, count >= 32);

            for (int tile = 0; tile < drawList.getTileCount(); ++tile)
            {
                // The indices are added behind those in the vector
                std::vector<int> expected = { -5 };
                for (int i = group.firstElement; i < group.firstElement + count; ++i)
                {
                    if (drawList.getElement(i).bounds.intersects(drawList.getTileRect(tile)))
                    {
                        expected.push_back(i);
                    }
                }
                std::vector<int> elements = { -5 };
                drawList.addTileElements(groupIndex, tile, elements);
                QCOMPARE(elements, expected);
            }
        }
    }
}

void RasterDrawListTest::limitsOfBins()
{
    // The bins need at most eight tiles for each element: 32 elements have them for 16 x 16 tiles, not for 16 x 17
    for (const int width : { 1024, 1088 })
    {
        for (const bool isTransposed : { false, true })
        {
            RasterTestTree tree;
            tree.size = isTransposed ? QSize(1024, width) : QSize(width, 1024);
            tree.children.assign(32, Node::fill(QRectF(0, 0, 8, 8), red()));
            Settings settings = tree.createSettings();
            settings.tileSize = 64;
            const DrawList drawList(tree.createScene(), settings);
            QCOMPARE(drawList.getGroup(0).firstBin >= 0, width == 1024);
        }
    }
}

void RasterDrawListTest::sizeOfBins()
{
    // An element in at most 16 tiles is in the bin of each of them, a larger one only once: else a page of large objects needs their number times
    // that of the tiles, and small objects among the large ones would be read for every tile. The picture has 32 x 32 tiles.
    struct Case
    {
        QRectF rect;
        size_t entries;
    };
    const std::vector<Case> cases = { { QRectF(0, 0, 2048, 2048), 1 }, { QRectF(0, 70, 2048, 10), 1 }, { QRectF(70, 0, 10, 2048), 1 },
                                      { QRectF(60, 60, 10, 10), 4 }, { QRectF(0, 0, 256, 256), 16 }, { QRectF(0, 0, 1024, 10), 16 }, { QRectF(0, 0, 10, 1024), 16 }, { QRectF(5, 5, 8, 8), 1 } };
    constexpr size_t COUNT = 200;
    for (const Case& testCase : cases)
    {
        RasterTestTree tree;
        tree.size = QSize(2048, 2048);
        tree.children.assign(COUNT, Node::fill(testCase.rect, red(), Mode::Normal, 0.5));
        Settings settings = tree.createSettings();
        settings.tileSize = 64;
        const DrawList drawList(tree.createScene(), settings);
        QCOMPARE(size_t(drawList.getElementCount()), COUNT);
        QCOMPARE(drawList.getBinItemCount(), COUNT * testCase.entries);
    }
}

void RasterDrawListTest::elementsOfMoreGroups()
{
    // The bins of all groups are in one array. Each of three groups lies in two tiles of its own; in the other tiles it has no element, also not
    // one of another group.
    const auto createGroup = [](int left, int top)
    {
        std::vector<Node> nodes;
        for (int i = 0; i < 40; ++i)
        {
            nodes.push_back(Node::fill(QRectF(left + i * 3, top + i, 7, 9), red(), Mode::Normal, 0.5));
        }
        return Node::group(true, false, nodes).withAlpha(0.5);
    };
    RasterTestTree tree;
    tree.size = QSize(384, 256);
    tree.children = { createGroup(64, 64), createGroup(192, 128), createGroup(0, 128) };
    Settings settings = tree.createSettings();
    settings.tileSize = 64;
    const DrawList drawList(tree.createScene(), settings);
    QCOMPARE(drawList.getGroupCount(), 4);
    QCOMPARE(drawList.getTileCount(), 24);
    for (int groupIndex = 1; groupIndex < 4; ++groupIndex)
    {
        const pdf::PDFRasterDrawGroup& group = drawList.getGroup(groupIndex);
        QVERIFY(group.firstBin >= 0);
        QCOMPARE(group.binArea.size(), QSize(2, 1));
        for (int tile = 0; tile < drawList.getTileCount(); ++tile)
        {
            std::vector<int> expected;
            for (int i = group.firstElement; i < group.firstElement + group.elementCount; ++i)
            {
                if (drawList.getElement(i).bounds.intersects(drawList.getTileRect(tile)))
                {
                    expected.push_back(i);
                }
            }
            std::vector<int> elements;
            drawList.addTileElements(groupIndex, tile, elements);
            QCOMPARE(elements, expected);
        }
    }
}

void RasterDrawListTest::flagsAreSingleBits()
{
    // Each shortcut and each feature can be set alone: they have one bit, no two of them the same one, and AllShortcuts are all of them
    int shortcuts = 0;
    for (const Settings::Shortcut shortcut : { Settings::TextUnion, Settings::FillStroke, Settings::DissolveGroups, Settings::SingleElement, Settings::IsolateNormal,
                                               Settings::ShapeWhenNeeded, Settings::SkipCovered, Settings::KnockoutNormal, Settings::SkipMasked, Settings::RepeatCells })
    {
        QCOMPARE(std::popcount(unsigned(shortcut)), 1);
        QCOMPARE(shortcuts & int(shortcut), 0);
        shortcuts |= int(shortcut);
    }
    QCOMPARE(int(Settings::AllShortcuts), shortcuts);
    QCOMPARE(int(Settings::NoShortcut), 0);
}

QTEST_MAIN(RasterDrawListTest)

#include "tst_rasterdrawlisttest.moc"
