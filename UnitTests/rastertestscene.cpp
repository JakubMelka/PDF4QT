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

#include "pdfcatalog.h"

#include <QDateTime>
#include <QMap>

#include <lcms2.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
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

RasterSceneNode RasterSceneNode::stencil(QRectF rect, std::vector<double> columns, RasterSourceColor color, RasterSceneState state)
{
    RasterSceneNode node = fill(rect, std::move(color), std::move(state));
    node.type = Type::Stencil;
    node.imageMask = std::move(columns);
    return node;
}

RasterSceneNode RasterSceneNode::with(const QTransform& nodeMatrix, std::optional<QRectF> nodeBox) const
{
    RasterSceneNode node = *this;
    node.matrix = nodeMatrix;
    node.box = nodeBox;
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

    /// The column of an image with \p count columns
    static size_t getColumn(const QRectF& rect, const QPointF& point, size_t count)
    {
        const double position = (point.x() - rect.left()) / rect.width() * double(count);
        return size_t(std::clamp(std::floor(position), 0.0, double(count - 1)));
    }

    /// The object that a pattern paints: is the point in it?
    static bool isInPaintedObject(const RasterSceneNode& node, const QPointF& point)
    {
        const RasterSceneNode object = getPaintedObject(node);
        return object.type == RasterSceneNode::Type::Stroke ? isInStroke(object, point) : contains(object.rects, point);
    }

    /// The object that a pattern paints, as a node of the type Fill or Stroke
    static RasterSceneNode getPaintedObject(const RasterSceneNode& node)
    {
        RasterSceneNode object;
        object.type = node.paint == RasterSceneNode::Paint::Stroke ? RasterSceneNode::Type::Stroke : RasterSceneNode::Type::Fill;
        object.rects = { node.rects.at(0) };
        object.lineWidth = node.lineWidth;
        return object;
    }

    /// The point in the coordinates of a form or of a group; none, if it is out of its /BBox
    static std::optional<QPointF> enterForm(const RasterSceneNode& node, const QPointF& point)
    {
        const QPointF local = node.matrix.inverted().map(point);
        return node.box && !node.box->contains(local) ? std::nullopt : std::optional<QPointF>(local);
    }

    static std::vector<RasterReferenceElement> createFormElements(const RasterSceneNode& node, const QPointF& point)
    {
        const std::optional<QPointF> local = enterForm(node, point);
        return local ? createElements(node.children, *local) : std::vector<RasterReferenceElement>();
    }

    /// The steps of a tiling pattern; their sign does not matter for the cells of the whole plane
    static QSizeF getStep(const RasterSceneNode& node)
    {
        const QRectF& cell = node.rects.at(1);
        const QSizeF step(node.step.width() != 0.0 ? std::abs(node.step.width()) : cell.width(), node.step.height() != 0.0 ? std::abs(node.step.height()) : cell.height());
        if (step.width() < cell.width() || step.height() < cell.height())
        {
            throw std::invalid_argument("the cells of a pattern of a scene must not overlap");
        }
        return step;
    }

    /// The point in the key cell; none, if it is in a gap between the cells
    static std::optional<QPointF> enterCell(const RasterSceneNode& node, const QPointF& point)
    {
        const QRectF& cell = node.rects.at(1);
        const QSizeF step = getStep(node);
        const QPointF local = node.matrix.inverted().map(point);
        const QPointF key(local.x() - std::floor((local.x() - cell.left()) / step.width()) * step.width(),
                          local.y() - std::floor((local.y() - cell.top()) / step.height()) * step.height());
        return cell.contains(key) ? std::optional<QPointF>(key) : std::nullopt;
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
        result->group = RasterReferenceElement::group(RasterReferenceState(), mask.group.isIsolated, mask.group.isKnockout, createFormElements(mask.group, point), mask.group.colorSpace);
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
                    RasterReferenceState glyphState = state;
                    glyphState.clip = node.isTextKnockout ? 1.0 : state.clip;
                    std::vector<RasterReferenceElement> glyphs;
                    for (size_t i = 0; i < node.rects.size(); ++i)
                    {
                        glyphs.push_back(RasterReferenceElement::fill(glyphState, node.rects[i].contains(point) ? 1.0 : 0.0, node.colors.size() == 1 ? node.colors[0] : node.colors.at(i)));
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
                    const double objectShape = isInPaintedObject(node, point) ? 1.0 : 0.0;
                    const double shadingShape = node.rects.at(1).contains(node.matrix.inverted().map(point)) ? 1.0 : 0.0;
                    addPainted(node, state, elements, [&](const RasterReferenceState& objectState)
                    {
                        return RasterReferenceElement::shadingPattern(objectState, objectShape, shadingShape, node.colors.at(0), background, node.paint == RasterSceneNode::Paint::Stroke);
                    });
                    break;
                }

                case RasterSceneNode::Type::TilingPattern:
                {
                    // The same place of the key cell; the cells do not overlap
                    const std::optional<QPointF> local = enterCell(node, point);
                    const std::vector<RasterReferenceElement> cell = local ? createElements(node.children, *local) : std::vector<RasterReferenceElement>();
                    const double objectShape = isInPaintedObject(node, point) ? 1.0 : 0.0;
                    addPainted(node, state, elements, [&](const RasterReferenceState& objectState)
                    {
                        return RasterReferenceElement::tilingPattern(objectState, objectShape, cell, node.paint == RasterSceneNode::Paint::Stroke);
                    });
                    break;
                }

                case RasterSceneNode::Type::Image:
                {
                    const size_t column = getColumn(node.rects.at(0), point, node.colors.size());
                    elements.push_back(RasterReferenceElement::image(state, shape, node.colors[column], node.imageMask.empty() ? std::nullopt : std::optional<double>(node.imageMask.at(column))));
                    break;
                }

                case RasterSceneNode::Type::Stencil:
                    // It is painted by the current color, only its shape comes from the samples (8.9.6.2)
                    elements.push_back(RasterReferenceElement::fill(state, shape * node.imageMask.at(getColumn(node.rects.at(0), point, node.imageMask.size())), node.colors.at(0)));
                    break;

                case RasterSceneNode::Type::Form:
                {
                    // A form leaves no trace but its clip and /BBox: every object sets its whole state itself
                    for (RasterReferenceElement& element : createFormElements(node, point))
                    {
                        element.clip *= state.clip;
                        elements.push_back(std::move(element));
                    }
                    break;
                }

                case RasterSceneNode::Type::Group:
                    elements.push_back(RasterReferenceElement::group(state, node.isIsolated, node.isKnockout, createFormElements(node, point), node.colorSpace));
                    break;
            }
        }
        return elements;
    }

    /// Adds the element of an object painted by a pattern: a glyph is one element of a text object with text knockout,
    /// which gets the clip
    static void addPainted(const RasterSceneNode& node, const RasterReferenceState& state, std::vector<RasterReferenceElement>& elements,
                           const std::function<RasterReferenceElement(const RasterReferenceState&)>& createElement)
    {
        if (node.paint == RasterSceneNode::Paint::Text && node.isTextKnockout)
        {
            RasterReferenceState glyphState = state;
            glyphState.clip = 1.0;
            elements.push_back(RasterReferenceElement::textKnockout({ createElement(glyphState) }, state.clip));
        }
        else
        {
            elements.push_back(createElement(state));
        }
    }

    // Edges

    struct Edges
    {
        std::set<double> x;
        std::set<double> y;

        /// \param matrix The matrix from the coordinates of the rectangle to the page
        void add(const QRectF& sourceRect, const QTransform& matrix)
        {
            // A sum of offsets may differ in the last bits: the edges are rounded far below any distance of two edges
            const QRectF rect = matrix.mapRect(sourceRect);
            for (double value : { rect.left(), rect.right() })
            {
                x.insert(std::clamp(std::round(value * 1024.0) / 1024.0, 0.0, RasterScene::PAGE_SIZE));
            }
            for (double value : { rect.top(), rect.bottom() })
            {
                y.insert(std::clamp(std::round(value * 1024.0) / 1024.0, 0.0, RasterScene::PAGE_SIZE));
            }
        }
    };

    /// The edges of the /BBox and of the children of a form or of a group
    static void addFormEdges(const RasterSceneNode& node, const QTransform& matrix, Edges& edges)
    {
        const QTransform formMatrix = node.matrix * matrix;
        if (node.box)
        {
            edges.add(*node.box, formMatrix);
        }
        addEdges(node.children, formMatrix, edges);
    }

    static void addObjectEdges(const RasterSceneNode& node, const QTransform& matrix, Edges& edges)
    {
        for (const QRectF& rect : node.rects)
        {
            if (node.type == RasterSceneNode::Type::Stroke || node.type == RasterSceneNode::Type::FillStroke)
            {
                const double half = 0.5 * node.lineWidth;
                edges.add(rect.adjusted(-half, -half, half, half), matrix);
                edges.add(rect.adjusted(half, half, -half, -half), matrix);
            }
            if (node.type != RasterSceneNode::Type::Stroke)
            {
                edges.add(rect, matrix);
            }
        }
    }

    static void addColumnEdges(const RasterSceneNode& node, size_t count, const QTransform& matrix, Edges& edges)
    {
        const QRectF& rect = node.rects.at(0);
        const double width = rect.width() / double(count);
        for (size_t i = 0; i < count; ++i)
        {
            edges.add(QRectF(rect.left() + double(i) * width, rect.top(), width, rect.height()), matrix);
        }
    }

    static void addEdges(const NodeList& nodes, const QTransform& matrix, Edges& edges)
    {
        for (const RasterSceneNode& node : nodes)
        {
            for (const QRectF& rect : node.state.clips)
            {
                edges.add(rect, matrix);
            }
            if (node.state.softMask)
            {
                addFormEdges(node.state.softMask->group, matrix, edges);
            }

            switch (node.type)
            {
                case RasterSceneNode::Type::TilingPattern:
                {
                    // The cells under the painted object
                    const RasterSceneNode object = getPaintedObject(node);
                    addObjectEdges(object, matrix, edges);
                    const double half = object.type == RasterSceneNode::Type::Stroke ? 0.5 * node.lineWidth : 0.0;
                    const QRectF rect = node.matrix.inverted().mapRect(object.rects.front().adjusted(-half, -half, half, half));
                    const QRectF& cell = node.rects.at(1);
                    const QSizeF step = getStep(node);
                    const QTransform patternMatrix = node.matrix * matrix;
                    const int lastColumn = int(std::ceil((rect.right() - cell.left()) / step.width()));
                    const int lastRow = int(std::ceil((rect.bottom() - cell.top()) / step.height()));
                    for (int row = int(std::floor((rect.top() - cell.top()) / step.height())); row < lastRow; ++row)
                    {
                        for (int column = int(std::floor((rect.left() - cell.left()) / step.width())); column < lastColumn; ++column)
                        {
                            const QTransform cellMatrix = QTransform::fromTranslate(column * step.width(), row * step.height()) * patternMatrix;
                            edges.add(cell, cellMatrix);
                            addEdges(node.children, cellMatrix, edges);
                        }
                    }
                    break;
                }

                case RasterSceneNode::Type::ShadingPattern:
                    addObjectEdges(getPaintedObject(node), matrix, edges);
                    edges.add(node.rects.at(1), node.matrix * matrix);
                    break;

                case RasterSceneNode::Type::Form:
                case RasterSceneNode::Type::Group:
                    addFormEdges(node, matrix, edges);
                    break;

                case RasterSceneNode::Type::Image:
                    addColumnEdges(node, node.colors.size(), matrix, edges);
                    break;

                case RasterSceneNode::Type::Stencil:
                    addColumnEdges(node, node.imageMask.size(), matrix, edges);
                    break;

                default:
                    addObjectEdges(node, matrix, edges);
                    break;
            }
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

    /// Writes the content of nodes
    struct Writer
    {
        bool isInitialStateOmitted = false;     ///< RasterScene::isInitialStateOmitted
        bool isInitialTransparency = true;      ///< The content begins with the initial blend mode, alpha constants and soft mask
        bool isInitialState = true;             ///< And with the initial values of all other parameters

        /// For the content of a transparency group, which is painted under an unknown state
        Writer createGroupWriter() const { return Writer{ isInitialStateOmitted, true, false }; }

        /// For a cell of a pattern: the state is that of the beginning of this content stream
        Writer createPatternWriter() const { return Writer{ isInitialStateOmitted, true, isInitialState }; }

        /// For a form
        Writer createFormWriter() const { return Writer{ isInitialStateOmitted, false, false }; }
    };

    static QByteArray getStateOperators(RasterTestPage& page, const RasterSceneState& state, bool isTextKnockout, const Writer& writer)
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
            const QByteArray form = addGroupObject(page, group, writer);
            mask = page.createSoftMask(state.softMask->type == RasterReferenceMask::Type::Alpha ? "Alpha" : "Luminosity", form, entries);
        }

        auto toBool = [](bool value) { return QByteArray(value ? "true" : "false"); };
        const RasterSceneState initial;
        const bool isTransparencyOmitted = writer.isInitialStateOmitted && writer.isInitialTransparency;
        const bool isRestOmitted = writer.isInitialStateOmitted && writer.isInitialState;
        QByteArray entries;
        const auto add = [&entries](const QByteArray& entry, bool isOmitted)
        {
            if (!isOmitted)
            {
                entries += entry + " ";
            }
        };
        const bool isOverprint = state.isFillOverprint || state.isStrokeOverprint;
        add("/BM /" + RasterReferenceBlend::getName(state.blendMode), isTransparencyOmitted && state.blendMode == initial.blendMode);
        add("/ca " + RasterTestPage::number(state.fillAlpha), isTransparencyOmitted && state.fillAlpha == initial.fillAlpha);
        add("/CA " + RasterTestPage::number(state.strokeAlpha), isTransparencyOmitted && state.strokeAlpha == initial.strokeAlpha);
        add("/AIS " + toBool(state.isAlphaShape), isRestOmitted && !state.isAlphaShape);
        add("/SMask " + mask, isTransparencyOmitted && !state.softMask);
        // OP alone sets op too (Table 57), so they are written together
        add("/op " + toBool(state.isFillOverprint) + " /OP " + toBool(state.isStrokeOverprint), isRestOmitted && !isOverprint);
        add("/OPM " + QByteArray::number(state.overprintMode), isRestOmitted && state.overprintMode == initial.overprintMode);
        add("/TK " + toBool(isTextKnockout), isRestOmitted && isTextKnockout);
        return entries.isEmpty() ? content : content + page.addState(entries) + " gs ";
    }

    static QByteArray getMatrixText(const QTransform& matrix)
    {
        return "/Matrix [" + RasterTestPage::numbers({ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }) + "]";
    }

    /// /BBox is required, so a form without a box gets one that is larger than anything (also with a matrix)
    static QRectF getFormBox(const RasterSceneNode& node) { return node.box.value_or(QRectF(-1000.0, -1000.0, 3000.0, 3000.0)); }

    static QByteArray addGroupObject(RasterTestPage& page, const RasterSceneNode& node, const Writer& writer)
    {
        return page.addGroup(getContent(page, node.children, writer.createGroupWriter()), node.isIsolated, node.isKnockout, node.colorSpace ? getSpaceText(page, *node.colorSpace) : QByteArray(),
                             getMatrixText(node.matrix), getFormBox(node));
    }

    /// Paints the object of a node with a pattern
    static QByteArray getPaintedContent(RasterTestPage& page, const RasterSceneNode& node, const QByteArray& pattern)
    {
        const QRectF& rect = node.rects.at(0);
        switch (node.paint)
        {
            case RasterSceneNode::Paint::Fill:
                return "/Pattern cs " + pattern + " scn " + RasterTestPage::rect(rect) + "f ";
            case RasterSceneNode::Paint::Stroke:
                return "/Pattern CS " + pattern + " SCN " + RasterTestPage::number(node.lineWidth) + " w " + RasterTestPage::rect(rect) + "S ";
            case RasterSceneNode::Paint::Text:
                return "/Pattern cs " + pattern + " scn BT " + page.addOutlineFont() + " 1 Tf " + RasterTestPage::numbers({ rect.width(), 0.0, 0.0, rect.height(), rect.left(), rect.top() }) + " Tm (A) Tj ET ";
        }
        throw std::logic_error("unknown object painted by a pattern");
    }

    static QByteArray getContent(RasterTestPage& page, const NodeList& nodes, const Writer& writer)
    {
        QByteArray content;
        for (const RasterSceneNode& node : nodes)
        {
            content += "q " + getStateOperators(page, node.state, node.isTextKnockout, writer);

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
                    if (node.colors.size() > 1)
                    {
                        content += page.addShading(getShadingEntries(page, node.colors[0]) + getBoxAndBackground(node, node.rects.at(0))) + " sh ";
                    }
                    else
                    {
                        content += path + "W n " + page.addShading(getShadingEntries(page, node.colors.at(0))) + " sh ";
                    }
                    break;

                case RasterSceneNode::Type::ShadingPattern:
                    content += getPaintedContent(page, node, page.addShadingPattern(getShadingEntries(page, node.colors.at(0)) + getBoxAndBackground(node, node.rects.at(1)), getMatrixText(node.matrix)));
                    break;

                case RasterSceneNode::Type::TilingPattern:
                {
                    const QRectF& cell = node.rects.at(1);
                    const double xStep = node.step.width() != 0.0 ? node.step.width() : cell.width();
                    const double yStep = node.step.height() != 0.0 ? node.step.height() : cell.height();
                    content += getPaintedContent(page, node, page.addTilingPattern(getContent(page, node.children, writer.createPatternWriter()), cell, xStep, yStep, node.matrix));
                    break;
                }

                case RasterSceneNode::Type::Image:
                    content += RasterTestPage::concat(QTransform(node.rects.at(0).width(), 0.0, 0.0, node.rects.at(0).height(), node.rects.at(0).left(), node.rects.at(0).top())) +
                               page.addImage(createImage(page, node)) + " Do ";
                    break;

                case RasterSceneNode::Type::Stencil:
                    content += getColorOperator(page, node.colors.at(0), false) +
                               RasterTestPage::concat(QTransform(node.rects.at(0).width(), 0.0, 0.0, node.rects.at(0).height(), node.rects.at(0).left(), node.rects.at(0).top())) +
                               page.addImage(createStencil(node)) + " Do ";
                    break;

                case RasterSceneNode::Type::Form:
                    content += page.addForm(getContent(page, node.children, writer.createFormWriter()), getMatrixText(node.matrix), getFormBox(node)) + " Do ";
                    break;

                case RasterSceneNode::Type::Group:
                    content += addGroupObject(page, node, writer) + " Do ";
                    break;
            }
            content += "Q\n";
        }
        return content;
    }

    /// /BBox of a shading, and /Background, if the node has the second color
    static QByteArray getBoxAndBackground(const RasterSceneNode& node, const QRectF& box)
    {
        const QByteArray entries = " /BBox [" + RasterTestPage::numbers({ box.left(), box.top(), box.right(), box.bottom() }) + "]";
        return node.colors.size() > 1 ? entries + " /Background [" + RasterTestPage::numbers(getColorValues(node.colors[1])) + "]" : entries;
    }

    /// The image has one sample for each unit of the page, so that smoothing touches only the edges of the columns
    static RasterTestImageData createImage(RasterTestPage& page, const RasterSceneNode& node)
    {
        RasterTestImageData image;
        image.width = std::max(int(node.colors.size()), int(std::lround(node.rects.at(0).width())));
        image.height = std::max(1, int(std::lround(node.rects.at(0).height())));
        image.bitsPerComponent = 16;
        image.colorSpace = getColorSpaceText(page, node.colors.at(0));

        for (int y = 0; y < image.height; ++y)
        {
            for (int x = 0; x < image.width; ++x)
            {
                const size_t column = size_t(x) * node.colors.size() / size_t(image.width);
                for (double value : getColorValues(node.colors[column]))
                {
                    image.samples.push_back(static_cast<unsigned int>(std::lround(value * 65535.0)));
                }
            }
        }
        if (!node.imageMask.empty())
        {
            const int width = node.isCoarseMask ? int(node.imageMask.size()) : image.width;
            RasterTestImageData mask = createColumns(node.imageMask, width, node.isCoarseMask ? 1 : image.height, 16);
            mask.colorSpace = "/DeviceGray";
            image.entries = "/SMask " + page.addImageObject(mask);
        }
        return image;
    }

    /// An image with one component whose columns have the values 0 - 1
    static RasterTestImageData createColumns(const std::vector<double>& columns, int width, int height, int bits)
    {
        RasterTestImageData image;
        image.width = width;
        image.height = height;
        image.bitsPerComponent = bits;
        image.samples.reserve(size_t(width) * size_t(height));
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                image.samples.push_back(static_cast<unsigned int>(std::lround(columns[size_t(x) * columns.size() / size_t(width)] * double((1u << bits) - 1u))));
            }
        }
        return image;
    }

    /// The sample 0 is painted (8.9.6.2)
    static RasterTestImageData createStencil(const RasterSceneNode& node)
    {
        std::vector<double> columns = node.imageMask;
        std::transform(columns.cbegin(), columns.cend(), columns.begin(), [](double value) { return 1.0 - value; });
        const QRectF& rect = node.rects.at(0);
        RasterTestImageData image = createColumns(columns, std::max(int(columns.size()), int(std::lround(rect.width()))), std::max(1, int(std::lround(rect.height()))), 1);
        image.entries = "/ImageMask true";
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

    static void addFormDescription(const RasterSceneNode& node, QStringList& texts)
    {
        if (!node.matrix.isIdentity())
        {
            texts << "matrix=" + QString::fromLatin1(RasterTestPage::numbers({ node.matrix.m11(), node.matrix.m12(), node.matrix.m21(), node.matrix.m22(), node.matrix.dx(), node.matrix.dy() })).replace(' ', ',');
        }
        if (node.box)
        {
            texts << "box=" + toString(*node.box);
        }
    }

    static void addDescription(const NodeList& nodes, int level, QString& result)
    {
        static const std::array<const char*, 11> names = { "Fill", "Stroke", "FillStroke", "Text", "Shading", "ShadingPattern", "TilingPattern", "Image", "Stencil", "Form", "Group" };
        static const std::array<const char*, 3> paints = { "fill", "stroke", "text" };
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
            if (node.isCoarseMask)
            {
                texts << "coarse";
            }
            if (node.type == RasterSceneNode::Type::ShadingPattern || node.type == RasterSceneNode::Type::TilingPattern)
            {
                texts << QString("paint=%1").arg(paints[size_t(node.paint)]);
            }
            if (!node.step.isNull())
            {
                texts << QString("step=%1,%2").arg(node.step.width()).arg(node.step.height());
            }
            addFormDescription(node, texts);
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
                QStringList formTexts;
                addFormDescription(mask.group, formTexts);
                QString text = QString("%1  SMask %2 I=%3 K=%4 CS=%5 ").arg(indent, QString(mask.type == RasterReferenceMask::Type::Alpha ? "Alpha" : "Luminosity")).arg(int(mask.group.isIsolated)).arg(int(mask.group.isKnockout))
                                                                      .arg(mask.group.colorSpace ? toString(*mask.group.colorSpace) : QString("-")) + formTexts.join(' ');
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

    // Conversions of the scenes. Those between device spaces are in RasterReferenceCompositor::convertDeviceColor, here are
    // only the CIE-based spaces: all their profiles are based on linear sRGB. The product (1 - c) (1 - k) is the color that
    // the CMYK profile of the test is made of (RasterTestProfiles::createCmyk), it is not the rule for DeviceCMYK.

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
        { "Orange", { 0.0, 0.5, 1.0, 0.0 } }, { "Lime", { 0.6, 0.0, 1.0, 0.0 } }, { "Red", { 0.0, 1.0, 1.0, 0.0 } }, { "Green", { 1.0, 0.0, 1.0, 0.0 } }, { "Blue", { 1.0, 1.0, 0.0, 0.0 } }, { "Violet", { 0.5, 1.0, 0.0, 0.0 } }, { "Silver", { 0.0, 0.0, 0.0, 0.4 } }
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
        {
            static const QByteArray profile = RasterTestProfiles::createGray(1.0);
            return profile;
        }
        case RasterColorSpace::Model::RGB:
        {
            static const QByteArray profile = RasterTestProfiles::createRgb(1.0);
            return profile;
        }
        case RasterColorSpace::Model::CMYK:
        {
            static const QByteArray profile = RasterTestProfiles::createCmyk();
            return profile;
        }
    }
    throw std::logic_error("unknown model of a color space");
}

