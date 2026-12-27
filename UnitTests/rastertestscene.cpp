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


#include "rastertestscene.h"

#include <QDateTime>
#include <QMap>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace pdftest
{

// ---------------------------------------------------------------------------------------------------------------------
//  Nodes
// ---------------------------------------------------------------------------------------------------------------------

RasterSceneNode RasterSceneNode::fill(QRectF rect, RasterSourceColor color, RasterSceneState state)
{
    RasterSceneNode node;
    node.type = Type::Fill;
    node.state = std::move(state);
    node.rects = { rect };
    node.colors = { std::move(color) };
    return node;
}

RasterSceneNode RasterSceneNode::stroke(QRectF rect, double lineWidth, RasterSourceColor color, RasterSceneState state)
{
    RasterSceneNode node = fill(rect, std::move(color), std::move(state));
    node.type = Type::Stroke;
    node.lineWidth = lineWidth;
    return node;
}

RasterSceneNode RasterSceneNode::fillStroke(QRectF rect, double lineWidth, RasterSourceColor fillColor, RasterSourceColor strokeColor, RasterSceneState state)
{
    RasterSceneNode node = stroke(rect, lineWidth, std::move(fillColor), std::move(state));
    node.type = Type::FillStroke;
    node.colors.push_back(std::move(strokeColor));
    return node;
}

RasterSceneNode RasterSceneNode::text(std::vector<QRectF> glyphs, std::vector<RasterSourceColor> colors, RasterSceneState state, bool isKnockout)
{
    RasterSceneNode node;
    node.type = Type::Text;
    node.state = std::move(state);
    node.rects = std::move(glyphs);
    node.colors = std::move(colors);
    node.isTextKnockout = isKnockout;
    return node;
}

RasterSceneNode RasterSceneNode::image(QRectF rect, std::vector<RasterSourceColor> columns, std::vector<double> mask, RasterSceneState state)
{
    RasterSceneNode node;
    node.type = Type::Image;
    node.state = std::move(state);
    node.rects = { rect };
    node.colors = std::move(columns);
    node.imageMask = std::move(mask);
    return node;
}

RasterSceneNode RasterSceneNode::shading(QRectF rect, RasterSourceColor color, RasterSceneState state)
{
    RasterSceneNode node = fill(rect, std::move(color), std::move(state));
    node.type = Type::Shading;
    return node;
}

RasterSceneNode RasterSceneNode::shadingPattern(QRectF rect, QRectF shadingRect, RasterSourceColor color, std::optional<RasterSourceColor> background, RasterSceneState state)
{
    RasterSceneNode node = fill(rect, std::move(color), std::move(state));
    node.type = Type::ShadingPattern;
    node.rects.push_back(shadingRect);
    if (background)
    {
        node.colors.push_back(std::move(*background));
    }
    return node;
}

RasterSceneNode RasterSceneNode::tilingPattern(QRectF rect, QRectF cell, std::vector<RasterSceneNode> children, RasterSceneState state)
{
    RasterSceneNode node;
    node.type = Type::TilingPattern;
    node.state = std::move(state);
    node.rects = { rect, cell };
    node.children = std::move(children);
    return node;
}

RasterSceneNode RasterSceneNode::group(bool isIsolated, bool isKnockout, std::vector<RasterSceneNode> children, RasterSceneState state, std::optional<RasterColorSpace> colorSpace)
{
    RasterSceneNode node;
    node.type = Type::Group;
    node.state = std::move(state);
    node.isIsolated = isIsolated;
    node.isKnockout = isKnockout;
    node.children = std::move(children);
    node.colorSpace = std::move(colorSpace);
    return node;
}

RasterSceneNode RasterSceneNode::form(std::vector<RasterSceneNode> children, RasterSceneState state)
{
    RasterSceneNode node;
    node.type = Type::Form;
    node.state = std::move(state);
    node.children = std::move(children);
    return node;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Helpers
// ---------------------------------------------------------------------------------------------------------------------

/// Local helpers of the scenes: static members only
class RasterSceneHelper
{
public:
    RasterSceneHelper() = delete;

    using NodeList = std::vector<RasterSceneNode>;

    static bool contains(const std::vector<QRectF>& rects, const QPointF& point)
    {
        return std::any_of(rects.cbegin(), rects.cend(), [&point](const QRectF& rect) { return rect.contains(point); });
    }

    static bool isInStroke(const RasterSceneNode& node, const QPointF& point)
    {
        const double half = 0.5 * node.lineWidth;
        return std::any_of(node.rects.cbegin(), node.rects.cend(), [&](const QRectF& rect)
        {
            const QRectF inner = rect.adjusted(half, half, -half, -half);
            return rect.adjusted(-half, -half, half, half).contains(point) && !(inner.isValid() && inner.contains(point));
        });
    }

    static const std::array<QByteArray, 4>& getProcessNames()
    {
        static const std::array<QByteArray, 4> names = { "Cyan", "Magenta", "Yellow", "Black" };
        return names;
    }

    static bool isSpotInk(const QByteArray& name)
    {
        return name != "All" && name != "None" && std::find(getProcessNames().cbegin(), getProcessNames().cend(), name) == getProcessNames().cend();
    }

    // Reference compositor

    static std::shared_ptr<const RasterReferenceMask> createMask(const RasterSceneMask& mask, const QPointF& point)
    {
        auto result = std::make_shared<RasterReferenceMask>();
        result->type = mask.type;
        result->group = RasterReferenceElement::group(RasterReferenceState(), mask.group.isIsolated, mask.group.isKnockout, createElements(mask.group.children, point), mask.group.colorSpace);
        result->backdrop = mask.backdrop;
        if (mask.transfer)
        {
            const auto [c0, c1] = *mask.transfer;
            result->transfer = [c0, c1](double x) { return c0 + x * (c1 - c0); };
        }
        return result;
    }

    static RasterReferenceState createState(const RasterSceneState& state, const QPointF& point)
    {
        RasterReferenceState result;
        result.blendMode = state.blendMode;
        result.fillAlpha = state.fillAlpha;
        result.strokeAlpha = state.strokeAlpha;
        result.isAlphaShape = state.isAlphaShape;
        result.softMask = state.softMask ? createMask(*state.softMask, point) : nullptr;
        result.isFillOverprint = state.isFillOverprint;
        result.isStrokeOverprint = state.isStrokeOverprint;
        result.overprintMode = state.overprintMode;
        result.clip = std::all_of(state.clips.cbegin(), state.clips.cend(), [&point](const QRectF& rect) { return rect.contains(point); }) ? 1.0 : 0.0;
        return result;
    }

    static std::vector<RasterReferenceElement> createElements(const NodeList& nodes, const QPointF& point)
    {
        std::vector<RasterReferenceElement> elements;
        for (const RasterSceneNode& node : nodes)
        {
            const RasterReferenceState state = createState(node.state, point);
            const double shape = contains(node.rects, point) ? 1.0 : 0.0;
            switch (node.type)
            {
                case RasterSceneNode::Type::Fill:
                    elements.push_back(RasterReferenceElement::fill(state, shape, node.colors.at(0)));
                    break;

                case RasterSceneNode::Type::Stroke:
                    elements.push_back(RasterReferenceElement::stroke(state, isInStroke(node, point) ? 1.0 : 0.0, node.colors.at(0)));
                    break;

                case RasterSceneNode::Type::FillStroke:
                    elements.push_back(RasterReferenceElement::fillAndStroke(state, shape, node.colors.at(0), isInStroke(node, point) ? 1.0 : 0.0, node.colors.at(1)));
                    break;

                case RasterSceneNode::Type::Text:
                {
                    std::vector<RasterReferenceElement> glyphs;
                    for (size_t i = 0; i < node.rects.size(); ++i)
                    {
                        glyphs.push_back(RasterReferenceElement::fill(state, node.rects[i].contains(point) ? 1.0 : 0.0, node.colors.size() == 1 ? node.colors[0] : node.colors.at(i)));
                    }
                    if (node.isTextKnockout)
                    {
                        elements.push_back(RasterReferenceElement::textKnockout(std::move(glyphs)));
                    }
                    else
                    {
                        elements.insert(elements.end(), glyphs.cbegin(), glyphs.cend());
                    }
                    break;
                }

                case RasterSceneNode::Type::Shading:
                    elements.push_back(RasterReferenceElement::fill(state, shape, node.colors.at(0).sampled()));
                    break;

                case RasterSceneNode::Type::ShadingPattern:
                {
                    std::optional<RasterSourceColor> background;
                    if (node.colors.size() > 1)
                    {
                        background = node.colors[1];
                    }
                    elements.push_back(RasterReferenceElement::shadingPattern(state, node.rects.at(0).contains(point) ? 1.0 : 0.0, node.rects.at(1).contains(point) ? 1.0 : 0.0, node.colors.at(0), background));
                    break;
                }

                case RasterSceneNode::Type::TilingPattern:
                {
                    // The same place of the key cell; the cells touch each other and do not overlap
                    const QRectF& cell = node.rects.at(1);
                    const QPointF local(point.x() - std::floor((point.x() - cell.left()) / cell.width()) * cell.width(),
                                        point.y() - std::floor((point.y() - cell.top()) / cell.height()) * cell.height());
                    elements.push_back(RasterReferenceElement::tilingPattern(state, node.rects.at(0).contains(point) ? 1.0 : 0.0, createElements(node.children, local)));
                    break;
                }

                case RasterSceneNode::Type::Image:
                {
                    const QRectF& rect = node.rects.at(0);
                    const double position = (point.x() - rect.left()) / rect.width() * double(node.colors.size());
                    const size_t column = size_t(std::clamp(std::floor(position), 0.0, double(node.colors.size() - 1)));
                    elements.push_back(RasterReferenceElement::image(state, shape, node.colors[column], node.imageMask.empty() ? std::nullopt : std::optional<double>(node.imageMask.at(column))));
                    break;
                }

                case RasterSceneNode::Type::Form:
                {
                    // A form leaves no trace but its clip: every object sets its whole state itself
                    for (RasterReferenceElement& element : createElements(node.children, point))
                    {
                        element.clip *= state.clip;
                        elements.push_back(std::move(element));
                    }
                    break;
                }

                case RasterSceneNode::Type::Group:
                    elements.push_back(RasterReferenceElement::group(state, node.isIsolated, node.isKnockout, createElements(node.children, point), node.colorSpace));
                    break;
            }
        }
        return elements;
    }

    // Edges

    struct Edges
    {
        std::set<double> x;
        std::set<double> y;

        void add(const QRectF& rect, const QPointF& offset)
        {
            // A sum of offsets may differ in the last bits: the edges are rounded far below any distance of two edges
            for (double value : { rect.left() + offset.x(), rect.right() + offset.x() })
            {
                x.insert(std::clamp(std::round(value * 1024.0) / 1024.0, 0.0, RasterScene::PAGE_SIZE));
            }
            for (double value : { rect.top() + offset.y(), rect.bottom() + offset.y() })
            {
                y.insert(std::clamp(std::round(value * 1024.0) / 1024.0, 0.0, RasterScene::PAGE_SIZE));
            }
        }
    };

    static void addEdges(const NodeList& nodes, const QPointF& offset, Edges& edges)
    {
        for (const RasterSceneNode& node : nodes)
        {
            for (const QRectF& rect : node.state.clips)
            {
                edges.add(rect, offset);
            }
            if (node.state.softMask)
            {
                addEdges(node.state.softMask->group.children, offset, edges);
            }

            if (node.type == RasterSceneNode::Type::TilingPattern)
            {
                const QRectF& rect = node.rects.at(0);
                const QRectF& cell = node.rects.at(1);
                edges.add(rect, offset);
                const int firstColumn = int(std::floor((rect.left() - cell.left()) / cell.width()));
                const int lastColumn = int(std::ceil((rect.right() - cell.left()) / cell.width()));
                const int firstRow = int(std::floor((rect.top() - cell.top()) / cell.height()));
                const int lastRow = int(std::ceil((rect.bottom() - cell.top()) / cell.height()));
                for (int row = firstRow; row < lastRow; ++row)
                {
                    for (int column = firstColumn; column < lastColumn; ++column)
                    {
                        const QPointF cellOffset = offset + QPointF(column * cell.width(), row * cell.height());
                        edges.add(cell, cellOffset);
                        addEdges(node.children, cellOffset, edges);
                    }
                }
                continue;
            }

            for (const QRectF& rect : node.rects)
            {
                if (node.type == RasterSceneNode::Type::Stroke || node.type == RasterSceneNode::Type::FillStroke)
                {
                    const double half = 0.5 * node.lineWidth;
                    edges.add(rect.adjusted(-half, -half, half, half), offset);
                    edges.add(rect.adjusted(half, half, -half, -half), offset);
                }
                if (node.type != RasterSceneNode::Type::Stroke)
                {
                    edges.add(rect, offset);
                }
            }
            if (node.type == RasterSceneNode::Type::Image)
            {
                const QRectF& rect = node.rects.at(0);
                const double width = rect.width() / double(node.colors.size());
                for (size_t i = 0; i < node.colors.size(); ++i)
                {
                    edges.add(QRectF(rect.left() + double(i) * width, rect.top(), width, rect.height()), offset);
                }
            }
            addEdges(node.children, offset, edges);
        }
    }

    // Page

    static QByteArray getSpaceText(RasterTestPage& page, const RasterColorSpace& space)
    {
        if (!space.isDevice())
        {
            return page.createIccBased(RasterScene::createProfile(space), space.getComponentCount());
        }
        switch (space.model)
        {
            case RasterColorSpace::Model::Gray:
                return "/DeviceGray";
            case RasterColorSpace::Model::RGB:
                return "/DeviceRGB";
            case RasterColorSpace::Model::CMYK:
                return "/DeviceCMYK";
        }
        throw std::logic_error("unknown model of a color space");
    }

    static QByteArray getColorSpaceText(RasterTestPage& page, const RasterSourceColor& color)
    {
        if (color.kind == RasterSourceColor::Kind::Process)
        {
            return getSpaceText(page, color.space);
        }

        QByteArrayList names;
        std::vector<std::vector<double>> inks;
        for (const auto& [name, tint] : color.colorants)
        {
            names << name;
            inks.push_back(RasterScene::getInkColor(name));
        }
        if (names.size() == 1)
        {
            return RasterTestPage::createSeparation(names.front(), "/DeviceCMYK", { 0.0, 0.0, 0.0, 0.0 }, inks.front());
        }
        return page.createDeviceN(names, inks);
    }

    /// The numbers of the color in its own space
    static RasterColorValues getColorValues(const RasterSourceColor& color)
    {
        if (color.kind == RasterSourceColor::Kind::Process)
        {
            return color.values;
        }
        RasterColorValues tints;
        for (const auto& [name, tint] : color.colorants)
        {
            tints.push_back(tint);
        }
        return tints;
    }

    static QByteArray getColorOperator(RasterTestPage& page, const RasterSourceColor& color, bool isStroke)
    {
        const QByteArray values = RasterTestPage::numbers(getColorValues(color));
        if (color.kind == RasterSourceColor::Kind::Process && color.space.isDevice())
        {
            switch (color.space.model)
            {
                case RasterColorSpace::Model::Gray:
                    return values + (isStroke ? " G " : " g ");
                case RasterColorSpace::Model::RGB:
                    return values + (isStroke ? " RG " : " rg ");
                case RasterColorSpace::Model::CMYK:
                    return values + (isStroke ? " K " : " k ");
            }
        }
        return page.addColorSpace(getColorSpaceText(page, color)) + (isStroke ? " CS " : " cs ") + values + (isStroke ? " SCN " : " scn ");
    }

    /// The entries of an axial shading with one color everywhere
    static QByteArray getShadingEntries(RasterTestPage& page, const RasterSourceColor& color)
    {
        const RasterColorValues values = getColorValues(color);
        return "/ShadingType 2 /ColorSpace " + getColorSpaceText(page, color) + " /Coords [0 0 200 0] /Extend [true true] /Function " + RasterTestPage::createExponentialFunction(values, values);
    }

    static QByteArray getStateOperators(RasterTestPage& page, const RasterSceneState& state, bool isTextKnockout)
    {
        QByteArray content;
        for (const QRectF& clip : state.clips)
        {
            content += RasterTestPage::rect(clip) + "W n ";
        }

        QByteArray mask = "/None";
        if (state.softMask)
        {
            const RasterSceneNode& group = state.softMask->group;
            QByteArray entries;
            if (!state.softMask->backdrop.empty())
            {
                entries += "/BC [" + RasterTestPage::numbers(state.softMask->backdrop) + "] ";
            }
            if (state.softMask->transfer)
            {
                entries += "/TR " + RasterTestPage::createExponentialFunction({ state.softMask->transfer->first }, { state.softMask->transfer->second });
            }
            const QByteArray form = page.addGroup(getContent(page, group.children), group.isIsolated, group.isKnockout, group.colorSpace ? getSpaceText(page, *group.colorSpace) : QByteArray());
            mask = page.createSoftMask(state.softMask->type == RasterReferenceMask::Type::Alpha ? "Alpha" : "Luminosity", form, entries);
        }

        auto toBool = [](bool value) { return QByteArray(value ? "true" : "false"); };
        content += page.addState("/BM /" + RasterReferenceBlend::getName(state.blendMode) + " /ca " + RasterTestPage::number(state.fillAlpha) + " /CA " + RasterTestPage::number(state.strokeAlpha) +
                                 " /AIS " + toBool(state.isAlphaShape) + " /SMask " + mask + " /op " + toBool(state.isFillOverprint) + " /OP " + toBool(state.isStrokeOverprint) +
                                 " /OPM " + QByteArray::number(state.overprintMode) + " /TK " + toBool(isTextKnockout)) + " gs ";
        return content;
    }

    static QByteArray getContent(RasterTestPage& page, const NodeList& nodes)
    {
        QByteArray content;
        for (const RasterSceneNode& node : nodes)
        {
            content += "q " + getStateOperators(page, node.state, node.isTextKnockout);

            QByteArray path;
            for (const QRectF& rect : node.rects)
            {
                path += RasterTestPage::rect(rect);
            }

            switch (node.type)
            {
                case RasterSceneNode::Type::Fill:
                    content += getColorOperator(page, node.colors.at(0), false) + path + "f ";
                    break;

                case RasterSceneNode::Type::Stroke:
                    content += getColorOperator(page, node.colors.at(0), true) + RasterTestPage::number(node.lineWidth) + " w " + path + "S ";
                    break;

                case RasterSceneNode::Type::FillStroke:
                    content += getColorOperator(page, node.colors.at(0), false) + getColorOperator(page, node.colors.at(1), true) + RasterTestPage::number(node.lineWidth) + " w " + path + "B ";
                    break;

                case RasterSceneNode::Type::Text:
                {
                    content += "BT " + page.addSquareFont() + " 1 Tf ";
                    for (size_t i = 0; i < node.rects.size(); ++i)
                    {
                        if (i < node.colors.size())
                        {
                            content += getColorOperator(page, node.colors[i], false);
                        }
                        const QRectF& rect = node.rects[i];
                        content += RasterTestPage::numbers({ rect.width(), 0.0, 0.0, rect.height(), rect.left(), rect.top() }) + " Tm (A) Tj ";
                    }
                    content += "ET ";
                    break;
                }

                case RasterSceneNode::Type::Shading:
                    content += path + "W n " + page.addShading(getShadingEntries(page, node.colors.at(0))) + " sh ";
                    break;

                case RasterSceneNode::Type::ShadingPattern:
                {
                    const QRectF& box = node.rects.at(1);
                    QByteArray entries = getShadingEntries(page, node.colors.at(0)) + " /BBox [" + RasterTestPage::numbers({ box.left(), box.top(), box.right(), box.bottom() }) + "]";
                    if (node.colors.size() > 1)
                    {
                        entries += " /Background [" + RasterTestPage::numbers(getColorValues(node.colors[1])) + "]";
                    }
                    content += "/Pattern cs " + page.addShadingPattern(entries) + " scn " + RasterTestPage::rect(node.rects.at(0)) + "f ";
                    break;
                }

                case RasterSceneNode::Type::TilingPattern:
                {
                    const QRectF& cell = node.rects.at(1);
                    content += "/Pattern cs " + page.addTilingPattern(getContent(page, node.children), cell, cell.width(), cell.height()) + " scn " + RasterTestPage::rect(node.rects.at(0)) + "f ";
                    break;
                }

                case RasterSceneNode::Type::Image:
                    content += RasterTestPage::concat(QTransform(node.rects.at(0).width(), 0.0, 0.0, node.rects.at(0).height(), node.rects.at(0).left(), node.rects.at(0).top())) +
                               page.addImage(createImage(page, node)) + " Do ";
                    break;

                case RasterSceneNode::Type::Form:
                    content += page.addForm(getContent(page, node.children)) + " Do ";
                    break;

                case RasterSceneNode::Type::Group:
                    content += page.addGroup(getContent(page, node.children), node.isIsolated, node.isKnockout, node.colorSpace ? getSpaceText(page, *node.colorSpace) : QByteArray()) + " Do ";
                    break;
            }
            content += "Q\n";
        }
        return content;
    }

    /// The image has one sample for each unit of the page, so that smoothing touches only the edges of the columns
    static RasterTestImageData createImage(RasterTestPage& page, const RasterSceneNode& node)
    {
        RasterTestImageData image;
        image.width = std::max(int(node.colors.size()), int(std::lround(node.rects.at(0).width())));
        image.height = std::max(1, int(std::lround(node.rects.at(0).height())));
        image.bitsPerComponent = 16;
        image.colorSpace = getColorSpaceText(page, node.colors.at(0));

        RasterTestImageData mask;
        mask.width = image.width;
        mask.height = image.height;
        mask.bitsPerComponent = 16;
        mask.colorSpace = "/DeviceGray";

        for (int y = 0; y < image.height; ++y)
        {
            for (int x = 0; x < image.width; ++x)
            {
                const size_t column = size_t(x) * node.colors.size() / size_t(image.width);
                for (double value : getColorValues(node.colors[column]))
                {
                    image.samples.push_back(static_cast<unsigned int>(std::lround(value * 65535.0)));
                }
                if (!node.imageMask.empty())
                {
                    mask.samples.push_back(static_cast<unsigned int>(std::lround(node.imageMask.at(column) * 65535.0)));
                }
            }
        }
        if (!node.imageMask.empty())
        {
            image.entries = "/SMask " + page.addImageObject(mask);
        }
        return image;
    }

    // Inks

    static void addInks(const NodeList& nodes, std::vector<QByteArray>& inks)
    {
        for (const RasterSceneNode& node : nodes)
        {
            for (const RasterSourceColor& color : node.colors)
            {
                for (const auto& [name, tint] : color.colorants)
                {
                    if (isSpotInk(name) && std::find(inks.cbegin(), inks.cend(), name) == inks.cend())
                    {
                        inks.push_back(name);
                    }
                }
            }
            // The mask cannot use a spot ink (11.6.5.1), so its inks are not inks of the page
            addInks(node.children, inks);
        }
    }

    // Text

    static QString toString(const QRectF& rect)
    {
        return QString("[%1 %2 %3 %4]").arg(rect.left()).arg(rect.top()).arg(rect.right()).arg(rect.bottom());
    }

    static QString toString(const RasterSourceColor& color)
    {
        QStringList texts;
        if (color.kind == RasterSourceColor::Kind::Colorants)
        {
            for (const auto& [name, tint] : color.colorants)
            {
                texts << QString("%1=%2").arg(QString::fromLatin1(name)).arg(tint);
            }
            return "(" + texts.join(' ') + ")";
        }
        for (double value : color.values)
        {
            texts << QString::number(value);
        }
        return QString("%1(%2)").arg(toString(color.space), texts.join(' '));
    }

    static QString toString(const RasterColorSpace& space)
    {
        const QString name = space.model == RasterColorSpace::Model::Gray ? "Gray" : space.model == RasterColorSpace::Model::RGB ? "RGB" : "CMYK";
        return space.isDevice() ? name : name + ":" + QString::fromLatin1(space.profile);
    }

    static void addDescription(const NodeList& nodes, int level, QString& result)
    {
        static const std::array<const char*, 10> names = { "Fill", "Stroke", "FillStroke", "Text", "Shading", "ShadingPattern", "TilingPattern", "Image", "Form", "Group" };
        const QString indent(level * 2, QChar(' '));
        for (const RasterSceneNode& node : nodes)
        {
            QStringList texts;
            texts << names[size_t(node.type)];
            for (const QRectF& rect : node.rects)
            {
                texts << toString(rect);
            }
            for (const RasterSourceColor& color : node.colors)
            {
                texts << toString(color);
            }
            if (node.type == RasterSceneNode::Type::Stroke || node.type == RasterSceneNode::Type::FillStroke)
            {
                texts << QString("w=%1").arg(node.lineWidth);
            }
            if (node.type == RasterSceneNode::Type::Text)
            {
                texts << QString("TK=%1").arg(int(node.isTextKnockout));
            }
            for (double value : node.imageMask)
            {
                texts << QString("mask=%1").arg(value);
            }
            if (node.type == RasterSceneNode::Type::Group)
            {
                texts << QString("I=%1 K=%2").arg(int(node.isIsolated)).arg(int(node.isKnockout));
                if (node.colorSpace)
                {
                    texts << "CS=" + toString(*node.colorSpace);
                }
            }

            const RasterSceneState& state = node.state;
            if (state.blendMode != RasterBlendMode::Normal)
            {
                texts << QString::fromLatin1(RasterReferenceBlend::getName(state.blendMode));
            }
            if (state.fillAlpha != 1.0)
            {
                texts << QString("ca=%1").arg(state.fillAlpha);
            }
            if (state.strokeAlpha != 1.0)
            {
                texts << QString("CA=%1").arg(state.strokeAlpha);
            }
            if (state.isAlphaShape)
            {
                texts << "AIS";
            }
            if (state.isFillOverprint || state.isStrokeOverprint)
            {
                texts << QString("op=%1 OP=%2 OPM=%3").arg(int(state.isFillOverprint)).arg(int(state.isStrokeOverprint)).arg(state.overprintMode);
            }
            for (const QRectF& clip : state.clips)
            {
                texts << "clip=" + toString(clip);
            }
            result += indent + texts.join(' ') + "\n";

            if (state.softMask)
            {
                const RasterSceneMask& mask = *state.softMask;
                QString text = QString("%1  SMask %2 I=%3 K=%4 CS=%5").arg(indent, QString(mask.type == RasterReferenceMask::Type::Alpha ? "Alpha" : "Luminosity")).arg(int(mask.group.isIsolated)).arg(int(mask.group.isKnockout))
                                                                      .arg(mask.group.colorSpace ? toString(*mask.group.colorSpace) : QString("-"));
                for (double value : mask.backdrop)
                {
                    text += QString(" BC=%1").arg(value);
                }
                if (mask.transfer)
                {
                    text += QString(" TR=%1..%2").arg(mask.transfer->first).arg(mask.transfer->second);
                }
                result += text + "\n";
                addDescription(mask.group.children, level + 2, result);
            }
            addDescription(node.children, level + 1, result);
        }
    }

    static size_t getNodeCount(const NodeList& nodes)
    {
        size_t count = nodes.size();
        for (const RasterSceneNode& node : nodes)
        {
            count += getNodeCount(node.children);
        }
        return count;
    }

    // Conversions of the scenes; all profiles of their CIE-based spaces are based on linear sRGB

    static RasterColorValues toLinearRgb(const RasterColorValues& values, const RasterColorSpace& space)
    {
        switch (space.model)
        {
            case RasterColorSpace::Model::Gray:
                return { values.at(0), values.at(0), values.at(0) };
            case RasterColorSpace::Model::RGB:
                return values;
            case RasterColorSpace::Model::CMYK:
                return { (1.0 - values.at(0)) * (1.0 - values.at(3)), (1.0 - values.at(1)) * (1.0 - values.at(3)), (1.0 - values.at(2)) * (1.0 - values.at(3)) };
        }
        throw std::logic_error("unknown model of a color space");
    }

    static double getLuminosity(const RasterColorValues& values, const RasterColorSpace& space)
    {
        const RasterColorValues rgb = toLinearRgb(values, space);
        return RasterTestProfiles::getSrgbLuminosity(rgb[0], rgb[1], rgb[2]);
    }

    static double encodeSrgb(double value)
    {
        const double clamped = std::clamp(value, 0.0, 1.0);
        return clamped <= 0.0031308 ? 12.92 * clamped : 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
    }

    static RasterColorValues convert(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to)
    {
        if (from == RasterColorSpace::cmyk() && to == RasterColorSpace::rgb())
        {
            // The conversion of DeviceCMYK to RGB depends on the implementation (10.4.2.1). This is the one of the
            // simple color management (PDFCMSGeneric); the formula 1 - min(1, c + k) of 10.4.2.5 is the same for k = 0
            // and for c = m = y = 0.
            return { (1.0 - values.at(0)) * (1.0 - values.at(3)), (1.0 - values.at(1)) * (1.0 - values.at(3)), (1.0 - values.at(2)) * (1.0 - values.at(3)) };
        }
        if (from.isDevice() && to.isDevice())
        {
            return RasterReferenceCompositor::convertDeviceColor(values, from, to);
        }

        if (!from.isDevice())
        {
            const RasterColorValues rgb = toLinearRgb(values, from);
            if (to.isDevice() && to.model == RasterColorSpace::Model::RGB)
            {
                // The output device is an sRGB display
                return { encodeSrgb(rgb[0]), encodeSrgb(rgb[1]), encodeSrgb(rgb[2]) };
            }
            if (!to.isDevice() && to.model == RasterColorSpace::Model::RGB)
            {
                return rgb;
            }
            if (!to.isDevice() && to.model == RasterColorSpace::Model::Gray)
            {
                return { getLuminosity(values, from) };
            }
            if (!to.isDevice() && to.model == RasterColorSpace::Model::CMYK)
            {
                const double white = std::max({ rgb[0], rgb[1], rgb[2] });
                if (white <= 0.0)
                {
                    return { 0.0, 0.0, 0.0, 1.0 };
                }
                return { 1.0 - rgb[0] / white, 1.0 - rgb[1] / white, 1.0 - rgb[2] / white, 1.0 - white };
            }
        }

        // A device color of another kind in a CIE-based group depends on the implementation (11.7.2)
        throw std::logic_error("the conversion between a device and a CIE-based space is not defined");
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  Scene
// ---------------------------------------------------------------------------------------------------------------------

RasterColorValues RasterScene::getInkColor(const QByteArray& name)
{
    static const QMap<QByteArray, RasterColorValues> inks = {
        { "Cyan", { 1.0, 0.0, 0.0, 0.0 } }, { "Magenta", { 0.0, 1.0, 0.0, 0.0 } }, { "Yellow", { 0.0, 0.0, 1.0, 0.0 } }, { "Black", { 0.0, 0.0, 0.0, 1.0 } },
        { "All", { 1.0, 1.0, 1.0, 1.0 } }, { "None", { 0.0, 0.0, 0.0, 0.0 } },
        { "Orange", { 0.0, 0.5, 1.0, 0.0 } }, { "Lime", { 0.6, 0.0, 1.0, 0.0 } }, { "Green", { 1.0, 0.0, 1.0, 0.0 } }, { "Violet", { 0.5, 1.0, 0.0, 0.0 } }, { "Silver", { 0.0, 0.0, 0.0, 0.4 } }
    };

    const auto it = inks.constFind(name);
    if (it == inks.cend())
    {
        throw std::invalid_argument("unknown ink of a scene");
    }
    return it.value();
}

RasterSourceColor RasterScene::deviceN(std::vector<std::pair<QByteArray, double>> colorants)
{
    RasterColorValues alternate(4, 0.0);
    for (const auto& [name, tint] : colorants)
    {
        const RasterColorValues ink = getInkColor(name);
        for (size_t i = 0; i < alternate.size(); ++i)
        {
            alternate[i] = std::min(1.0, alternate[i] + tint * ink[i]);
        }
    }
    return RasterSourceColor::deviceN(std::move(colorants), RasterColorSpace::cmyk(), std::move(alternate));
}

QByteArray RasterScene::createProfile(const RasterColorSpace& space)
{
    switch (space.model)
    {
        case RasterColorSpace::Model::Gray:
            return RasterTestProfiles::createGray(1.0);
        case RasterColorSpace::Model::RGB:
            return RasterTestProfiles::createRgb(1.0);
        case RasterColorSpace::Model::CMYK:
        {
            static const QByteArray profile = RasterTestProfiles::createCmyk();
            return profile;
        }
    }
    throw std::logic_error("unknown model of a color space");
}

std::vector<QByteArray> RasterScene::getInks() const
{
    std::vector<QByteArray> inks;
    RasterSceneHelper::addInks(children, inks);
    return inks;
}

void RasterScene::writePage(RasterTestPage& page) const
{
    page.setGroup("/K " + QByteArray(isPageKnockout ? "true" : "false") + " /CS " + RasterSceneHelper::getSpaceText(page, pageSpace));
    page.add(RasterSceneHelper::getContent(page, children));
}

pdf::PDFDocument RasterScene::createPage() const
{
    RasterTestPage page(QRectF(0, 0, PAGE_SIZE, PAGE_SIZE));
    writePage(page);
    return page.build();
}

std::vector<RasterReferenceElement> RasterScene::getElements(QPointF point) const
{
    return RasterSceneHelper::createElements(children, point);
}

RasterReferenceCompositor RasterScene::createCompositor(const std::vector<QByteArray>& inks) const
{
    RasterReferenceCompositor::Settings settings;
    settings.pageSpace = pageSpace;
    settings.spotInks = inks;
    settings.converter = &RasterSceneHelper::convert;
    settings.luminosity = &RasterSceneHelper::getLuminosity;
    return RasterReferenceCompositor(std::move(settings));
}

std::vector<RasterTestArea> RasterScene::getAreas(const std::vector<QByteArray>& inks) const
{
    RasterSceneHelper::Edges edges;
    edges.add(QRectF(0, 0, PAGE_SIZE, PAGE_SIZE), QPointF());
    RasterSceneHelper::addEdges(children, QPointF(), edges);

    const std::vector<double> x(edges.x.cbegin(), edges.x.cend());
    const std::vector<double> y(edges.y.cbegin(), edges.y.cend());
    for (const std::vector<double>* coordinates : { &x, &y })
    {
        for (size_t i = 1; i < coordinates->size(); ++i)
        {
            if (coordinates->at(i) - coordinates->at(i - 1) < MINIMUM_AREA_SIZE)
            {
                throw std::logic_error("two edges of a scene are too close to each other");
            }
        }
    }

    const RasterReferenceCompositor inkCompositor = createCompositor(inks);
    const RasterReferenceCompositor paperCompositor = createCompositor({ });

    std::vector<RasterTestArea> areas;
    areas.reserve((x.size() - 1) * (y.size() - 1));
    for (size_t row = 1; row < y.size(); ++row)
    {
        for (size_t column = 1; column < x.size(); ++column)
        {
            RasterTestArea area;
            area.rect = QRectF(QPointF(x[column - 1], y[row - 1]), QPointF(x[column], y[row]));
            const std::vector<RasterReferenceElement> elements = getElements(area.rect.center());
            area.pageGroup = inkCompositor.compositePage(elements, isPageKnockout);
            area.paper = paperCompositor.compositeOnWhitePaperRgb(paperCompositor.compositePage(elements, isPageKnockout));
            areas.push_back(std::move(area));
        }
    }
    return areas;
}

QString RasterScene::toString() const
{
    QString result = QString("Page K=%1 CS=%2\n").arg(int(isPageKnockout)).arg(RasterSceneHelper::toString(pageSpace));
    RasterSceneHelper::addDescription(children, 1, result);
    return result;
}

size_t RasterScene::getNodeCount() const
{
    return RasterSceneHelper::getNodeCount(children);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Random scenes
// ---------------------------------------------------------------------------------------------------------------------

RasterSceneOptions RasterSceneOptions::complete(RasterColorSpace pageSpace, int inkCount)
{
    RasterSceneOptions options;
    options.pageSpace = std::move(pageSpace);
    options.inkCount = inkCount;
    options.isOverprint = true;
    return options;
}

RasterSceneOptions RasterSceneOptions::simple()
{
    RasterSceneOptions options;
    options.isAlphaShape = false;
    options.isBlendMode = false;
    options.isSoftMask = false;
    options.isGroup = false;
    options.isPattern = false;
    return options;
}

RasterSceneGenerator::RasterSceneGenerator(quint64 seed, RasterSceneOptions options) :
    m_generator(seed),
    m_options(std::move(options))
{
    const std::array<QByteArray, 4> names = { "Orange", "Lime", "Violet", "Silver" };
    m_inks.assign(names.cbegin(), names.cbegin() + std::clamp(m_options.inkCount, 0, 4));
}

int RasterSceneGenerator::getInteger(int maximum)
{
    // The small deviation from the uniform distribution does not matter here
    return maximum > 0 ? int(m_generator() % quint64(maximum)) : 0;
}

double RasterSceneGenerator::getAlpha()
{
    constexpr std::array<double, 7> alphas = { 0.0, 0.2, 0.25, 0.5, 0.6, 0.75, 0.9 };
    return m_options.isAlpha && isChance(60) ? alphas[size_t(getInteger(int(alphas.size())))] : 1.0;
}

QRectF RasterSceneGenerator::getRect(const QRectF& area)
{
    // All edges are on a grid of 8 units, so two edges are never closer
    constexpr int GRID = 8;
    const int columns = std::max(1, int(area.width()) / GRID);
    const int rows = std::max(1, int(area.height()) / GRID);
    const int left = getInteger(columns);
    const int top = getInteger(rows);
    const int width = 1 + getInteger(columns - left);
    const int height = 1 + getInteger(rows - top);
    return QRectF(area.left() + left * GRID, area.top() + top * GRID, width * GRID, height * GRID);
}

RasterSourceColor RasterSceneGenerator::getColor(const RasterColorSpace& space, bool isSpotAllowed)
{
    // Zero and one are frequent: they are the limits of the blend functions, and the tint 0 matters for OPM 1
    constexpr std::array<double, 8> values = { 0.0, 0.0, 1.0, 1.0, 0.2, 0.4, 0.6, 0.8 };
    auto getValue = [this, &values]() { return values[size_t(getInteger(int(values.size())))]; };

    if (isSpotAllowed && !m_inks.empty() && isChance(35))
    {
        std::vector<std::pair<QByteArray, double>> colorants;
        for (const QByteArray& ink : m_inks)
        {
            if (isChance(50))
            {
                colorants.emplace_back(ink, getValue());
            }
        }
        if (space.model == RasterColorSpace::Model::CMYK && isChance(40))
        {
            colorants.emplace_back(RasterSceneHelper::getProcessNames()[size_t(getInteger(4))], getValue());
        }
        if (colorants.empty())
        {
            colorants.emplace_back(m_inks.front(), getValue());
        }
        return RasterScene::deviceN(std::move(colorants));
    }

    // A gray has a defined conversion to every device space
    if (space.isDevice() && space.model != RasterColorSpace::Model::Gray && isChance(15))
    {
        return RasterSourceColor::gray(getValue());
    }

    RasterColorValues components;
    for (int i = 0; i < space.getComponentCount(); ++i)
    {
        components.push_back(getValue());
    }
    return RasterSourceColor::process(space, std::move(components));
}

std::shared_ptr<const RasterSceneMask> RasterSceneGenerator::getMask(const QRectF& area, int depth)
{
    auto mask = std::make_shared<RasterSceneMask>();
    mask->type = isChance(60) ? RasterReferenceMask::Type::Luminosity : RasterReferenceMask::Type::Alpha;
    const RasterColorSpace space = isChance(50) ? RasterColorSpace::gray() : RasterColorSpace::rgb();
    std::vector<RasterSceneNode> children;
    const int count = 1 + getInteger(2);
    for (int i = 0; i < count; ++i)
    {
        children.push_back(getNode(area, space, depth, true));
    }
    mask->group = RasterSceneNode::group(isChance(70), isChance(25), std::move(children), RasterSceneState(), space);
    if (mask->type == RasterReferenceMask::Type::Luminosity && isChance(50))
    {
        for (int i = 0; i < space.getComponentCount(); ++i)
        {
            mask->backdrop.push_back(0.2 * getInteger(6));
        }
    }
    if (isChance(25))
    {
        // Also out of the range 0 - 1
        mask->transfer = std::make_pair(0.5 * getInteger(4) - 0.5, 0.5 * getInteger(5));
    }
    return mask;
}

RasterSceneState RasterSceneGenerator::getState(const QRectF& area, int depth, bool isMaskAllowed)
{
    RasterSceneState state;
    if (m_options.isBlendMode && isChance(45))
    {
        const std::vector<RasterBlendMode>& modes = RasterReferenceBlend::getAllModes();
        state.blendMode = modes[size_t(getInteger(int(modes.size())))];
    }
    state.fillAlpha = getAlpha();
    state.strokeAlpha = isChance(50) ? state.fillAlpha : getAlpha();
    state.isAlphaShape = m_options.isAlphaShape && isChance(25);
    if (m_options.isSoftMask && isMaskAllowed && isChance(20))
    {
        state.softMask = getMask(area, depth + 1);
    }
    if (m_options.isOverprint && isChance(40))
    {
        state.isFillOverprint = isChance(75);
        state.isStrokeOverprint = isChance(75);
        state.overprintMode = getInteger(2);
    }
    if (m_options.isClip)
    {
        while (state.clips.size() < 3 && isChance(20))
        {
            state.clips.push_back(getRect(area));
        }
    }
    return state;
}

RasterSceneNode RasterSceneGenerator::getNode(const QRectF& area, const RasterColorSpace& space, int depth, bool isMaskContent)
{
    using Type = RasterSceneNode::Type;

    const bool isDeep = depth >= m_options.maximumDepth;
    std::vector<Type> types = { Type::Fill, Type::Fill, Type::Fill };
    if (m_options.isStroke)
    {
        types.push_back(Type::Stroke);
        types.push_back(Type::FillStroke);
    }
    if (m_options.isText)
    {
        types.push_back(Type::Text);
    }
    if (m_options.isImage && !isMaskContent)
    {
        types.push_back(Type::Image);
    }
    if (m_options.isPattern && !isMaskContent)
    {
        types.push_back(Type::Shading);
        types.push_back(Type::ShadingPattern);
        if (!isDeep && area.width() >= RasterScene::PAGE_SIZE)
        {
            types.push_back(Type::TilingPattern);
        }
    }
    if (!isDeep)
    {
        types.push_back(Type::Form);
        if (m_options.isGroup)
        {
            types.insert(types.end(), 5, Type::Group);
        }
    }

    const bool isSpotAllowed = !isMaskContent;
    RasterSceneNode node;
    node.type = types[size_t(getInteger(int(types.size())))];
    node.state = getState(area, depth, !isMaskContent);
    if (!m_options.isGroup && node.type != Type::Fill)
    {
        // The simple pages: only a fill has an alpha
        node.state.fillAlpha = 1.0;
        node.state.strokeAlpha = 1.0;
    }

    switch (node.type)
    {
        case Type::Fill:
        case Type::Shading:
            node.rects = { getRect(area) };
            node.colors = { getColor(space, isSpotAllowed) };
            break;

        case Type::Stroke:
        case Type::FillStroke:
            node.rects = { getRect(area) };
            node.lineWidth = 16.0;
            node.colors = { getColor(space, isSpotAllowed), getColor(space, isSpotAllowed) };
            if (node.type == Type::Stroke)
            {
                node.colors.pop_back();
            }
            break;

        case Type::Text:
        {
            const int count = 1 + getInteger(3);
            const bool isOneColor = isChance(40);
            for (int i = 0; i < count; ++i)
            {
                node.rects.push_back(getRect(area));
                if (i == 0 || !isOneColor)
                {
                    node.colors.push_back(getColor(space, isSpotAllowed));
                }
            }
            node.isTextKnockout = isChance(70);
            break;
        }

        case Type::ShadingPattern:
            node.rects = { getRect(area), getRect(area) };
            node.colors = { getColor(space, isSpotAllowed) };
            if (isChance(50))
            {
                // The background has the color space of the shading
                RasterSourceColor background = node.colors.front();
                if (background.kind == RasterSourceColor::Kind::Colorants)
                {
                    std::vector<std::pair<QByteArray, double>> colorants = background.colorants;
                    for (auto& colorant : colorants)
                    {
                        colorant.second = 0.2 * getInteger(6);
                    }
                    background = RasterScene::deviceN(std::move(colorants));
                }
                else
                {
                    for (double& value : background.values)
                    {
                        value = 0.2 * getInteger(6);
                    }
                }
                node.colors.push_back(std::move(background));
            }
            break;

        case Type::TilingPattern:
        {
            const QRectF cell(0.0, 0.0, 40.0, 40.0);
            node.rects = { getRect(area), cell };
            const int count = 1 + getInteger(3);
            for (int i = 0; i < count; ++i)
            {
                node.children.push_back(getNode(cell, space, depth + 1, isMaskContent));
            }
            break;
        }

        case Type::Image:
        {
            // Two columns of the same color space, each at least one unit of the grid wide
            QRectF rect = getRect(area);
            const int columns = rect.width() >= 16.0 && int(rect.width()) % 16 == 0 ? 2 : 1;
            for (int i = 0; i < columns; ++i)
            {
                RasterColorValues values;
                for (int j = 0; j < space.getComponentCount(); ++j)
                {
                    values.push_back(0.2 * getInteger(6));
                }
                node.colors.push_back(RasterSourceColor::process(space, std::move(values)));
                if (m_options.isSoftMask)
                {
                    node.imageMask.push_back(0.2 * getInteger(6));
                }
            }
            if (isChance(50))
            {
                node.imageMask.clear();
            }
            node.rects = { rect };
            break;
        }

        case Type::Form:
        case Type::Group:
        {
            RasterColorSpace childSpace = space;
            if (node.type == Type::Group)
            {
                node.isIsolated = isChance(50);
                node.isKnockout = isChance(40);
                if (node.isIsolated && m_options.isGroupColorSpace && isChance(40))
                {
                    childSpace = isChance(50) ? RasterColorSpace::gray() : RasterColorSpace::rgb();
                    node.colorSpace = childSpace;
                }
            }
            const int count = 1 + getInteger(m_options.maximumChildren);
            for (int i = 0; i < count; ++i)
            {
                node.children.push_back(getNode(area, childSpace, depth + 1, isMaskContent));
            }
            break;
        }
    }
    return node;
}

RasterScene RasterSceneGenerator::create()
{
    RasterScene scene;
    scene.pageSpace = m_options.pageSpace;
    scene.isPageKnockout = m_options.isGroup && isChance(10);
    const int count = 2 + getInteger(m_options.maximumChildren);
    for (int i = 0; i < count; ++i)
    {
        scene.children.push_back(getNode(QRectF(0.0, 0.0, RasterScene::PAGE_SIZE, RasterScene::PAGE_SIZE), scene.pageSpace, 0, false));
    }
    return scene;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Reduction
// ---------------------------------------------------------------------------------------------------------------------

/// The changes that make a scene smaller: static members only
class RasterSceneReducerHelper
{
public:
    RasterSceneReducerHelper() = delete;

    using NodeList = std::vector<RasterSceneNode>;

    /// A place of a node: its list and its index
    using Place = std::pair<NodeList*, size_t>;

    static void collect(NodeList& nodes, std::vector<Place>& places)
    {
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            places.emplace_back(&nodes, i);
            collect(nodes[i].children, places);
        }
    }

    /// Number of the kinds of the changes
    static constexpr int CHANGE_COUNT = 21;

    /// Makes one change of the node. Every change makes the scene simpler, so the reduction ends.
    /// \returns false, if there is nothing to change
    static bool change(const Place& place, int kind)
    {
        NodeList& nodes = *place.first;
        RasterSceneNode& node = nodes[place.second];
        RasterSceneState& state = node.state;

        switch (kind)
        {
            case 0:
                nodes.erase(nodes.begin() + std::ptrdiff_t(place.second));
                return true;

            case 1:
            {
                if (node.children.empty())
                {
                    return false;
                }
                const NodeList children = node.children;
                nodes.erase(nodes.begin() + std::ptrdiff_t(place.second));
                nodes.insert(nodes.begin() + std::ptrdiff_t(place.second), children.cbegin(), children.cend());
                return true;
            }

            case 2:
                return reset(state.softMask, std::shared_ptr<const RasterSceneMask>());
            case 3:
                return reset(state.blendMode, RasterBlendMode::Normal);
            case 4:
                return reset(state.fillAlpha, 1.0);
            case 5:
                return reset(state.strokeAlpha, 1.0);
            case 6:
                return reset(state.isAlphaShape, false);
            case 7:
                return reset(state.isFillOverprint, false);
            case 8:
                return reset(state.isStrokeOverprint, false);
            case 9:
                return reset(state.overprintMode, 0);

            case 10:
                if (state.clips.empty())
                {
                    return false;
                }
                state.clips.pop_back();
                return true;

            case 11:
                if (node.type != RasterSceneNode::Type::Text || node.rects.size() < 2)
                {
                    return false;
                }
                node.rects.erase(node.rects.begin());
                if (node.colors.size() > 1)
                {
                    node.colors.erase(node.colors.begin());
                }
                return true;

            case 12:
                if (node.type != RasterSceneNode::Type::Text || node.rects.size() < 2)
                {
                    return false;
                }
                node.rects.pop_back();
                if (node.colors.size() > node.rects.size())
                {
                    node.colors.pop_back();
                }
                return true;

            case 13:
                if (node.imageMask.empty())
                {
                    return false;
                }
                node.imageMask.clear();
                return true;

            case 14:
                if (node.type != RasterSceneNode::Type::FillStroke)
                {
                    return false;
                }
                node.type = RasterSceneNode::Type::Fill;
                node.colors.pop_back();
                return true;

            case 15:
                return reset(node.isIsolated, false);
            case 16:
                return reset(node.isKnockout, false);
            case 17:
                if (!node.colorSpace)
                {
                    return false;
                }
                node.colorSpace.reset();
                return true;

            case 18:
                return changeMask(state, [](RasterSceneMask& mask) { return mask.group.children.size() > 1 && (mask.group.children.pop_back(), true); });
            case 19:
                return changeMask(state, [](RasterSceneMask& mask) { return mask.group.children.size() > 1 && (mask.group.children.erase(mask.group.children.begin()), true); });
            case 20:
                return changeMask(state, [](RasterSceneMask& mask)
                {
                    const bool isChanged = !mask.backdrop.empty() || mask.transfer.has_value();
                    mask.backdrop.clear();
                    mask.transfer.reset();
                    return isChanged;
                });

            default:
                return false;
        }
    }

private:
    template<typename T>
    static bool reset(T& value, T simple)
    {
        if (value == simple)
        {
            return false;
        }
        value = std::move(simple);
        return true;
    }

    static bool changeMask(RasterSceneState& state, const std::function<bool(RasterSceneMask&)>& function)
    {
        if (!state.softMask)
        {
            return false;
        }
        auto mask = std::make_shared<RasterSceneMask>(*state.softMask);
        if (!function(*mask))
        {
            return false;
        }
        state.softMask = std::move(mask);
        return true;
    }
};

RasterScene RasterSceneReducer::reduce(RasterScene scene, const IsFailing& isFailing, int maximumChecks)
{
    int checks = 0;
    bool isChanged = true;
    while (isChanged && checks < maximumChecks)
    {
        isChanged = false;
        for (int kind = 0; kind < RasterSceneReducerHelper::CHANGE_COUNT; ++kind)
        {
            for (size_t index = 0; checks < maximumChecks;)
            {
                RasterScene candidate = scene;
                std::vector<RasterSceneReducerHelper::Place> places;
                RasterSceneReducerHelper::collect(candidate.children, places);
                if (index >= places.size())
                {
                    break;
                }

                if (RasterSceneReducerHelper::change(places[index], kind))
                {
                    ++checks;
                    if (isFailing(candidate))
                    {
                        // The same index is tried again: it is another node now, or the change can be repeated
                        scene = std::move(candidate);
                        isChanged = true;
                        continue;
                    }
                }
                ++index;
            }
        }

        if (scene.isPageKnockout && checks < maximumChecks)
        {
            RasterScene candidate = scene;
            candidate.isPageKnockout = false;
            ++checks;
            if (isFailing(candidate))
            {
                scene = std::move(candidate);
                isChanged = true;
            }
        }
    }
    return scene;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Runs
// ---------------------------------------------------------------------------------------------------------------------

int RasterRandomPages::getCount(int defaultCount)
{
    bool isValid = false;
    const int count = qEnvironmentVariableIntValue("PDF4QT_RASTER_RANDOM_COUNT", &isValid);
    return isValid && count > 0 ? count : defaultCount;
}

quint64 RasterRandomPages::getFirstSeed(quint64 defaultSeed)
{
    const QString text = qEnvironmentVariable("PDF4QT_RASTER_RANDOM_SEED");
    if (text == QLatin1String("time"))
    {
        return quint64(QDateTime::currentMSecsSinceEpoch());
    }
    bool isValid = false;
    const quint64 seed = text.toULongLong(&isValid);
    return isValid ? seed : defaultSeed;
}

QString RasterRandomPages::run(quint64 firstSeed, int count, const RasterSceneOptions& options, const Check& check)
{
    for (int i = 0; i < count; ++i)
    {
        const quint64 seed = firstSeed + quint64(i);
        const RasterScene scene = RasterSceneGenerator(seed, options).create();
        if (check(scene).isEmpty())
        {
            continue;
        }

        const RasterScene reduced = RasterSceneReducer::reduce(scene, [&check](const RasterScene& candidate) { return !check(candidate).isEmpty(); });
        RasterTestPage page;
        reduced.writePage(page);
        return QString("Seed %1, reduced from %2 to %3 objects.\n%4\n%5\nContent of the page:\n%6")
            .arg(seed).arg(scene.getNodeCount()).arg(reduced.getNodeCount()).arg(check(reduced), reduced.toString(), QString::fromLatin1(page.getContent()));
    }
    return QString();
}

}   // namespace pdftest
