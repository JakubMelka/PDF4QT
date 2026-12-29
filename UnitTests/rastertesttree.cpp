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

#include "rastertesttree.h"

#include "pdfdocument.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"

#include <QStringList>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>

namespace pdftest
{

/// Conversion of the nodes
class RasterTestTreeHelper
{
public:
    RasterTestTreeHelper() = delete;

    using Node = RasterTestTreeNode;

    static pdf::PDFRasterPaint createPaint(const RasterSourceColor& color)
    {
        pdf::PDFRasterPaint paint;
        paint.type = pdf::PDFRasterPaint::Type::Color;
        paint.colorSpace = RasterTestTree::createSpace(color.space.model);
        for (const double value : color.values)
        {
            paint.color.push_back(float(value));
        }
        return paint;
    }

    static int addClip(const QRectF& rect, pdf::PDFRasterScene& scene)
    {
        pdf::PDFRasterClipNode clip;
        clip.type = pdf::PDFRasterClipNode::Type::Path;
        clip.path = RasterTestTree::createGeometry({ rect });
        scene.clips.push_back(std::move(clip));
        return int(scene.clips.size()) - 1;
    }

    static int addGroup(const std::vector<Node>& nodes, pdf::PDFRasterGroup group, pdf::PDFRasterScene& scene)
    {
        const size_t index = scene.groups.size();
        scene.groups.emplace_back();
        for (const Node& node : nodes)
        {
            pdf::PDFRasterItem item;
            item.state.blendMode = RasterTestTree::getBlendMode(node.blendMode);
            item.state.fillAlpha = node.fillAlpha;
            item.state.strokeAlpha = node.strokeAlpha;
            item.state.alphaIsShape = node.isAlphaShape;
            item.state.overprint.overprintFilling = node.isOverprint;
            item.state.overprint.overprintStroking = node.isOverprint;
            item.state.clip = node.clip ? addClip(*node.clip, scene) : 0;
            item.stroke.width = node.lineWidth;
            item.stroke.isFilledToo = isFilled(node) && isStroked(node);

            if (node.type == Node::Type::Group)
            {
                pdf::PDFRasterGroup child;
                child.isolated = node.isIsolated;
                child.knockout = node.isKnockout;
                child.colorSpace = node.colorSpace ? RasterTestTree::createSpace(*node.colorSpace) : pdf::PDFColorSpacePointer();
                item.type = pdf::PDFRasterItem::Type::Group;
                item.group = addGroup(node.children, std::move(child), scene);
            }
            else
            {
                item.fill = isFilled(node) ? createPaint(node.color) : pdf::PDFRasterPaint();
                item.strokePaint = isStroked(node) ? createPaint(node.type == Node::Type::Stroke ? node.color : node.strokeColor) : pdf::PDFRasterPaint();
                if (isText(node))
                {
                    item.type = pdf::PDFRasterItem::Type::Glyphs;
                    item.isTextKnockout = node.isTextKnockout;
                    for (const QRectF& rect : node.rects)
                    {
                        // The matrix of a glyph moves the outline, it has no other effect on the rectangle
                        pdf::PDFRasterGlyph glyph;
                        glyph.outline = RasterTestTree::createGeometry({ QRectF(QPointF(0, 0), rect.size()) });
                        glyph.matrix = QTransform::fromTranslate(rect.left(), rect.top());
                        item.glyphs.push_back(std::move(glyph));
                    }
                }
                else
                {
                    item.type = pdf::PDFRasterItem::Type::Path;
                    item.path = RasterTestTree::createGeometry(node.rects);
                }
            }
            group.items.push_back(int(scene.items.size()));
            scene.items.push_back(std::move(item));
        }
        scene.groups[index] = std::move(group);
        return int(index);
    }

    static bool isText(const Node& node) { return node.type == Node::Type::Text || node.type == Node::Type::TextFillStroke; }
    static bool isFilled(const Node& node) { return node.type != Node::Type::Stroke; }
    static bool isStroked(const Node& node) { return node.type == Node::Type::Stroke || node.type == Node::Type::FillStroke || node.type == Node::Type::TextFillStroke; }