/// Conversions by LittleCMS directly, in floats without its tables and its cache
class RasterSceneProfiles
{
public:
    RasterSceneProfiles() = delete;

    /// \param to No space = XYZ (D50, the white has Y = 1)
    static RasterColorValues convert(const RasterColorValues& values, const RasterColorSpace& from, const std::optional<RasterColorSpace>& to)
    {
        // The amounts of the inks are in percents
        std::array<float, 4> input = { };
        std::array<float, 4> output = { };
        const double inputScale = from.model == RasterColorSpace::Model::CMYK ? 100.0 : 1.0;
        for (size_t i = 0; i < values.size(); ++i)
        {
            input[i] = float(values[i] * inputScale);
        }
        cmsDoTransform(getTransform(from, to), input.data(), output.data(), 1);

        RasterColorValues result(output.cbegin(), output.cbegin() + (to ? to->getComponentCount() : 3));
        const double outputScale = to && to->model == RasterColorSpace::Model::CMYK ? 100.0 : 1.0;
        for (double& value : result)
        {
            value = std::clamp(value / outputScale, 0.0, 1.0);
        }
        return result;
    }

private:
    static cmsHTRANSFORM getTransform(const RasterColorSpace& from, const std::optional<RasterColorSpace>& to)
    {
        // They live to the end of the test
        using Key = std::pair<std::pair<int, QByteArray>, std::pair<int, QByteArray>>;
        static std::map<Key, cmsHTRANSFORM> transforms;
        cmsHTRANSFORM& transform = transforms[Key({ int(from.model), from.profile }, { to ? int(to->model) : -1, to ? to->profile : QByteArray() })];
        if (!transform)
        {
            cmsHPROFILE source = openProfile(from);
            cmsHPROFILE target = openProfile(to);
            transform = cmsCreateTransform(source, getFormat(from), target, getFormat(to), INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE);
            cmsCloseProfile(source);
            cmsCloseProfile(target);
            if (!transform)
            {
                throw std::runtime_error("the profiles of a scene cannot be connected");
            }
        }
        return transform;
    }

