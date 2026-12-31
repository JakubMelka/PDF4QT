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

#include "pdfdecodedimage.h"
#include "pdfdocument.h"
#include "pdffunction.h"
#include "pdfimage.h"
#include "pdfrastersink.h"
#include "pdfrastersources.h"
#include "pdftilerenderer.h"

#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

namespace pdftest
{

/// A tint transformation that always gives the same color
class RasterTestTreeTint : public pdf::PDFFunction
{
public:
    explicit RasterTestTreeTint(size_t inputCount, const RasterColorValues& values) :
        pdf::PDFFunction(uint32_t(inputCount), uint32_t(values.size()), createIntervals(inputCount), createIntervals(values.size())),
        m_values(values)
    {

    }

    virtual FunctionResult apply(const_iterator, const_iterator, iterator y_1, iterator y_n) const override
    {
        if (size_t(std::distance(y_1, y_n)) != m_values.size())
        {
            return QString("wrong number of outputs");
        }
        std::copy(m_values.cbegin(), m_values.cend(), y_1);
        return true;
    }

private:
    static std::vector<pdf::PDFReal> createIntervals(size_t count)
    {
        std::vector<pdf::PDFReal> result(2 * count, 0.0);
        for (size_t i = 0; i < count; ++i)
        {
            result[2 * i + 1] = 1.0;
        }
        return result;
    }

    RasterColorValues m_values;
};

/// The colors of RasterTestTree::getSourceColor
class RasterTestTreeSource : public pdf::PDFRasterSource
{
public:
    explicit RasterTestTreeSource(RasterColorSpace::Model model, bool isShape, bool isOpacity, bool isAlpha, bool isInk) :
        m_model(model),
        m_isShape(isShape),
        m_isOpacity(isOpacity),
        m_isAlpha(isAlpha),
        m_isInk(isInk)
    {

    }

    /// A pattern is a group, it paints everything (Table 146, the last row)
    virtual pdf::PDFRasterComponents::Mask getPaintedComponents() const override { return m_isAlpha ? PDFRasterSource::getPaintedComponents() : getComponents(); }

    virtual pdf::PDFRasterComponents::Mask getComponents() const override
    {
        if (m_isInk)
        {
            return pdf::PDFRasterComponents::getMask(pdf::PDFRasterComponents::getInk(0));
        }
        return pdf::PDFRasterComponents::getMask(RasterColorSpace{ m_model, QByteArray() }.getComponentCount()) - 1;
    }

    virtual bool hasShape() const override { return m_isShape; }
    virtual bool hasOpacity() const override { return m_isOpacity; }
    virtual bool hasAlpha() const override { return m_isAlpha; }

    virtual void getRows(const Rows& rows, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(renderer);
        for (int y = rows.area.top(); y <= rows.area.bottom(); ++y)
        {
            // Up to the next multiple of 16
            for (int x = rows.area.left(); (x - rows.area.left()) % 16 != 0 || x <= rows.area.right(); ++x)
            {
                const qsizetype index = qsizetype(y - rows.area.top()) * rows.rowLength + x - rows.area.left();
                const RasterSourceColor color = RasterTestTree::getSourceColor(m_model, x, y);
                if (m_isInk)
                {
                    rows.colors[pdf::PDFRasterComponents::getInk(0)][index] = float(RasterTestTree::getSourceTint(x, y));
                }
                for (size_t i = 0; i < color.values.size() && !m_isInk; ++i)
                {
                    rows.colors[i][index] = float(m_model == RasterColorSpace::Model::CMYK ? color.values[i] : 1.0 - color.values[i]);
                }
                if (rows.shape)
                {
                    rows.shape[index] = float(RasterTestTree::getSourceShape(x, y));
                }
                if (rows.opacity)
                {
                    rows.opacity[index] = float(RasterTestTree::getSourceOpacity(x, y));
                }
                if (rows.alpha)
                {
                    rows.alpha[index] = float((m_isShape ? RasterTestTree::getSourceShape(x, y) : 1.0) * RasterTestTree::getSourceAlpha(x, y));
                }
            }
        }
    }

private:
    RasterColorSpace::Model m_model;
    bool m_isShape;
    bool m_isOpacity;
    bool m_isAlpha;
    bool m_isInk;
};

class RasterTestTreeValueMask : public pdf::PDFRasterMask
{
public:
    virtual pdf::PDFRasterFill getValues(const pdf::PDFRasterPlane& plane, const QPointF& offset, pdf::PDFTileRenderer& renderer) const override
    {
        Q_UNUSED(offset);
        Q_UNUSED(renderer);
        for (int y = plane.area.top(); y <= plane.area.bottom(); ++y)
        {
            for (int x = plane.area.left(); x <= plane.area.right(); ++x)
            {
                plane.getRow(y)[x - plane.area.left()] = float(RasterTestTree::getMaskValue(x, y));
            }
        }
        return pdf::PDFRasterFill::Partial;
    }
};

class RasterTestTreeFactory : public pdf::PDFRasterSourceFactory
{
public:
    virtual std::shared_ptr<const pdf::PDFRasterSource> createSource(const Request& request) const override
    {
        const bool isImage = request.item->type == pdf::PDFRasterItem::Type::Image || request.item->type == pdf::PDFRasterItem::Type::StencilMask;
        if (isImage || (request.isStroke ? request.item->strokePaint : request.item->fill).type == pdf::PDFRasterPaint::Type::Tiling)
        {
            return m_contentFactory.createSource(request);
        }
        const size_t count = request.colorSpace->getColorComponentCount();
        const RasterColorSpace::Model model = count == 1 ? RasterColorSpace::Model::Gray : count == 3 ? RasterColorSpace::Model::RGB : RasterColorSpace::Model::CMYK;
        const int pattern = (request.isStroke ? request.item->strokePaint : request.item->fill).pattern;
        return std::make_shared<RasterTestTreeSource>(model, pattern & 1, pattern & 2, pattern & 4, (pattern & 8) && !request.groupColors->inks.empty());
    }

    virtual std::shared_ptr<const pdf::PDFRasterMask> createMask(const MaskRequest& request) const override
    {
        // The first mask of each scene is the one computed here
        return request.softMask == 0 ? std::make_shared<RasterTestTreeValueMask>() : m_contentFactory.createMask(request);
    }

private:
    pdf::PDFRasterContentFactory m_contentFactory;
};

/// Conversion of the nodes
class RasterTestTreeHelper
{
public:
    RasterTestTreeHelper() = delete;

    using Node = RasterTestTreeNode;