    static double getStrokeCoverage(const QRectF& rect, double lineWidth, int x, int y, const std::optional<QRectF>& clip)
    {
        const double half = 0.5 * lineWidth;
        QRectF outer = rect.adjusted(-half, -half, half, half);
        QRectF inner = rect.adjusted(half, half, -half, -half);
        if (clip)
        {
            outer = outer.intersected(*clip);
            inner = inner.isValid() ? inner.intersected(*clip) : inner;
        }
        return RasterTestTree::getCoverage(outer, x, y) - RasterTestTree::getCoverage(inner, x, y);
    }

    static std::vector<RasterReferenceElement> getElements(const std::vector<Node>& nodes, int x, int y)
    {
        std::vector<RasterReferenceElement> elements;
        for (const Node& node : nodes)
        {
            RasterReferenceState state;
            state.blendMode = node.blendMode;
            state.fillAlpha = node.fillAlpha;
            state.strokeAlpha = node.strokeAlpha;
            state.isAlphaShape = node.isAlphaShape;
            state.isFillOverprint = node.isOverprint;
            state.isStrokeOverprint = node.isOverprint;
            state.clip = node.clip ? RasterTestTree::getCoverage(*node.clip, x, y) : 1.0;

            switch (node.type)
            {
                case Node::Type::Fill:
                {
                    // One simple shape is intersected with its clip, an edge of both is not counted twice
                    const QRectF rect = node.clip ? node.rects.front().intersected(*node.clip) : node.rects.front();
                    state.clip = 1.0;
                    elements.push_back(RasterReferenceElement::fill(state, RasterTestTree::getCoverage(rect, x, y), node.color));
                    break;
                }

                case Node::Type::Stroke:
                    state.clip = 1.0;
                    elements.push_back(RasterReferenceElement::stroke(state, getStrokeCoverage(node.rects.front(), node.lineWidth, x, y, node.clip), node.color));
                    break;

                case Node::Type::FillStroke:
                    elements.push_back(createFillStroke(node, state, node.rects.front(), x, y));
                    break;

                case Node::Type::Text:
                case Node::Type::TextFillStroke:
                {
                    RasterReferenceState glyphState = state;
                    glyphState.clip = node.isTextKnockout ? 1.0 : state.clip;
                    std::vector<RasterReferenceElement> glyphs;
                    for (const QRectF& rect : node.rects)
                    {
                        glyphs.push_back(node.type == Node::Type::Text ? RasterReferenceElement::fill(glyphState, RasterTestTree::getCoverage(rect, x, y), node.color)
                                                                       : createFillStroke(node, glyphState, rect, x, y));
                    }
                    if (node.isTextKnockout)
                    {
                        elements.push_back(RasterReferenceElement::textKnockout(std::move(glyphs), state.clip));
                    }
                    else
                    {
                        elements.insert(elements.end(), glyphs.cbegin(), glyphs.cend());
                    }
                    break;
                }

                case Node::Type::Group:
                {
                    std::optional<RasterColorSpace> space;
                    if (node.colorSpace)
                    {
                        space = RasterColorSpace{ *node.colorSpace, QByteArray() };
                    }
                    elements.push_back(RasterReferenceElement::group(state, node.isIsolated, node.isKnockout, getElements(node.children, x, y), space));
                    break;
                }
            }
        }
        return elements;
    }

    static RasterReferenceElement createFillStroke(const Node& node, const RasterReferenceState& state, const QRectF& rect, int x, int y)
    {
        return RasterReferenceElement::fillAndStroke(state, RasterTestTree::getCoverage(rect, x, y), node.color, getStrokeCoverage(rect, node.lineWidth, x, y, std::nullopt), node.strokeColor);
    }