    static cmsHPROFILE openProfile(const std::optional<RasterColorSpace>& space)
    {
        if (!space)
        {
            return cmsCreateXYZProfile();
        }
        if (space->isDevice() && space->model == RasterColorSpace::Model::RGB)
        {
            return cmsCreate_sRGBProfile();
        }
        if (space->isDevice() && space->model == RasterColorSpace::Model::Gray)
        {
            cmsCIExyY white = { };
            cmsWhitePointFromTemp(&white, 6500.0);
            cmsToneCurve* curve = cmsBuildGamma(nullptr, 2.2);
            cmsHPROFILE profile = cmsCreateGrayProfile(&white, curve);
            cmsFreeToneCurve(curve);
            return profile;
        }
        const QByteArray data = RasterScene::createProfile(*space);
        return cmsOpenProfileFromMem(data.constData(), cmsUInt32Number(data.size()));
    }

    static cmsUInt32Number getFormat(const std::optional<RasterColorSpace>& space)
    {
        if (!space)
        {
            return TYPE_XYZ_FLT;
        }
        return space->model == RasterColorSpace::Model::Gray ? TYPE_GRAY_FLT : space->model == RasterColorSpace::Model::RGB ? TYPE_RGB_FLT : TYPE_CMYK_FLT;
    }
};