    static pdf::PDFRasterPaint createPaint(const Node& node, const RasterSourceColor& color, bool isSource)
    {
        pdf::PDFRasterPaint paint;
        if (isSource)
        {
            paint.type = pdf::PDFRasterPaint::Type::Shading;
            paint.pattern = (node.isSourceShape ? 1 : 0) + (node.isSourceOpacity ? 2 : 0) + (node.isSourceAlpha ? 4 : 0) + (node.isSourceInk ? 8 : 0);
            return paint;
        }
        paint.type = pdf::PDFRasterPaint::Type::Color;
        paint.colorSpace = RasterTestTree::createSpace(color);
        paint.color = RasterTestTree::createColor(color);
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

    static int addMask(const RasterTestTreeMask& mask, pdf::PDFRasterScene& scene)
    {
        pdf::PDFRasterGroup group;
        group.kind = pdf::PDFRasterGroup::Kind::SoftMask;
        group.isolated = mask.group.isIsolated;
        group.knockout = mask.group.isKnockout;
        group.colorSpace = RasterTestTree::createSpace(mask.group.colorSpace.value_or(RasterColorSpace::Model::RGB));

        pdf::PDFRasterSoftMask softMask;
        softMask.type = mask.isLuminosity ? pdf::PDFRasterSoftMask::Type::Luminosity : pdf::PDFRasterSoftMask::Type::Alpha;
        softMask.group = addGroup(mask.group.children, std::move(group), scene);
        for (const double value : mask.backdrop)
        {
            softMask.backdrop.push_back(float(value));
        }
        if (mask.transfer)
        {
            softMask.transferFunction = std::make_shared<pdf::PDFExponentialFunction>(1, 1, std::vector<pdf::PDFReal>{ 0.0, 1.0 }, std::vector<pdf::PDFReal>(), std::vector<pdf::PDFReal>{ mask.transfer->first }, std::vector<pdf::PDFReal>{ mask.transfer->second }, 1.0);
        }
        scene.softMasks.push_back(std::move(softMask));
        return int(scene.softMasks.size()) - 1;
    }

    static pdf::PDFRasterPaint createTiling(const RasterTestTreeTiling& tiling, pdf::PDFRasterScene& scene)
    {
        pdf::PDFRasterGroup group;
        group.kind = pdf::PDFRasterGroup::Kind::Cell;
        pdf::PDFRasterTiling result;
        result.cell = addGroup(tiling.children, std::move(group), scene);
        result.matrix = QTransform::fromTranslate(tiling.origin.x(), tiling.origin.y());
        result.boundingBox = tiling.box;
        result.xStep = tiling.xStep;
        result.yStep = tiling.yStep;
        scene.tilings.push_back(result);

        pdf::PDFRasterPaint paint;
        paint.type = pdf::PDFRasterPaint::Type::Tiling;
        paint.pattern = int(scene.tilings.size()) - 1;
        return paint;
    }

    /// A stencil mask with one sample that is painted
    static pdf::PDFDecodedImagePointer createStencil()
    {
        pdf::PDFDictionaryBuilder dictionary;
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Width"), pdf::PDFObject::createInteger(1));
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Height"), pdf::PDFObject::createInteger(1));
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("BitsPerComponent"), pdf::PDFObject::createInteger(1));
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("ImageMask"), pdf::PDFObject::createBool(true));
        const pdf::PDFStream stream(std::move(dictionary), QByteArray(1, '\0'));
        const pdf::PDFDocument document;
        pdf::PDFRenderErrorReporterDummy reporter;
        return std::make_shared<const pdf::PDFDecodedImage>(pdf::PDFImage::createImage(&document, &stream, pdf::PDFColorSpacePointer(), false, pdf::RenderingIntent::Perceptual, &reporter));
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
            item.state.overprint.overprintFilling = node.isFillOverprint;
            item.state.overprint.overprintStroking = node.isStrokeOverprint;
            item.state.overprint.overprintMode = node.overprintMode;
            item.state.softMask = node.softMask ? addMask(*node.softMask, scene) : node.isMasked ? 0 : -1;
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
                item.fill = isFilled(node) ? createPaint(node, node.color, node.isSource) : pdf::PDFRasterPaint();
                item.strokePaint = isStroked(node) ? createPaint(node, isFilled(node) ? node.strokeColor : node.color, isStrokeSource(node)) : pdf::PDFRasterPaint();
                if (node.tiling)
                {
                    (isFilled(node) ? item.fill : item.strokePaint) = createTiling(*node.tiling, scene);
                }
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
                else if (node.isImage)
                {
                    const QRectF& rect = node.rects.front();
                    item.type = pdf::PDFRasterItem::Type::StencilMask;
                    item.matrix = QTransform(rect.width(), 0.0, 0.0, rect.height(), rect.left(), rect.top());
                    item.image = int(scene.images.size());
                    scene.images.push_back(createStencil());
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

    static bool isText(const Node& node) { return node.type == Node::Type::Text || node.type == Node::Type::TextStroke || node.type == Node::Type::TextFillStroke; }
    static bool isFilled(const Node& node) { return node.type != Node::Type::Stroke && node.type != Node::Type::TextStroke; }
    static bool isStrokeSource(const Node& node) { return node.isSource && (node.isStrokeSource || !isFilled(node)); }
    static bool isStroked(const Node& node) { return node.type != Node::Type::Fill && node.type != Node::Type::Text; }

    /// The place where the elements are composited: a pixel, or its part inside of the bounding boxes of the cells around
    struct Pixel
    {
        int x = 0;
        int y = 0;
        QRectF part;
        std::optional<QRectF> box;      ///< Of the innermost cell
    };

    /// The part of the place inside of the rectangle
    static double getCoverage(const QRectF& rect, const Pixel& pixel)
    {
        const QRectF common = rect.isValid() ? rect.intersected(pixel.part) : QRectF();
        return common.width() * common.height() / (pixel.part.width() * pixel.part.height());
    }

    /// The painted area of an image: a pixel belongs to it as a whole, when the image has its middle. In a cell the middle of the part inside of the box
    /// counts. An image without any middle has its exact area.
    static QRectF getImageArea(const QRectF& rect, const std::optional<QRectF>& clip, const Pixel& pixel)
    {
        const QRectF area = clip ? rect.intersected(*clip) : rect;
        constexpr double INFINITE = 1e6;
        const QRectF box = pixel.box.value_or(QRectF(-INFINITE, -INFINITE, 2.0 * INFINITE, 2.0 * INFINITE));
        if (!area.isValid() || !area.intersects(box))
        {
            return QRectF();
        }
        const auto getSides = [](double begin, double end, double boxBegin, double boxEnd)
        {
            begin = std::max(begin, boxBegin);
            end = std::min(end, boxEnd);
            constexpr double TOLERANCE = 1e-6;
            double first = end;
            double last = begin;
            for (double i = std::floor(begin); i < end; i += 1.0)
            {
                const double middle = 0.5 * (std::max(i, boxBegin) + std::min(i + 1.0, boxEnd));
                if (begin < middle - TOLERANCE && end >= middle - TOLERANCE)
                {
                    first = std::min(first, i);
                    last = std::max(last, i + 1.0);
                }
            }
            return first < last ? std::make_pair(first, last) : std::make_pair(begin, end);
        };
        const auto [left, right] = getSides(area.left(), area.right(), box.left(), box.right());
        const auto [top, bottom] = getSides(area.top(), area.bottom(), box.top(), box.bottom());
        return QRectF(QPointF(left, top), QPointF(right, bottom));
    }

    static double getStrokeCoverage(const QRectF& rect, double lineWidth, const Pixel& pixel, const std::optional<QRectF>& clip)
    {
        const double half = 0.5 * lineWidth;
        QRectF outer = rect.adjusted(-half, -half, half, half);
        QRectF inner = rect.adjusted(half, half, -half, -half);
        if (clip)
        {
            outer = outer.intersected(*clip);
            inner = inner.isValid() ? inner.intersected(*clip) : inner;
        }
        return getCoverage(outer, pixel) - getCoverage(inner, pixel);
    }

    /// \param space The space of the group with the nodes
    /// \param ink The first spot ink, empty = none
    static std::vector<RasterReferenceElement> getElements(const std::vector<Node>& nodes, RasterColorSpace::Model space, const QByteArray& ink, const Pixel& pixel)
    {
        std::vector<RasterReferenceElement> elements;
        for (const Node& node : nodes)
        {
            RasterReferenceState state;
            state.blendMode = node.blendMode;
            state.fillAlpha = node.fillAlpha;
            state.strokeAlpha = node.strokeAlpha;
            state.isAlphaShape = node.isAlphaShape;
            state.isFillOverprint = node.isFillOverprint;
            state.isStrokeOverprint = node.isStrokeOverprint;
            state.overprintMode = node.overprintMode;
            state.softMask = node.softMask ? createMask(*node.softMask, pixel) : node.isMasked ? createMask(RasterTestTree::getMaskValue(pixel.x, pixel.y)) : nullptr;
            state.clip = node.clip ? getCoverage(*node.clip, pixel) : 1.0;

            if (node.type == Node::Type::Group)
            {
                std::optional<RasterColorSpace> groupSpace;
                if (node.colorSpace)
                {
                    groupSpace = RasterColorSpace{ *node.colorSpace, QByteArray() };
                }
                const RasterColorSpace::Model childSpace = node.isIsolated && node.colorSpace ? *node.colorSpace : space;
                elements.push_back(RasterReferenceElement::group(state, node.isIsolated, node.isKnockout, getElements(node.children, childSpace, ink, pixel), groupSpace));
            }
            else if (isText(node))
            {
                RasterReferenceState glyphState = state;
                glyphState.clip = node.isTextKnockout ? 1.0 : state.clip;
                std::vector<RasterReferenceElement> glyphs;
                for (const QRectF& rect : node.rects)
                {
                    glyphs.push_back(createObject(node, glyphState, space, ink, getFillCoverage(node, rect, pixel, std::nullopt), getStrokeCoverage(node, rect, pixel, std::nullopt), pixel));
                }
                if (node.isTextKnockout)
                {
                    elements.push_back(RasterReferenceElement::textKnockout(std::move(glyphs), state.clip));
                }
                else
                {
                    elements.insert(elements.end(), glyphs.cbegin(), glyphs.cend());
                }
            }
            else
            {
                // One simple shape is intersected with its clip, an edge of both is not counted twice. The clip of B belongs to the
                // whole object; when only one of its shapes is in the picture, it does not matter there.
                const QRectF rect = node.isImage ? getImageArea(node.rects.front(), node.clip, pixel) : node.rects.front();
                const bool isSingle = !isFilled(node) || !isStroked(node);
                const std::optional<QRectF> clip = isSingle && !node.isImage ? node.clip : std::nullopt;
                state.clip = isSingle ? 1.0 : state.clip;
                elements.push_back(createObject(node, state, space, ink, getFillCoverage(node, rect, pixel, clip), getStrokeCoverage(node, rect, pixel, clip), pixel));
            }
        }
        return elements;
    }

    static std::shared_ptr<const RasterReferenceMask> createMask(const RasterTestTreeMask& source, const Pixel& pixel)
    {
        const RasterColorSpace::Model space = source.group.colorSpace.value_or(RasterColorSpace::Model::RGB);
        auto mask = std::make_shared<RasterReferenceMask>();
        mask->type = source.isLuminosity ? RasterReferenceMask::Type::Luminosity : RasterReferenceMask::Type::Alpha;
        mask->group = RasterReferenceElement::group(RasterReferenceState(), source.group.isIsolated, source.group.isKnockout, getElements(source.group.children, space, QByteArray(), pixel), RasterColorSpace{ space, QByteArray() });
        mask->backdrop = source.backdrop;
        if (source.transfer)
        {
            const std::pair<double, double> transfer = *source.transfer;
            mask->transfer = [transfer](double value) { return transfer.first + value * (transfer.second - transfer.first); };
        }
        return mask;
    }

    /// The node of a cell in the page
    static Node createMoved(Node node, const QPointF& offset)
    {
        for (QRectF& rect : node.rects)
        {
            rect.translate(offset);
        }
        if (node.clip)
        {
            node.clip->translate(offset);
        }
        moveNodes(node.children, offset);
        if (node.softMask)
        {
            RasterTestTreeMask mask = *node.softMask;
            moveNodes(mask.group.children, offset);
            node.softMask = std::make_shared<RasterTestTreeMask>(std::move(mask));
        }
        if (node.tiling)
        {
            RasterTestTreeTiling tiling = *node.tiling;
            tiling.origin += offset;
            node.tiling = std::make_shared<RasterTestTreeTiling>(std::move(tiling));
        }
        return node;
    }

    static void moveNodes(std::vector<Node>& nodes, const QPointF& offset)
    {
        for (Node& node : nodes)
        {
            node = createMoved(std::move(node), offset);
        }
    }

    /// The groups of all cells that touch the pixel (11.6.7). Each of them is composited in its part of the pixel. Those that have no common area with
    /// each other, in one or in both directions, are one sum by the areas, the others are painted over each other.
    static std::vector<RasterReferenceElement> getCellElements(const RasterTestTreeTiling& tiling, RasterColorSpace::Model space, const QByteArray& ink, const Pixel& pixel)
    {
        // A common strip up to 1/8 of the pixel, or of the step of smaller cells, is from the rounding of the box: the cells are beside each other
        const auto isOverlapping = [](double length, double step) { return length - step > 0.125 * std::min(step, 1.0); };
        const bool isColumnOverlapping = isOverlapping(tiling.box.width(), tiling.xStep);
        const bool isRowOverlapping = isOverlapping(tiling.box.height(), tiling.yStep);
        const bool hasStrip = (!isColumnOverlapping && tiling.box.width() > tiling.xStep) || (!isRowOverlapping && tiling.box.height() > tiling.yStep);
        const auto createSum = [hasStrip]()
        {
            RasterReferenceElement element;
            element.type = RasterReferenceElement::Type::Group;
            element.isAreaSum = true;
            element.hasStrip = hasStrip;
            return element;
        };
        const auto getIndices = [](double first, double last, double start, double end, double step) { return std::make_pair(int(std::floor((first - end) / step)), int(std::ceil((last - start) / step))); };
        const QRectF part = pixel.part.translated(-tiling.origin);
        const auto [firstColumn, lastColumn] = getIndices(part.left(), part.right(), tiling.box.left(), tiling.box.right(), tiling.xStep);
        const auto [firstRow, lastRow] = getIndices(part.top(), part.bottom(), tiling.box.top(), tiling.box.bottom(), tiling.yStep);

        // The sums by the row and column that matter for the order
        std::map<std::pair<int, int>, RasterReferenceElement> sums;
        for (int row = firstRow; row <= lastRow; ++row)
        {
            for (int column = firstColumn; column <= lastColumn; ++column)
            {
                const QPointF offset = tiling.origin + QPointF(column * tiling.xStep, row * tiling.yStep);
                Pixel cellPixel = pixel;
                cellPixel.box = tiling.box.translated(offset);
                cellPixel.part = pixel.part.intersected(*cellPixel.box);
                if (cellPixel.part.isEmpty())
                {
                    continue;
                }
                std::vector<Node> nodes = tiling.children;
                moveNodes(nodes, offset);
                RasterReferenceElement cell;
                cell.type = RasterReferenceElement::Type::Group;
                cell.clip = getCoverage(*cellPixel.box, pixel);
                cell.elements = getElements(nodes, space, ink, cellPixel);
                const auto it = sums.try_emplace(std::make_pair(isRowOverlapping ? row : 0, isColumnOverlapping ? column : 0), createSum()).first;
                it->second.elements.push_back(std::move(cell));
            }
        }

        std::vector<RasterReferenceElement> elements;
        for (auto& [index, sum] : sums)
        {
            elements.push_back(std::move(sum));
        }
        return elements;
    }

    /// The object painted by the pattern: the group of the cells cut by the shape of the element, with its parameters
    static RasterReferenceElement createTilingElement(const Node& node, RasterReferenceElement element, RasterColorSpace::Model space, const QByteArray& ink, const Pixel& pixel)
    {
        element.type = RasterReferenceElement::Type::Group;
        element.isIsolated = false;
        element.isKnockout = false;
        element.isOverprint = false;
        element.clip *= element.shape;
        // A pattern is a source of colors for whole pixels, also in the cell of another pattern: its shape is multiplied by the area in that cell
        element.elements = getCellElements(*node.tiling, space, ink, Pixel{ pixel.x, pixel.y, QRectF(pixel.x, pixel.y, 1.0, 1.0), std::nullopt });
        return element;
    }

    /// A soft mask with the value: the alpha of a group with an object
    static std::shared_ptr<const RasterReferenceMask> createMask(double value)
    {
        RasterReferenceState state;
        state.fillAlpha = value;
        auto mask = std::make_shared<RasterReferenceMask>();
        mask->type = RasterReferenceMask::Type::Alpha;
        mask->group = RasterReferenceElement::group(RasterReferenceState(), true, false, { RasterReferenceElement::fill(state, 1.0, RasterSourceColor::gray(0.0)) }, RasterColorSpace::gray());
        return mask;
    }

    static double getFillCoverage(const Node& node, const QRectF& rect, const Pixel& pixel, const std::optional<QRectF>& clip)
    {
        return isFilled(node) ? getCoverage(clip ? rect.intersected(*clip) : rect, pixel) : 0.0;
    }

    static double getStrokeCoverage(const Node& node, const QRectF& rect, const Pixel& pixel, const std::optional<QRectF>& clip)
    {
        return isStroked(node) ? getStrokeCoverage(rect, node.lineWidth, pixel, clip) : 0.0;
    }

    static RasterReferenceElement createObject(const Node& node, RasterReferenceState state, RasterColorSpace::Model space, const QByteArray& ink, double fillShape, double strokeShape, const Pixel& pixel)
    {
        RasterSourceColor fillColor = node.color;
        RasterSourceColor strokeColor = isFilled(node) ? node.strokeColor : node.color;
        const bool isInk = node.isSourceInk && !ink.isEmpty();
        const RasterSourceColor sourceColor = (isInk ? RasterSourceColor::separation(ink, RasterTestTree::getSourceTint(pixel.x, pixel.y), RasterColorSpace::gray(), { 0.0 }) : RasterTestTree::getSourceColor(space, pixel.x, pixel.y)).sampled();
        if (node.isSource)
        {
            fillColor = sourceColor;
        }
        if (isStrokeSource(node))
        {
            strokeColor = sourceColor;
        }

        if (!isStroked(node))
        {
            RasterReferenceElement element = RasterReferenceElement::fill(state, fillShape, fillColor);
            return node.tiling ? createTilingElement(node, std::move(element), space, ink, pixel) : createSourceElement(node, std::move(element), node.isSource, pixel);
        }
        if (!isFilled(node))
        {
            RasterReferenceElement element = RasterReferenceElement::stroke(state, strokeShape, strokeColor);
            return node.tiling ? createTilingElement(node, std::move(element), space, ink, pixel) : createSourceElement(node, std::move(element), node.isSource, pixel);
        }

        RasterReferenceElement element = RasterReferenceElement::fillAndStroke(state, fillShape, fillColor, strokeShape, strokeColor);
        if (node.tiling)
        {
            element.elements[0] = createTilingElement(node, std::move(element.elements[0]), space, ink, pixel);
            element.elements[1] = createSourceElement(node, std::move(element.elements[1]), isStrokeSource(node), pixel);
            return element;
        }
        element.elements[0] = createSourceElement(node, std::move(element.elements[0]), node.isSource, pixel);
        element.elements[1] = createSourceElement(node, std::move(element.elements[1]), isStrokeSource(node), pixel);
        return element;
    }

    /// The element painted by the source of the node
    static RasterReferenceElement createSourceElement(const Node& node, RasterReferenceElement element, bool isSource, const Pixel& pixel)
    {
        if (!isSource)
        {
            return element;
        }

        if (node.isSourceOpacity)
        {
            // The mask of an image stands in the place of the soft mask, here both are used: their product
            const double mask = element.softMask ? RasterReferenceCompositor(RasterReferenceCompositor::Settings()).getMaskValue(*element.softMask) : 1.0;
            element.imageMask = RasterTestTree::getSourceOpacity(pixel.x, pixel.y) * mask;
        }

        const double sourceShape = node.isSourceShape ? RasterTestTree::getSourceShape(pixel.x, pixel.y) : 1.0;
        if (!node.isSourceAlpha)
        {
            element.shape *= sourceShape;
            return element;
        }

        // A tiling pattern: a non-isolated, non-knockout group cut by the painted shape (11.6.7), with the parameters of the element. In
        // the cell is an object with the shape and the alpha.
        RasterReferenceState cellState;
        cellState.fillAlpha = RasterTestTree::getSourceAlpha(pixel.x, pixel.y);
        RasterReferenceElement pattern = element;
        pattern.type = RasterReferenceElement::Type::Group;
        pattern.isIsolated = false;
        pattern.isKnockout = false;
        pattern.isOverprint = false;
        pattern.clip = element.clip * element.shape;
        pattern.elements = { RasterReferenceElement::fill(cellState, sourceShape, element.color) };
        return pattern;
    }

    static void addDescription(const std::vector<Node>& nodes, int level, QString& text)
    {
        static const char* const names[] = { "Fill", "Stroke", "FillStroke", "Text", "TextStroke", "TextFillStroke", "Group" };
        const auto getColor = [](const RasterSourceColor& color)
        {
            QStringList values;
            for (const double value : color.values)
            {
                values << QString::number(value);
            }
            for (const auto& [name, tint] : color.colorants)
            {
                values << QString("/%1 %2").arg(QString::fromLatin1(name)).arg(tint);
            }
            return "(" + values.join(' ') + ")";
        };
        for (const Node& node : nodes)
        {
            text += QString(level * 2, ' ') + names[int(node.type)] + " " + QString::fromLatin1(RasterReferenceBlend::getName(node.blendMode));
            text += QString(" ca %1 CA %2 AIS %3 op %4 OP %5 OPM %6 SMask %7").arg(node.fillAlpha).arg(node.strokeAlpha).arg(node.isAlphaShape).arg(node.isFillOverprint).arg(node.isStrokeOverprint).arg(node.overprintMode).arg(node.isMasked);
            text += node.isImage ? " image" : "";
            text += node.isSource ? QString(" source (ink %1, stroke %2, shape %3, opacity %4, alpha %5)").arg(node.isSourceInk).arg(node.isStrokeSource).arg(node.isSourceShape).arg(node.isSourceOpacity).arg(node.isSourceAlpha) : QString();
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
            if (node.softMask)
            {
                const RasterTestTreeMask& mask = *node.softMask;
                text += QString(level * 2 + 2, ' ') + QString("Mask: luminosity %1 I %2 K %3 CS %4 BC").arg(mask.isLuminosity).arg(mask.group.isIsolated).arg(mask.group.isKnockout).arg(mask.group.colorSpace ? int(*mask.group.colorSpace) : -1);
                for (const double value : mask.backdrop)
                {
                    text += QString(" %1").arg(value);
                }
                text += (mask.transfer ? QString(" TR %1 %2").arg(mask.transfer->first).arg(mask.transfer->second) : QString()) + "\n";
                addDescription(mask.group.children, level + 2, text);
            }
            if (node.tiling)
            {
                const RasterTestTreeTiling& tiling = *node.tiling;
                text += QString(level * 2 + 2, ' ') + QString("Pattern: box [%1 %2 %3 %4] steps %5 %6 origin %7 %8\n").arg(tiling.box.left()).arg(tiling.box.top()).arg(tiling.box.right()).arg(tiling.box.bottom())
                        .arg(tiling.xStep).arg(tiling.yStep).arg(tiling.origin.x()).arg(tiling.origin.y());
                addDescription(tiling.children, level + 2, text);
            }
        }
    }

    /// Calls the function for the list of nodes and all lists inside of it, until it returns true
    static bool visit(std::vector<Node>& nodes, const std::function<bool(std::vector<Node>&)>& function)
    {
        return function(nodes) || std::any_of(nodes.begin(), nodes.end(), [&function](Node& node) { return visit(node.children, function) || visitNested(node, function); });
    }

    /// The node without one of its parameters
    static std::vector<Node> getSimplerNodes(const Node& node)
    {
        std::vector<Node> nodes;
        const auto addNode = [&](bool isChanged, const std::function<void(Node&)>& change)
        {
            if (isChanged)
            {
                change(nodes.emplace_back(node));
            }
        };
        const bool isGroup = node.type == Node::Type::Group;
        const bool isOnlyFilled = node.type == Node::Type::Fill;
        addNode(node.clip.has_value(), [](Node& changed) { changed.clip.reset(); });
        addNode(node.softMask != nullptr, [](Node& changed) { changed.softMask.reset(); });
        addNode(node.isMasked, [](Node& changed) { changed.isMasked = false; });
        addNode(node.isImage, [](Node& changed) { changed.isImage = false; });
        addNode(node.tiling != nullptr, [](Node& changed) { changed.tiling.reset(); });
        addNode(node.isSource, [](Node& changed) { changed.isSource = false; });
        addNode(node.rects.size() > 1, [](Node& changed) { changed.rects.erase(changed.rects.begin()); });
        addNode(node.rects.size() > 1, [](Node& changed) { changed.rects.pop_back(); });
        addNode(!isGroup && !isOnlyFilled && node.rects.size() == 1, [](Node& changed) { changed.type = Node::Type::Fill; });
        addNode(node.blendMode != RasterBlendMode::Normal, [](Node& changed) { changed.blendMode = RasterBlendMode::Normal; });
        addNode(node.fillAlpha != 1.0, [](Node& changed) { changed.fillAlpha = 1.0; });
        addNode(node.strokeAlpha != 1.0, [](Node& changed) { changed.strokeAlpha = 1.0; });
        addNode(node.isAlphaShape, [](Node& changed) { changed.isAlphaShape = false; });
        addNode(node.isFillOverprint, [](Node& changed) { changed.isFillOverprint = false; });
        addNode(node.isStrokeOverprint, [](Node& changed) { changed.isStrokeOverprint = false; });
        addNode(node.isKnockout, [](Node& changed) { changed.isKnockout = false; });
        addNode(node.isIsolated, [](Node& changed) { changed.isIsolated = false; });
        addNode(node.colorSpace.has_value(), [](Node& changed) { changed.colorSpace.reset(); });
        return nodes;
    }

    /// The nodes in the mask and in the pattern of a node. They are changed in a copy, because the trees share them.
    static bool visitNested(Node& node, const std::function<bool(std::vector<Node>&)>& function)
    {
        if (node.softMask)
        {
            const std::shared_ptr<const RasterTestTreeMask> original = node.softMask;
            const std::shared_ptr<RasterTestTreeMask> mask = std::make_shared<RasterTestTreeMask>(*original);
            node.softMask = mask;
            if (visit(mask->group.children, function))
            {
                return true;
            }
            node.softMask = original;
        }
        if (node.tiling)
        {
            const std::shared_ptr<const RasterTestTreeTiling> original = node.tiling;
            const std::shared_ptr<RasterTestTreeTiling> tiling = std::make_shared<RasterTestTreeTiling>(*original);
            node.tiling = tiling;
            if (visit(tiling->children, function))
            {
                return true;
            }
            node.tiling = original;
        }
        return false;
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

RasterTestTreeNode RasterTestTreeNode::withOverprint(int mode) const
{
    RasterTestTreeNode node = *this;
    node.overprintMode = mode;
    node.isFillOverprint = true;
    node.isStrokeOverprint = true;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withMask() const
{
    RasterTestTreeNode node = *this;
    node.isMasked = true;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withMask(RasterTestTreeMask newMask) const
{
    RasterTestTreeNode node = *this;
    node.softMask = std::make_shared<RasterTestTreeMask>(std::move(newMask));
    return node;
}

RasterTestTreeNode RasterTestTreeNode::asImage() const
{
    RasterTestTreeNode node = *this;
    node.isImage = true;
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withTiling(RasterTestTreeTiling newTiling) const
{
    RasterTestTreeNode node = *this;
    node.tiling = std::make_shared<RasterTestTreeTiling>(std::move(newTiling));
    return node;
}

RasterTestTreeNode RasterTestTreeNode::withSource(bool isShape, bool isOpacity, bool isAlpha) const
{
    RasterTestTreeNode node = *this;
    node.isSource = true;
    node.isSourceShape = isShape;
    node.isSourceOpacity = isOpacity;
    node.isSourceAlpha = isAlpha;
    return node;
}

RasterSourceColor RasterTestTree::getSourceColor(RasterColorSpace::Model model, int x, int y)
{
    const auto get = [x, y](int shift) { return ((x + 3 * y + shift) % 11) / 10.0; };
    switch (model)
    {
        case RasterColorSpace::Model::Gray:
            return RasterSourceColor::gray(get(0));
        case RasterColorSpace::Model::RGB:
            return RasterSourceColor::rgb(get(0), get(4), get(7));
        case RasterColorSpace::Model::CMYK:
            return RasterSourceColor::cmyk(get(0), get(4), get(7), get(2));
    }
    throw std::logic_error("unknown model of a color space");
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

pdf::PDFColorSpacePointer RasterTestTree::createSpace(const RasterSourceColor& color)
{
    const pdf::PDFColorSpacePointer space = createSpace(color.space.model);
    if (color.kind == RasterSourceColor::Kind::Process)
    {
        return space;
    }

    const auto tint = std::make_shared<RasterTestTreeTint>(color.colorants.size(), color.values);
    if (color.colorants.size() == 1)
    {
        return pdf::PDFColorSpacePointer(new pdf::PDFSeparationColorSpace(QByteArray(color.colorants.front().first), space, tint));
    }
    pdf::PDFDeviceNColorSpace::Colorants colorants;
    for (const auto& [name, value] : color.colorants)
    {
        colorants.push_back(pdf::PDFDeviceNColorSpace::ColorantInfo{ name, pdf::PDFColorSpacePointer(), 0.0, pdf::PDFFunctionPtr() });
    }
    return pdf::PDFColorSpacePointer(new pdf::PDFDeviceNColorSpace(pdf::PDFDeviceNColorSpace::Type::DeviceN, std::move(colorants), space, pdf::PDFColorSpacePointer(), tint, { }, { }));
}

pdf::PDFRasterColor RasterTestTree::createColor(const RasterSourceColor& color)
{
    pdf::PDFRasterColor result;
    for (size_t i = 0; i < color.values.size() && color.colorants.empty(); ++i)
    {
        result.push_back(float(color.values[i]));
    }
    for (const auto& [name, value] : color.colorants)
    {
        result.push_back(float(value));
    }
    return result;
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
    scene.softMasks.emplace_back();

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
    return RasterTestTreeHelper::getElements(children, pageSpace, spotInks.empty() ? QByteArray() : spotInks.front(), RasterTestTreeHelper::Pixel{ x, y, QRectF(x, y, 1.0, 1.0), std::nullopt });
}

RasterReferenceCompositor::Result RasterTestTree::getExpected(int x, int y) const
{
    RasterReferenceCompositor::Settings settings;
    settings.pageSpace = RasterColorSpace{ pageSpace, QByteArray() };
    settings.spotInks = spotInks;
    return RasterReferenceCompositor(std::move(settings)).compositePage(getElements(x, y), isPageKnockout);
}

pdf::PDFRasterDrawListSettings RasterTestTree::createSettings() const
{
    static const RasterTestTreeFactory factory;
    pdf::PDFRasterDrawListSettings settings;
    settings.size = size;
    settings.sourceFactory = &factory;
    settings.inks = spotInks;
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
    std::vector<std::optional<RasterReferenceCompositor::Result>> expected;
    return compare(image, tolerance, expected);
}

QString RasterTestTree::compare(const Image& image, double tolerance, std::vector<std::optional<RasterReferenceCompositor::Result>>& expectedPixels) const
{
    expectedPixels.resize(size_t(size.width()) * size_t(size.height()));
    for (const pdf::PDFRenderError& error : image.errors)
    {
        return "Rendering error: " + error.message;
    }

    const int componentCount = RasterColorSpace{ pageSpace, QByteArray() }.getComponentCount();
    if (image.channelCount != componentCount + int(spotInks.size()) + 1 || image.values.size() != size_t(size.width()) * size_t(size.height()) * size_t(image.channelCount))
    {
        return "Nothing was drawn.";
    }

    for (int y = 0; y < size.height(); ++y)
    {
        for (int x = 0; x < size.width(); ++x)
        {
            std::optional<RasterReferenceCompositor::Result>& expectedPixel = expectedPixels[size_t(y) * size_t(size.width()) + size_t(x)];
            if (!expectedPixel)
            {
                expectedPixel = getExpected(x, y);
            }
            const RasterReferenceCompositor::Result& expected = *expectedPixel;
            if (expected.isIllConditioned)
            {
                continue;
            }

            const float* pixel = image.values.data() + (size_t(y) * size_t(size.width()) + size_t(x)) * size_t(image.channelCount);
            for (int i = 0; i < image.channelCount; ++i)
            {
                // The color is undefined for the alpha 0, and its error grows with 1 / alpha
                const bool isAlpha = i == image.channelCount - 1;
                const double expectedValue = isAlpha ? expected.alpha : i < componentCount ? expected.process[size_t(i)] : expected.spots[size_t(i - componentCount)];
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

QString RasterTestTree::check(const pdf::PDFRasterDrawListSettings& settings, double tolerance, std::vector<std::optional<RasterReferenceCompositor::Result>>& expectedPixels) const
{
    return compare(draw(settings), tolerance, expectedPixels);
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

                for (const RasterTestTreeNode& simpler : RasterTestTreeHelper::getSimplerNodes(nodes[i]))
                {
                    const RasterTestTreeNode original = std::exchange(nodes[i], simpler);
                    if (!tree.check(settings, tolerance).isEmpty())
                    {
                        return true;
                    }
                    nodes[i] = original;
                }
            }
            return false;
        });
    }
    return tree;
}

QString RasterTestTree::toString() const
{
    QString text = QString("Page %1 x %2, space %3, K %4, %5 inks\n").arg(size.width()).arg(size.height()).arg(int(pageSpace)).arg(isPageKnockout).arg(spotInks.size());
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
    RasterSourceColor color;
    switch (getInteger(3))
    {
        case 0:
            color = RasterSourceColor::gray(getValue());
            break;
        case 1:
            color = RasterSourceColor::rgb(getValue(), getValue(), getValue());
            break;
        default:
            color = RasterSourceColor::cmyk(getValue(), getValue(), getValue(), getValue());
            break;
    }
    if (isChance(65))
    {
        return color;
    }

    // One to four colorants with different names: inks of the output, process colorants, sometimes None or a missing ink, rarely All
    if (isChance(8))
    {
        return RasterSourceColor::separation("All", getValue(), color.space, color.values);
    }
    std::vector<QByteArray> names = m_spotInks;
    names.insert(names.end(), { "Cyan", "Magenta", "Yellow", "Black" });
    std::vector<std::pair<QByteArray, double>> colorants;
    for (int count = 1 + (isChance(50) ? getInteger(4) : 0); count > 0; --count)
    {
        // Mostly an ink, otherwise the page would have only a few of them
        const int range = !m_spotInks.empty() && names.size() > 4 && isChance(60) ? int(names.size()) - 4 : int(names.size());
        const int index = getInteger(range);
        colorants.emplace_back(names[size_t(index)], getValue());
        names.erase(names.begin() + index);
    }
    if (isChance(8))
    {
        colorants.back().first = isChance(50) ? "None" : "Missing";
    }
    return RasterSourceColor::deviceN(std::move(colorants), color.space, color.values);
}

std::vector<RasterTestTreeNode> RasterTestTreeGenerator::createNodes(QSize size, int depth, int maximumChildren)
{
    std::vector<RasterTestTreeNode> nodes;
    const int count = 1 + getInteger(maximumChildren);
    for (int i = 0; i < count; ++i)
    {
        nodes.push_back(createNode(size, depth, maximumChildren));
    }
    return nodes;
}

RasterTestTreeMask RasterTestTreeGenerator::createMask(QSize size, int depth, int maximumChildren)
{
    ++m_nesting;
    RasterTestTreeMask mask;
    mask.isLuminosity = isChance(65);
    mask.group.type = RasterTestTreeNode::Type::Group;
    mask.group.isIsolated = isChance(50);
    mask.group.isKnockout = isChance(35);
    const RasterColorSpace::Model space = RasterColorSpace::Model(getInteger(3));
    mask.group.colorSpace = space;
    mask.group.children = createNodes(size, depth, maximumChildren);
    if (isChance(50))
    {
        const int count = RasterColorSpace{ space, QByteArray() }.getComponentCount();
        for (int i = 0; i < count; ++i)
        {
            mask.backdrop.push_back(getValue());
        }
    }
    if (isChance(35))
    {
        // Also values out of the range
        mask.transfer = std::make_pair(getValue() * 1.5 - 0.25, getValue() * 1.5 - 0.25);
    }
    --m_nesting;
    return mask;
}

RasterTestTreeTiling RasterTestTreeGenerator::createTiling(QSize size, int depth, int maximumChildren)
{
    if (m_isStrip || (m_isFractional && isChance(60)))
    {
        return createCutTiling(size, depth, maximumChildren);
    }

    ++m_nesting;
    RasterTestTreeTiling tiling;
    if (m_isFractional)
    {
        constexpr double MARGIN = 2.0;
        const auto getPart = [this]() { return isChance(25) ? 0.5 : getInteger(1000) / 1000.0; };
        const QSize contentSize(std::min(size.width(), 3 + getInteger(5)), std::min(size.height(), 2 + getInteger(3)));
        const QPointF corner(getInteger(4) - 2 + getPart(), getInteger(4) - 2 + getPart());
        tiling.box = QRectF(corner, QSizeF(contentSize.width() + 2.0 * MARGIN + getPart(), contentSize.height() + 2.0 * MARGIN + getPart()));
        tiling.xStep = isChance(40) ? tiling.box.width() : 2 + getInteger(2 * contentSize.width()) + getPart();
        tiling.yStep = isChance(40) ? tiling.box.height() : 2 + getInteger(2 * contentSize.height()) + getPart();
        tiling.origin = QPointF(getInteger(9) - 4 + getPart(), getInteger(9) - 4 + getPart());
        tiling.children = createNodes(contentSize, depth, maximumChildren);
        RasterTestTreeHelper::moveNodes(tiling.children, corner + QPointF(MARGIN, MARGIN));
        --m_nesting;
        return tiling;
    }

    // Whole pixels: gaps, touching and overlapping cells
    const QSize cellSize(3 + getInteger(6), 2 + getInteger(3));
    tiling.box = QRectF(getInteger(4) - 2, getInteger(4) - 2, cellSize.width(), cellSize.height());
    tiling.xStep = isChance(40) ? cellSize.width() : 2 + getInteger(2 * cellSize.width());
    tiling.yStep = isChance(40) ? cellSize.height() : 2 + getInteger(2 * cellSize.height());
    tiling.origin = QPointF(getInteger(9) - 4, getInteger(9) - 4);
    tiling.children = createNodes(QSize(std::min(size.width(), cellSize.width() + 2), std::min(size.height(), cellSize.height() + 2)), depth, maximumChildren);
    --m_nesting;
    return tiling;
}

RasterTestTreeTiling RasterTestTreeGenerator::createCutTiling(QSize size, int depth, int maximumChildren)
{
    ++m_nesting;
    const auto getPart = [this]() { return isChance(25) ? 0.5 : getInteger(1000) / 1000.0; };
    // Also inside of one pixel, or of one row or column of them. Not in another cell: small cells in small cells are too many.
    const bool isInCell = m_nesting > 1;
    const auto getLength = [&](int maximum) { return isChance(25) && !isInCell ? 0.25 + 0.7 * getPart() : 1.0 + getInteger(maximum) + getPart(); };
    // The cells touch each other, there are gaps between them, or they overlap
    const auto getStep = [&](double length) { return isChance(45) ? length : std::max(length * (0.4 + 1.2 * getPart()), isInCell ? 1.0 : 0.25); };
    // On both sides of the limit for a narrow common strip
    const auto getStripStep = [&](double length) { return length - 0.15 * getPart() * std::min(length, 1.0); };
    RasterTestTreeTiling tiling;
    const double width = getLength(7);
    const double height = getLength(4);
    tiling.box = QRectF(getPart(), getPart(), width, height);
    tiling.xStep = m_isStrip && isChance(75) ? getStripStep(width) : getStep(width);
    tiling.yStep = m_isStrip && isChance(75) ? getStripStep(height) : getStep(height);
    tiling.origin = QPointF(getInteger(9) - 4 + getPart(), getInteger(9) - 4 + getPart());

    const QSize contentSize(std::min(size.width(), int(width) + 2), std::min(size.height(), int(height) + 2));
    std::vector<RasterTestTreeNode> nodes = createNodes(contentSize, depth, maximumChildren);
    RasterTestTreeHelper::moveNodes(nodes, isChance(50) ? tiling.box.topLeft() : QPointF());
    for (RasterTestTreeNode& node : nodes)
    {
        if (node.type == RasterTestTreeNode::Type::Fill && isChance(50))
        {
            node.rects.front() = tiling.box;
        }
        node.isImage = node.type == RasterTestTreeNode::Type::Fill && isChance(40);
    }
    if (isChance(40))
    {
        // Two images beside each other fill the box. One of them alone would be thinner than a pixel only in a smaller box.
        const double space = width - 2.0;
        const double left = space > 0.0 ? 1.0 + space * getPart() : width;
        nodes.push_back(RasterTestTreeNode::fill(QRectF(tiling.box.topLeft(), QSizeF(left, height)), getColor()).asImage());
        if (left < width)
        {
            nodes.push_back(RasterTestTreeNode::fill(QRectF(tiling.box.topLeft() + QPointF(left, 0.0), tiling.box.bottomRight()), getColor()).asImage());
        }
    }
    tiling.children = std::move(nodes);
    --m_nesting;
    return tiling;
}

RasterTestTreeNode RasterTestTreeGenerator::createNode(QSize size, int depth, int maximumChildren)
{
    using Type = RasterTestTreeNode::Type;

    // The mask by numbers and the source of colors do not move with a cell, so they are only outside of them
    constexpr int MAXIMUM_NESTING = 2;
    const bool isNested = m_nesting > 0;
    RasterTestTreeNode node;
    const std::vector<RasterBlendMode>& modes = RasterReferenceBlend::getAllModes();
    node.blendMode = isChance(50) ? RasterBlendMode::Normal : modes[size_t(getInteger(int(modes.size())))];
    node.fillAlpha = isChance(50) ? 1.0 : getValue();
    node.strokeAlpha = isChance(50) ? node.fillAlpha : getValue();
    node.isAlphaShape = isChance(30);
    node.isMasked = isChance(12);
    node.isMasked = node.isMasked && !isNested;
    if (isChance(30))
    {
        node.clip = getRect(size);
    }
    if (m_isMask && m_nesting < MAXIMUM_NESTING && isChance(30))
    {
        node.isMasked = false;
        node.softMask = std::make_shared<RasterTestTreeMask>(createMask(size, std::min(depth, 1), std::min(maximumChildren, 3)));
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
        if (m_isFractional && isNested)
        {
            // As that of a text below
            node.clip.reset();
        }
        const int count = 1 + getInteger(maximumChildren);
        for (int i = 0; i < count; ++i)
        {
            node.children.push_back(createNode(size, depth - 1, maximumChildren));
        }
        return node;
    }

    static constexpr std::array<Type, 11> TYPES = { Type::Fill, Type::Fill, Type::Fill, Type::Fill, Type::Fill, Type::Stroke, Type::FillStroke, Type::FillStroke, Type::Text, Type::TextStroke, Type::TextFillStroke };
    node.type = TYPES[size_t(getInteger(int(TYPES.size())))];
    if (m_isFractional && isNested && node.type != Type::Fill && node.type != Type::Stroke)
    {
        // The clip is multiplied with the coverages in the reference, and in a cell the renderer leaves it out, when it cuts nothing
        node.clip.reset();
    }
    if (m_isTiling && isNested && node.type == Type::FillStroke && node.clip)
    {
        // When only one of both shapes is in the box of the cell, it is intersected with the clip, else the coverages are multiplied (getElements).
        // Both are the same at whole pixels.
        node.clip = QRectF(node.clip->toAlignedRect());
    }
    node.color = getColor();
    node.strokeColor = getColor();
    node.isFillOverprint = isChance(30);
    node.isStrokeOverprint = isChance(node.isFillOverprint ? 70 : 10);
    node.overprintMode = getInteger(2);
    if (node.isFillOverprint && node.isStrokeOverprint && isChance(50))
    {
        node.strokeAlpha = node.fillAlpha;
    }
    if (isChance(20))
    {
        node = node.withSource(isChance(50), isChance(40), isChance(40));
        node.isStrokeSource = isChance(70);
        node.isSourceInk = isChance(40);
        node.isSource = !isNested;
    }
    if (m_isTiling && m_nesting < MAXIMUM_NESTING && isChance(30))
    {
        node.isSource = false;
        node.tiling = std::make_shared<RasterTestTreeTiling>(createTiling(size, std::min(depth, 2), std::min(maximumChildren, 3)));
    }
    node.isTextKnockout = isChance(60);
    const int count = RasterTestTreeHelper::isText(node) ? 1 + getInteger(3) : 1;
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
    static const std::array<QByteArray, 3> INKS = { "Orange", "Lime", "Violet" };
    m_spotInks.assign(INKS.cbegin(), INKS.cbegin() + getInteger(int(INKS.size()) + 1));
    tree.spotInks = m_spotInks;
    const int count = 1 + getInteger(maximumChildren);
    for (int i = 0; i < count; ++i)
    {
        tree.children.push_back(createNode(size, maximumDepth, maximumChildren));
    }
    return tree;
}

}   // namespace pdftest