    static void addDescription(const std::vector<Node>& nodes, int level, QString& text)
    {
        static const char* const names[] = { "Fill", "Stroke", "FillStroke", "Text", "TextFillStroke", "Group" };
        const auto getColor = [](const RasterSourceColor& color)
        {
            QStringList values;
            for (const double value : color.values)
            {
                values << QString::number(value);
            }
            return "(" + values.join(' ') + ")";
        };
        for (const Node& node : nodes)
        {
            text += QString(level * 2, ' ') + names[int(node.type)] + " " + QString::fromLatin1(RasterReferenceBlend::getName(node.blendMode));
            text += QString(" ca %1 CA %2 AIS %3 OP %4").arg(node.fillAlpha).arg(node.strokeAlpha).arg(node.isAlphaShape).arg(node.isOverprint);
            for (const QRectF& rect : node.rects)
            {
                text += QString(" [%1 %2 %3 %4]").arg(rect.left()).arg(rect.top()).arg(rect.right()).arg(rect.bottom());
            }
            if (node.clip)
            {
                text += QString(" clip [%1 %2 %3 %4]").arg(node.clip->left()).arg(node.clip->top()).arg(node.clip->right()).arg(node.clip->bottom());
            }
            if (node.type == Node::Type::Group)
            {
                text += QString(" I %1 K %2 CS %3").arg(node.isIsolated).arg(node.isKnockout).arg(node.colorSpace ? int(*node.colorSpace) : -1);
            }
            else
            {
                text += " " + getColor(node.color) + (isStroked(node) ? QString(" w %1 ").arg(node.lineWidth) + getColor(node.strokeColor) : QString()) + (isText(node) ? QString(" TK %1").arg(node.isTextKnockout) : QString());
            }
            text += "\n";
            addDescription(node.children, level + 1, text);
        }
    }