RasterColorValues RasterScene::convertByProfiles(const RasterColorValues& values, const RasterColorSpace& from, const RasterColorSpace& to)
{
    if (from == to)
    {
        return values;
    }
    if (from.isDevice() && from.model == RasterColorSpace::Model::Gray && to.model == RasterColorSpace::Model::CMYK)
    {
        return { 0.0, 0.0, 0.0, 1.0 - values.at(0) };
    }
    return RasterSceneProfiles::convert(values, from, to);
}

double RasterScene::getProfileLuminosity(const RasterColorValues& values, const RasterColorSpace& space)
{
    return RasterSceneProfiles::convert(values, space, std::nullopt).at(1);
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
    page.add(RasterSceneHelper::getContent(page, children, RasterSceneHelper::Writer{ isInitialStateOmitted }));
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
    settings.converter = pageSpace.isDevice() ? &RasterSceneHelper::convert : &RasterScene::convertByProfiles;
    settings.luminosity = &RasterScene::getProfileLuminosity;
    return RasterReferenceCompositor(std::move(settings));
}

std::vector<RasterTestArea> RasterScene::getAreas(const std::vector<QByteArray>& inks) const
{
    RasterSceneHelper::Edges edges;
    edges.add(QRectF(0, 0, PAGE_SIZE, PAGE_SIZE), QTransform());
    RasterSceneHelper::addEdges(children, QTransform(), edges);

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
            const RasterReferenceCompositor::Result paper = paperCompositor.compositePage(elements, isPageKnockout);
            area.paper = paperCompositor.compositeOnWhitePaperRgb(paper);
            area.isIllConditioned = area.pageGroup->isIllConditioned || paper.isIllConditioned;
            areas.push_back(std::move(area));
        }
    }
    return areas;
}