    /// Calls the function for the list of nodes and all lists inside of it, until it returns true
    static bool visit(std::vector<Node>& nodes, const std::function<bool(std::vector<Node>&)>& function)
    {
        return function(nodes) || std::any_of(nodes.begin(), nodes.end(), [&function](Node& node) { return visit(node.children, function); });
    }
};

RasterTestTreeNode RasterTestTreeNode::fill(QRectF rect, RasterSourceColor color, RasterBlendMode blendMode, double alpha)
{
    RasterTestTreeNode node;
    node.rects = { rect };
    node.color = std::move(color);
    node.blendMode = blendMode;
    node.fillAlpha = alpha;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::fillStroke(QRectF rect, double lineWidth, RasterSourceColor color, RasterSourceColor strokeColor)
{
    RasterTestTreeNode node = fill(rect, std::move(color));
    node.type = Type::FillStroke;
    node.lineWidth = lineWidth;
    node.strokeColor = std::move(strokeColor);
    return node;
}

RasterTestTreeNode RasterTestTreeNode::text(std::vector<QRectF> glyphs, RasterSourceColor color, bool isTextKnockout)
{
    RasterTestTreeNode node;
    node.type = Type::Text;
    node.rects = std::move(glyphs);
    node.color = std::move(color);
    node.isTextKnockout = isTextKnockout;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::group(bool isIsolated, bool isKnockout, std::vector<RasterTestTreeNode> children)
{
    RasterTestTreeNode node;
    node.type = Type::Group;
    node.isIsolated = isIsolated;
    node.isKnockout = isKnockout;
    node.children = std::move(children);
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withAlpha(double alpha, bool isShape) const
{
    RasterTestTreeNode node = *this;
    node.fillAlpha = alpha;
    node.strokeAlpha = alpha;
    node.isAlphaShape = isShape;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withMode(RasterBlendMode mode) const
{
    RasterTestTreeNode node = *this;
    node.blendMode = mode;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withClip(QRectF rect) const
{
    RasterTestTreeNode node = *this;
    node.clip = rect;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withSpace(RasterColorSpace::Model model) const
{
    RasterTestTreeNode node = *this;
    node.colorSpace = model;
    return node;
}

pdf::BlendMode RasterTestTree::getBlendMode(RasterBlendMode blendMode)
{
    return pdf::PDFBlendModeInfo::getBlendMode(RasterReferenceBlend::getName(blendMode));
}

pdf::PDFColorSpacePointer RasterTestTree::createSpace(RasterColorSpace::Model model)
{
    static const char* const NAMES[] = { "DeviceGray", "DeviceRGB", "DeviceCMYK" };
    const pdf::PDFDocument document;
    return pdf::PDFAbstractColorSpace::createDeviceColorSpaceByName(nullptr, &document, nullptr, NAMES[int(model)]);
}

pdf::PDFRasterGeometryPointer RasterTestTree::createGeometry(const std::vector<QRectF>& rects)
{
    using Element = pdf::PDFRasterGeometry::Element;

    auto geometry = std::make_shared<pdf::PDFRasterGeometry>();
    for (const QRectF& rect : rects)
    {
        geometry->elements.insert(geometry->elements.end(), { Element::Move, Element::Line, Element::Line, Element::Line, Element::Close });
        geometry->points.insert(geometry->points.end(), { rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft() });
        geometry->bounds = geometry->bounds.united(rect);
    }
    return geometry;
}

double RasterTestTree::getCoverage(const QRectF& rect, int x, int y)
{
    if (!rect.isValid())
    {
        return 0.0;
    }
    const double width = std::min(rect.right(), x + 1.0) - std::max(rect.left(), double(x));
    const double height = std::min(rect.bottom(), y + 1.0) - std::max(rect.top(), double(y));
    return std::max(width, 0.0) * std::max(height, 0.0);
}

pdf::PDFRasterScene RasterTestTree::createScene() const
{
    pdf::PDFRasterScene scene;
    scene.pageBox = QRectF(QPointF(0, 0), QSizeF(size));
    scene.clips.emplace_back();

    pdf::PDFRasterGroup page;
    page.kind = pdf::PDFRasterGroup::Kind::Page;
    page.isolated = true;
    page.knockout = isPageKnockout;
    page.colorSpace = createSpace(pageSpace);
    RasterTestTreeHelper::addGroup(children, std::move(page), scene);
    return scene;
}

std::vector<RasterReferenceElement> RasterTestTree::getElements(int x, int y) const
{
    return RasterTestTreeHelper::getElements(children, x, y);
}

RasterReferenceCompositor::Result RasterTestTree::getExpected(int x, int y) const
{
    RasterReferenceCompositor::Settings settings;
    settings.pageSpace = RasterColorSpace{ pageSpace, QByteArray() };
    return RasterReferenceCompositor(std::move(settings)).compositePage(getElements(x, y), isPageKnockout);
}

pdf::PDFRasterDrawListSettings RasterTestTree::createSettings() const
{
    pdf::PDFRasterDrawListSettings settings;
    settings.size = size;
    settings.cms = pdf::PDFCMSPointer(new pdf::PDFCMSGeneric());
    return settings;
}

RasterTestTree::Image RasterTestTree::draw(const pdf::PDFRasterDrawListSettings& settings) const
{
    const pdf::PDFRasterDrawList drawList(createScene(), settings);
    pdf::PDFRasterFloatSink sink(drawList);
    pdf::PDFTileRenderer renderer(drawList, sink);
    renderer.draw(QRect(QPoint(0, 0), size));
    return Image{ sink.getChannelCount(), sink.getValues(), drawList.getErrors() };
}

QString RasterTestTree::compare(const Image& image, double tolerance) const
{
    for (const pdf::PDFRenderError& error : image.errors)
    {
        return "Rendering error: " + error.message;
    }

    const int componentCount = RasterColorSpace{ pageSpace, QByteArray() }.getComponentCount();
    if (image.channelCount != componentCount + 1 || image.values.size() != size_t(size.width()) * size_t(size.height()) * size_t(image.channelCount))
    {
        return "Nothing was drawn.";
    }

    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            const RasterReferenceCompositor::Result expected = getExpected(x, y);
            if (expected.isIllConditioned)
            {
                continue;
            }

            const float* pixel = image.values.data() + (size_t(y) * size_t(size.width()) + size_t(x)) * size_t(image.channelCount);
            for (int i = 0; i < image.channelCount; ++i)
            {
                // The color is undefined for the alpha 0, and its error grows with 1 / alpha
                const bool isAlpha = i == componentCount;
                const double expectedValue = isAlpha ? expected.alpha : expected.process[size_t(i)];
                const double weight = isAlpha ? 1.0 : expected.alpha;
                if (!(std::abs(double(pixel[i]) - expectedValue) * weight <= tolerance))
                {
                    return QString("Pixel (%1, %2), channel %3: %4, expected %5 (alpha %6)").arg(x).arg(y).arg(i).arg(double(pixel[i]), 0, 'g', 8).arg(expectedValue, 0, 'g', 8).arg(expected.alpha);
                }
            }
        }
    }
    return QString();
}

QString RasterTestTree::check(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const
{
    return compare(draw(settings), tolerance);
}

RasterTestTree RasterTestTree::reduce(const pdf::PDFRasterDrawListSettings& settings, double tolerance) const
{
    RasterTestTree tree = *this;
    for (bool isReduced = true; isReduced; )
    {
        isReduced = RasterTestTreeHelper::visit(tree.children, [&tree, &settings, tolerance](std::vector<RasterTestTreeNode>& nodes)
        {
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                RasterTestTreeNode node = nodes[i];
                nodes.erase(nodes.begin() + qsizetype(i));
                if (!tree.check(settings, tolerance).isEmpty())
                {
                    return true;
                }
                nodes.insert(nodes.begin() + qsizetype(i), std::move(node));
            }
            return false;
        });
    }
    return tree;
}

QString RasterTestTree::toString() const
{
    QString text = QString("Page %1 x %2, space %3, K %4\n").arg(size.width()).arg(size.height()).arg(int(pageSpace)).arg(isPageKnockout);
    RasterTestTreeHelper::addDescription(children, 1, text);
    return text;
}

QRectF RasterTestTreeGenerator::getRect(QSize size)
{
    // The edges are multiples of 1/8 pixel, at least one pixel apart. Some are at the edges of the pixels.
    const auto getInterval = [this](int length)
    {
        const int step = isChance(40) ? 8 : 1;
        const int first = getInteger((length - 1) * 8) / step * step;
        const int last = isChance(30) ? length * 8 : std::min(length * 8, first + 8 + getInteger(length * 8) / step * step);
        return std::make_pair(first / 8.0, last / 8.0);
    };
    const auto [left, right] = getInterval(size.width());
    const auto [top, bottom] = getInterval(size.height());
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

RasterSourceColor RasterTestTreeGenerator::getColor()
{
    switch (getInteger(3))
    {
        case 0:
            return RasterSourceColor::gray(getValue());
        case 1:
            return RasterSourceColor::rgb(getValue(), getValue(), getValue());
        default:
            return RasterSourceColor::cmyk(getValue(), getValue(), getValue(), getValue());
    }
}

RasterTestTreeNode RasterTestTreeGenerator::createNode(QSize size, int depth, int maximumChildren)
{
    using Type = RasterTestTreeNode::Type;

    RasterTestTreeNode node;
    const std::vector<RasterBlendMode>& modes = RasterReferenceBlend::getAllModes();
    node.blendMode = isChance(50) ? RasterBlendMode::Normal : modes[size_t(getInteger(int(modes.size())))];
    node.fillAlpha = isChance(50) ? 1.0 : getValue();
    node.strokeAlpha = isChance(50) ? node.fillAlpha : getValue();
    node.isAlphaShape = isChance(30);
    if (isChance(30))
    {
        node.clip = getRect(size);
    }

    if (depth > 0 && isChance(55))
    {
        node.type = Type::Group;
        node.isIsolated = isChance(50);
        node.isKnockout = isChance(40);
        if (isChance(30))
        {
            node.colorSpace = RasterColorSpace::Model(getInteger(3));
        }
        const int count = 1 + getInteger(maximumChildren);
        for (int i = 0; i < count; ++i)
        {
            node.children.push_back(createNode(size, depth - 1, maximumChildren));
        }
        return node;
    }

    const int type = getInteger(10);
    node.type = type < 5 ? Type::Fill : type < 6 ? Type::Stroke : type < 8 ? Type::FillStroke : type < 9 ? Type::Text : Type::TextFillStroke;
    node.color = getColor();
    node.strokeColor = getColor();
    node.isOverprint = isChance(20);
    if (node.isOverprint && node.strokeColor.space.model == RasterColorSpace::Model::CMYK && isChance(50))
    {
        node.strokeAlpha = node.fillAlpha;
    }
    node.isTextKnockout = isChance(60);
    const int count = node.type == Type::Text || node.type == Type::TextFillStroke ? 1 + getInteger(3) : 1;
    for (int i = 0; i < count; ++i)
    {
        node.rects.push_back(getRect(size));
    }
    return node;
}

RasterTestTree RasterTestTreeGenerator::create(RasterColorSpace::Model pageSpace, QSize size, int maximumDepth, int maximumChildren)
{
    RasterTestTree tree;
    tree.size = size;
    tree.pageSpace = pageSpace;
    tree.isPageKnockout = isChance(20);
    const int count = 1 + getInteger(maximumChildren);
    for (int i = 0; i < count; ++i)
    {
        tree.children.push_back(createNode(size, maximumDepth, maximumChildren));
    }
    return tree;
}

}   // namespace pdftest