QString RasterScene::toString() const
{
    QString result = QString("Page K=%1 CS=%2%3\n").arg(int(isPageKnockout)).arg(RasterSceneHelper::toString(pageSpace), isInitialStateOmitted ? QString(" initial values omitted") : QString());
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
    options.isGroupColorSpace = false;
    return options;
}

const std::vector<RasterSceneOptions>& RasterSceneOptions::getRandomSets()
{
    static const std::vector<RasterSceneOptions> sets = {
        complete(RasterColorSpace::rgb(), 0), complete(RasterColorSpace::cmyk(), 3), complete(RasterColorSpace::rgb(), 2),
        complete(RasterColorSpace::gray(), 1), complete(RasterColorSpace::cmyk(), 0),
        complete(RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb"), 0), complete(RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "cmyk"), 2) };
    return sets;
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
    // Some reach from one side to the other one: objects without a common part test nothing
    const bool isWide = isChance(35);
    const bool isHigh = isChance(35);
    const int left = isWide ? 0 : getInteger(columns);
    const int top = isHigh ? 0 : getInteger(rows);
    const int width = isWide ? columns : 1 + getInteger(columns - left);
    const int height = isHigh ? rows : 1 + getInteger(rows - top);
    return QRectF(area.left() + left * GRID, area.top() + top * GRID, width * GRID, height * GRID);
}

QTransform RasterSceneGenerator::getMatrix()
{
    // Every matrix maps the grid of getRect to the grid, and the page to a rectangle that covers most of it
    switch (getInteger(5))
    {
        case 0:
            return QTransform::fromTranslate(8.0 * getInteger(4), -8.0 * getInteger(4));
        case 1:
            return QTransform(-1.0, 0.0, 0.0, 1.0, RasterScene::PAGE_SIZE, 0.0);
        case 2:
            // A quarter of a turn
            return QTransform(0.0, 1.0, -1.0, 0.0, RasterScene::PAGE_SIZE, 0.0);
        case 3:
            return QTransform(2.0, 0.0, 0.0, 2.0, -8.0 * getInteger(20), -8.0 * getInteger(20));
        default:
            return QTransform(2.0, 0.0, 0.0, -1.0, -8.0 * getInteger(20), RasterScene::PAGE_SIZE);
    }
}

RasterBlendMode RasterSceneGenerator::getBlendMode()
{
    if (!m_options.isBlendMode || !isChance(50))
    {
        return RasterBlendMode::Normal;
    }

    // The modes with special limits (11.3.5.2, Table 134) need a color 0 or 1 of both objects at one place, so they are
    // more frequent
    if (isChance(25))
    {
        return isChance(50) ? RasterBlendMode::ColorDodge : RasterBlendMode::ColorBurn;
    }
    const std::vector<RasterBlendMode>& modes = RasterReferenceBlend::getAllModes();
    return modes[size_t(getInteger(int(modes.size())))];
}

std::vector<double> RasterSceneGenerator::getColumns(int count, bool isStencil)
{
    std::vector<double> columns;
    for (int i = 0; i < count; ++i)
    {
        columns.push_back(isStencil ? double(getInteger(2)) : 0.2 * getInteger(6));
    }
    return columns;
}

RasterSourceColor RasterSceneGenerator::getColor(const RasterColorSpace& space, bool isSpotAllowed)
{
    // Zero and one are frequent: they are the limits of the blend functions, and the tint 0 matters for OPM 1
    constexpr std::array<double, 8> values = { 0.0, 0.0, 1.0, 1.0, 0.2, 0.4, 0.6, 0.8 };
    auto getValue = [this, &values]() { return values[size_t(getInteger(int(values.size())))]; };

    // The colorants All and None are for every device (8.6.6.4)
    if (m_options.inkCount > 0 && isChance(6))
    {
        return RasterScene::separation(isChance(70) ? "All" : "None", getValue());
    }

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
        // In a group that is not a CMYK one a process colorant sends the whole color to the alternate space (8.6.6.5)
        if (isChance(space.model == RasterColorSpace::Model::CMYK ? 40 : 20))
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

    // A device color in a group with a profile of the same kind has the space of the group (11.7.2)
    const bool isDevice = !space.isDevice() && isChance(50);
    return RasterSourceColor::process(isDevice ? RasterColorSpace{ space.model, QByteArray() } : space, std::move(components));
}

std::shared_ptr<const RasterSceneMask> RasterSceneGenerator::getMask(const QRectF& area, int depth)
{
    auto mask = std::make_shared<RasterSceneMask>();
    mask->type = isChance(60) ? RasterReferenceMask::Type::Luminosity : RasterReferenceMask::Type::Alpha;
    const RasterColorSpace space = isChance(40) ? RasterColorSpace::gray() : isChance(50) ? RasterColorSpace::rgb() : RasterColorSpace::cmyk();
    std::vector<RasterSceneNode> children;
    const int count = 1 + getInteger(3);
    for (int i = 0; i < count; ++i)
    {
        children.push_back(getNode(area, space, depth, true));
    }
    mask->group = RasterSceneNode::group(isChance(65), isChance(25), std::move(children), RasterSceneState(), space);
    if (m_options.isMatrix)
    {
        if (isChance(25))
        {
            mask->group.matrix = getMatrix();
        }
        if (isChance(35))
        {
            mask->group.box = getRect(area);
        }
    }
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

RasterSourceColor RasterSceneGenerator::getBackground(RasterSourceColor color)
{
    if (color.kind == RasterSourceColor::Kind::Colorants)
    {
        std::vector<std::pair<QByteArray, double>> colorants = color.colorants;
        for (auto& colorant : colorants)
        {
            colorant.second = 0.2 * getInteger(6);
        }
        return RasterScene::deviceN(std::move(colorants));
    }
    for (double& value : color.values)
    {
        value = 0.2 * getInteger(6);
    }
    return color;
}

RasterSceneState RasterSceneGenerator::getState(const QRectF& area, int depth, bool isMaskAllowed)
{
    RasterSceneState state;
    state.blendMode = getBlendMode();
    state.fillAlpha = getAlpha();
    state.strokeAlpha = isChance(50) ? state.fillAlpha : getAlpha();
    state.isAlphaShape = m_options.isAlphaShape && isChance(25);
    if (m_options.isSoftMask && isMaskAllowed && isChance(20))
    {
        state.softMask = getMask(area, depth + 1);
    }
    if (m_options.isOverprint && isChance(50))
    {
        state.isFillOverprint = isChance(80);
        state.isStrokeOverprint = isChance(80);
        state.overprintMode = isChance(65) ? 1 : 0;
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
    if (m_options.isImage)
    {
        types.push_back(Type::Image);
        types.push_back(Type::Stencil);
    }
    if (m_options.isPattern)
    {
        if (m_options.isShading)
        {
            types.push_back(Type::Shading);
            if (m_options.isGroup)
            {
                types.push_back(Type::ShadingPattern);
            }
        }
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

    // A spot ink in the group of a mask is painted by its alternate color (11.6.5.1)
    const bool isSpotAllowed = true;
    RasterSceneNode node;
    node.type = types[size_t(getInteger(int(types.size())))];
    node.state = getState(area, depth, !isMaskContent);
    if (node.type == Type::ShadingPattern || node.type == Type::TilingPattern)
    {
        node.paint = isChance(60) ? RasterSceneNode::Paint::Fill : isChance(50) ? RasterSceneNode::Paint::Stroke : RasterSceneNode::Paint::Text;
        node.isTextKnockout = node.paint != RasterSceneNode::Paint::Text || isChance(70);
        node.lineWidth = 16.0;
    }
    if (m_options.isMatrix && (node.type == Type::Form || node.type == Type::Group || node.type == Type::ShadingPattern || node.type == Type::TilingPattern))
    {
        if (isChance(25))
        {
            node.matrix = getMatrix();
        }
        if ((node.type == Type::Form || node.type == Type::Group) && isChance(25))
        {
            node.box = getRect(area);
        }
    }
    if (!m_options.isGroup && node.type != Type::Fill)
    {
        // The simple pages: only a fill has an alpha
        node.state.fillAlpha = 1.0;
        node.state.strokeAlpha = 1.0;
    }

    switch (node.type)
    {
        case Type::Fill:
            node.rects = { getRect(area) };
            node.colors = { getColor(space, isSpotAllowed) };
            break;

        case Type::Shading:
            node.rects = { getRect(area) };
            node.colors = { getColor(space, isSpotAllowed) };
            if (isChance(30))
            {
                node.colors.push_back(getBackground(node.colors.front()));
            }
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
                node.colors.push_back(getBackground(node.colors.front()));
            }
            break;

        case Type::TilingPattern:
        {
            const QRectF cell(0.0, 0.0, 40.0, 40.0);
            node.rects = { getRect(area), cell };
            if (m_options.isMatrix && isChance(40))
            {
                // Gaps between the cells; the sign of a step does not matter
                node.step = QSizeF((isChance(50) ? -1.0 : 1.0) * (40.0 + 8.0 * getInteger(3)), 40.0 + 8.0 * getInteger(3));
            }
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
                // Often without some components: OPM 1 must not keep them (8.6.7)
                RasterColorValues values;
                for (int j = 0; j < space.getComponentCount(); ++j)
                {
                    values.push_back(isChance(30) ? 0.0 : 0.2 * getInteger(6));
                }
                node.colors.push_back(RasterSourceColor::process(space, std::move(values)));
            }
            if (m_options.isSoftMask && isChance(50))
            {
                node.imageMask = getColumns(columns, false);
                node.isCoarseMask = isChance(40);
            }
            node.rects = { rect };
            break;
        }

        case Type::Stencil:
        {
            const QRectF rect = getRect(area);
            node.rects = { rect };
            node.imageMask = getColumns(rect.width() >= 16.0 && int(rect.width()) % 16 == 0 ? 2 : 1, true);
            node.colors = { getColor(space, isSpotAllowed) };
            break;
        }

        case Type::Form:
        case Type::Group:
        {
            RasterColorSpace childSpace = space;
            if (node.type == Type::Group)
            {
                node.isIsolated = isChance(50);
                node.isKnockout = isChance(45);
                if (m_options.isGroupColorSpace && isChance(30))
                {
                    // A group that is not isolated ignores its space (11.6.6). In a group with a profile the conversion of a
                    // device space of another kind is not defined, so there is only the same kind.
                    node.colorSpace = !space.isDevice() ? RasterColorSpace{ space.model, QByteArray() } : isChance(33) ? RasterColorSpace::gray() : isChance(50) ? RasterColorSpace::rgb() : RasterColorSpace::cmyk();
                    childSpace = !space.isDevice() ? space : node.isIsolated ? *node.colorSpace : space;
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
    scene.isInitialStateOmitted = isChance(50);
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
    static constexpr int CHANGE_COUNT = 28;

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

            case 21:
                return reset(node.matrix, QTransform());
            case 22:
                return reset(node.box, std::optional<QRectF>());
            case 23:
                return reset(node.step, QSizeF(0.0, 0.0));
            case 24:
                return reset(node.paint, RasterSceneNode::Paint::Fill);
            case 25:
                return reset(node.isCoarseMask, false);
            case 26:
                return changeMask(state, [](RasterSceneMask& mask) { return reset(mask.group.matrix, QTransform()); });
            case 27:
                return changeMask(state, [](RasterSceneMask& mask) { return reset(mask.group.box, std::optional<QRectF>()); });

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

QString RasterRandomPages::checkScene(const RasterScene& scene, const RasterTestDrawer& drawer, double tolerance)
{
    const pdf::PDFDocument document = scene.createPage();
    RasterTestDrawOptions options;
    options.spotInks = scene.getInks();
    options.pageSpace = scene.pageSpace;
    if (!scene.pageSpace.isDevice())
    {
        options.colorManagement = RasterTestDrawOptions::ColorManagement::LittleCms;
    }
    const RasterTestImage image = drawer.draw(document, 0, options);
    if (!image.errors.isEmpty())
    {
        return drawer.getName() + ": rendering errors: " + image.errors.join("; ");
    }
    const QString difference = RasterTestComparison::compareAreas(image, document.getCatalog()->getPage(0), scene.getAreas(), tolerance);
    return difference.isEmpty() ? QString() : drawer.getName() + ": " + difference;
}

QString RasterRandomPages::runSets(quint64 firstSeed, int count, const RasterTestDrawer& drawer, double tolerance)
{
    for (const RasterSceneOptions& options : RasterSceneOptions::getRandomSets())
    {
        const QString failure = run(firstSeed, count, options, [&drawer, tolerance](const RasterScene& scene) { return checkScene(scene, drawer, tolerance); });
        if (!failure.isEmpty())
        {
            return failure;
        }
    }
    return QString();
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
