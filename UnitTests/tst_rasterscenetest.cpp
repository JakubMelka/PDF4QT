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

#include "rastertestcatalog.h"
#include "rastertestpages.h"
#include "rastertestscene.h"

#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpattern.h"
#include "pdfrasterscenerecorder.h"
#include "pdfrenderer.h"

#include <QDebug>
#include <QMap>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <stdexcept>

using namespace pdf;
using namespace pdftest;

/// Checks what every scene has to hold, whatever the document is: valid indices, finite numbers, no cycle, a limited depth
class SceneValidator
{
public:
    /// \returns The first violation, empty = the scene is valid
    static QString validate(const PDFRasterScene& scene, int maximumDepth);

private:
    explicit SceneValidator(const PDFRasterScene& scene) : m_scene(scene), m_heights(scene.groups.size(), -1) { }

    static bool isFinite(const QTransform& matrix) { return std::isfinite(matrix.m11() + matrix.m12() + matrix.m21() + matrix.m22() + matrix.dx() + matrix.dy()); }
    static bool isFinite(const QRectF& rect) { return std::isfinite(rect.left() + rect.right() + rect.top() + rect.bottom()); }

    static void require(bool condition, const char* text)
    {
        if (!condition)
        {
            throw std::runtime_error(text);
        }
    }

    template<typename Container>
    static void requireIndex(int index, const Container& container, const char* text) { require(index >= 0 && size_t(index) < container.size(), text); }

    void checkGeometry(const PDFRasterGeometryPointer& geometry) const;
    void checkGlyphs(const std::vector<PDFRasterGlyph>& glyphs) const;
    void checkPaint(const PDFRasterPaint& paint) const;
    void checkClips() const;
    void checkItem(const PDFRasterItem& item) const;
    int getHeight(int group);

    const PDFRasterScene& m_scene;
    std::vector<int> m_heights;     ///< Groups inside of each other, -1 = not computed, 0 = being computed
};

void SceneValidator::checkGeometry(const PDFRasterGeometryPointer& geometry) const
{
    require(geometry && !geometry->isEmpty(), "geometry is empty");
    size_t pointCount = 0;
    int subpathLength = 1;
    for (const PDFRasterGeometry::Element element : geometry->elements)
    {
        const bool isMove = element == PDFRasterGeometry::Element::Move;
        require(isMove ? subpathLength > 0 : subpathLength >= 0, "subpath without a segment");
        subpathLength = isMove ? 0 : subpathLength + 1;
        pointCount += element == PDFRasterGeometry::Element::Cubic ? 3 : element == PDFRasterGeometry::Element::Close ? 0 : 1;
    }
    require(subpathLength > 0 && geometry->elements.front() == PDFRasterGeometry::Element::Move, "subpath without a segment");
    require(pointCount == geometry->points.size(), "wrong number of points");
    require(isFinite(geometry->bounds), "bounds are not finite");
    // QRectF has a width, so its right side is rounded
    const QRectF& bounds = geometry->bounds;
    const double margin = 1e-12 * qMax(qMax(std::abs(bounds.left()), std::abs(bounds.right())), qMax(std::abs(bounds.top()), std::abs(bounds.bottom())));
    const QRectF box = bounds.adjusted(-margin, -margin, margin, margin);
    for (const QPointF& point : geometry->points)
    {
        require(point.x() >= box.left() && point.x() <= box.right() && point.y() >= box.top() && point.y() <= box.bottom(), "point out of the bounds");
    }
}

void SceneValidator::checkGlyphs(const std::vector<PDFRasterGlyph>& glyphs) const
{
    require(!glyphs.empty(), "no glyphs");
    for (const PDFRasterGlyph& glyph : glyphs)
    {
        checkGeometry(glyph.outline);
        require(isFinite(glyph.matrix), "matrix of a glyph is not finite");
    }
}

void SceneValidator::checkPaint(const PDFRasterPaint& paint) const
{
    switch (paint.type)
    {
        case PDFRasterPaint::Type::None:
            break;
        case PDFRasterPaint::Type::Color:
            require(paint.colorSpace && !paint.colorSpace->asPatternColorSpace(), "color without a color space");
            require(paint.color.size() == paint.colorSpace->getColorComponentCount(), "wrong number of components");
            for (size_t i = 0; i < paint.color.size(); ++i)
            {
                require(std::isfinite(paint.color[i]), "color is not finite");
            }
            break;
        case PDFRasterPaint::Type::Shading:
            requireIndex(paint.pattern, m_scene.shadings, "index of a shading");
            break;
        case PDFRasterPaint::Type::Tiling:
            requireIndex(paint.pattern, m_scene.tilings, "index of a tiling");
            break;
    }
}

void SceneValidator::checkClips() const
{
    require(!m_scene.clips.empty() && m_scene.clips.front().type == PDFRasterClipNode::Type::Root, "root of the clips");
    std::vector<bool> isUsed(m_scene.clips.size(), false);
    isUsed.front() = true;
    for (const PDFRasterItem& item : m_scene.items)
    {
        requireIndex(item.state.clip, m_scene.clips, "index of a clip");
        for (int clip = item.state.clip; !isUsed[size_t(clip)]; clip = m_scene.clips[size_t(clip)].parent)
        {
            isUsed[size_t(clip)] = true;
            require(m_scene.clips[size_t(clip)].parent >= 0 && m_scene.clips[size_t(clip)].parent < clip, "parent of a clip is not before it");
        }
    }
    for (size_t i = 1; i < m_scene.clips.size(); ++i)
    {
        const PDFRasterClipNode& clip = m_scene.clips[i];
        require(isUsed[i], "clip is not used");
        require(isFinite(clip.matrix), "matrix of a clip is not finite");
        require(m_scene.clips[size_t(clip.parent)].type != PDFRasterClipNode::Type::Everything, "child of everything clipped");
        switch (clip.type)
        {
            case PDFRasterClipNode::Type::Path:
                checkGeometry(clip.path);
                break;
            case PDFRasterClipNode::Type::Text:
                checkGlyphs(clip.glyphs);
                break;
            case PDFRasterClipNode::Type::Everything:
                break;
            default:
                require(false, "second root of the clips");
        }
    }
}

void SceneValidator::checkItem(const PDFRasterItem& item) const
{
    require(isFinite(item.matrix), "matrix is not finite");
    require(item.state.fillAlpha >= 0.0 && item.state.fillAlpha <= 1.0 && item.state.strokeAlpha >= 0.0 && item.state.strokeAlpha <= 1.0, "alpha");
    require(int(item.state.blendMode) <= int(BlendMode::Luminosity), "blend mode");
    require(item.state.renderingIntent != RenderingIntent::Auto && item.state.renderingIntent != RenderingIntent::Unknown, "rendering intent");
    require(std::isfinite(item.stroke.width) && std::isfinite(item.stroke.miterLimit) && std::isfinite(item.stroke.dash.getDashOffset()), "stroke is not finite");
    for (const PDFReal value : item.stroke.dash.getDashArray())
    {
        require(std::isfinite(value) && value >= 0.0, "dash");
    }
    checkPaint(item.fill);
    checkPaint(item.strokePaint);

    const bool isPainted = item.fill.type != PDFRasterPaint::Type::None || item.strokePaint.type != PDFRasterPaint::Type::None;
    switch (item.type)
    {
        case PDFRasterItem::Type::Path:
            require(isPainted, "path without a paint");
            checkGeometry(item.path);
            break;
        case PDFRasterItem::Type::Glyphs:
            require(isPainted, "glyphs without a paint");
            checkGlyphs(item.glyphs);
            break;
        case PDFRasterItem::Type::StencilMask:
            require(isPainted, "mask without a paint");
            requireIndex(item.image, m_scene.images, "index of an image");
            break;
        case PDFRasterItem::Type::Image:
            requireIndex(item.image, m_scene.images, "index of an image");
            break;
        case PDFRasterItem::Type::Shading:
            require(item.fill.type == PDFRasterPaint::Type::Shading, "shading without a paint");
            break;
        case PDFRasterItem::Type::Group:
            requireIndex(item.group, m_scene.groups, "index of a group");
            require(item.group > 0 && !m_scene.groups[size_t(item.group)].items.empty(), "empty group");
            break;
    }
}

int SceneValidator::getHeight(int group)
{
    requireIndex(group, m_scene.groups, "index of a group");
    int& height = m_heights[size_t(group)];
    require(height != 0, "cycle");
    if (height < 0)
    {
        height = 0;
        int childHeight = 0;
        for (const int index : m_scene.groups[size_t(group)].items)
        {
            requireIndex(index, m_scene.items, "index of an item");
            const PDFRasterItem& item = m_scene.items[size_t(index)];
            if (item.group >= 0)
            {
                childHeight = qMax(childHeight, getHeight(item.group));
            }
            if (item.state.softMask >= 0)
            {
                requireIndex(item.state.softMask, m_scene.softMasks, "index of a soft mask");
                childHeight = qMax(childHeight, getHeight(m_scene.softMasks[size_t(item.state.softMask)].group));
            }
            for (const PDFRasterPaint* paint : { &item.fill, &item.strokePaint })
            {
                if (paint->type == PDFRasterPaint::Type::Tiling)
                {
                    childHeight = qMax(childHeight, getHeight(m_scene.tilings.at(size_t(paint->pattern)).cell));
                }
            }
        }
        height = childHeight + 1;
    }
    return height;
}

QString SceneValidator::validate(const PDFRasterScene& scene, int maximumDepth)
{
    try
    {
        SceneValidator validator(scene);
        validator.checkClips();
        for (const PDFRasterItem& item : scene.items)
        {
            validator.checkItem(item);
        }
        for (const PDFRasterTiling& tiling : scene.tilings)
        {
            require(isFinite(tiling.matrix) && isFinite(tiling.boundingBox) && tiling.boundingBox.isValid() && tiling.xStep > 0.0 && tiling.yStep > 0.0, "tiling");
            require(scene.groups.at(size_t(tiling.cell)).kind == PDFRasterGroup::Kind::Cell, "kind of a cell");
        }
        for (const PDFRasterShading& shading : scene.shadings)
        {
            require(isFinite(shading.matrix) && shading.pattern && shading.pattern->getShadingPattern(), "shading");
        }
        for (const PDFRasterSoftMask& mask : scene.softMasks)
        {
            const PDFRasterGroup& group = scene.groups.at(size_t(mask.group));
            require(group.kind == PDFRasterGroup::Kind::SoftMask && group.colorSpace, "group of a soft mask");
            require(mask.backdrop.empty() || mask.backdrop.size() == group.colorSpace->getColorComponentCount(), "backdrop");
        }
        for (size_t i = 0; i < scene.groups.size(); ++i)
        {
            require((i == 0) == (scene.groups[i].kind == PDFRasterGroup::Kind::Page), "page group");
            require(!scene.groups[i].colorSpace || scene.groups[i].colorSpace->isBlendColorSpace(), "blending space");
            require(validator.getHeight(int(i)) <= maximumDepth, "depth");
        }
    }
    catch (const std::exception& exception)
    {
        return QString::fromLatin1(exception.what());
    }
    return QString();
}

/// Recorded page of a document
struct RecordedScene
{
    PDFRasterScenePointer scene;
    QStringList errors;
    QString violation;      ///< SceneValidator

    static RecordedScene record(const PDFDocument& document, const PDFOperationControl* control = nullptr, const PDFRasterSceneLimits& limits = PDFRasterSceneLimits());

    const PDFRasterItem& getItem(size_t group, size_t index) const { return scene->items.at(size_t(scene->groups.at(group).items.at(index))); }
};

RecordedScene RecordedScene::record(const PDFDocument& document, const PDFOperationControl* control, const PDFRasterSceneLimits& limits)
{
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    PDFCMSGeneric cms;

    RecordedScene result;
    QList<PDFRenderError> errors;
    result.scene = PDFRasterSceneRecorder::record(document.getCatalog()->getPage(0), &document, &fontCache, &iccProfileCache, &cms, &activity, control, &errors, limits);
    for (const PDFRenderError& error : errors)
    {
        result.errors << error.message;
    }
    if (result.scene)
    {
        result.violation = SceneValidator::validate(*result.scene, limits.maximumDepth);
        if (!result.violation.isEmpty())
        {
            QTest::qFail(qPrintable(result.violation), __FILE__, __LINE__);
        }
    }
    return result;
}

/// Reads a recorded scene back to the elements of the reference compositor at one point of the page. It knows nothing of the
/// content stream, so the result can be compared with the color computed from the description of the page. The shapes are not
/// smoothed: a point is inside or outside.
class SceneInterpreter
{
public:
    explicit SceneInterpreter(const PDFRasterScene& scene) : m_scene(scene) { }

    std::vector<RasterReferenceElement> getPageElements(const QPointF& point) const { return getElements(m_scene.groups.front(), point); }

    /// A CIE-based space gets the names of the profiles of RasterScene
    static RasterColorSpace getSpace(const PDFAbstractColorSpace* colorSpace);

private:
    using Elements = std::vector<RasterReferenceElement>;

    static QPointF mapBack(const QTransform& matrix, const QPointF& point) { return matrix.inverted().map(point); }
    static QPainterPath createPath(const PDFRasterGeometry& geometry);
    static bool isInFill(const PDFRasterGeometry& geometry, const QPointF& point) { return createPath(geometry).contains(point); }
    static bool isInStroke(const PDFRasterGeometry& geometry, const QTransform& matrix, const PDFRasterStroke& stroke, const QPointF& point);
    static RasterSourceColor getSource(const PDFAbstractColorSpace* colorSpace, std::vector<PDFColorComponent> color);
    static double getSample(const PDFImageData& image, size_t x, size_t y, size_t component);
    static double getDecoded(const PDFImageData& image, double sample, size_t component, double minimum, double maximum);

    bool isInClip(int clip, const QPointF& point) const;
    RasterReferenceState getState(const PDFRasterState& state, const QPointF& point) const;
    std::shared_ptr<const RasterReferenceMask> getMask(int softMask, const QPointF& point) const;
    Elements getElements(const PDFRasterGroup& group, const QPointF& point) const;
    RasterReferenceElement getPaintElement(const RasterReferenceState& state, const PDFRasterPaint& paint, double shape, bool isStroke, const QPointF& point) const;
    RasterReferenceElement getObjectElement(const RasterReferenceState& state, const PDFRasterItem& item, double fillShape, double strokeShape, const QPointF& point) const;
    void addImage(const RasterReferenceState& state, const PDFRasterItem& item, const QPointF& point, Elements* elements) const;

    const PDFRasterScene& m_scene;
};

RasterColorSpace SceneInterpreter::getSpace(const PDFAbstractColorSpace* colorSpace)
{
    switch (colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::DeviceGray:
            return RasterColorSpace::gray();
        case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
            return RasterColorSpace::rgb();
        case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
            return RasterColorSpace::cmyk();
        case PDFAbstractColorSpace::ColorSpace::ICCBased:
            switch (colorSpace->getColorComponentCount())
            {
                case 1:
                    return RasterColorSpace::cie(RasterColorSpace::Model::Gray, "gray");
                case 3:
                    return RasterColorSpace::cie(RasterColorSpace::Model::RGB, "rgb");
                default:
                    return RasterColorSpace::cie(RasterColorSpace::Model::CMYK, "cmyk");
            }
        default:
            throw std::logic_error("color space without a reference");
    }
}

QPainterPath SceneInterpreter::createPath(const PDFRasterGeometry& geometry)
{
    QPainterPath path;
    path.setFillRule(geometry.fillRule);
    size_t index = 0;
    for (const PDFRasterGeometry::Element element : geometry.elements)
    {
        switch (element)
        {
            case PDFRasterGeometry::Element::Move:
                path.moveTo(geometry.points.at(index++));
                break;
            case PDFRasterGeometry::Element::Line:
                path.lineTo(geometry.points.at(index++));
                break;
            case PDFRasterGeometry::Element::Cubic:
                path.cubicTo(geometry.points.at(index), geometry.points.at(index + 1), geometry.points.at(index + 2));
                index += 3;
                break;
            case PDFRasterGeometry::Element::Close:
                path.closeSubpath();
                break;
        }
    }
    return path;
}

bool SceneInterpreter::isInStroke(const PDFRasterGeometry& geometry, const QTransform& matrix, const PDFRasterStroke& stroke, const QPointF& point)
{
    QPainterPathStroker stroker;
    stroker.setWidth(stroke.width);
    stroker.setCapStyle(stroke.cap);
    stroker.setJoinStyle(stroke.join);
    stroker.setMiterLimit(stroke.miterLimit);
    if (!stroke.dash.isSolid())
    {
        stroker.setDashPattern(stroke.dash.createForQPen(stroke.width));
        stroker.setDashOffset(stroke.dash.createOffsetForQPen(stroke.width));
    }
    return stroker.createStroke(matrix.map(createPath(geometry))).contains(point);
}

RasterSourceColor SceneInterpreter::getSource(const PDFAbstractColorSpace* colorSpace, std::vector<PDFColorComponent> color)
{
    auto toValues = [](const std::vector<PDFColorComponent>& components)
    {
        RasterColorValues values;
        for (const PDFColorComponent component : components)
        {
            values.push_back(std::clamp(double(component), 0.0, 1.0));
        }
        return values;
    };

    switch (colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::Indexed:
        {
            const auto* indexed = static_cast<const PDFIndexedColorSpace*>(colorSpace);
            return getSource(indexed->getBaseColorSpace().data(), indexed->transformColorsToBaseColorSpace(PDFColorBuffer(color.data(), color.size())));
        }

        case PDFAbstractColorSpace::ColorSpace::Separation:
        {
            const auto* separation = static_cast<const PDFSeparationColorSpace*>(colorSpace);
            const std::vector<PDFColorComponent> alternate = separation->transformColorsToBaseColorSpace(PDFColorBuffer(color.data(), color.size()));
            return RasterSourceColor::separation(separation->getColorName(), double(color.at(0)), getSpace(separation->getAlternateColorSpace().data()), toValues(alternate));
        }

        case PDFAbstractColorSpace::ColorSpace::DeviceN:
        {
            const auto* deviceN = static_cast<const PDFDeviceNColorSpace*>(colorSpace);
            const std::vector<PDFColorComponent> alternate = deviceN->transformColorsToBaseColorSpace(PDFColorBuffer(color.data(), color.size()));
            std::vector<std::pair<QByteArray, double>> colorants;
            for (size_t i = 0; i < color.size(); ++i)
            {
                colorants.emplace_back(deviceN->getColorants().at(i).name, double(color[i]));
            }
            return RasterSourceColor::deviceN(std::move(colorants), getSpace(deviceN->getAlternateColorSpace().data()), toValues(alternate));
        }

        default:
            return RasterSourceColor::process(getSpace(colorSpace), toValues(color));
    }
}

bool SceneInterpreter::isInClip(int clip, const QPointF& point) const
{
    for (int index = clip; index != 0; index = m_scene.clips.at(size_t(index)).parent)
    {
        const PDFRasterClipNode& node = m_scene.clips.at(size_t(index));
        const QPointF nodePoint = mapBack(node.matrix, point);
        bool isInside = false;
        switch (node.type)
        {
            case PDFRasterClipNode::Type::Path:
                isInside = isInFill(*node.path, nodePoint);
                break;
            case PDFRasterClipNode::Type::Text:
                isInside = std::any_of(node.glyphs.cbegin(), node.glyphs.cend(), [&nodePoint](const PDFRasterGlyph& glyph) { return isInFill(*glyph.outline, mapBack(glyph.matrix, nodePoint)); });
                break;
            default:
                break;
        }
        if (!isInside)
        {
            return false;
        }
    }
    return true;
}

std::shared_ptr<const RasterReferenceMask> SceneInterpreter::getMask(int softMask, const QPointF& point) const
{
    if (softMask < 0)
    {
        return nullptr;
    }

    const PDFRasterSoftMask& mask = m_scene.softMasks.at(size_t(softMask));
    const PDFRasterGroup& group = m_scene.groups.at(size_t(mask.group));
    auto result = std::make_shared<RasterReferenceMask>();
    result->type = mask.type == PDFRasterSoftMask::Type::Alpha ? RasterReferenceMask::Type::Alpha : RasterReferenceMask::Type::Luminosity;
    result->group = RasterReferenceElement::group(RasterReferenceState(), group.isolated, group.knockout, getElements(group, point), getSpace(group.colorSpace.data()));
    for (size_t i = 0; i < mask.backdrop.size(); ++i)
    {
        result->backdrop.push_back(double(mask.backdrop[i]));
    }
    if (const PDFFunctionPtr function = mask.transferFunction)
    {
        result->transfer = [function](double value)
        {
            double output = 0.0;
            function->apply(&value, &value + 1, &output, &output + 1);
            return output;
        };
    }
    return result;
}

RasterReferenceState SceneInterpreter::getState(const PDFRasterState& state, const QPointF& point) const
{
    static_assert(int(BlendMode::Normal) == int(RasterBlendMode::Normal) && int(BlendMode::Exclusion) == int(RasterBlendMode::Exclusion) && int(BlendMode::Luminosity) == int(RasterBlendMode::Luminosity));

    RasterReferenceState result;
    result.blendMode = RasterBlendMode(int(state.blendMode));
    result.fillAlpha = state.fillAlpha;
    result.strokeAlpha = state.strokeAlpha;
    result.isAlphaShape = state.alphaIsShape;
    result.softMask = getMask(state.softMask, point);
    result.isFillOverprint = state.overprint.overprintFilling;
    result.isStrokeOverprint = state.overprint.overprintStroking;
    result.overprintMode = state.overprint.overprintMode;
    result.clip = isInClip(state.clip, point) ? 1.0 : 0.0;
    return result;
}

RasterReferenceElement SceneInterpreter::getPaintElement(const RasterReferenceState& state, const PDFRasterPaint& paint, double shape, bool isStroke, const QPointF& point) const
{
    switch (paint.type)
    {
        case PDFRasterPaint::Type::Color:
        {
            std::vector<PDFColorComponent> color;
            for (size_t i = 0; i < paint.color.size(); ++i)
            {
                color.push_back(paint.color[i]);
            }
            const RasterSourceColor source = getSource(paint.colorSpace.data(), std::move(color));
            return isStroke ? RasterReferenceElement::stroke(state, shape, source) : RasterReferenceElement::fill(state, shape, source);
        }

        case PDFRasterPaint::Type::Shading:
        {
            const PDFRasterShading& shading = m_scene.shadings.at(size_t(paint.pattern));
            const PDFShadingPattern* pattern = shading.pattern->getShadingPattern();
            const std::unique_ptr<PDFShadingSampler> sampler(pattern->createSampler(shading.matrix));
            std::vector<PDFColorComponent> color(pattern->getColorSpace()->getColorComponentCount(), 0.0f);
            const QRectF& box = pattern->getBoundingBox();
            const bool isInBox = !box.isValid() || box.contains(mapBack(shading.matrix, point));
            bool isPainted = isInBox && sampler->sample(point, PDFColorBuffer(color.data(), color.size()), 100);
            if (!isPainted && !shading.isOperator)
            {
                isPainted = sampler->fillBackgroundColor(PDFColorBuffer(color.data(), color.size()));
            }
            const RasterSourceColor source = getSource(pattern->getColorSpace(), std::move(color)).sampled();
            const double paintedShape = isPainted ? shape : 0.0;
            return isStroke ? RasterReferenceElement::stroke(state, paintedShape, source) : RasterReferenceElement::fill(state, paintedShape, source);
        }

        case PDFRasterPaint::Type::Tiling:
        {
            // Every cell, whose box has the point, in the order of the lattice
            const PDFRasterTiling& tiling = m_scene.tilings.at(size_t(paint.pattern));
            const QPointF patternPoint = mapBack(tiling.matrix, point);
            const QRectF& box = tiling.boundingBox;
            Elements cell;
            for (double i = std::ceil((patternPoint.x() - box.right()) / tiling.xStep); i <= std::floor((patternPoint.x() - box.left()) / tiling.xStep); ++i)
            {
                for (double j = std::ceil((patternPoint.y() - box.bottom()) / tiling.yStep); j <= std::floor((patternPoint.y() - box.top()) / tiling.yStep); ++j)
                {
                    const Elements elements = getElements(m_scene.groups.at(size_t(tiling.cell)), patternPoint - QPointF(i * tiling.xStep, j * tiling.yStep));
                    cell.insert(cell.end(), elements.cbegin(), elements.cend());
                }
            }
            return RasterReferenceElement::tilingPattern(state, shape, std::move(cell), isStroke);
        }

        default:
            throw std::logic_error("nothing is painted");
    }
}

RasterReferenceElement SceneInterpreter::getObjectElement(const RasterReferenceState& state, const PDFRasterItem& item, double fillShape, double strokeShape, const QPointF& point) const
{
    const bool isFill = item.fill.type != PDFRasterPaint::Type::None;
    const bool isStroke = item.strokePaint.type != PDFRasterPaint::Type::None;
    if (!isFill || !isStroke)
    {
        return isFill ? getPaintElement(state, item.fill, fillShape, false, point) : getPaintElement(state, item.strokePaint, strokeShape, true, point);
    }

    if (item.fill.type == PDFRasterPaint::Type::Color && item.strokePaint.type == PDFRasterPaint::Type::Color)
    {
        const RasterReferenceElement fill = getPaintElement(state, item.fill, fillShape, false, point);
        const RasterReferenceElement stroke = getPaintElement(state, item.strokePaint, strokeShape, true, point);
        return RasterReferenceElement::fillAndStroke(state, fillShape, fill.color, strokeShape, stroke.color);
    }

    // 11.7.4.4 with a pattern, the pages of the tests have no overprint there
    RasterReferenceState partState = state;
    partState.clip = 1.0;
    RasterReferenceState groupState;
    groupState.clip = state.clip;
    return RasterReferenceElement::group(groupState, false, true, { getPaintElement(partState, item.fill, fillShape, false, point), getPaintElement(partState, item.strokePaint, strokeShape, true, point) });
}

double SceneInterpreter::getSample(const PDFImageData& image, size_t x, size_t y, size_t component)
{
    const size_t bits = image.getBitsPerComponent();
    const size_t firstBit = (x * image.getComponents() + component) * bits;
    const unsigned char* row = image.getRow(unsigned(y));
    unsigned int sample = 0;
    for (size_t bit = firstBit; bit < firstBit + bits; ++bit)
    {
        sample = sample * 2 + ((row[bit / 8] >> (7 - bit % 8)) & 1);
    }
    return sample;
}

double SceneInterpreter::getDecoded(const PDFImageData& image, double sample, size_t component, double minimum, double maximum)
{
    if (image.getDecode().size() > 2 * component + 1)
    {
        minimum = image.getDecode()[2 * component];
        maximum = image.getDecode()[2 * component + 1];
    }
    return minimum + sample / (std::pow(2.0, image.getBitsPerComponent()) - 1.0) * (maximum - minimum);
}

void SceneInterpreter::addImage(const RasterReferenceState& state, const PDFRasterItem& item, const QPointF& point, Elements* elements) const
{
    const QPointF imagePoint = mapBack(item.matrix, point);
    if (!QRectF(0.0, 0.0, 1.0, 1.0).contains(imagePoint))
    {
        return;
    }

    auto getColumn = [&imagePoint](const PDFImageData& data) { return qMin(size_t(imagePoint.x() * data.getWidth()), size_t(data.getWidth() - 1)); };
    auto getRow = [&imagePoint](const PDFImageData& data) { return qMin(size_t((1.0 - imagePoint.y()) * data.getHeight()), size_t(data.getHeight() - 1)); };

    const PDFDecodedImage& image = *m_scene.images.at(size_t(item.image));
    const PDFImageData& data = image.getImageData();
    if (item.type == PDFRasterItem::Type::StencilMask)
    {
        // 8.9.6.2: the value 0 marks the page
        const double value = getDecoded(data, getSample(data, getColumn(data), getRow(data), 0), 0, 0.0, 1.0);
        elements->push_back(getPaintElement(state, item.fill, value < 0.5 ? 1.0 : 0.0, false, point));
        return;
    }

    const PDFAbstractColorSpace* colorSpace = image.getColorSpace().data();
    const bool isIndexed = colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::Indexed;
    std::vector<PDFColorComponent> color;
    bool isMasked = data.getMaskingType() == PDFImageData::MaskingType::ColorKeyMasking;
    for (size_t i = 0; i < data.getComponents(); ++i)
    {
        const double sample = getSample(data, getColumn(data), getRow(data), i);
        color.push_back(PDFColorComponent(getDecoded(data, sample, i, 0.0, isIndexed ? std::pow(2.0, data.getBitsPerComponent()) - 1.0 : 1.0)));
        isMasked = isMasked && sample >= double(data.getColorKeyMask().at(2 * i)) && sample <= double(data.getColorKeyMask().at(2 * i + 1));
    }

    // 11.6.4.2: an explicit mask is the shape
    double shape = isMasked ? 0.0 : 1.0;
    std::optional<double> mask;
    if (data.getMaskingType() == PDFImageData::MaskingType::SoftMask)
    {
        const PDFImageData& maskData = image.getMaskData();
        const double value = getDecoded(maskData, getSample(maskData, getColumn(maskData), getRow(maskData), 0), 0, 0.0, 1.0);
        if (image.getMaskType() == PDFDecodedImage::MaskType::Explicit)
        {
            shape = value;
        }
        else
        {
            mask = value;
        }
        for (size_t i = 0; i < maskData.getMatte().size() && value > 0.0; ++i)
        {
            // 11.6.5.2: c' = m + alpha (c - m)
            const double matte = maskData.getMatte()[i];
            color.at(i) = PDFColorComponent(matte + (double(color[i]) - matte) / value);
        }
    }
    elements->push_back(RasterReferenceElement::image(state, shape, getSource(colorSpace, std::move(color)), mask));
}

SceneInterpreter::Elements SceneInterpreter::getElements(const PDFRasterGroup& group, const QPointF& point) const
{
    Elements elements;
    for (const int itemIndex : group.items)
    {
        const PDFRasterItem& item = m_scene.items.at(size_t(itemIndex));
        const RasterReferenceState state = getState(item.state, point);
        const QPointF itemPoint = mapBack(item.matrix, point);
        switch (item.type)
        {
            case PDFRasterItem::Type::Path:
                elements.push_back(getObjectElement(state, item, isInFill(*item.path, itemPoint) ? 1.0 : 0.0, isInStroke(*item.path, QTransform(), item.stroke, itemPoint) ? 1.0 : 0.0, point));
                break;

            case PDFRasterItem::Type::Glyphs:
            {
                // The clip belongs to the text object as a whole (R1 of rastertestreference.h)
                const bool isGroup = item.isTextKnockout && group.kind != PDFRasterGroup::Kind::Text;
                RasterReferenceState glyphState = state;
                glyphState.clip = isGroup ? 1.0 : state.clip;
                Elements glyphs;
                for (const PDFRasterGlyph& glyph : item.glyphs)
                {
                    const double fillShape = isInFill(*glyph.outline, mapBack(glyph.matrix, itemPoint)) ? 1.0 : 0.0;
                    const double strokeShape = isInStroke(*glyph.outline, glyph.matrix, item.stroke, itemPoint) ? 1.0 : 0.0;
                    glyphs.push_back(getObjectElement(glyphState, item, fillShape, strokeShape, point));
                }
                if (isGroup)
                {
                    elements.push_back(RasterReferenceElement::textKnockout(std::move(glyphs), state.clip));
                }
                else
                {
                    elements.insert(elements.end(), glyphs.cbegin(), glyphs.cend());
                }
                break;
            }

            case PDFRasterItem::Type::Image:
            case PDFRasterItem::Type::StencilMask:
                addImage(state, item, point, &elements);
                break;

            case PDFRasterItem::Type::Shading:
                elements.push_back(getPaintElement(state, item.fill, 1.0, false, point));
                break;

            case PDFRasterItem::Type::Group:
            {
                const PDFRasterGroup& child = m_scene.groups.at(size_t(item.group));
                std::optional<RasterColorSpace> space;
                if (child.colorSpace)
                {
                    space = getSpace(child.colorSpace.data());
                }
                elements.push_back(RasterReferenceElement::group(state, child.isolated, child.knockout, getElements(child, point), space));
                break;
            }
        }
    }
    return elements;
}

class RasterSceneTest : public QObject
{
    Q_OBJECT

private slots:
    void paths();
    void strokeParameters();
    void states();
    void noneColors();
    void formsAndGroups();
    void clips();
    void textObjects();
    void glyphRuns_data();
    void glyphRuns();
    void textClips();
    void unbalancedTextObjects();
    void type3Glyphs();
    void softMasks();
    void softMaskInheritance();
    void softMaskResources();
    void invalidSoftMasks_data();
    void invalidSoftMasks();
    void tilingPatterns();
    void uncoloredTilingPatterns();
    void coloredPatternOfNone();
    void patternsInOtherContents();
    void initialStateOfCell();
    void unendedTextOfCellsAndMasks();
    void maskUnderSingularMatrix();
    void colorSpaceOfInheritedGroup();
    void recursivePatterns();
    void shadings();
    void images();
    void invalidImages_data();
    void invalidImages();
    void masksOfImages();
    void optionalContent();
    void directObjects();
    void invalidPaints();
    void extremeColors();
    void singularMatrix();
    void hugeNumbers();
    void limits_data();
    void limits();
    void memoryOfMaskLevel();
    void wrongMatte();
    void defaultCmyk();
    void depth();
    void depthOfCellsAndMasks();
    void nestedPatterns();
    void depthOfSharedObjects();
    void inheritedStates_data();
    void inheritedStates();
    void matricesOfMasks_data();
    void matricesOfMasks();
    void sharedClips_data();
    void sharedClips();
    void sharedTextClips_data();
    void sharedTextClips();
    void defaultColorSpaces();
    void groupDefaults();
    void inheritedPatternOfOtherResources();
    void cellResources_data();
    void cellResources();
    void sharedPaints();
    void unknownIntentOfShading();
    void initialStateOfShadingPattern();
    void stencilMaskOfPattern();
    void clipOfType3Glyph();
    void textInsideOfType3Glyph();
    void sharedPatternMatrices();
    void smallCells();
    void sharedOutlines();
    void textOutOfTextObjects();
    void clipInsideOfText();
    void defaultBackdrop();
    void incompleteObjects();
    void incompleteForms();
    void incompletePlaces();
    void incompleteMasks();
    void incompleteUses();
    void depthOfPaints_data();
    void depthOfPaints();
    void depthOfMaskedText();
    void exactMemory_data();
    void exactMemory();
    void memoryOfImages();
    void memoryLimit_data();
    void memoryLimit();
    void limitBoundaries_data();
    void limitBoundaries();
    void inheritedColors_data();
    void inheritedColors();
    void repeatedSoftMask_data();
    void repeatedSoftMask();
    void repeatedInvalidSoftMask();
    void inheritedColorsOfNestedMasks();
    void fillAndStrokeByPatterns();
    void inlineImages_data();
    void inlineImages();
    void inlineImagesOfColorSpaces();
    void subpaths();
    void groupInsideOfText();
    void matricesOfTextClips();
    void invalidGlyphsOfTextClips();
    void cancellation();
    void appearanceStreams();
    void randomContents();
    void catalogScenes_data();
    void catalogScenes();
    void randomScenes();

private:
    /// The state of an object, which is painted without any gs and ri. The initial intent is RelativeColorimetric (8.6.5.8).
    static PDFRasterState createInitialState();

    /// "Gray 0.5", "RGB 1 0 0", "CMYK 0 0 0 1", "tiling", "shading" or "none"
    static QString describe(const PDFRasterPaint& paint);

    /// The items of the group: a path by the left side of its box in its own space, a glyph as A
    static QString describe(const RecordedScene& recorded, int group);

    /// Everything of the items of the group, also of the groups, soft masks and patterns, which they use: two objects with the same text are
    /// painted the same way
    static QString dump(const PDFRasterScene& scene, int group);

    /// Bytes taken by the objects of the scene
    static size_t getSceneSize(const PDFRasterScene& scene);

    /// The items of the group, in brackets those of the soft mask or of the cell of the item
    static QString describeNested(const RecordedScene& recorded, int group);

    /// The clips from the outer one: a path by its box in its own space [x y width height], with the scale of its matrix
    static QString describeClip(const PDFRasterScene& scene, int clip);

    /// Compares the results of the page group. The color is undefined for the alpha 0.
    static QString compare(const RasterReferenceCompositor::Result& result, const RasterReferenceCompositor::Result& expected, double tolerance);

    static RasterReferenceCompositor createCompositor(const PDFRasterScene& scene, const RasterColorSpace& defaultSpace, const std::vector<QByteArray>& inks);
};

PDFRasterState RasterSceneTest::createInitialState()
{
    PDFRasterState state;
    state.renderingIntent = RenderingIntent::RelativeColorimetric;
    return state;
}

QString RasterSceneTest::describe(const PDFRasterPaint& paint)
{
    switch (paint.type)
    {
        case PDFRasterPaint::Type::None:
            return "none";
        case PDFRasterPaint::Type::Shading:
            return "shading";
        case PDFRasterPaint::Type::Tiling:
            return "tiling";
        default:
            break;
    }

    QStringList texts;
    switch (paint.colorSpace->getColorSpace())
    {
        case PDFAbstractColorSpace::ColorSpace::DeviceGray:
            texts << "Gray";
            break;
        case PDFAbstractColorSpace::ColorSpace::DeviceRGB:
            texts << "RGB";
            break;
        case PDFAbstractColorSpace::ColorSpace::DeviceCMYK:
            texts << "CMYK";
            break;
        default:
            texts << "other";
            break;
    }
    for (size_t i = 0; i < paint.color.size(); ++i)
    {
        texts << QString::number(double(paint.color[i]));
    }
    return texts.join(' ');
}

QString RasterSceneTest::describe(const RecordedScene& recorded, int group)
{
    QStringList texts;
    for (const int index : recorded.scene->groups.at(size_t(group)).items)
    {
        const PDFRasterItem& item = recorded.scene->items.at(size_t(index));
        switch (item.type)
        {
            case PDFRasterItem::Type::Path:
                texts << QString::number(item.path->bounds.left());
                break;
            case PDFRasterItem::Type::Glyphs:
                texts << QString(qsizetype(item.glyphs.size()), QChar('A'));
                break;
            case PDFRasterItem::Type::Group:
                texts << QString(recorded.scene->groups.at(size_t(item.group)).kind == PDFRasterGroup::Kind::Text ? "text(%1)" : "group(%1)").arg(describe(recorded, item.group));
                break;
            default:
                texts << "other";
                break;
        }
    }
    return texts.join(' ');
}

QString RasterSceneTest::dump(const PDFRasterScene& scene, int group)
{
    // The outlines of two fonts are not the same object, also when they have the same shape
    std::vector<const void*> outlines;
    auto getOutline = [&outlines](const PDFRasterGlyph& glyph)
    {
        const auto it = std::find(outlines.cbegin(), outlines.cend(), glyph.outline.get());
        const int index = int(it - outlines.cbegin());
        if (it == outlines.cend())
        {
            outlines.push_back(glyph.outline.get());
        }
        return index;
    };
    for (const PDFRasterItem& item : scene.items)
    {
        std::for_each(item.glyphs.cbegin(), item.glyphs.cend(), getOutline);
    }

    QString text;
    QDebug stream(&text);
    auto dumpGeometry = [&stream](const PDFRasterGeometryPointer& geometry)
    {
        stream << geometry->fillRule << geometry->points;
        for (const PDFRasterGeometry::Element element : geometry->elements)
        {
            stream << int(element);
        }
    };
    auto dumpGlyphs = [&](const std::vector<PDFRasterGlyph>& glyphs)
    {
        for (const PDFRasterGlyph& glyph : glyphs)
        {
            stream << "glyph" << getOutline(glyph) << glyph.matrix;
        }
    };
    auto dumpPaint = [&](const PDFRasterPaint& paint)
    {
        stream << describe(paint);
        if (paint.type == PDFRasterPaint::Type::Color)
        {
            stream << int(paint.colorSpace->getColorSpace());
        }
        if (paint.type == PDFRasterPaint::Type::Tiling)
        {
            const PDFRasterTiling& tiling = scene.tilings.at(size_t(paint.pattern));
            stream << tiling.matrix << tiling.boundingBox << tiling.xStep << tiling.yStep << dump(scene, tiling.cell);
        }
        if (paint.type == PDFRasterPaint::Type::Shading)
        {
            const PDFRasterShading& shading = scene.shadings.at(size_t(paint.pattern));
            stream << paint.pattern << shading.matrix << int(shading.renderingIntent) << int(shading.blackPointCompensation) << shading.isOperator;
        }
    };

    const PDFRasterGroup& source = scene.groups.at(size_t(group));
    stream << "{" << int(source.kind) << source.isolated << source.knockout << (source.colorSpace ? int(source.colorSpace->getColorSpace()) : -1);
    for (const int index : source.items)
    {
        const PDFRasterItem& item = scene.items.at(size_t(index));
        stream << "item" << int(item.type) << item.matrix << item.image << item.isTextKnockout << item.state.fillAlpha << item.state.strokeAlpha << int(item.state.blendMode) << item.state.alphaIsShape
               << item.state.overprint.overprintFilling << item.state.overprint.overprintStroking << item.state.overprint.overprintMode << int(item.state.renderingIntent) << int(item.state.blackPointCompensation)
               << describeClip(scene, item.state.clip) << item.stroke.width << item.stroke.cap << item.stroke.join << item.stroke.miterLimit << item.stroke.dash.getDashArray() << item.stroke.dash.getDashOffset() << item.stroke.isFilledToo;
        dumpPaint(item.fill);
        dumpPaint(item.strokePaint);
        if (item.path)
        {
            dumpGeometry(item.path);
        }
        dumpGlyphs(item.glyphs);
        if (item.state.softMask >= 0)
        {
            stream << "mask" << dump(scene, scene.softMasks.at(size_t(item.state.softMask)).group);
        }
        if (item.group >= 0)
        {
            stream << dump(scene, item.group);
        }
    }
    stream << "}";
    return text;
}

QString RasterSceneTest::describeNested(const RecordedScene& recorded, int group)
{
    const PDFRasterScene& scene = *recorded.scene;
    QStringList texts;
    for (const int index : scene.groups.at(size_t(group)).items)
    {
        const PDFRasterItem& item = scene.items.at(size_t(index));
        QString text = item.group >= 0 ? QString("group(%1)").arg(describeNested(recorded, item.group)) : QString::number(item.path->points.front().x());
        if (item.state.softMask >= 0)
        {
            text += QString("(%1)").arg(describeNested(recorded, scene.softMasks.at(size_t(item.state.softMask)).group));
        }
        if (item.fill.type == PDFRasterPaint::Type::Tiling)
        {
            text += QString("(%1)").arg(describeNested(recorded, scene.tilings.at(size_t(item.fill.pattern)).cell));
        }
        texts << text;
    }
    return texts.join(' ');
}

QString RasterSceneTest::describeClip(const PDFRasterScene& scene, int clip)
{
    QStringList texts;
    for (int index = clip; index != 0; index = scene.clips.at(size_t(index)).parent)
    {
        const PDFRasterClipNode& node = scene.clips.at(size_t(index));
        switch (node.type)
        {
            case PDFRasterClipNode::Type::Path:
            {
                const QRectF& box = node.path->bounds;
                texts.prepend(QString("[%1 %2 %3 %4]%5%6").arg(box.left()).arg(box.top()).arg(box.width()).arg(box.height()).arg(node.path->fillRule == Qt::OddEvenFill ? QString("eo") : QString(),
                              node.matrix.m11() == 1.0 ? QString() : QString("*%1").arg(node.matrix.m11())));
                break;
            }
            case PDFRasterClipNode::Type::Text:
                texts.prepend(QString("text(%1)").arg(node.glyphs.size()));
                break;
            default:
                texts.prepend("everything");
                break;
        }
    }
    return texts.join(' ');
}

void RasterSceneTest::paths()
{
    RasterTestPage page;
    page.add("q 2 0 0 3 10 20 cm 1 0 0 rg 0 1 0 0 K 5 w 1 J 2 j 4 M [3 2] 1 d 0 0 m 10 0 l 10 10 l h 20 20 m 20 30 30 30 30 20 c B* Q ");
    // The second subpath returns to its beginning without h, the third one is a single point
    page.add("0 0 m 10 0 l 0 0 l 5 5 m 5 5 l 7 7 m S ");
    page.add("0 0 m 9 0 l 9 9 l f 0 0 m 0 9 9 9 0 0 c h S");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.scene->groups.size(), size_t(1));
    QCOMPARE(recorded.scene->pageBox, QRectF(0, 0, 200, 200));

    const PDFRasterGroup& group = recorded.scene->groups.front();
    QVERIFY(group.kind == PDFRasterGroup::Kind::Page && group.isolated && !group.knockout && !group.colorSpace);
    QCOMPARE(group.items.size(), size_t(4));

    using Element = PDFRasterGeometry::Element;
    const PDFRasterItem& first = recorded.getItem(0, 0);
    QVERIFY(first.type == PDFRasterItem::Type::Path);
    QCOMPARE(first.matrix, QTransform(2, 0, 0, 3, 10, 20));
    QVERIFY(first.path->elements == std::vector<Element>({ Element::Move, Element::Line, Element::Line, Element::Close, Element::Move, Element::Cubic }));
    QVERIFY(first.path->points == std::vector<QPointF>({ { 0, 0 }, { 10, 0 }, { 10, 10 }, { 20, 20 }, { 20, 30 }, { 30, 30 }, { 30, 20 } }));
    QVERIFY(first.path->fillRule == Qt::OddEvenFill);
    QCOMPARE(first.path->bounds, QRectF(0, 0, 30, 30));
    QCOMPARE(describe(first.fill), QString("RGB 1 0 0"));
    QCOMPARE(describe(first.strokePaint), QString("CMYK 0 1 0 0"));
    QCOMPARE(first.stroke.width, 5.0);
    QVERIFY(first.stroke.cap == Qt::RoundCap && first.stroke.join == Qt::BevelJoin);
    QCOMPARE(first.stroke.miterLimit, 4.0);
    QVERIFY(first.stroke.dash == PDFLineDashPattern({ 3.0, 2.0 }, 1.0));
    QVERIFY(first.stroke.isFilledToo);

    const PDFRasterItem& second = recorded.getItem(0, 1);
    QCOMPARE(second.matrix, QTransform());
    QCOMPARE(describe(second.fill), QString("none"));
    QCOMPARE(describe(second.strokePaint), QString("Gray 0"));
    QCOMPARE(second.stroke.width, 1.0);
    QVERIFY(second.stroke.cap == Qt::FlatCap && second.stroke.join == Qt::SvgMiterJoin && second.stroke.miterLimit == 10.0 && second.stroke.dash.isSolid());
    QVERIFY(!second.stroke.isFilledToo);
    // 8.5.3.2: the open subpath has two caps and no join, so its end is not the same point as its beginning
    QVERIFY(second.path->elements == std::vector<Element>({ Element::Move, Element::Line, Element::Line, Element::Move, Element::Line }));
    QVERIFY(second.path->points[2] != QPointF(0, 0) && QLineF(second.path->points[2], QPointF(0, 0)).length() < 1e-6);
    QVERIFY(second.path->points[4] != QPointF(5, 5) && QLineF(second.path->points[4], QPointF(5, 5)).length() < 1e-6);

    const PDFRasterItem& third = recorded.getItem(0, 2);
    QCOMPARE(describe(third.fill), QString("Gray 0"));
    QCOMPARE(describe(third.strokePaint), QString("none"));
    QVERIFY(third.path->fillRule == Qt::WindingFill);

    // A curve, which ends at the beginning, is joined there by h
    QVERIFY(recorded.getItem(0, 3).path->elements == std::vector<Element>({ Element::Move, Element::Cubic, Element::Close }));
}

void RasterSceneTest::strokeParameters()
{
    // A dash array of zeros is no dash (8.4.3.6), a phase is kept in the units of the user space
    RasterTestPage page;
    page.add("[0 0] 0 d 0 0 m 9 0 l S [0 4] 3 d 0 0 m 9 0 l S [1 2 3] 0 d 0 0 m 9 0 l S 0 w 0 0 m 9 0 l S [-3 5] 0 d 0 0 m 9 0 l S ");
    const QByteArray large = "1" + QByteArray(308, '0');
    page.add("[" + large + " " + large + "] 0 d 0 0 m 9 0 l S [0.25] 0 d 0 0 m 9 0 l S");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->items.size(), size_t(7));
    QVERIFY(recorded.getItem(0, 4).stroke.dash == PDFLineDashPattern({ 0.0, 5.0 }, 0.0));
    QVERIFY(recorded.getItem(0, 6).stroke.dash == PDFLineDashPattern({ 0.25, 0.25 }, 0.0));
    QVERIFY(recorded.getItem(0, 5).stroke.dash.isSolid());     // The length of the pattern overflows
    QVERIFY(recorded.getItem(0, 0).stroke.dash.isSolid());
    QVERIFY(recorded.getItem(0, 1).stroke.dash == PDFLineDashPattern({ 0.0, 4.0 }, 3.0));
    QVERIFY(recorded.getItem(0, 2).stroke.dash.getDashArray() == std::vector<PDFReal>({ 1.0, 2.0, 3.0, 1.0, 2.0, 3.0 }));
    QCOMPARE(recorded.getItem(0, 3).stroke.width, 0.0);
}

void RasterSceneTest::states()
{
    RasterTestPage page;
    const QByteArray all = page.addState("/ca 0.25 /CA 0.75 /BM /Multiply /AIS true /OP true /op false /OPM 1 /RI /Saturation /UseBlackPtComp /ON");
    const QByteArray limits = page.addState("/ca 7 /CA -1 /BM /Compatible /AIS false /RI /Unknown /OPM 0");
    page.add("0 0 9 9 re f q " + all + " gs 0 0 9 9 re f " + limits + " gs 0 0 9 9 re f Q 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->items.size(), size_t(4));

    const PDFRasterState initial = createInitialState();
    QVERIFY(recorded.getItem(0, 0).state == initial);
    QVERIFY(recorded.getItem(0, 3).state == initial);

    PDFRasterState state;
    state.fillAlpha = 0.25;
    state.strokeAlpha = 0.75;
    state.blendMode = BlendMode::Multiply;
    state.alphaIsShape = true;
    state.overprint.overprintStroking = true;
    state.overprint.overprintMode = 1;
    state.renderingIntent = RenderingIntent::Saturation;
    state.blackPointCompensation = BlackPointCompensationMode::ON;
    QVERIFY(recorded.getItem(0, 1).state == state);

    // The constants are limited to 0 - 1, Compatible is Normal (Table 134), an unknown intent is RelativeColorimetric (8.6.5.8)
    state.fillAlpha = 1.0;
    state.strokeAlpha = 0.0;
    state.blendMode = BlendMode::Normal;
    state.alphaIsShape = false;
    state.overprint.overprintMode = 0;
    state.renderingIntent = RenderingIntent::RelativeColorimetric;
    QVERIFY(recorded.getItem(0, 2).state == state);
}

void RasterSceneTest::noneColors()
{
    // 8.6.6.4: nothing is painted by /None, but the other part of the object is
    RasterTestPage page;
    const QByteArray none = page.addColorSpace(RasterTestPage::createSeparation("None", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0, 0, 1 }));
    page.add(none + " cs 1 scn 0 0 9 9 re f 0 0 9 9 re B " + none + " CS 1 SCN 0 0 9 9 re B BT " + page.addOutlineFont() + " 9 Tf 2 Tr (AA) Tj ET BI /IM true /W 8 /H 1 /BPC 1 ID \x55 EI");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->items.size(), size_t(1));
    QCOMPARE(describe(recorded.getItem(0, 0).fill), QString("none"));
    QCOMPARE(describe(recorded.getItem(0, 0).strokePaint), QString("Gray 0"));
}

void RasterSceneTest::formsAndGroups()
{
    RasterTestPage page;
    page.setGroup("/CS /DeviceCMYK /K true /I false");
    const QByteArray state = page.addState("/ca 0.5 /CA 0.25 /BM /Screen /AIS true /op true /RI /Saturation");
    const QByteArray box = "10 10 20 20 re f ";
    const QByteArray form = page.addForm(box);
    const QByteArray other = page.addForm(box, "/Group << /S /Other /I true >>");
    const QByteArray isolated = page.addGroup("1 0 0 rg " + box + "S " + form + " Do", true, false, "/DeviceGray", "/Matrix [2 0 0 2 0 0]", QRectF(0, 0, 50, 50));
    const QByteArray nonIsolated = page.addGroup(isolated + " Do", false, true, "/DeviceGray");
    const QByteArray invalid = page.addGroup(box, true, false, "/Pattern");
    const QByteArray empty = page.addGroup("0 0 9 9 re n", true, false);
    page.add(form + " Do " + other + " Do " + empty + " Do q " + state + " gs 5 5 100 100 re W n " + nonIsolated + " Do Q " + invalid + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 1);    // The color space Pattern
    const PDFRasterScene& scene = *recorded.scene;

    // The page: always isolated (11.4.7), so its /CS is used
    const PDFRasterGroup& pageGroup = scene.groups.front();
    QVERIFY(pageGroup.isolated && pageGroup.knockout);
    QVERIFY(pageGroup.colorSpace && pageGroup.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceCMYK);

    // The two forms without a transparency group leave only their objects (11.6.6), the empty group nothing
    QCOMPARE(pageGroup.items.size(), size_t(4));
    QVERIFY(recorded.getItem(0, 0).type == PDFRasterItem::Type::Path);
    QVERIFY(recorded.getItem(0, 1).type == PDFRasterItem::Type::Path);
    QCOMPARE(scene.groups.size(), size_t(4));

    // The parameters and the clip of the moment of Do are those of the group
    const PDFRasterItem& outerItem = recorded.getItem(0, 2);
    QVERIFY(outerItem.type == PDFRasterItem::Type::Group);
    QVERIFY(outerItem.state.fillAlpha == 0.5 && outerItem.state.blendMode == BlendMode::Screen && outerItem.state.alphaIsShape && outerItem.state.renderingIntent == RenderingIntent::Saturation);
    QCOMPARE(describeClip(scene, outerItem.state.clip), QString("[5 5 100 100]"));

    // A non-isolated group inherits the color space (Table 145)
    const PDFRasterGroup& outer = scene.groups.at(size_t(outerItem.group));
    QVERIFY(outer.kind == PDFRasterGroup::Kind::Form && !outer.isolated && outer.knockout && !outer.colorSpace);
    QCOMPARE(outer.items.size(), size_t(1));

    // Do resets only the blend mode, the alphas and the soft mask, the rest is inherited (11.6.6). The clips begin in the group.
    const PDFRasterItem& innerItem = recorded.getItem(size_t(outerItem.group), 0);
    PDFRasterState inherited = createInitialState();
    inherited.alphaIsShape = true;
    inherited.overprint.overprintFilling = true;
    inherited.renderingIntent = RenderingIntent::Saturation;
    inherited.clip = innerItem.state.clip;
    QVERIFY(innerItem.state == inherited);
    QCOMPARE(describeClip(scene, innerItem.state.clip), QString("[0 0 200 200]"));   // /BBox of the outer group

    const PDFRasterGroup& inner = scene.groups.at(size_t(innerItem.group));
    QVERIFY(inner.isolated && !inner.knockout && inner.colorSpace && inner.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceGray);
    QCOMPARE(inner.items.size(), size_t(2));
    const PDFRasterItem& object = recorded.getItem(size_t(innerItem.group), 0);
    QCOMPARE(object.matrix, QTransform(2, 0, 0, 2, 0, 0));
    QCOMPARE(describeClip(scene, object.state.clip), QString("[0 0 50 50]*2"));
    // The nested form without a group inherits the color, its /BBox is one more clip
    const PDFRasterItem& nested = recorded.getItem(size_t(innerItem.group), 1);
    QCOMPARE(describe(nested.fill), QString("RGB 1 0 0"));
    QCOMPARE(describeClip(scene, nested.state.clip), QString("[0 0 50 50]*2 [0 0 200 200]*2"));

    // A refused color space is that of the parent
    QVERIFY(!scene.groups.at(size_t(recorded.getItem(0, 3).group)).colorSpace);
    QVERIFY(recorded.getItem(0, 3).state == createInitialState());
}

void RasterSceneTest::clips()
{
    RasterTestPage page;
    page.add("q 0 0 50 50 re W n 1 1 2 2 re f q 10 10 20 20 re W* n 1 1 2 2 re f 10 10 20 20 re W* n 1 1 2 2 re f Q 1 1 2 2 re f "    // 0 - 3
             "10 10 20 20 re W* n 1 1 2 2 re f Q 1 1 2 2 re f "         // 4, 5
             "q 60 60 20 20 re W S 1 1 2 2 re f Q "                     // 6, 7
             "q 5 5 m W n 1 1 2 2 re f 0 0 9 9 re W n 1 1 2 2 re f Q "  // 8, 9
             "q 5 5 0 10 re W n 1 1 2 2 re f Q "                        // 10
             "q 77 77 1 1 re W n Q");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;

    QStringList clips;
    std::vector<int> indices;
    for (const int item : scene.groups.front().items)
    {
        indices.push_back(scene.items[size_t(item)].state.clip);
        clips << describeClip(scene, indices.back());
    }
    const QString outer = "[0 0 50 50]";
    const QString inner = "[0 0 50 50] [10 10 20 20]eo";
    QCOMPARE(clips, QStringList({ outer, inner, inner, outer, inner, "", "", "[60 60 20 20]", "everything", "everything", "everything" }));

    // The same clip is one node: after another one, and after Q again. The root, three paths and the empty clip; the unused clip is gone.
    QCOMPARE(indices[1], indices[2]);
    QCOMPARE(indices[1], indices[4]);
    QCOMPARE(scene.clips.size(), size_t(5));
}

void RasterSceneTest::textObjects()
{
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray noKnockout = page.addState("/TK false");
    const QByteArray alpha = page.addState("/ca 0.5 /TK false");
    page.add("BT " + font + " 10 Tf 1 0 0 1 20 30 Tm (AA) Tj 3 Tc (A) Tj " + font + " 20 Tf (A) Tj ET ");      // 0
    page.add("q 0 0 99 99 re W n BT " + font + " 10 Tf (A) Tj 1 0 0 rg (AA) Tj " + alpha + " gs (A) Tj ET Q ");  // 1
    page.add("q " + noKnockout + " gs BT " + font + " 10 Tf (A) Tj 1 0 0 rg (AA) Tj ET Q ");                     // 2, 3
    page.add("BT " + font + " 10 Tf 3 Tr (A) Tj 2 Tr (A) Tj ET ");                                               // 4
    page.add("BT ET");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(5));

    // One run: the position, the spacing and the size are not a change of the paint and of the state
    const PDFRasterItem& run = recorded.getItem(0, 0);
    QVERIFY(run.type == PDFRasterItem::Type::Glyphs && run.isTextKnockout);
    QCOMPARE(run.glyphs.size(), size_t(4));
    QVERIFY(run.glyphs[0].outline == run.glyphs[1].outline && run.glyphs[0].outline == run.glyphs[2].outline);
    // The glyph A is the unit square, its advance is 1
    const std::vector<QRectF> squares = { QRectF(20, 30, 10, 10), QRectF(30, 30, 10, 10), QRectF(40, 30, 10, 10), QRectF(53, 30, 20, 20) };
    for (size_t i = 0; i < squares.size(); ++i)
    {
        const QRectF square = (run.glyphs[i].matrix * run.matrix).mapRect(run.glyphs[i].outline->bounds);
        QVERIFY2(QLineF(square.topLeft(), squares[i].topLeft()).length() < 1e-3 && QLineF(square.bottomRight(), squares[i].bottomRight()).length() < 1e-3, qPrintable(QString("%1: %2 %3 %4 %5").arg(i).arg(square.x()).arg(square.y()).arg(square.width()).arg(square.height())));
    }

    // 9.3.8: more paints and the knockout, which is taken at BT: a group painted by Normal and 1, the clip is only there
    const PDFRasterItem& textItem = recorded.getItem(0, 1);
    QVERIFY(textItem.type == PDFRasterItem::Type::Group);
    QCOMPARE(describeClip(scene, textItem.state.clip), QString("[0 0 99 99]"));
    PDFRasterState textState;
    textState.clip = textItem.state.clip;
    QVERIFY(textItem.state == textState);
    const PDFRasterGroup& text = scene.groups.at(size_t(textItem.group));
    QVERIFY(text.kind == PDFRasterGroup::Kind::Text && text.knockout && !text.isolated && !text.colorSpace);
    QCOMPARE(text.items.size(), size_t(3));
    const std::vector<size_t> glyphCounts = { 1, 2, 1 };
    const std::vector<PDFReal> alphas = { 1.0, 1.0, 0.5 };
    for (size_t i = 0; i < text.items.size(); ++i)
    {
        const PDFRasterItem& item = recorded.getItem(size_t(textItem.group), i);
        QCOMPARE(item.glyphs.size(), glyphCounts[i]);
        QCOMPARE(item.state.fillAlpha, alphas[i]);
        QCOMPARE(item.state.clip, 0);
        QVERIFY(item.isTextKnockout);
        QCOMPARE(describe(item.fill), i == 0 ? QString("Gray 0") : QString("RGB 1 0 0"));
    }

    // Without the knockout, the runs are elements of the parent
    for (size_t i = 2; i < 4; ++i)
    {
        QVERIFY(recorded.getItem(0, i).type == PDFRasterItem::Type::Glyphs && !recorded.getItem(0, i).isTextKnockout);
    }

    // The mode 3 paints nothing, the mode 2 is one object
    const PDFRasterItem& both = recorded.getItem(0, 4);
    QCOMPARE(both.glyphs.size(), size_t(1));
    QCOMPARE(describe(both.fill), QString("Gray 0"));
    QCOMPARE(describe(both.strokePaint), QString("Gray 0"));
    QVERIFY(both.stroke.isFilledToo);
}

void RasterSceneTest::glyphRuns_data()
{
    QTest::addColumn<QByteArray>("before");
    QTest::addColumn<QByteArray>("between");
    QTest::addColumn<bool>("isOneRun");

    const QByteArray stroke = "2 Tr 0 1 0 RG 3 w [2 1] 0 d ";
    QTest::newRow("nothing") << QByteArray() << QByteArray() << true;
    QTest::newRow("position") << stroke << QByteArray("5 5 Td 2 Tc 3 Tw 50 Tz 4 Ts 7 TL T* 1 0 0 1 9 9 Tm") << true;
    // The value is the same again
    QTest::newRow("same state") << stroke << QByteArray("5 w 3 w 1 g 0 g [] 0 d [2 1] 0 d /ALPHA gs /OPAQUE gs") << true;
    QTest::newRow("line of a filled text") << QByteArray() << QByteArray("5 w 1 J 1 j 3 M [3] 0 d 1 0 0 RG") << true;
    QTest::newRow("fill color") << stroke << QByteArray("0.5 g") << false;
    QTest::newRow("fill color space") << stroke << QByteArray("0 0 0 rg") << false;
    QTest::newRow("same value in another space") << stroke << QByteArray("/CALGRAY cs 0 scn") << false;
    QTest::newRow("stroke color") << stroke << QByteArray("0 1 1 RG") << false;
    QTest::newRow("line width") << stroke << QByteArray("5 w") << false;
    QTest::newRow("line cap") << stroke << QByteArray("1 J") << false;
    QTest::newRow("line join") << stroke << QByteArray("1 j") << false;
    QTest::newRow("miter limit") << stroke << QByteArray("5 M") << false;
    QTest::newRow("dash") << stroke << QByteArray("[2 2] 0 d") << false;
    QTest::newRow("dash phase") << stroke << QByteArray("[2 1] 1 d") << false;
    QTest::newRow("fill only") << stroke << QByteArray("0 Tr") << false;
    QTest::newRow("stroke only") << stroke << QByteArray("1 Tr") << false;
    QTest::newRow("alpha") << stroke << QByteArray("/ALPHA gs") << false;
    QTest::newRow("intent") << stroke << QByteArray("/Saturation ri") << false;
    QTest::newRow("matrix") << stroke << QByteArray("1 0 0 1 5 5 cm") << false;
    QTest::newRow("pattern") << QByteArray("/Pattern cs /FIRST scn") << QByteArray("/SECOND scn") << false;
    QTest::newRow("kind of the paint") << QByteArray("/Pattern cs /FIRST scn") << QByteArray("/SHADING scn") << false;
    // The space of a name is one object, whenever it is selected
    QTest::newRow("same color space") << QByteArray("/CALGRAY cs 0 scn") << QByteArray("/CALGRAY cs 0 scn") << true;
    QTest::newRow("same pattern") << QByteArray("/Pattern cs /FIRST scn") << QByteArray("/SECOND scn /FIRST scn") << true;
    QTest::newRow("path") << QByteArray() << QByteArray("0 0 9 9 re f") << false;
    QTest::newRow("clip") << QByteArray() << QByteArray("0 0 9 9 re W n") << false;
    QTest::newRow("soft mask") << QByteArray() << QByteArray("/MASK gs") << false;
    // Only the stroke is painted in both, but a thin stroke of the first one is not widened (PDFDeviceGeometry)
    QTest::newRow("stroke of a filled text") << QByteArray("/NONE cs 1 scn 2 Tr") << QByteArray("1 Tr") << false;
    // The parameters of a line that is not painted
    QTest::newRow("line of a stroke without a color") << QByteArray("/NONE CS 1 SCN 2 Tr") << QByteArray("5 w 1 J") << true;
    QTest::newRow("nothing painted between") << QByteArray() << QByteArray("3 Tr (A) Tj 0 Tr") << true;
}

void RasterSceneTest::glyphRuns()
{
    // Two strings of one text object: glyphs of the same paint and state are one item
    QFETCH(QByteArray, before);
    QFETCH(QByteArray, between);
    QFETCH(bool, isOneRun);

    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray content = "BT " + font + " 10 Tf " + before + " (A) Tj " + between + " (A) Tj ET";
    const std::vector<std::pair<QByteArray, QByteArray>> names = {
        { "/CALGRAY", page.addColorSpace("[/CalGray << /WhitePoint [0.95 1 1.09] >>]") }, { "/ALPHA", page.addState("/ca 0.5") }, { "/OPAQUE", page.addState("/ca 1") },
        { "/FIRST", page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) }, { "/SECOND", page.addTilingPattern("0 0 1 2 re f", QRectF(0, 0, 2, 2), 2, 2) },
        { "/MASK", page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false))) },
        { "/NONE", page.addColorSpace(RasterTestPage::createSeparation("None", "/DeviceGray", { 1 }, { 0 })) },
        { "/SHADING", page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 })) } };
    QByteArray named = content;
    for (const auto& [name, resource] : names)
    {
        named.replace(name, resource);
    }
    page.add(named);
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));

    const QString text = describe(recorded, 0);
    QVERIFY2(isOneRun ? text == "AA" : text == "text(A A)" || text == "text(A 0 A)", qPrintable(text));
}

void RasterSceneTest::extremeColors()
{
    // A number out of the range of a float, the color is the nearest one of the space
    RasterTestPage page;
    const QByteArray large = "1" + QByteArray(200, '0');
    page.add(large + " g 0 0 9 9 re f -" + large + " 0 0.5 rg 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(describe(recorded.getItem(0, 0).fill), QString("Gray 1e+06"));
    QCOMPARE(describe(recorded.getItem(0, 1).fill), QString("RGB -1e+06 0 0.5"));
}

void RasterSceneTest::directObjects()
{
    // Resources written directly in the dictionaries have no reference, by which they could be found again
    RasterTestPage page;
    const QByteArray shadingText = "<< /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) + " >>";
    const QByteArray shading = page.addResource("Shading", shadingText);
    const QByteArray pattern = page.addResource("Pattern", "<< /PatternType 2 /Shading " + shadingText + " /ExtGState << /LW 3 >> >>");
    page.add(shading + " sh /Pattern cs " + pattern + " scn 0 0 9 9 re f 0 0 9 9 re f");
    // A pattern without /Resources finds the names in the content, in which it is painted (NOTES.txt 7.8.3)
    const QByteArray width = page.addState("/LW 7");
    const QByteArray tiling = page.addResource("Pattern", page.addStream("/PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 5 5] /XStep 5 /YStep 5", width + " gs 0 0 9 9 re S"));
    page.add(" " + tiling + " scn 0 0 9 9 re f");
    // A group without /S is tolerated, a wrong one is a form
    const QByteArray group = page.addForm("0 0 9 9 re f", "/Group << /K true >>");
    const QByteArray form = page.addForm("0 0 9 9 re f", "/Group << /S 5 >>");
    page.add(" 0 g " + group + " Do " + form + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;

    QCOMPARE(scene.groups.front().items.size(), size_t(6));
    QCOMPARE(scene.shadings.size(), size_t(2));
    QCOMPARE(recorded.getItem(0, 1).fill.pattern, recorded.getItem(0, 2).fill.pattern);
    const PDFRasterTiling& cell = scene.tilings.at(size_t(recorded.getItem(0, 3).fill.pattern));
    QCOMPARE(recorded.getItem(size_t(cell.cell), 0).stroke.width, 7.0);
    QVERIFY(recorded.getItem(0, 4).type == PDFRasterItem::Type::Group && scene.groups.at(size_t(recorded.getItem(0, 4).group)).knockout);
    QVERIFY(recorded.getItem(0, 5).type == PDFRasterItem::Type::Path);
}

void RasterSceneTest::invalidPaints()
{
    // The object with a wrong paint is left out, the content goes on
    RasterTestPage page;
    const QByteArray larger = "1" + QByteArray(200, '0');
    const QByteArray shading = page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }), "/Matrix [" + larger + " 0 0 " + larger + " 0 0]");
    const QByteArray form = page.addForm("/Pattern cs " + shading + " scn 0 0 9 9 re f", "/Matrix [" + larger + " 0 0 " + larger + " 0 0]");
    const QByteArray broken = page.addMaskState(page.createSoftMask("Alpha", page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 9 9] /Filter /LZWDecode", "\xFF\xFF\xFF"))));
    page.add("/Pattern cs 1 0 9 9 re f " + form + " Do 0 g " + broken + " gs 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 2);
    QCOMPARE(recorded.errors.front(), QString("Invalid pattern."));
    QCOMPARE(describe(recorded, 0), QString("2"));
    QCOMPARE(recorded.getItem(0, 0).state.softMask, -1);
}

void RasterSceneTest::textClips()
{
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    page.add("q 0 0 99 99 re W n BT " + font + " 10 Tf 5 Tr 2 0 0 2 20 30 Tm (A) Tj 7 Tr (A) Tj ET 0 0 9 9 re f Q ");
    page.add("BT " + font + " 10 Tf 7 Tr ( ) Tj ET 0 0 9 9 re f ");
    for (const QByteArray& position : { "1", "1", "2" })
    {
        page.add("q BT " + font + " 10 Tf 7 Tr " + position + " 0 Td (A) Tj ET 0 0 9 9 re f Q ");
    }
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.items.size(), size_t(6));
    QCOMPARE(recorded.getItem(0, 3).state.clip, recorded.getItem(0, 4).state.clip);
    QVERIFY(recorded.getItem(0, 5).state.clip != recorded.getItem(0, 4).state.clip);

    // 9.3.6: the glyphs clip from the end of the text object, they are not clipped by themselves
    QVERIFY(recorded.getItem(0, 0).type == PDFRasterItem::Type::Glyphs);
    QCOMPARE(describe(recorded.getItem(0, 0).strokePaint), QString("Gray 0"));
    QCOMPARE(describeClip(scene, recorded.getItem(0, 0).state.clip), QString("[0 0 99 99]"));
    QCOMPARE(describeClip(scene, recorded.getItem(0, 1).state.clip), QString("[0 0 99 99] text(2)"));
    const PDFRasterClipNode& node = scene.clips.at(size_t(recorded.getItem(0, 1).state.clip));
    const QRectF square = (node.glyphs[1].matrix * node.matrix).mapRect(node.glyphs[1].outline->bounds);
    QVERIFY(QLineF(square.topLeft(), QPointF(40, 30)).length() < 1e-3 && QLineF(square.bottomRight(), QPointF(60, 50)).length() < 1e-3);

    // A text without outlines does not clip
    QCOMPARE(recorded.getItem(0, 2).state.clip, 0);
}

void RasterSceneTest::unbalancedTextObjects()
{
    // The groups stay nested in the right way, whatever is done with BT and ET. The rectangles are at x = 1, 2, ...
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray text = " BT " + font + " 10 Tf 0 g (A) Tj 1 g (A) Tj ";
    const QByteArray open = page.addGroup(text, true, false);
    const QByteArray close = page.addGroup("1 0 9 9 re f ET 2 0 9 9 re f", true, false);
    page.add(open + " Do 3 0 9 9 re f ET ET ");
    page.add(text + close + " Do 4 0 9 9 re f ");
    page.add(text + "BT ET 5 0 9 9 re f ET ");
    // A glyph, whose content ends a text object, which is ended already, does not end the text it belongs to
    page.add("BT " + page.addType3Font({ "1 0 d0 " + open + " Do ET 7 0 1 1 re f" }) + " 1 Tf (A) Tj 8 0 9 9 re f ET 9 0 9 9 re f ");
    page.add(text);
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY(!recorded.errors.isEmpty());

    // The first ET belongs to the text object of the form. The form after it ends the second text object, so the rectangle 4 is
    // out of it. The rectangle 5 is between the two ET of the third one.
    QCOMPARE(describe(recorded, 0), QString("group(text(A A)) 3 text(A A group(1 2)) 4 text(A A 5) text(group(group(text(A A)) 7) 8) 9 text(A A)"));
}

void RasterSceneTest::type3Glyphs()
{
    RasterTestPage page;
    const QByteArray font = page.addType3Font({ "1 0 d0 1 0 0 rg 0 0 1 1 re f",
                                                "1 0 0 0 1 1 d1 0 1 0 rg 0 0 1 1 re f 0 0 2 1 re f",
                                                "1 0 d0 q 0 0 1 1 re W n 0 0 3 1 re f Q",
                                                "1 0 d0",
                                                "1 0 d0 q 0 0 1 1 re W n 0 0 4 1 re f Q 0 0 5 1 re f" });
    const QByteArray state = page.addState("/ca 0.5");
    const QByteArray noKnockout = page.addState("/TK false");
    page.add("0 0 1 rg q 0 0 99 99 re W n BT " + font + " 10 Tf (A) Tj ET Q ");          // 0
    page.add("q " + state + " gs 0 0 99 99 re W n BT " + font + " 10 Tf (BD) Tj ET Q "); // 1
    page.add("q 0 0 99 99 re W n BT " + font + " 10 Tf (C) Tj ET Q ");                   // 2
    page.add("q 0 0 99 99 re W n BT " + font + " 10 Tf (EA) Tj ET Q ");                  // 3
    page.add("q " + noKnockout + " gs BT " + font + " 10 Tf (BA) Tj ET Q ");             // 4, 5
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(6));

    // d0: the glyph has its own color. One object needs no group.
    const PDFRasterItem& colored = recorded.getItem(0, 0);
    QVERIFY(colored.type == PDFRasterItem::Type::Path);
    QCOMPARE(describe(colored.fill), QString("RGB 1 0 0"));
    QCOMPARE(colored.matrix, QTransform(10, 0, 0, 10, 0, 0));
    QCOMPARE(describeClip(scene, colored.state.clip), QString("[0 0 99 99]"));

    // d1: the color operators are ignored (8.6.8). Two objects are one element of the text (9.3.8): a group painted by Normal and 1,
    // the alpha belongs to the objects. The second glyph paints nothing.
    const PDFRasterItem& uncolored = recorded.getItem(0, 1);
    QVERIFY(uncolored.type == PDFRasterItem::Type::Group);
    PDFRasterState groupState;
    groupState.clip = uncolored.state.clip;
    QVERIFY(uncolored.state == groupState);
    QCOMPARE(describeClip(scene, uncolored.state.clip), QString("[0 0 99 99]"));
    const PDFRasterGroup& glyph = scene.groups.at(size_t(uncolored.group));
    QVERIFY(glyph.kind == PDFRasterGroup::Kind::Form && !glyph.isolated && !glyph.knockout);
    QCOMPARE(glyph.items.size(), size_t(2));
    for (size_t i = 0; i < 2; ++i)
    {
        const PDFRasterItem& item = recorded.getItem(size_t(uncolored.group), i);
        QCOMPARE(describe(item.fill), QString("RGB 0 0 1"));
        QCOMPARE(item.state.fillAlpha, 0.5);
        QCOMPARE(item.state.clip, 0);
    }

    // The clip of the glyph continues the one of the text, when there is no group
    QCOMPARE(describeClip(scene, recorded.getItem(0, 2).state.clip), QString("[0 0 99 99] [0 0 1 1]*10"));

    // Text of two glyphs, the first one has a clip inside: the clip of the text is only in the item of the text
    const PDFRasterItem& text = recorded.getItem(0, 3);
    QVERIFY(scene.groups.at(size_t(text.group)).kind == PDFRasterGroup::Kind::Text);
    QCOMPARE(describeClip(scene, text.state.clip), QString("[0 0 99 99]"));
    const PDFRasterItem& clippedGlyph = recorded.getItem(size_t(text.group), 0);
    QVERIFY(clippedGlyph.type == PDFRasterItem::Type::Group && clippedGlyph.state.clip == 0);
    QCOMPARE(describeClip(scene, recorded.getItem(size_t(clippedGlyph.group), 0).state.clip), QString("[0 0 1 1]*10"));
    QCOMPARE(recorded.getItem(size_t(clippedGlyph.group), 1).state.clip, 0);
    QCOMPARE(recorded.getItem(size_t(text.group), 1).state.clip, 0);

    // 9.3.8: a glyph is one elementary object without the knockout too
    QVERIFY(recorded.getItem(0, 4).type == PDFRasterItem::Type::Group);
    QVERIFY(recorded.getItem(0, 5).type == PDFRasterItem::Type::Path);
}

void RasterSceneTest::softMasks()
{
    RasterTestPage page;
    const QByteArray group = page.addGroup("1 g 0 0 9 9 re f", false, true, "/DeviceRGB", "/Matrix [1 0 0 1 5 0]", QRectF(0, 0, 20, 20));
    const QByteArray luminosity = page.addMaskState(page.createSoftMask("Luminosity", group, "/BC [0.25 0.5 0.75] /TR " + RasterTestPage::createExponentialFunction({ 1 }, { 0 })));
    const QByteArray alpha = page.addState("/ca 0.5 /BM /Multiply /SMask " + page.createSoftMask("Alpha", group, "/BC [1 1 1] /TR /Identity"));
    const QByteArray none = page.addState("/SMask /None");
    const QByteArray image = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, "/SMask " + page.addImageObject({ 1, 1, 8, "/DeviceGray", { 128 }, QByteArray() }) });
    const QByteArray keyed = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, "/Mask [0 0]" });
    const QByteArray plain = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    page.add("q 2 0 0 2 0 0 cm " + luminosity + " gs 1 0 0 1 7 7 cm 0 0 9 9 re f q " + none + " gs 0 0 9 9 re f Q 0 0 9 9 re f Q ");      // 0 - 2
    page.add("q 2 0 0 2 0 0 cm " + luminosity + " gs 0 0 9 9 re f Q " + luminosity + " gs 0 0 9 9 re f ");                              // 3, 4
    page.add(alpha + " gs 0 0 9 9 re f " + image + " Do " + keyed + " Do " + plain + " Do");                                           // 5 - 8
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;

    std::vector<int> masks;
    for (const int item : scene.groups.front().items)
    {
        masks.push_back(scene.items[size_t(item)].state.softMask);
    }
    // The same mask with the same matrix is one object, also after Q; another matrix is another one. Any mask of an image
    // is used in place of it (11.6.4.3).
    QVERIFY(masks == std::vector<int>({ 0, -1, 0, 0, 1, 2, -1, -1, 2 }));
    QCOMPARE(scene.softMasks.size(), size_t(3));

    const PDFRasterSoftMask& first = scene.softMasks[0];
    QVERIFY(first.type == PDFRasterSoftMask::Type::Luminosity);
    QCOMPARE(first.backdrop.size(), size_t(3));
    QVERIFY(first.backdrop[0] == 0.25f && first.backdrop[1] == 0.5f && first.backdrop[2] == 0.75f);
    const PDFReal input = 0.25;
    PDFReal output = 0.0;
    QVERIFY(first.transferFunction && first.transferFunction->apply(&input, &input + 1, &output, &output + 1));
    QCOMPARE(output, 0.75);

    // The matrix of the moment of gs, then that of the form (11.6.5.1); the parameters of the transparency are initial ones, also
    // those set by the same gs. /CS is used in a non-isolated group, because it has no parent.
    const PDFRasterGroup& maskGroup = scene.groups.at(size_t(first.group));
    QVERIFY(maskGroup.kind == PDFRasterGroup::Kind::SoftMask && !maskGroup.isolated && maskGroup.knockout);
    QVERIFY(maskGroup.colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceRGB);
    QCOMPARE(recorded.getItem(size_t(first.group), 0).matrix, QTransform(2, 0, 0, 2, 10, 0));
    QCOMPARE(describeClip(scene, recorded.getItem(size_t(first.group), 0).state.clip), QString("[0 0 20 20]*2"));
    QCOMPARE(recorded.getItem(size_t(scene.softMasks[1].group), 0).matrix, QTransform(1, 0, 0, 1, 5, 0));
    const PDFRasterSoftMask& third = scene.softMasks[2];
    QVERIFY(third.type == PDFRasterSoftMask::Type::Alpha && third.backdrop.empty());
    PDFRasterState objectState = createInitialState();
    objectState.clip = recorded.getItem(size_t(third.group), 0).state.clip;
    QVERIFY(recorded.getItem(size_t(third.group), 0).state == objectState);
}

void RasterSceneTest::softMaskInheritance()
{
    // 11.6.6: the content of the mask inherits the rest of the graphic state of the moment of gs
    RasterTestPage page;
    const QByteArray inherited = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false)));
    const QByteArray own = page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0.5 g 0 0 9 9 re f", true, false)));
    const QByteArray stroked = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 0 RG 0 0 9 9 re S", true, false)));
    // A mask, whose content uses a mask, which inherits the color
    const QByteArray outer = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(inherited + " gs 0 0 1 0 k 0 0 9 9 re f", true, false)));
    const QByteArray none = page.addState("/SMask /None");
    for (const QByteArray& mask : { inherited, own, stroked, outer })
    {
        for (const QByteArray& state : { QByteArray("1 0 0 rg 3 w"), QByteArray("0 1 0 rg 3 w"), QByteArray("1 0 0 rg 4 w") })
        {
            page.add("q " + state + " " + mask + " gs 0 0 9 9 re f Q ");
        }
    }
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(12));

    auto getMask = [&](size_t index) { return recorded.getItem(0, index).state.softMask; };
    auto getMaskItem = [&](size_t index) { return recorded.getItem(size_t(scene.softMasks.at(size_t(getMask(index))).group), 0); };
    QCOMPARE(describe(getMaskItem(0).fill), QString("RGB 1 0 0"));
    QCOMPARE(describe(getMaskItem(1).fill), QString("RGB 0 1 0"));
    // The color does not matter for the masks, which set it by themselves
    QCOMPARE(getMask(3), getMask(4));
    QCOMPARE(describe(getMaskItem(3).fill), QString("Gray 0.5"));
    QCOMPARE(getMask(6), getMask(7));
    QCOMPARE(getMaskItem(6).stroke.width, 3.0);
    QCOMPARE(getMaskItem(8).stroke.width, 4.0);
    // The nested one depends on it
    QVERIFY(getMask(9) != getMask(10));
    QCOMPARE(describe(recorded.getItem(size_t(scene.softMasks.at(size_t(getMaskItem(10).state.softMask)).group), 0).fill), QString("RGB 0 1 0"));
}

void RasterSceneTest::softMaskResources()
{
    // 7.8.3: a mask without /Resources finds the names in the content, in which it was set, not in the one, which is painted
    RasterTestPage page;
    const QByteArray gray = page.addState("/LW 7");
    const QByteArray form = page.addStream("/Type /XObject /Subtype /Form /BBox [0 0 99 99] /Group << /S /Transparency /CS /DeviceGray >>", gray + " gs 0 0 9 9 re S");
    const QByteArray maskDictionary = page.addObject("<< /S /Alpha /G " + form + " >>");
    const QByteArray mask = page.addState("/SMask " + maskDictionary);
    // A form with resources of its own, where the same name is another state. The same mask is another one there.
    const QByteArray other = page.addStream("/Type /XObject /Subtype /Form /BBox [0 0 99 99] /Resources << /ExtGState << " + gray + " << /LW 9 >> /None << /SMask /None >> /Mask << /SMask " + maskDictionary + " >> >> >>",
                                            "0 0 9 9 re f /None gs /Mask gs 0 0 9 9 re f");
    const QByteArray name = page.addResource("XObject", other);
    page.add(mask + " gs " + name + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const std::vector<PDFReal> widths = { 7.0, 9.0 };
    for (size_t i = 0; i < widths.size(); ++i)
    {
        const int softMask = recorded.getItem(0, i).state.softMask;
        QVERIFY(softMask >= 0);
        QCOMPARE(recorded.getItem(size_t(recorded.scene->softMasks.at(size_t(softMask)).group), 0).stroke.width, widths[i]);
    }
}

void RasterSceneTest::invalidSoftMasks_data()
{
    QTest::addColumn<QByteArray>("mask");
    QTest::addColumn<bool>("isUsed");
    QTest::addColumn<QString>("error");

    const QByteArray form = "/G @";
    QTest::newRow("no group") << QByteArray("/S /Alpha") << false << QString("Invalid soft mask.");
    QTest::newRow("type") << QByteArray("/S /Other " + form) << false << QString("Invalid soft mask type.");
    // The mask of a luminosity without /CS is composited in DeviceRGB
    QTest::newRow("backdrop") << QByteArray("/S /Luminosity /BC [0 0] " + form) << true << QString("Invalid backdrop color of soft mask - it has 2 components, the color space of the group has 3.");
    QTest::newRow("function") << QByteArray("/S /Alpha /TR 5 " + form) << true << QString("Invalid soft mask transfer function.");
}

void RasterSceneTest::invalidSoftMasks()
{
    QFETCH(QByteArray, mask);
    QFETCH(bool, isUsed);
    QFETCH(QString, error);

    RasterTestPage page;
    const QByteArray form = page.addStream("/Type /XObject /Subtype /Form /BBox [0 0 99 99]", "0 0 9 9 re f");
    const QByteArray state = page.addState("/SMask << " + mask.replace("@", form) + " >>");
    page.add(state + " gs 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList(error));
    QCOMPARE(recorded.scene->groups.front().items.size(), size_t(1));
    QCOMPARE(recorded.getItem(0, 0).state.softMask, isUsed ? 0 : -1);
    if (isUsed)
    {
        const PDFRasterSoftMask& softMask = recorded.scene->softMasks.front();
        QVERIFY(softMask.backdrop.empty() && !softMask.transferFunction);
        QVERIFY(recorded.scene->groups.at(size_t(softMask.group)).colorSpace->getColorSpace() == PDFAbstractColorSpace::ColorSpace::DeviceRGB);
    }
}

void RasterSceneTest::tilingPatterns()
{
    RasterTestPage page;
    const QByteArray state = page.addState("/ca 0.5 /BM /Multiply /AIS true");
    const QByteArray inner = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2, QTransform(3, 0, 0, 3, 1, 1));
    const QByteArray outer = page.addTilingPattern("/Pattern cs " + inner + " scn 0 0 5 5 re f 0 0 1 rg 0 0 5 5 re f", QRectF(1, 2, 10, 20), -12, 25, QTransform(2, 0, 0, 2, 7, 7));
    const QByteArray empty = page.addTilingPattern("0 0 5 5 re n", QRectF(0, 0, 5, 5), 5, 5);
    const QByteArray flat = page.addTilingPattern("0 0 5 5 re f", QRectF(0, 0, 0, 5), 5, 5);
    const QByteArray singular = page.addTilingPattern("0 0 5 5 re f", QRectF(0, 0, 5, 5), 5, 5, QTransform(1, 1, 1, 1, 0, 0));
    // A box without an area is refused (the error). The matrix of a pattern belongs to the content, not to the current matrix (8.7.2)
    page.add("9 w q 5 0 0 5 0 0 cm " + state + " gs 1 0 0 rg /Pattern cs " + outer + " scn 0 0 100 100 re f /Pattern CS " + outer + " SCN 1 0 0 RG 0 0 9 9 re B Q ");
    page.add("/Pattern cs " + empty + " scn 0 0 9 9 re f " + flat + " scn 0 0 9 9 re f " + singular + " scn 0 0 9 9 re f 0 0 9 9 re B");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 1);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(3));

    const PDFRasterItem& item = recorded.getItem(0, 0);
    QVERIFY(item.type == PDFRasterItem::Type::Path && item.fill.type == PDFRasterPaint::Type::Tiling);
    QVERIFY(item.state.fillAlpha == 0.5 && item.state.blendMode == BlendMode::Multiply);
    const PDFRasterItem& both = recorded.getItem(0, 1);
    QVERIFY(both.fill.type == PDFRasterPaint::Type::Tiling && both.fill.pattern == item.fill.pattern);
    QCOMPARE(describe(both.strokePaint), QString("RGB 1 0 0"));

    const PDFRasterTiling& tiling = scene.tilings.at(size_t(item.fill.pattern));
    QCOMPARE(tiling.matrix, QTransform(2, 0, 0, 2, 7, 7));
    QCOMPARE(tiling.boundingBox, QRectF(1, 2, 10, 20));
    QCOMPARE(tiling.xStep, 12.0);
    QCOMPARE(tiling.yStep, 25.0);

    // The cell is recorded once in its own space. It begins with the state of the beginning of the page (8.7.3.1), so
    // neither the parameters of the object nor the line width are there; it is not clipped by the box.
    const PDFRasterGroup& cell = scene.groups.at(size_t(tiling.cell));
    QVERIFY(cell.kind == PDFRasterGroup::Kind::Cell && !cell.isolated && !cell.knockout);
    QCOMPARE(cell.items.size(), size_t(2));
    QCOMPARE(scene.tilings.size(), size_t(2));
    QCOMPARE(scene.groups.size(), size_t(3));
    const PDFRasterItem& nested = recorded.getItem(size_t(tiling.cell), 0);
    QCOMPARE(nested.matrix, QTransform());
    QVERIFY(nested.state == createInitialState());
    QCOMPARE(describe(recorded.getItem(size_t(tiling.cell), 1).fill), QString("RGB 0 0 1"));
    // The matrix of the inner pattern leads to the space of the outer one
    QCOMPARE(scene.tilings.at(size_t(nested.fill.pattern)).matrix, QTransform(3, 0, 0, 3, 1, 1));

    // Patterns without anything to paint are no paint; B has its stroke still
    QCOMPARE(describe(recorded.getItem(0, 2).fill), QString("none"));
    QCOMPARE(describe(recorded.getItem(0, 2).strokePaint), QString("Gray 0"));
}

void RasterSceneTest::uncoloredTilingPatterns()
{
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("1 0 0 rg 0 0 1 1 re B", QRectF(0, 0, 2, 2), 2, 2, QTransform(), false);
    const QByteArray space = page.addColorSpace("[/Pattern /DeviceRGB]");
    const QByteArray none = page.addColorSpace("[/Pattern " + RasterTestPage::createSeparation("None", "/DeviceCMYK", { 0, 0, 0, 0 }, { 0, 0, 0, 1 }) + "]");
    page.add(space + " cs 0 1 0 " + pattern + " scn 0 0 9 9 re f 0 0 1 " + pattern + " scn 0 0 9 9 re f 0 1 0 " + pattern + " scn 0 0 9 9 re f ");
    page.add(none + " cs 1 " + pattern + " scn 0 0 9 9 re f /Pattern cs " + pattern + " scn 0 0 9 9 re f 0 g 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    // The ignored color operator, and the pattern without a color, which paints nothing
    QCOMPARE(recorded.errors.size(), 2);
    QCOMPARE(scene.groups.front().items.size(), size_t(4));

    auto getCell = [&](size_t index) { return scene.tilings.at(size_t(recorded.getItem(0, index).fill.pattern)).cell; };
    QCOMPARE(describe(recorded.getItem(size_t(getCell(0)), 0).fill), QString("RGB 0 1 0"));
    QCOMPARE(describe(recorded.getItem(size_t(getCell(0)), 0).strokePaint), QString("RGB 0 1 0"));
    QCOMPARE(describe(recorded.getItem(size_t(getCell(1)), 0).fill), QString("RGB 0 0 1"));
    QCOMPARE(describe(recorded.getItem(size_t(getCell(1)), 0).strokePaint), QString("RGB 0 0 1"));
    QCOMPARE(getCell(2), getCell(0));
    QCOMPARE(scene.tilings.size(), size_t(2));
    QCOMPARE(describe(recorded.getItem(0, 3).fill), QString("Gray 0"));
}

void RasterSceneTest::coloredPatternOfNone()
{
    // 8.7.3.2: a colored pattern has its own colors, so the underlying space of the pattern space has no meaning for it, also /None
    RasterTestPage page;
    const QByteArray space = page.addColorSpace("[/Pattern " + RasterTestPage::createSeparation("None", "/DeviceGray", { 1 }, { 0 }) + "]");
    page.add(space + " cs " + page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) + " scn 1 0 9 9 re f 1 " +
             page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2, QTransform(), false) + " scn 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(describe(recorded, 0), QString("1"));
}

void RasterSceneTest::patternsInOtherContents()
{
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("1 0 0 rg 0 0 1 1 re f 0 0 1 1 re S", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray shading = page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    // The uncolored glyph is painted by the current pattern, but the content of the pattern has its colors
    const QByteArray font = page.addSquareFont();
    // The pattern set in the page stays in the page, also when a form paints by it (8.7.2); its cell has the line width of the page
    const QByteArray inherited = page.addForm("0 0 9 9 re B", "/Matrix [4 0 0 4 0 0]");
    const QByteArray own = page.addForm("/Pattern cs " + pattern + " scn 0 0 9 9 re f", "/Matrix [4 0 0 4 0 0]");
    page.add("6 w BT /Pattern cs " + pattern + " scn " + font + " 9 Tf (A) Tj ET /Pattern CS " + shading + " SCN " + inherited + " Do " + own + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(3));

    const PDFRasterTiling& glyphTiling = scene.tilings.at(size_t(recorded.getItem(0, 0).fill.pattern));
    QCOMPARE(glyphTiling.matrix, QTransform());
    QCOMPARE(describe(recorded.getItem(size_t(glyphTiling.cell), 0).fill), QString("RGB 1 0 0"));

    QCOMPARE(recorded.getItem(0, 1).fill.pattern, recorded.getItem(0, 0).fill.pattern);
    QCOMPARE(scene.shadings.at(size_t(recorded.getItem(0, 1).strokePaint.pattern)).matrix, QTransform());
    QCOMPARE(recorded.getItem(size_t(glyphTiling.cell), 1).stroke.width, 1.0);

    // The parent content of the pattern is the form: its matrix, and the line width at its beginning (8.7.3.1)
    const PDFRasterTiling& formTiling = scene.tilings.at(size_t(recorded.getItem(0, 2).fill.pattern));
    QCOMPARE(formTiling.matrix, QTransform(4, 0, 0, 4, 0, 0));
    QVERIFY(formTiling.cell != glyphTiling.cell);
    QCOMPARE(recorded.getItem(size_t(formTiling.cell), 1).stroke.width, 6.0);

    // The patterns, which a glyph sets by itself, are in the glyph space: each glyph has its own place (8.7.2, 9.6.4)
    RasterTestPage glyphPage;
    const QByteArray glyphPattern = glyphPage.addTilingPattern("1 0 0 rg 0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray glyphShading = glyphPage.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    const QByteArray glyphFont = glyphPage.addType3Font({ "1 0 d0 /Pattern cs " + glyphPattern + " scn 0 0 1 1 re f", "1 0 d0 /Pattern cs " + glyphShading + " scn 0 0 1 1 re f" });
    glyphPage.add("BT " + glyphFont + " 9 Tf 5 7 Td (A) Tj (A) Tj (B) Tj ET");
    const PDFDocument glyphDocument = glyphPage.build();
    const RecordedScene recordedGlyphs = RecordedScene::record(glyphDocument);
    QVERIFY2(recordedGlyphs.errors.isEmpty(), qPrintable(recordedGlyphs.errors.join("; ")));
    QCOMPARE(recordedGlyphs.scene->groups.front().items.size(), size_t(1));
    const size_t textGroup = size_t(recordedGlyphs.getItem(0, 0).group);
    QCOMPARE(recordedGlyphs.scene->groups.at(textGroup).items.size(), size_t(3));
    QCOMPARE(recordedGlyphs.scene->tilings.at(size_t(recordedGlyphs.getItem(textGroup, 0).fill.pattern)).matrix, QTransform(9, 0, 0, 9, 5, 7));
    QCOMPARE(recordedGlyphs.scene->tilings.at(size_t(recordedGlyphs.getItem(textGroup, 1).fill.pattern)).matrix, QTransform(9, 0, 0, 9, 14, 7));
    QCOMPARE(recordedGlyphs.scene->shadings.at(size_t(recordedGlyphs.getItem(textGroup, 2).fill.pattern)).matrix, QTransform(9, 0, 0, 9, 23, 7));
}

void RasterSceneTest::initialStateOfCell()
{
    // A cell begins with the state of the beginning of its parent content (8.7.3.1). Here it is a form, which begins with the parameters of the
    // transparency of the page, but these have their initial values in a cell (11.6.7).
    RasterTestPage page;
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false)));
    const QByteArray state = page.addState("/ca 0.5 /CA 0.25 /BM /Multiply /AIS true");
    const QByteArray pattern = page.addTilingPattern("0 0 1 1 re B", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray form = page.addForm("/Pattern cs " + pattern + " scn 0 0 9 9 re f");
    page.add(mask + " gs " + state + " gs 5 w " + form + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.scene->groups.front().items.size(), size_t(1));

    const PDFRasterItem& object = recorded.getItem(0, 0);
    QVERIFY(object.state.softMask >= 0 && object.state.alphaIsShape && object.state.blendMode == BlendMode::Multiply);
    QCOMPARE(object.state.fillAlpha, 0.5);
    const PDFRasterItem& cellObject = recorded.getItem(size_t(recorded.scene->tilings.at(size_t(object.fill.pattern)).cell), 0);
    QCOMPARE(cellObject.stroke.width, 5.0);
    QCOMPARE(cellObject.state.fillAlpha, 1.0);
    QCOMPARE(cellObject.state.strokeAlpha, 1.0);
    QVERIFY(cellObject.state.blendMode == BlendMode::Normal);
    QVERIFY(!cellObject.state.alphaIsShape);
    QCOMPARE(cellObject.state.softMask, -1);
}

void RasterSceneTest::unendedTextOfCellsAndMasks()
{
    // A text object without its end ends with the cell or the mask, and it is an error. The page goes on out of it: its own ET ends its own text.
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray text = "BT " + font + " 1 Tf 0 g (A) Tj 1 g (A) Tj";
    const QByteArray pattern = page.addTilingPattern(text, QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(text, true, false)));
    page.add("/Pattern cs " + pattern + " scn 1 0 9 9 re f " + mask + " gs 0 g 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList({ "Text object of a tiling pattern is not ended.", "Text object of a soft mask is not ended." }));
    QCOMPARE(describe(recorded, 0), QString("1 2"));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(describe(recorded, size_t(scene.tilings.at(size_t(recorded.getItem(0, 0).fill.pattern)).cell)), QString("text(A A)"));
    QCOMPARE(describe(recorded, size_t(scene.softMasks.at(size_t(recorded.getItem(0, 1).state.softMask)).group)), QString("text(A A)"));
}

void RasterSceneTest::maskUnderSingularMatrix()
{
    // A matrix without an inverse is refused and hides what follows, until the state is restored. The matrix before it stays, so the mask set there is
    // the same one as the mask set after it, and it must have its content.
    RasterTestPage page;
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("3 0 9 9 re f", true, false)));
    page.add("q 0 0 0 0 0 0 cm " + mask + " gs 1 0 9 9 re f Q " + mask + " gs 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 1);
    QCOMPARE(describe(recorded, 0), QString("2"));
    const int softMask = recorded.getItem(0, 0).state.softMask;
    QVERIFY(softMask >= 0);
    QCOMPARE(describe(recorded, size_t(recorded.scene->softMasks.at(size_t(softMask)).group)), QString("3"));
}

void RasterSceneTest::colorSpaceOfInheritedGroup()
{
    // NOTES.txt 7.8.3: a form without /Resources finds a name in the content which uses it, then in the page; also the color space of its group
    RasterTestPage page;
    const QByteArray space = page.addColorSpace("/DeviceGray");
    const QByteArray pageSpace = page.addColorSpace("/DeviceRGB");
    const auto createForm = [&page](const QByteArray& name) { return page.addStream("/Subtype /Form /BBox [0 0 99 99] /Group << /S /Transparency /I true /CS " + name + " >>", "0 0 9 9 re f"); };
    const QByteArray outer = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources << /ColorSpace << " + space + " /DeviceCMYK >> /XObject << /A " + createForm(space) + " /B " + createForm(pageSpace) + " >> >>", "/A Do /B Do"));
    page.add(outer + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.scene->groups.front().items.size(), size_t(2));
    const auto getSpace = [&recorded](size_t index) { return recorded.scene->groups.at(size_t(recorded.getItem(0, index).group)).colorSpace->getColorSpace(); };
    QVERIFY(getSpace(0) == PDFAbstractColorSpace::ColorSpace::DeviceCMYK);
    QVERIFY(getSpace(1) == PDFAbstractColorSpace::ColorSpace::DeviceRGB);
}

void RasterSceneTest::recursivePatterns()
{
    // The names of the resources of a page are R1, R2, ...: a cell can use its own pattern and a mask itself
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("0 0 1 1 re f /Pattern cs /R1 scn 0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    QCOMPARE(pattern, QByteArray("/R1"));
    const QByteArray maskForm = page.addGroup("0 0 1 1 re f /R3 gs 0 0 9 9 re f", true, false);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", maskForm));
    QCOMPARE(mask, QByteArray("/R3"));
    page.add(mask + " gs /Pattern cs " + pattern + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList({ "Soft mask uses itself, it was not used again.", "Tiling pattern draws itself, it was not painted again." }));
    const PDFRasterItem& item = recorded.getItem(0, 0);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.at(size_t(scene.tilings.at(size_t(item.fill.pattern)).cell)).items.size(), size_t(1));
    const size_t maskGroup = size_t(scene.softMasks.at(size_t(item.state.softMask)).group);
    QCOMPARE(scene.groups.at(maskGroup).items.size(), size_t(2));
    QCOMPARE(recorded.getItem(maskGroup, 1).state.softMask, -1);
}

void RasterSceneTest::shadings()
{
    RasterTestPage page;
    const QByteArray entries = "/ShadingType 2 /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) + " /Background [0.5] /ColorSpace ";
    const QByteArray shading = page.addShading(entries + "/DeviceGray");
    const QByteArray none = page.addShading(entries + RasterTestPage::createSeparation("None", "/DeviceGray", { 1 }, { 0 }));
    const QByteArray pattern = page.addPatternOfShading(shading, "/Matrix [3 0 0 3 0 0]");
    const QByteArray special = page.addPatternOfShading(shading, "/ExtGState << /RI /AbsoluteColorimetric /UseBlackPtComp /OFF /ca 0.25 /LW 5 >>");
    const QByteArray invalid = page.addPatternOfShading(shading, "/ExtGState 5");
    const QByteArray nonePattern = page.addPatternOfShading(none);
    const QByteArray flat = page.addPatternOfShading(shading, "/Matrix [0 0 0 0 0 0]");
    page.add("q /Saturation ri 2 0 0 2 0 0 cm 0 0 9 9 re W n " + shading + " sh " + shading + " sh " + none + " sh Q ");     // 0, 1
    page.add("/Saturation ri 2 0 0 2 0 0 cm /Pattern cs " + pattern + " scn 0 0 9 9 re f " + pattern + " scn 0 0 9 9 re f " + special + " scn 0 0 9 9 re f ");     // 2 - 4
    page.add(nonePattern + " scn 0 0 9 9 re f " + flat + " scn 0 0 9 9 re f " + invalid + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList("Shading pattern graphic state is invalid."));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(5));
    QCOMPARE(scene.shadings.size(), size_t(3));

    // sh paints the clip by the current matrix and intent, without the background
    const PDFRasterItem& operatorItem = recorded.getItem(0, 0);
    QVERIFY(operatorItem.type == PDFRasterItem::Type::Shading);
    QCOMPARE(describeClip(scene, operatorItem.state.clip), QString("[0 0 9 9]*2"));
    const PDFRasterShading& operatorShading = scene.shadings.at(size_t(operatorItem.fill.pattern));
    QVERIFY(operatorShading.isOperator && operatorShading.renderingIntent == RenderingIntent::Saturation);
    QCOMPARE(operatorShading.matrix, QTransform(2, 0, 0, 2, 0, 0));
    QCOMPARE(operatorShading.pattern->getShadingPattern()->getOriginalBackgroundColor().size(), size_t(0));
    QCOMPARE(recorded.getItem(0, 1).fill.pattern, operatorItem.fill.pattern);

    // A pattern: the matrix of the page and the intent of its beginning (11.6.7), the item has that of the object
    const PDFRasterItem& patternItem = recorded.getItem(0, 2);
    QVERIFY(patternItem.type == PDFRasterItem::Type::Path && patternItem.fill.type == PDFRasterPaint::Type::Shading);
    QVERIFY(patternItem.state.renderingIntent == RenderingIntent::Saturation);
    const PDFRasterShading& patternShading = scene.shadings.at(size_t(patternItem.fill.pattern));
    QVERIFY(!patternShading.isOperator && patternShading.renderingIntent == RenderingIntent::RelativeColorimetric);
    QCOMPARE(patternShading.matrix, QTransform(3, 0, 0, 3, 0, 0));
    QCOMPARE(patternShading.pattern->getShadingPattern()->getOriginalBackgroundColor().size(), size_t(1));
    QCOMPARE(recorded.getItem(0, 3).fill.pattern, patternItem.fill.pattern);

    // /ExtGState: only what has an effect on sh
    const PDFRasterItem& specialItem = recorded.getItem(0, 4);
    QCOMPARE(specialItem.state.fillAlpha, 1.0);
    const PDFRasterShading& specialShading = scene.shadings.at(size_t(specialItem.fill.pattern));
    QVERIFY(specialShading.renderingIntent == RenderingIntent::AbsoluteColorimetric && specialShading.blackPointCompensation == BlackPointCompensationMode::OFF);
}

void RasterSceneTest::images()
{
    RasterTestPage page;
    const QByteArray gray = page.addImage({ 2, 1, 8, "/DeviceGray", { 0, 255 }, "/Intent /AbsoluteColorimetric" });
    const QByteArray none = page.addImage({ 1, 1, 8, RasterTestPage::createSeparation("None", "/DeviceGray", { 1 }, { 0 }), { 255 }, QByteArray() });
    const QByteArray stencil = page.addImage({ 2, 1, 1, QByteArray(), { 0, 1 }, "/ImageMask true" });
    const QByteArray hidden = page.addLayer(false);
    const QByteArray inlineMask = "BI /IM true /W 8 /H 1 /BPC 1 ID \x55 EI ";
    page.add("/Saturation ri 1 0 0 rg q 10 0 0 20 5 5 cm " + gray + " Do 1 0 0 1 1 0 cm " + gray + " Do " + none + " Do " + stencil + " Do Q ");  // 0 - 2
    page.add(inlineMask + inlineMask + "BI /IM true /W 8 /H 1 /BPC 1 ID \x54 EI BI /IM true /W 8 /H 1 /BPC 1 /D [1 0] ID \x55 EI ");   // 3 - 6
    page.add("/OC " + hidden + " BDC " + gray + " Do " + inlineMask + "EMC ");
    page.add("BI /IM true /W 7 /H 1 /BPC 1 ID \x55 EI BI /IM true /W 8 /H 1 /BPC 1 /I true ID \x55 EI BI /W 1 /H 1 /BPC 8 /CS /G ID \x55 EI");   // 7 - 9
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(10));

    const PDFRasterItem& image = recorded.getItem(0, 0);
    QVERIFY(image.type == PDFRasterItem::Type::Image);
    QCOMPARE(image.matrix, QTransform(10, 0, 0, 20, 5, 5));
    QVERIFY(image.state.renderingIntent == RenderingIntent::AbsoluteColorimetric);    // Of the image (Table 87), not the current one
    const PDFImageData& data = scene.images.at(size_t(image.image))->getImageData();
    QCOMPARE(data.getData(), QByteArray("\x00\xFF", 2));
    // The same image is there once
    QCOMPARE(recorded.getItem(0, 1).image, image.image);
    QCOMPARE(recorded.getItem(0, 1).matrix, QTransform(10, 0, 0, 20, 15, 5));

    const PDFRasterItem& mask = recorded.getItem(0, 2);
    QVERIFY(mask.type == PDFRasterItem::Type::StencilMask);
    QCOMPARE(describe(mask.fill), QString("RGB 1 0 0"));
    QVERIFY(mask.state.renderingIntent == RenderingIntent::Saturation);

    // The same inline masks are one image, other samples or another /Decode is another one
    QCOMPARE(recorded.getItem(0, 3).image, recorded.getItem(0, 4).image);
    QVERIFY(recorded.getItem(0, 5).image != recorded.getItem(0, 3).image);
    QVERIFY(recorded.getItem(0, 6).image != recorded.getItem(0, 3).image);
    QCOMPARE(scene.images.size(), size_t(9));   // With the one in the space /None
}

void RasterSceneTest::invalidImages_data()
{
    QTest::addColumn<QByteArray>("entries");

    QTest::newRow("broken JPEG") << QByteArray("/Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceGray /Filter /DCTDecode");
    QTest::newRow("broken JPEG 2000") << QByteArray("/Width 1 /Height 1 /Filter /JPXDecode");
    QTest::newRow("no width") << QByteArray("/Width 0 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceGray");
    QTest::newRow("no height") << QByteArray("/Width 1 /Height 0 /BitsPerComponent 1 /ImageMask true");
}

void RasterSceneTest::invalidImages()
{
    // An image without its samples is an error and nothing of it is in the scene, the content goes on
    QFETCH(QByteArray, entries);

    RasterTestPage page;
    page.add(page.addResource("XObject", page.addStream("/Subtype /Image " + entries, "abc")) + " Do 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY(!recorded.errors.isEmpty());
    QCOMPARE(describe(recorded, 0), QString("2"));
    QVERIFY(recorded.scene->images.empty());
}

void RasterSceneTest::masksOfImages()
{
    // 11.6.4.2, 11.6.4.3: an explicit mask is always the shape, a soft mask is the shape or the opacity by AIS
    RasterTestPage page;
    const QByteArray softMask = page.addImageObject({ 1, 1, 1, "/DeviceGray", { 1 }, "/Decode [1 0]" });
    const QByteArray stencil = page.addImageObject({ 1, 1, 1, QByteArray(), { 1 }, "/ImageMask true" });
    const RasterTestImageData gray = { 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() };
    auto addImage = [&](const QByteArray& entries)
    {
        RasterTestImageData image = gray;
        image.entries = entries;
        page.add(page.addImage(image) + " Do ");
    };
    addImage("/SMask " + softMask);
    addImage("/Mask " + stencil);
    addImage("/SMask " + softMask + " /Mask " + stencil);
    addImage("/Mask [3 4]");
    addImage(QByteArray());
    page.add(page.addJpeg2000Image(40, { 255, 0, 0, 128 }, "/ColorSpace /DeviceRGB /SMaskInData 1") + " Do ");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.scene->items.size(), size_t(6));

    using MaskType = PDFDecodedImage::MaskType;
    const std::vector<MaskType> expected = { MaskType::Soft, MaskType::Explicit, MaskType::Soft, MaskType::ColorKey, MaskType::None, MaskType::Soft };
    for (size_t i = 0; i < expected.size(); ++i)
    {
        QVERIFY2(recorded.scene->images.at(size_t(recorded.getItem(0, i).image))->getMaskType() == expected[i], qPrintable(QString::number(i)));
    }
}

void RasterSceneTest::optionalContent()
{
    RasterTestPage page;
    const QByteArray hidden = page.addLayer(false);
    const QByteArray visible = page.addLayer(true);
    const QByteArray font = page.addOutlineFont();
    const QByteArray group = page.addGroup("1 0 9 9 re f", true, false);
    const QByteArray pattern = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", group));
    const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    page.add("/OC " + hidden + " BDC " + group + " Do " + shading + " sh 2 0 9 9 re f q /Pattern cs " + pattern + " scn 0 0 9 9 re f Q BT " + font + " 9 Tf (A) Tj ET " + mask + " gs EMC ");
    page.add("/OC " + visible + " BDC 3 0 9 9 re f EMC");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(describe(recorded, 0), QString("3"));
    QVERIFY(recorded.scene->tilings.empty() && recorded.scene->shadings.empty());
    // The graphic state does not depend on the visibility, and the content of the mask is not a part of the layer
    const int softMask = recorded.getItem(0, 0).state.softMask;
    QVERIFY(softMask >= 0);
    QCOMPARE(recorded.scene->groups.at(size_t(recorded.scene->softMasks.at(size_t(softMask)).group)).items.size(), size_t(1));
}

void RasterSceneTest::singularMatrix()
{
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    page.add("q 1 1 1 1 0 0 cm 0 0 9 9 re f BT " + font + " 9 Tf (A) Tj ET Q 3 0 9 9 re f");
    const PDFDocument document = page.build();
    QCOMPARE(describe(RecordedScene::record(document), 0), QString("3"));
}

void RasterSceneTest::hugeNumbers()
{
    // The coordinates overflow in the matrix: nothing is painted at an unknown place, and a clip there hides everything
    RasterTestPage page;
    const QByteArray large = "1" + QByteArray(120, '0');
    const QByteArray larger = "1" + QByteArray(200, '0');
    const QByteArray font = page.addOutlineFont();
    const QByteArray image = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    const QByteArray scale = larger + " 0 0 " + larger + " 0 0 cm ";
    const QByteArray text = "BT " + font + " 1 Tf " + larger + " 0 0 " + larger + " 0 0 Tm ";
    page.add("q " + scale + "1 0 " + large + " 9 re f 1 0 " + large + " 9 re S 1 0 " + large + " 9 re B " + text + "(A) Tj ET Q ");
    page.add("q " + scale + "0 0 " + large + " 9 re W n 2 0 9 9 re f Q ");
    page.add("q " + scale + text + "7 Tr (A) Tj ET 3 0 9 9 re f Q ");
    page.add("q " + scale + scale + image + " Do " + shading + " sh Q ");
    page.add("4 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(describe(recorded, 0), QString("2 3 4"));
    QCOMPARE(describeClip(*recorded.scene, recorded.getItem(0, 0).state.clip), QString("everything"));
    QCOMPARE(describeClip(*recorded.scene, recorded.getItem(0, 1).state.clip), QString("everything"));
    QCOMPARE(recorded.getItem(0, 2).state.clip, 0);
}

void RasterSceneTest::limits_data()
{
    QTest::addColumn<PDFRasterSceneLimits>("limits");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<QString>("error");

    const QString tooComplex = "The shapes of the page are too complex, the rest of the page is not painted.";
    const QString tooMany = "The page has too many objects, the rest of it is not painted.";
    const QString tooLarge = "The page needs too much memory, the rest of it is not painted.";

    PDFRasterSceneLimits limits;
    limits.maximumItemCount = 2;
    QTest::newRow("items") << limits << QByteArray("1 0 9 9 re f 2 0 9 9 re f 3 0 9 9 re f 4 0 9 9 re f") << QString("1 2") << tooMany;
    // What was recorded in the open groups is kept
    QTest::newRow("items in a group") << limits << QByteArray("1 0 9 9 re f GROUP Do 4 0 9 9 re f") << QString("1 group(7)") << tooMany;
    QTest::newRow("soft masks") << limits << QByteArray("MASK1 gs MASK2 gs MASK3 gs 1 0 9 9 re f") << QString() << tooMany;
    QTest::newRow("clips") << limits << QByteArray("1 0 9 9 re W f 2 0 9 9 re W n 2 0 9 9 re f") << QString("1") << tooMany;

    // A rectangle has 5 points in the path of the processor
    limits = PDFRasterSceneLimits();
    limits.maximumPointCount = 10;
    QTest::newRow("points") << limits << QByteArray("1 0 9 9 re f 2 0 9 9 re f 3 0 9 9 re f") << QString("1 2") << tooComplex;
    limits.maximumPointCount = 6;
    QTest::newRow("points of a clip") << limits << QByteArray("1 0 9 9 re W f 2 0 9 9 re f") << QString("1") << tooComplex;
    limits.maximumPointCount = 3;
    QTest::newRow("points of one path") << limits << QByteArray("1 0 9 9 re f") << QString() << tooComplex;
    limits.maximumPointCount = 6;
    // The outline of the square has 5 points too, then each glyph is one
    QTest::newRow("glyphs") << limits << QByteArray("BT FONT 9 Tf (AAA) Tj ET") << QString("A") << tooComplex;

    limits = PDFRasterSceneLimits();
    limits.maximumMemory = 3 * sizeof(PDFRasterItem);
    QTest::newRow("memory") << limits << QByteArray("1 0 9 9 re f 2 0 9 9 re f 3 0 9 9 re f 4 0 9 9 re f") << QString("1 2") << tooLarge;
    // Each part of the object needs more than that
    limits.maximumMemory = 1;
    QTest::newRow("memory of one object") << limits << QByteArray("1 0 9 9 re f") << QString() << tooLarge;
    limits.maximumMemory = 5000;
    QTest::newRow("memory of an image") << limits << QByteArray("1 0 9 9 re f IMAGE Do 2 0 9 9 re f") << QString("1") << tooLarge;

    limits = PDFRasterSceneLimits();
    limits.maximumOperatorCount = 5;
    QTest::newRow("operators") << limits << QByteArray("1 0 9 9 re f 2 0 9 9 re f q Q 3 0 9 9 re f") << QString("1 2") << QString("The page has too many operators, the rest of it is not painted.");
}

void RasterSceneTest::memoryOfMaskLevel()
{
    // The level of a mask, which is much more detailed than its image, belongs to the memory of the scene. When there is no memory for it, the image is
    // recorded without the level.
    RasterTestPage page;
    const QByteArray mask = page.addImageObject({ 400, 400, 8, "/DeviceGray", std::vector<unsigned int>(160000, 100), QByteArray() });
    page.add(page.addImage({ 10, 10, 8, "/DeviceGray", std::vector<unsigned int>(100, 0), "/SMask " + mask }) + " Do");
    const PDFDocument document = page.build();
    constexpr size_t SIZE = 160000 + 100;
    const auto getImageSize = [&document](size_t memory)
    {
        PDFRasterSceneLimits limits;
        limits.maximumMemory = memory;
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        return recorded.errors.isEmpty() && recorded.scene->images.size() == 1 && recorded.scene->items.size() == 1 ? recorded.scene->images.front()->getMemorySize() : qint64(-1);
    };

    // 100 x 100 and 25 x 25 samples with 16 bits
    constexpr size_t LEVEL_SIZE = 2 * (10000 + 625);
    QCOMPARE(getImageSize(10 * SIZE), qint64(SIZE + LEVEL_SIZE));
    QCOMPARE(getImageSize(SIZE + LEVEL_SIZE / 2), qint64(SIZE));

    // The level takes the memory of the next object: there is a place for the path without the level only
    RasterTestPage otherPage;
    const QByteArray otherMask = otherPage.addImageObject({ 400, 400, 8, "/DeviceGray", std::vector<unsigned int>(160000, 100), QByteArray() });
    otherPage.add(otherPage.addImage({ 10, 10, 8, "/DeviceGray", std::vector<unsigned int>(100, 0), "/SMask " + otherMask }) + " Do 1 0 9 9 re f");
    const PDFDocument otherDocument = otherPage.build();
    PDFRasterSceneLimits limits;
    limits.maximumMemory = sizeof(PDFDecodedImage) + SIZE + LEVEL_SIZE + sizeof(PDFRasterItem);
    const RecordedScene recorded = RecordedScene::record(otherDocument, nullptr, limits);
    QCOMPARE(recorded.errors, QStringList("The page needs too much memory, the rest of it is not painted."));
    QCOMPARE(recorded.scene->items.size(), size_t(1));
}

void RasterSceneTest::wrongMatte()
{
    // Table 144: /Matte has as many numbers as the color space of the image has components. Another number of them is reported and not used.
    for (const auto& [matte, isWrong] : { std::pair("[0.5]", false), std::pair("[0.5 0.5]", true) })
    {
        RasterTestPage page;
        const QByteArray mask = page.addImageObject({ 1, 1, 8, "/DeviceGray", { 128 }, QByteArray("/Matte ") + matte });
        page.add(page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, "/SMask " + mask }) + " Do");
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document);
        QCOMPARE(recorded.errors, isWrong ? QStringList("The matte color of an image does not agree with its color space, it is not used.") : QStringList());
        QCOMPARE(recorded.scene->items.size(), size_t(1));
        QCOMPARE(recorded.scene->images.front()->isMatteInvalid(), isWrong);
    }
}

void RasterSceneTest::defaultCmyk()
{
    // 8.6.5.6, 8.6.5.7: the paint knows that its color was given in DeviceCMYK, also when /DefaultCMYK has replaced the space. The same space by its name is not such a color.
    RasterTestPage page;
    page.setResource("ColorSpace", "DefaultCMYK", page.createDeviceN({ "A", "B", "C", "D" }, { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } }));
    page.add("0 0.8 0 0 k 0 0 9 9 re f /DefaultCMYK cs 0 0.8 0 0 scn 0 0 9 9 re f 0.5 g 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QVERIFY(recorded.getItem(0, 0).fill.isDefaultCmyk);
    QVERIFY(!recorded.getItem(0, 1).fill.isDefaultCmyk);
    QVERIFY(!recorded.getItem(0, 2).fill.isDefaultCmyk);
}

void RasterSceneTest::limits()
{
    QFETCH(PDFRasterSceneLimits, limits);
    QFETCH(QByteArray, content);
    QFETCH(QString, expected);
    QFETCH(QString, error);

    RasterTestPage page;
    const QByteArray group = page.addGroup("7 0 9 9 re f 8 0 9 9 re f", true, false);
    const QByteArray image = page.addImage({ 100, 100, 8, "/DeviceGray", std::vector<unsigned int>(10000, 0), QByteArray() });
    for (int i = 1; content.contains("MASK") && i <= 3; ++i)
    {
        content.replace("MASK" + QByteArray::number(i), page.addMaskState(page.createSoftMask("Alpha", page.addGroup(QByteArray(), true, false))));
    }
    page.add(content.replace("GROUP", group).replace("FONT", content.contains("FONT") ? page.addOutlineFont() : QByteArray()).replace("IMAGE", image));
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
    QVERIFY(recorded.scene);
    QCOMPARE(recorded.errors, QStringList(error));
    QCOMPARE(describe(recorded, 0), expected);
}

void RasterSceneTest::depth()
{
    // The page, the groups 1 to 3, inside of each other
    RasterTestPage page;
    const QByteArray third = page.addGroup("4 0 9 9 re f", true, false);
    const QByteArray second = page.addGroup("3 0 9 9 re f " + third + " Do", true, false);
    const QByteArray first = page.addGroup("2 0 9 9 re f " + second + " Do", true, false);
    page.add("1 0 9 9 re f " + first + " Do 5 0 9 9 re f");
    const PDFDocument document = page.build();

    PDFRasterSceneLimits limits;
    limits.maximumDepth = 4;
    const RecordedScene whole = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(whole.errors, QStringList());
    QCOMPARE(describe(whole, 0), QString("1 group(2 group(3 group(4))) 5"));

    limits.maximumDepth = 3;
    const RecordedScene cut = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(cut.errors, QStringList("Transparency groups are nested too deeply, the innermost ones were not painted."));
    QCOMPARE(describe(cut, 0), QString("1 group(2 group(3)) 5"));
}

void RasterSceneTest::depthOfCellsAndMasks()
{
    // The page is 1, the group 2; a cell, a mask and a group inside of the group are too deep for the limit 2
    RasterTestPage page;
    const QByteArray pattern = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray inner = page.addGroup("9 0 9 9 re f", true, false);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", inner));
    const QByteArray group = page.addGroup("2 0 9 9 re f q /Pattern cs " + pattern + " scn 3 0 9 9 re f Q q " + mask + " gs 4 0 9 9 re f Q " + inner + " Do", true, false);
    page.add("q /Pattern cs " + pattern + " scn 1 0 9 9 re f Q " + group + " Do 5 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFRasterSceneLimits limits;
    limits.maximumDepth = 2;
    const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(recorded.errors, QStringList("Transparency groups are nested too deeply, the innermost ones were not painted."));
    QCOMPARE(describe(recorded, 0), QString("1 group(2 4) 5"));

    // Everything inside of a group, which is too deep, is left out too
    limits.maximumDepth = 1;
    const RecordedScene flat = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(describe(flat, 0), QString("5"));
}

void RasterSceneTest::nestedPatterns()
{
    // Each pattern is painted by the one before it: the processor allows 8 of them inside of each other
    RasterTestPage page;
    QByteArray pattern = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    for (int i = 1; i < 12; ++i)
    {
        pattern = page.addTilingPattern("0 0 1 1 re f /Pattern cs " + pattern + " scn 0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    }
    page.add("/Pattern cs " + pattern + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList("Tiling patterns are nested too deeply, the innermost pattern was not painted."));
    QCOMPARE(recorded.scene->tilings.size(), size_t(8));
}

void RasterSceneTest::depthOfSharedObjects()
{
    // Each mask uses the one before it. Used from the first one, each of them is recorded at a small depth and found again
    // by the next one, but their chain is as deep as if the last one was used first.
    PDFRasterSceneLimits limits;
    limits.maximumDepth = 6;
    for (const bool isReversed : { false, true })
    {
        RasterTestPage page;
        QByteArrayList masks;
        for (int i = 0; i < 10; ++i)
        {
            masks << page.addMaskState(page.createSoftMask("Alpha", page.addGroup((i > 0 ? masks.back() + " gs " : QByteArray()) + "0 0 9 9 re f", true, false)));
        }
        const QByteArray none = page.addState("/SMask /None");
        for (int i = 0; i < 10; ++i)
        {
            page.add("q " + masks[isReversed ? 9 - i : i] + " gs 0 0 9 9 re f Q ");
        }
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        QCOMPARE(recorded.errors, QStringList("Transparency groups are nested too deeply, the innermost ones were not painted."));
        QVERIFY(!recorded.scene->groups.front().items.empty());
    }
}

void RasterSceneTest::inheritedStates_data()
{
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<bool>("isMaskDifferent");
    QTest::addColumn<bool>("isCellDifferent");

    // Each row changes one parameter of the graphic state, which was set before it to: 3 w, 1 J, 1 j, 5 M, [2 1] 1 d, /Saturation ri,
    // 1 Tc 2 Tw 90 Tz 11 TL, the first font 9 Tf, 2 Tr, 1 Ts, /ca 1 /CA 1 /BM /Normal /AIS false /OP false /op false /OPM 0 /TK true
    // and /UseBlackPtComp /Default
    QTest::newRow("nothing") << QByteArray() << false << false;
    QTest::newRow("same values") << QByteArray("5 w 3 w 0 J 1 J [2 1] 0 d [2 1] 1 d /SECOND 9 Tf /FIRST 9 Tf") << false << false;
    QTest::newRow("line width") << QByteArray("4 w") << true << true;
    QTest::newRow("line cap") << QByteArray("2 J") << true << true;
    QTest::newRow("line join") << QByteArray("2 j") << true << true;
    QTest::newRow("miter limit") << QByteArray("6 M") << true << true;
    QTest::newRow("dash array") << QByteArray("[2 3] 1 d") << true << true;
    QTest::newRow("length of the dash array") << QByteArray("[2 1 2 1] 1 d") << true << true;
    QTest::newRow("dash phase") << QByteArray("[2 1] 2 d") << true << true;
    QTest::newRow("intent") << QByteArray("/Perceptual ri") << true << true;
    QTest::newRow("black point compensation") << QByteArray("/BPC gs") << true << true;
    QTest::newRow("overprint of strokes") << QByteArray("/STROKEOP gs") << true << true;
    QTest::newRow("overprint of fills") << QByteArray("/FILLOP gs") << true << true;
    QTest::newRow("overprint mode") << QByteArray("/OPM gs") << true << true;
    QTest::newRow("character spacing") << QByteArray("2 Tc") << true << true;
    QTest::newRow("word spacing") << QByteArray("3 Tw") << true << true;
    QTest::newRow("horizontal scaling") << QByteArray("80 Tz") << true << true;
    QTest::newRow("leading") << QByteArray("12 TL") << true << true;
    QTest::newRow("font") << QByteArray("/SECOND 9 Tf") << true << true;
    QTest::newRow("font size") << QByteArray("/FIRST 10 Tf") << true << true;
    QTest::newRow("text rendering mode") << QByteArray("1 Tr") << true << true;
    QTest::newRow("text rise") << QByteArray("2 Ts") << true << true;
    QTest::newRow("text knockout") << QByteArray("/NOKNOCKOUT gs") << true << true;
    // 11.6.7: a cell has the initial value of the parameters of the transparency and the initial colors
    QTest::newRow("alpha is shape") << QByteArray("/SHAPE gs") << true << false;
    QTest::newRow("fill color") << QByteArray("0.75 g") << true << false;
    QTest::newRow("fill color space") << QByteArray("0.5 0.5 0.5 rg") << true << false;
    QTest::newRow("stroke color") << QByteArray("0.25 G") << true << false;
    QTest::newRow("stroke color space") << QByteArray("0 0 0 RG") << true << false;
    // The same value in another space
    QTest::newRow("calibrated fill color") << QByteArray("/CALGRAY cs 0.5 scn") << true << false;
    QTest::newRow("calibrated stroke color") << QByteArray("/CALGRAY CS 0 SCN") << true << false;
    // 11.6.6: they are reset for a group too
    QTest::newRow("alpha and blend mode") << QByteArray("/ALPHA gs") << false << false;
}

void RasterSceneTest::inheritedStates()
{
    // A soft mask and a cell, which inherit another state, are other objects with another content. The same ones are shared.
    QFETCH(QByteArray, state);
    QFETCH(bool, isMaskDifferent);
    QFETCH(bool, isCellDifferent);

    RasterTestPage page;
    const QByteArray initial = page.addState("/ca 1 /CA 1 /BM /Normal /AIS false /OP false /op false /OPM 0 /TK true /UseBlackPtComp /Default");
    const std::vector<std::pair<QByteArray, QByteArray>> names = { { "/FIRST", page.addOutlineFont() }, { "/SECOND", page.addOutlineFont() }, { "/BPC", page.addState("/UseBlackPtComp /ON") },
        { "/STROKEOP", page.addState("/OP true /op false") }, { "/FILLOP", page.addState("/op true") }, { "/OPM", page.addState("/OPM 1") }, { "/NOKNOCKOUT", page.addState("/TK false") },
        { "/CALGRAY", page.addColorSpace("[/CalGray << /WhitePoint [0.95 1 1.09] >>]") }, { "/SHAPE", page.addState("/AIS true") }, { "/ALPHA", page.addState("/ca 0.5 /CA 0.25 /BM /Multiply") } };
    QByteArray base = initial + " gs 0.5 g 0 G 3 w 1 J 1 j 5 M [2 1] 1 d /Saturation ri 1 Tc 2 Tw 90 Tz 11 TL /FIRST 9 Tf 2 Tr 1 Ts ";
    for (const auto& [name, resource] : names)
    {
        base.replace(name, resource);
        state.replace(name, resource);
    }

    // The word spacing needs a font with a space
    const QByteArray space = page.addResource("Font", page.addObject("<< /Type /Font /Subtype /Type3 /FontBBox [0 0 1 1] /FontMatrix [1 0 0 1 0 0] /CharProcs << /A " + page.addStream(QByteArray(), "1 0 0 0 1 1 d1 0 0 1 1 re f") +
                                                                     " /space " + page.addStream(QByteArray(), "1 0 d0") + " >> /Encoding << /Type /Encoding /Differences [32 /space 65 /A] >> /FirstChar 32 /LastChar 65 /Widths [1" + QByteArray(" 0").repeated(32) + " 1] /Resources << >> >>"));
    const QByteArray content = "0 0 9 9 re B BT (A) Tj T* (A) Tj " + space + " 9 Tf (A A) Tj ET";
    const QByteArray pattern = page.addTilingPattern(content, QRectF(0, 0, 99, 99), 99, 99);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(content, true, false)));
    const QByteArray form = page.addForm("/Pattern cs " + pattern + " scn 0 0 9 9 re f");
    const QByteArray objects = " " + form + " Do " + mask + " gs 0 0 9 9 re f Q ";
    page.add("q " + base + objects + "q " + base + state + objects + "q " + base + objects);
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(6));

    auto getCell = [&](size_t index) { return scene.tilings.at(size_t(recorded.getItem(0, 2 * index).fill.pattern)).cell; };
    auto getMask = [&](size_t index) { return scene.softMasks.at(size_t(recorded.getItem(0, 2 * index + 1).state.softMask)).group; };
    QCOMPARE(getCell(2), getCell(0));
    QCOMPARE(getMask(2), getMask(0));
    QCOMPARE(getCell(1) != getCell(0), isCellDifferent);
    QCOMPARE(getMask(1) != getMask(0), isMaskDifferent);
    // The difference is a real one
    QCOMPARE(dump(scene, getCell(1)) != dump(scene, getCell(0)), isCellDifferent);
    QCOMPARE(dump(scene, getMask(1)) != dump(scene, getMask(0)), isMaskDifferent);
}

void RasterSceneTest::matricesOfMasks_data()
{
    QTest::addColumn<QByteArray>("matrix");
    QTest::addColumn<bool>("isShared");

    QTest::newRow("same") << QByteArray("2 0 0 2 0 0 cm 0.5 0 0 0.5 0 0 cm") << true;
    QTest::newRow("m11") << QByteArray("2 0 0 1 0 0 cm") << false;
    QTest::newRow("m12") << QByteArray("1 2 0 1 0 0 cm") << false;
    QTest::newRow("m21") << QByteArray("1 0 2 1 0 0 cm") << false;
    QTest::newRow("m22") << QByteArray("1 0 0 2 0 0 cm") << false;
    QTest::newRow("dx") << QByteArray("1 0 0 1 2 0 cm") << false;
    QTest::newRow("dy") << QByteArray("1 0 0 1 0 2 cm") << false;
}

void RasterSceneTest::matricesOfMasks()
{
    // The matrix of a soft mask, of a pattern, of a shading, of a clip and of a clipping glyph
    QFETCH(QByteArray, matrix);
    QFETCH(bool, isShared);

    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false)));
    const QByteArray pattern = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray shading = page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    const QByteArray form = page.addForm(mask + " gs /Pattern cs " + pattern + " scn /Pattern CS " + shading + " SCN 0 0 9 9 re W B 0 g BT " + font + " 9 Tf 7 Tr (A) Tj ET 0 0 9 9 re f");
    page.add(form + " Do " + matrix + " " + form + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(4));

    const PDFRasterItem& first = recorded.getItem(0, 0);
    const PDFRasterItem& second = recorded.getItem(0, 2);
    QCOMPARE(first.state.softMask == second.state.softMask, isShared);
    QCOMPARE(first.fill.pattern == second.fill.pattern, isShared);
    QCOMPARE(first.strokePaint.pattern == second.strokePaint.pattern, isShared);
    QCOMPARE(scene.tilings.at(size_t(first.fill.pattern)).cell, scene.tilings.at(size_t(second.fill.pattern)).cell);
    // The clips: /BBox of the form, the path and the glyph
    QCOMPARE(first.state.clip == second.state.clip, isShared);
    QCOMPARE(recorded.getItem(0, 1).state.clip == recorded.getItem(0, 3).state.clip, isShared);
    QCOMPARE(scene.clips.size(), size_t(isShared ? 4 : 7));
}

void RasterSceneTest::sharedClips_data()
{
    QTest::addColumn<QByteArray>("clip");
    QTest::addColumn<bool>("isShared");

    QTest::newRow("same") << QByteArray("0 0 9 9 re W n") << true;
    QTest::newRow("point") << QByteArray("0 0 9 8 re W n") << false;
    QTest::newRow("fill rule") << QByteArray("0 0 9 9 re W* n") << false;
    QTest::newRow("matrix") << QByteArray("2 0 0 2 0 0 cm 0 0 9 9 re W n") << false;
    QTest::newRow("elements") << QByteArray("0 0 m 9 0 l 9 9 l 0 9 l W n") << false;
    QTest::newRow("curve in place of lines") << QByteArray("0 0 m 9 0 9 9 0 9 c h W n") << false;
    QTest::newRow("more points") << QByteArray("0 0 9 9 re 1 1 1 1 re W n") << false;
    QTest::newRow("text") << QByteArray("BT /FIRST 9 Tf 7 Tr (A) Tj ET") << false;
    QTest::newRow("parent") << QByteArray("0 0 9 5 re W n 0 0 9 9 re W n") << false;
}

void RasterSceneTest::sharedClips()
{
    // Two clips after each other, and the second one again at the same place
    QFETCH(QByteArray, clip);
    QFETCH(bool, isShared);

    RasterTestPage page;
    clip.replace("/FIRST", page.addOutlineFont());
    page.add("q 0 0 9 9 re W n 1 0 9 9 re f Q q " + clip + " 2 0 9 9 re f Q q " + clip + " 3 0 9 9 re f Q ");
    page.add("q 0 0 9 9 re W n " + clip + " 4 0 9 9 re f Q");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    auto getClip = [&](size_t index) { return recorded.getItem(0, index).state.clip; };
    QCOMPARE(getClip(0) == getClip(1), isShared);
    QCOMPARE(getClip(1), getClip(2));
    // Clipped twice by the same path is clipped once
    QCOMPARE(getClip(0) == getClip(3), isShared);
}

void RasterSceneTest::sharedTextClips_data()
{
    QTest::addColumn<QByteArray>("text");
    QTest::addColumn<bool>("isShared");

    QTest::newRow("same") << QByteArray("/FIRST 9 Tf (AA) Tj") << true;
    QTest::newRow("fewer glyphs") << QByteArray("/FIRST 9 Tf (A) Tj") << false;
    QTest::newRow("more glyphs") << QByteArray("/FIRST 9 Tf (AAA) Tj") << false;
    QTest::newRow("position of the second glyph") << QByteArray("/FIRST 9 Tf (A) Tj 1 Tc (A) Tj 0 Tc") << true;
    QTest::newRow("another place of the second glyph") << QByteArray("/FIRST 9 Tf 1 Tc (AA) Tj 0 Tc") << false;
    QTest::newRow("outline") << QByteArray("/SECOND 9 Tf (AA) Tj") << false;
}

void RasterSceneTest::sharedTextClips()
{
    // Two clips by a text after each other: the second one is left out only if it is the same
    QFETCH(QByteArray, text);
    QFETCH(bool, isShared);

    RasterTestPage page;
    const QByteArray first = page.addOutlineFont();
    text.replace("/FIRST", first).replace("/SECOND", page.addOutlineFont());
    page.add("BT " + first + " 9 Tf 7 Tr (AA) Tj ET 1 0 9 9 re f BT " + text + " ET 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.getItem(0, 0).state.clip == recorded.getItem(0, 1).state.clip, isShared);
    QCOMPARE(recorded.scene->clips.size(), size_t(isShared ? 2 : 3));
}

void RasterSceneTest::defaultColorSpaces()
{
    // 8.6.5.6: a device space is remapped by the resources of the content, to which it belongs. The objects are used by the
    // page and by a form with another /DefaultRGB, in both orders.
    for (const bool isPageFirst : { true, false })
    {
        RasterTestPage page;
        const QByteArray calRgb = "[/CalRGB << /WhitePoint [0.95 1 1.09] /Gamma [2 2 2] >>]";
        const QByteArray function = RasterTestPage::createExponentialFunction({ 0, 0, 0 }, { 1, 1, 1 });
        const QByteArray image = page.addStream("/Subtype /Image /Width 1 /Height 1 /BitsPerComponent 8 /ColorSpace /DeviceRGB", "abc");
        const QByteArray shading = page.addObject("<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 1 0] /Function " + function + " >>");
        const QByteArray pattern = page.addObject("<< /PatternType 2 /Shading " + shading + " >>");
        // The groups have resources of their own, which decide about their /CS; the last one inherits them
        const QByteArray groupEntries = "/Subtype /Form /BBox [0 0 99 99] /Group << /S /Transparency /I true /CS /DeviceRGB >> ";
        const QByteArray plainGroup = page.addStream(groupEntries + "/Resources << >>", "0 0 9 9 re f");
        const QByteArray calibratedGroup = page.addStream(groupEntries + "/Resources << /ColorSpace << /DefaultRGB " + calRgb + " >> >>", "0 0 9 9 re f");
        const QByteArray inheritingGroup = page.addStream(groupEntries, "0 0 9 9 re f");
        auto addMask = [&page](const QByteArray& group) { return page.addObject("<< /SMask << /S /Luminosity /G " + group + " >> >>"); };
        const QByteArray plainMask = addMask(plainGroup);
        const QByteArray calibratedMask = addMask(calibratedGroup);
        const QByteArray inheritingMask = addMask(inheritingGroup);

        const QByteArray content = "/Image Do /Shading sh /Pattern cs /Pattern1 scn 0 0 9 9 re f 0 g /Plain Do /Calibrated Do /Inheriting Do "
                                   "q /PlainMask gs 0 0 9 9 re f Q q /CalibratedMask gs 0 0 9 9 re f Q q /InheritingMask gs 0 0 9 9 re f Q";
        const QByteArray resources = "/XObject << /Image " + image + " /Plain " + plainGroup + " /Calibrated " + calibratedGroup + " /Inheriting " + inheritingGroup + " >> /Shading << /Shading " + shading +
                                     " >> /Pattern << /Pattern1 " + pattern + " >> /ExtGState << /PlainMask " + plainMask + " /CalibratedMask " + calibratedMask + " /InheritingMask " + inheritingMask + " >> ";
        auto addContent = [&](const QByteArray& colorSpaces) { return page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources << " + resources + colorSpaces + " >>", content)); };
        const QByteArray plain = addContent(QByteArray());
        const QByteArray calibrated = addContent("/ColorSpace << /DefaultRGB " + calRgb + " >>");
        page.add((isPageFirst ? plain + " Do " + calibrated : calibrated + " Do " + plain) + " Do " + (isPageFirst ? plain : calibrated) + " Do");
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document);
        QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
        const PDFRasterScene& scene = *recorded.scene;
        constexpr size_t COUNT = 9;
        QCOMPARE(scene.groups.front().items.size(), 3 * COUNT);

        using ColorSpace = PDFAbstractColorSpace::ColorSpace;
        for (size_t use = 0; use < 3; ++use)
        {
            const ColorSpace own = (use == 1) == isPageFirst ? ColorSpace::CalRGB : ColorSpace::DeviceRGB;
            const ColorSpace expected[COUNT] = { own, own, own, ColorSpace::DeviceRGB, ColorSpace::CalRGB, own, ColorSpace::DeviceRGB, ColorSpace::CalRGB, own };
            for (size_t i = 0; i < COUNT; ++i)
            {
                const PDFRasterItem& item = recorded.getItem(0, use * COUNT + i);
                const PDFAbstractColorSpace* colorSpace = nullptr;
                if (item.type == PDFRasterItem::Type::Image)
                {
                    colorSpace = scene.images.at(size_t(item.image))->getColorSpace().data();
                }
                else if (item.type == PDFRasterItem::Type::Group)
                {
                    colorSpace = scene.groups.at(size_t(item.group)).colorSpace.data();
                }
                else if (item.state.softMask >= 0)
                {
                    colorSpace = scene.groups.at(size_t(scene.softMasks.at(size_t(item.state.softMask)).group)).colorSpace.data();
                }
                else
                {
                    colorSpace = scene.shadings.at(size_t(item.fill.pattern)).pattern->getShadingPattern()->getColorSpace();
                }
                QVERIFY2(colorSpace && colorSpace->getColorSpace() == expected[i], qPrintable(QString("use %1, object %2").arg(use).arg(i)));
            }
        }

        // What does not depend on the content is shared: one image, two shadings, two masks with own resources for each kind of the content
        QCOMPARE(scene.images.size(), size_t(2));
        QCOMPARE(scene.shadings.size(), size_t(4));
        QCOMPARE(scene.softMasks.size(), size_t(4));
    }
}

void RasterSceneTest::groupDefaults()
{
    // Table 145: /I and /K are false, when they are missing. A color space, which cannot be read, is an error and the group has none.
    for (const QByteArray& resources : { "<< >>", "5" })
    {
        RasterTestPage page;
        const QByteArray group = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources " + resources + " /Group << /S /Transparency /CS /Strange >>", "0 0 9 9 re f"));
        page.add(group + " Do");
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document);
        QCOMPARE(recorded.errors.size(), 1);
        const PDFRasterGroup& form = recorded.scene->groups.at(size_t(recorded.getItem(0, 0).group));
        QVERIFY(!form.isolated && !form.knockout && !form.colorSpace);
    }

    // Table 145 is only for the subtype /Transparency, which is the default one here
    for (const QByteArray& subtype : { "/S /Transparency", "", "/S /Strange", "/S (Transparency)" })
    {
        RasterTestPage page;
        page.setPageEntries("/Group << " + subtype + " /K true /CS /DeviceCMYK >>");
        page.add("0 0 9 9 re f");
        const PDFDocument document = page.build();
        const PDFRasterGroup group = RecordedScene::record(document).scene->groups.front();
        const bool isTransparency = subtype.isEmpty() || subtype == "/S /Transparency";
        QVERIFY2(group.knockout == isTransparency && bool(group.colorSpace) == isTransparency && group.isolated, subtype.constData());
    }
}

void RasterSceneTest::inheritedPatternOfOtherResources()
{
    // The pattern set on the page is painted in a form, whose resources remap its color space; then the form sets the same pattern
    RasterTestPage page;
    const QByteArray shading = page.addObject("<< /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }) + " >>");
    const QByteArray object = page.addObject("<< /PatternType 2 /Shading " + shading + " >>");
    const QByteArray pattern = page.addResource("Pattern", object);
    const QByteArray form = page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources << /Pattern << /P " + object + " >> /ColorSpace << /DefaultGray [/CalGray << /WhitePoint [0.95 1 1.09] >>] >> >>",
                                                                      "0 0 9 9 re f /Pattern cs /P scn 0 0 9 9 re f"));
    page.add("/Pattern cs " + pattern + " scn " + form + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    auto getSpace = [&](size_t index) { return recorded.scene->shadings.at(size_t(recorded.getItem(0, index).fill.pattern)).pattern->getShadingPattern()->getColorSpace()->getColorSpace(); };
    QVERIFY(getSpace(0) == PDFAbstractColorSpace::ColorSpace::DeviceGray);
    QVERIFY(getSpace(1) == PDFAbstractColorSpace::ColorSpace::CalGray);
}

void RasterSceneTest::cellResources_data()
{
    QTest::addColumn<QByteArray>("category");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QByteArray>("first");
    QTest::addColumn<QByteArray>("second");

    const QByteArray function = RasterTestPage::createExponentialFunction({ 0 }, { 1 });
    QTest::newRow("color spaces") << QByteArray("ColorSpace") << QByteArray("/N cs 1 scn 0 0 9 9 re f") << QByteArray("/DeviceGray") << RasterTestPage::createSeparation("Ink", "/DeviceGray", { 1 }, { 0 });
    QTest::newRow("graphic states") << QByteArray("ExtGState") << QByteArray("/N gs 0 0 9 9 re S") << QByteArray("<< /LW 5 >>") << QByteArray("<< /LW 6 >>");
    QTest::newRow("shadings") << QByteArray("Shading") << QByteArray("/N sh") << QByteArray("<< /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + function + " >>")
                              << QByteArray("<< /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 2 0] /Function " + function + " >>");
    QTest::newRow("patterns") << QByteArray("Pattern") << QByteArray("/Pattern cs /N scn 0 0 9 9 re f") << QByteArray("<< /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + function + " >> >>")
                              << QByteArray("<< /PatternType 2 /Matrix [2 0 0 2 0 0] /Shading << /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + function + " >> >>");
    QTest::newRow("objects") << QByteArray("XObject") << QByteArray("/N Do") << QByteArray("@1 0 9 9 re f") << QByteArray("@2 0 9 9 re f");
    QTest::newRow("fonts") << QByteArray("Font") << QByteArray("BT /N 9 Tf (A) Tj ET") << QByteArray("@") << QByteArray("@");
    QTest::newRow("properties") << QByteArray("Properties") << QByteArray("/OC /N BDC 1 0 9 9 re f EMC 2 0 9 9 re f") << QByteArray("@visible") << QByteArray("@hidden");
}

void RasterSceneTest::cellResources()
{
    // NOTES.txt 7.8.3: a cell and a mask without /Resources find a name in the content, which uses them, so they are other objects in another content
    QFETCH(QByteArray, category);
    QFETCH(QByteArray, content);
    QFETCH(QByteArray, first);
    QFETCH(QByteArray, second);

    RasterTestPage page;
    auto getValue = [&](QByteArray value)
    {
        if (category == "XObject")
        {
            return page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources << >>", value.mid(1));
        }
        if (category == "Font" || category == "Properties")
        {
            // The object of the resource is the last one, which was added
            const QByteArray name = category == "Font" ? page.addOutlineFont() : page.addLayer(value == "@visible");
            const int number = page.addObject("null").split(' ').front().toInt() - 1;
            return QByteArray::number(number) + " 0 R";
        }
        return value;
    };
    const QByteArray cell = page.addStream("/PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 99 99] /XStep 99 /YStep 99", content);
    const QByteArray mask = page.addObject("<< /SMask << /S /Alpha /G " + page.addStream("/Subtype /Form /BBox [0 0 99 99] /Group << /S /Transparency >>", content) + " >> >>");
    auto addForm = [&](const QByteArray& value)
    {
        QMap<QByteArray, QByteArray> categories = { { "Pattern", "/Cell " + cell }, { "ExtGState", "/Mask " + mask } };
        categories[category] += " /N " + getValue(value);
        QByteArray resources;
        for (auto it = categories.cbegin(); it != categories.cend(); ++it)
        {
            resources += "/" + it.key() + " << " + it.value() + " >> ";
        }
        return page.addResource("XObject", page.addStream("/Subtype /Form /BBox [0 0 99 99] /Resources << " + resources + " >>", "/Pattern cs /Cell scn 0 0 9 9 re f 0 g /Mask gs 0 0 9 9 re f"));
    };
    const QByteArray firstForm = addForm(first);
    page.add(firstForm + " Do " + addForm(second) + " Do " + firstForm + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(6));

    auto getCell = [&](size_t index) { return scene.tilings.at(size_t(recorded.getItem(0, 2 * index).fill.pattern)).cell; };
    auto getMask = [&](size_t index) { return scene.softMasks.at(size_t(recorded.getItem(0, 2 * index + 1).state.softMask)).group; };
    QVERIFY(dump(scene, getCell(0)) != dump(scene, getCell(1)));
    QVERIFY(dump(scene, getMask(0)) != dump(scene, getMask(1)));
    QCOMPARE(getCell(2), getCell(0));
    QCOMPARE(getMask(2), getMask(0));
}

void RasterSceneTest::sharedPaints()
{
    // The members of the keys of the cells, images and shadings, which are not in the graphic state
    RasterTestPage page;
    const QByteArray function = RasterTestPage::createExponentialFunction({ 0 }, { 1 });
    const QByteArray uncolored = page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2, QTransform(), false);
    const QByteArray otherUncolored = page.addTilingPattern("0 0 1 2 re f", QRectF(0, 0, 2, 2), 2, 2, QTransform(), false);
    const QByteArray rgb = page.addColorSpace("[/Pattern /DeviceRGB]");
    const QByteArray calRgb = page.addColorSpace("[/Pattern [/CalRGB << /WhitePoint [0.95 1 1.09] >>]]");
    // One object is both a shading and its pattern, so sh and the pattern have the same reference and the same matrix
    const QByteArray both = page.addObject("<< /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Background [1] /Function " + function + " >> "
                                           "/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + function + " >>");
    const QByteArray pattern = page.addResource("Pattern", both);
    const QByteArray shading = page.addResource("Shading", both);
    const QByteArray image = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const QByteArray otherImage = page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() });
    const QByteArray bpc = page.addState("/UseBlackPtComp /ON");
    auto addRect = [&page](const QByteArray& color) { page.add(color + " 0 0 9 9 re f "); };

    addRect(rgb + " cs 0 0.5 1 " + uncolored + " scn");         // 0
    addRect("0 0.5 1 " + uncolored + " scn");                   // 1
    addRect("0.25 0.5 1 " + uncolored + " scn");                // 2
    addRect("0 0.25 1 " + uncolored + " scn");                  // 3
    addRect("0 0.5 0.25 " + uncolored + " scn");                // 4
    addRect("0 0.5 1 " + otherUncolored + " scn");              // 5
    addRect(calRgb + " cs 0 0.5 1 " + uncolored + " scn");      // 6
    page.add(image + " Do " + image + " Do " + otherImage + " Do /Saturation ri " + image + " Do /Perceptual ri ");     // 7 - 10
    addRect("/Pattern cs " + pattern + " scn");                 // 11
    page.add(shading + " sh " + shading + " sh /Saturation ri " + shading + " sh /Perceptual ri " + bpc + " gs " + shading + " sh");     // 12 - 15
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(16));

    auto getCell = [&](size_t index) { return scene.tilings.at(size_t(recorded.getItem(0, index).fill.pattern)).cell; };
    QCOMPARE(getCell(1), getCell(0));
    for (size_t i = 2; i < 7; ++i)
    {
        QVERIFY2(getCell(i) != getCell(0), qPrintable(QString::number(i)));
    }
    QCOMPARE(scene.tilings.size(), size_t(6));

    QCOMPARE(recorded.getItem(0, 8).image, recorded.getItem(0, 7).image);
    QVERIFY(recorded.getItem(0, 9).image != recorded.getItem(0, 7).image);
    QVERIFY(recorded.getItem(0, 10).image != recorded.getItem(0, 7).image);
    QVERIFY(recorded.getItem(0, 10).state.renderingIntent == RenderingIntent::Saturation);  // An image without /Intent has the current one

    auto getShading = [&](size_t index) { return scene.shadings.at(size_t(recorded.getItem(0, index).fill.pattern)); };
    QVERIFY(!getShading(11).isOperator && getShading(12).isOperator);
    QCOMPARE(recorded.getItem(0, 13).fill.pattern, recorded.getItem(0, 12).fill.pattern);
    QVERIFY(getShading(14).renderingIntent == RenderingIntent::Saturation);
    QVERIFY(getShading(15).blackPointCompensation == BlackPointCompensationMode::ON && getShading(12).blackPointCompensation == BlackPointCompensationMode::Default);
    QCOMPARE(scene.shadings.size(), size_t(4));
}

void RasterSceneTest::unknownIntentOfShading()
{
    // 8.6.5.8: an unknown intent is RelativeColorimetric, also in the graphic state of a shading pattern
    RasterTestPage page;
    const QByteArray shading = "/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 });
    page.add("/Saturation ri /Pattern cs " + page.addShadingPattern(shading, "/ExtGState << /RI /Strange >>") + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->shadings.size(), size_t(1));
    QVERIFY(recorded.scene->shadings.front().renderingIntent == RenderingIntent::RelativeColorimetric);
}

void RasterSceneTest::initialStateOfShadingPattern()
{
    // 11.6.7: a pattern has the parameters of the beginning of its parent content, not those of the painted object
    RasterTestPage page;
    const QByteArray shading = "/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 });
    const QByteArray use = "/Pattern cs " + page.addShadingPattern(shading) + " scn 0 0 9 9 re f ";
    const QByteArray on = page.addState("/UseBlackPtComp /ON");
    page.add(on + " gs " + use + page.addForm(page.addState("/UseBlackPtComp /OFF") + " gs " + use) + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    auto getCompensation = [&recorded](size_t index) { return recorded.scene->shadings.at(size_t(recorded.getItem(0, index).fill.pattern)).blackPointCompensation; };
    QVERIFY(getCompensation(0) == BlackPointCompensationMode::Default);
    QVERIFY(getCompensation(1) == BlackPointCompensationMode::ON);

    // The graphic state of the pattern changes only the parameters that it has
    RasterTestPage intentPage;
    const auto createUse = [&](const QByteArray& entries) { return "/Pattern cs " + intentPage.addShadingPattern(shading, "/ExtGState << " + entries + " >>") + " scn 0 0 9 9 re f "; };
    intentPage.add("/Saturation ri " + intentPage.addState("/UseBlackPtComp /ON") + " gs " + intentPage.addForm(createUse("/UseBlackPtComp /OFF") + createUse("/RI /Perceptual")) + " Do");
    const PDFDocument intentDocument = intentPage.build();
    const RecordedScene intents = RecordedScene::record(intentDocument);
    auto getShading = [&intents](size_t index) { return intents.scene->shadings.at(size_t(intents.getItem(0, index).fill.pattern)); };
    QVERIFY(getShading(0).renderingIntent == RenderingIntent::Saturation && getShading(0).blackPointCompensation == BlackPointCompensationMode::OFF);
    QVERIFY(getShading(1).renderingIntent == RenderingIntent::Perceptual && getShading(1).blackPointCompensation == BlackPointCompensationMode::ON);
}

void RasterSceneTest::stencilMaskOfPattern()
{
    // The mask is one item, the processor does not paint its samples as a path
    RasterTestPage page;
    page.add("/Pattern cs " + page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) + " scn 20 0 0 20 0 0 cm BI /IM true /W 8 /H 1 /BPC 1 ID U EI");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->groups.front().items.size(), size_t(1));
    QVERIFY(recorded.getItem(0, 0).type == PDFRasterItem::Type::StencilMask);
    QVERIFY(recorded.getItem(0, 0).fill.type == PDFRasterPaint::Type::Tiling);
}

void RasterSceneTest::clipOfType3Glyph()
{
    // A glyph of one object has its own clip, also when there is no clip around the text. The glyph after it does not belong to its object.
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray clippedFont = page.addType3Font({ "1 0 d0 0 0 1 1 re W n 0 0 3 1 re f" });
    page.add("BT " + clippedFont + " 10 Tf (A) Tj " + font + " 10 Tf (A) Tj ET");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(describe(recorded, 0), QString("text(0 A)"));
    const size_t text = size_t(recorded.getItem(0, 0).group);
    QCOMPARE(describeClip(*recorded.scene, recorded.getItem(text, 0).state.clip), QString("[0 0 1 1]*10"));
    QCOMPARE(recorded.getItem(text, 1).state.clip, 0);
    QCOMPARE(recorded.getItem(text, 0).glyphs.size(), size_t(0));
}

void RasterSceneTest::textInsideOfType3Glyph()
{
    // 9.3.8: the text knockout is taken at the beginning of a text object. The one inside of the glyph of a Type 3 font begins after /TK
    // false, the one with the glyph before it, so their glyphs are not one run.
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    page.add("BT " + page.addState("/TK false") + " gs " + page.addType3Font({ "1 0 d0 BT " + font + " 1 Tf (A) Tj ET" }) + " 1 Tf (A) Tj " + font + " 1 Tf (A) Tj ET");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(describe(recorded, 0), QString("text(A A)"));
    const size_t text = size_t(recorded.getItem(0, 0).group);
    QVERIFY(!recorded.getItem(text, 0).isTextKnockout);
    QVERIFY(recorded.getItem(text, 1).isTextKnockout);
}

void RasterSceneTest::sharedPatternMatrices()
{
    // The same cell with other matrices of the pattern is recorded once; equal matrices of two patterns do not join them
    RasterTestPage page;
    const QByteArray cell = "/PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 5 5] /XStep 5 /YStep 5 /Resources << >>";
    const QByteArray first = page.addResource("Pattern", page.addStream(cell, "0 0 1 1 re f"));
    const QByteArray second = page.addResource("Pattern", page.addStream(cell, "0 0 1 2 re f"));
    const QByteArray scaled = page.addForm("/Pattern cs " + first + " scn 0 0 9 9 re f", "/Matrix [2 0 0 2 0 0]");
    page.add("/Pattern cs " + first + " scn 0 0 9 9 re f " + second + " scn 0 0 9 9 re f " + scaled + " Do " + first + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    auto getTiling = [&](size_t index) { return scene.tilings.at(size_t(recorded.getItem(0, index).fill.pattern)); };
    QCOMPARE(scene.tilings.size(), size_t(3));
    QCOMPARE(getTiling(2).cell, getTiling(0).cell);
    QVERIFY(getTiling(1).cell != getTiling(0).cell);
    QCOMPARE(getTiling(2).matrix, QTransform(2, 0, 0, 2, 0, 0));
    QCOMPARE(recorded.getItem(0, 3).fill.pattern, recorded.getItem(0, 0).fill.pattern);
}

void RasterSceneTest::smallCells()
{
    // Any positive size of the cell and any step is valid
    RasterTestPage page;
    page.add("/Pattern cs " + page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 0.25, 0.25), 0.25, 0.25) + " scn 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->tilings.size(), size_t(1));
    const PDFRasterTiling& tiling = recorded.scene->tilings.front();
    QCOMPARE(tiling.boundingBox, QRectF(0, 0, 0.25, 0.25));
    QVERIFY(tiling.xStep == 0.25 && tiling.yStep == 0.25);

    // A cell without an area and an infinite step paint nothing
    const double large = 1.0e308;
    for (const auto& [box, xStep, yStep] : { std::make_tuple(QRectF(0, 0, 0, 5), 2.0, 2.0), std::make_tuple(QRectF(0, 0, 5, 0), 2.0, 2.0), std::make_tuple(QRectF(0, 0, 5, 5), large, large) })
    {
        RasterTestPage emptyPage;
        emptyPage.add("/Pattern cs " + emptyPage.addTilingPattern("0 0 1 1 re f", box, xStep, yStep) + " scn 0 0 9 9 re f");
        const PDFDocument emptyDocument = emptyPage.build();
        const RecordedScene empty = RecordedScene::record(emptyDocument);
        QVERIFY(empty.scene->groups.front().items.empty());
        QVERIFY(empty.scene->tilings.empty());
    }
}

void RasterSceneTest::sharedOutlines()
{
    // One geometry for a glyph of one font, in more sizes and text objects; the glyph of another font has its own
    RasterTestPage page;
    const QByteArray first = page.addOutlineFont();
    const QByteArray second = page.addOutlineFont();
    page.add("BT " + first + " 9 Tf (A) Tj ET BT " + first + " 9 Tf (A) Tj ET BT " + second + " 9 Tf (A) Tj ET");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    auto getOutline = [&](size_t index) { return recorded.getItem(0, index).glyphs.front().outline; };
    QCOMPARE(getOutline(1).get(), getOutline(0).get());
    QVERIFY(getOutline(2) != getOutline(0));
}

void RasterSceneTest::textOutOfTextObjects()
{
    // It is not allowed (9.4.1), but it is painted: each string is one element, never a part of the text object before it
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    const QByteArray noKnockout = page.addState("/TK false");
    page.add("BT " + font + " 9 Tf (A) Tj ET (AA) Tj 1 0 0 rg (A) Tj 0 g " + noKnockout + " gs (A) Tj");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(describe(recorded, 0), QString("A AA A A"));
    QVERIFY(recorded.getItem(0, 1).isTextKnockout);
    QVERIFY(!recorded.getItem(0, 3).isTextKnockout);
}

void RasterSceneTest::clipInsideOfText()
{
    // The clip cannot change inside of a valid text object. If it does, then every item keeps its own clip.
    RasterTestPage page;
    const QByteArray font = page.addOutlineFont();
    page.add("0 0 99 99 re W n BT " + font + " 9 Tf (A) Tj 0 0 50 50 re W n (A) Tj ET 0 0 9 9 re f ");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(describe(recorded, 0), QString("text(A A) 0"));
    const PDFRasterItem& text = recorded.getItem(0, 0);
    QCOMPARE(text.state.clip, 0);
    QCOMPARE(describeClip(scene, recorded.getItem(size_t(text.group), 0).state.clip), QString("[0 0 99 99]"));
    QCOMPARE(describeClip(scene, recorded.getItem(size_t(text.group), 1).state.clip), QString("[0 0 99 99] [0 0 50 50]"));
    QCOMPARE(describeClip(scene, recorded.getItem(0, 1).state.clip), QString("[0 0 99 99] [0 0 50 50]"));

    // The clip restored by Q divides the runs too
    RasterTestPage restoredPage;
    restoredPage.add("BT " + restoredPage.addOutlineFont() + " 9 Tf q 0 0 50 50 re W n (A) Tj Q (A) Tj ET");
    const PDFDocument restoredDocument = restoredPage.build();
    const RecordedScene restored = RecordedScene::record(restoredDocument);
    QCOMPARE(describe(restored, 0), QString("text(A A)"));
}

void RasterSceneTest::defaultBackdrop()
{
    // Table 142: without /BC the backdrop is black, the initial color of the space of the group
    RasterTestPage page;
    for (const QByteArray& space : { "/DeviceGray", "/DeviceRGB", "/DeviceCMYK" })
    {
        page.add("q " + page.addMaskState(page.createSoftMask("Luminosity", page.addGroup("0 0 9 9 re f", true, false, space))) + " gs 0 0 9 9 re f Q ");
    }
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const std::vector<std::vector<float>> black = { { 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f } };
    QCOMPARE(recorded.scene->softMasks.size(), black.size());
    for (size_t i = 0; i < black.size(); ++i)
    {
        const PDFColor& backdrop = recorded.scene->softMasks[i].backdrop;
        for (size_t j = 0; j < backdrop.size(); ++j)
        {
            QCOMPARE(backdrop[j], black[i].at(j));
        }
    }
}

void RasterSceneTest::incompleteObjects()
{
    // A mask and a cell are used in a deep place first, where only a part of them fits. In a shallower place they are whole again, and
    // what was recorded there is not changed by the use in the deep place.
    for (const bool isDeepFirst : { true, false })
    {
        RasterTestPage page;
        const QByteArray inner = page.addGroup("1 0 9 9 re f", true, false);
        const QByteArray content = "0 0 9 9 re f " + inner + " Do";
        const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(content, true, false)));
        // The outer mask is cut only inside of the mask, which it uses
        const QByteArray outerMask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(mask + " gs 0 0 9 9 re f", true, false)));
        const QByteArray pattern = page.addTilingPattern(content, QRectF(0, 0, 5, 5), 5, 5);
        const QByteArray objects = "q " + mask + " gs 5 0 9 9 re f Q q " + outerMask + " gs 6 0 9 9 re f Q /Pattern cs " + pattern + " scn 7 0 9 9 re f 0 g ";
        const QByteArray deep = page.addGroup(page.addGroup(objects, true, false) + " Do", true, false) + " Do ";
        page.add(isDeepFirst ? deep + objects + objects : objects + objects + deep);
        const PDFDocument document = page.build();
        const QStringList deepObjects = { "5(0) 6(0) 7(0)", "5(0 group(1)) 6(0(0)) 7(0 group(1))", "5(0 group(1)) 6(0(0 group(1))) 7(0 group(1))" };

        // The page, the outer mask, the mask, the group: 4 levels, and 2 more in the deep place
        PDFRasterSceneLimits limits;
        for (limits.maximumDepth = 4; limits.maximumDepth <= 6; ++limits.maximumDepth)
        {
            const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
            QCOMPARE(recorded.errors.isEmpty(), limits.maximumDepth == 6);
            const PDFRasterScene& scene = *recorded.scene;
            const size_t firstItem = isDeepFirst ? 1 : 0;
            QCOMPARE(scene.groups.front().items.size(), size_t(7));

            // In the deep place, there is always the same: everything what fits, whatever was recorded before
            const PDFRasterItem& deepItem = recorded.getItem(0, isDeepFirst ? 0 : 6);
            const PDFRasterItem& deepGroup = recorded.getItem(size_t(deepItem.group), 0);
            QCOMPARE(describeNested(recorded, deepGroup.group), deepObjects.at(limits.maximumDepth - 4));
            for (size_t i = 0; i < 2; ++i)
            {
                const PDFRasterItem& masked = recorded.getItem(0, firstItem + 3 * i);
                const PDFRasterItem& outer = recorded.getItem(0, firstItem + 3 * i + 1);
                const PDFRasterItem& tiled = recorded.getItem(0, firstItem + 3 * i + 2);
                auto getMaskGroup = [&scene](const PDFRasterItem& item) { return scene.softMasks.at(size_t(item.state.softMask)).group; };
                QCOMPARE(describe(recorded, getMaskGroup(masked)), QString("0 group(1)"));
                QCOMPARE(describe(recorded, getMaskGroup(recorded.getItem(size_t(getMaskGroup(outer)), 0))), QString("0 group(1)"));
                QCOMPARE(describe(recorded, scene.tilings.at(size_t(tiled.fill.pattern)).cell), QString("0 group(1)"));
                // The whole objects are shared
                QCOMPARE(masked.state.softMask, recorded.getItem(0, firstItem).state.softMask);
                QCOMPARE(outer.state.softMask, recorded.getItem(0, firstItem + 1).state.softMask);
                QCOMPARE(tiled.fill.pattern, recorded.getItem(0, firstItem + 2).fill.pattern);
            }
        }
    }
}

void RasterSceneTest::incompleteForms()
{
    // The processor draws 32 forms inside of each other. A mask, which was cut by it, is whole on the page.
    RasterTestPage page;
    QByteArray chain = page.addForm("1 0 9 9 re f");
    for (int i = 0; i < 9; ++i)
    {
        chain = page.addForm(chain + " Do");
    }
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f " + chain + " Do", true, false)));
    QByteArray deep = page.addForm(mask + " gs 2 0 9 9 re f");
    for (int i = 0; i < 24; ++i)
    {
        deep = page.addForm(deep + " Do");
    }
    page.add(deep + " Do " + mask + " gs 3 0 9 9 re f " + deep + " Do");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 1);
    QCOMPARE(describe(recorded, 0), QString("2 3 2"));
    auto getMaskGroup = [&](size_t index) { return recorded.scene->softMasks.at(size_t(recorded.getItem(0, index).state.softMask)).group; };
    QCOMPARE(describe(recorded, getMaskGroup(0)), QString("0"));
    QCOMPARE(describe(recorded, getMaskGroup(1)), QString("0 1"));
    QCOMPARE(getMaskGroup(2), getMaskGroup(1));
}

void RasterSceneTest::incompletePlaces()
{
    // The processor allows 8 patterns inside of each other. The same object is used inside of 7 patterns and inside of 7 forms: it is the
    // same number of the levels and of the contents, but only the patterns leave something out.
    for (const bool isPatternFirst : { true, false })
    {
        RasterTestPage page;
        const QByteArray inner = page.addTilingPattern("1 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
        const QByteArray object = page.addTilingPattern("0 0 9 9 re f /Pattern cs " + inner + " scn 2 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
        const QByteArray content = "/Pattern cs " + object + " scn 3 0 9 9 re f";
        QByteArray pattern = page.addTilingPattern(content, QRectF(0, 0, 5, 5), 5, 5);
        QByteArray group = page.addGroup(content, true, false);
        for (int i = 0; i < 6; ++i)
        {
            pattern = page.addTilingPattern("/Pattern cs " + pattern + " scn 4 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
            group = page.addGroup(group + " Do", true, false);
        }
        const QByteArray patternUse = "/Pattern cs " + pattern + " scn 4 0 9 9 re f ";
        const QByteArray groupUse = group + " Do ";
        page.add(isPatternFirst ? patternUse + groupUse + patternUse : groupUse + patternUse + groupUse);
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document);
        const PDFRasterScene& scene = *recorded.scene;
        QCOMPARE(scene.groups.front().items.size(), size_t(3));
        for (size_t i = 0; i < 3; ++i)
        {
            const bool isPattern = (i == 1) != isPatternFirst;
            const PDFRasterItem* item = &recorded.getItem(0, i);
            for (int j = 0; j < 7; ++j)
            {
                item = &recorded.getItem(size_t(isPattern ? scene.tilings.at(size_t(item->fill.pattern)).cell : item->group), 0);
            }
            // A cell recorded whole is used everywhere
            QCOMPARE(describe(recorded, scene.tilings.at(size_t(item->fill.pattern)).cell), QString(isPattern && isPatternFirst ? "0" : "0 2"));
        }
        QCOMPARE(recorded.errors, isPatternFirst ? QStringList("Tiling patterns are nested too deeply, the innermost pattern was not painted.") : QStringList());
    }
}

void RasterSceneTest::incompleteMasks()
{
    // The mask is cut inside of another mask, where the nesting of the forms and of the patterns is the same as on the page
    RasterTestPage page;
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f " + page.addGroup("1 0 9 9 re f", true, false) + " Do", true, false)));
    const QByteArray outerMask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(mask + " gs 2 0 9 9 re f", true, false)));
    page.add("q " + outerMask + " gs 3 0 9 9 re f Q " + mask + " gs 4 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFRasterSceneLimits limits;
    limits.maximumDepth = 3;
    const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(recorded.errors.size(), 1);
    QCOMPARE(describeNested(recorded, 0), QString("3(2(0)) 4(0 group(1))"));
}

void RasterSceneTest::incompleteUses()
{
    // Inside of 7 patterns, a pattern loses the one inside of it, and a mask uses it again. So the mask is not complete too, and it is
    // recorded again on the page.
    RasterTestPage page;
    const QByteArray inner = page.addTilingPattern("1 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
    const QByteArray object = "/Pattern cs " + page.addTilingPattern("0 0 9 9 re f /Pattern cs " + inner + " scn 2 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5) + " scn 3 0 9 9 re f ";
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(object, true, false)));
    QByteArray pattern = page.addTilingPattern(object + "0 g " + mask + " gs 4 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
    for (int i = 0; i < 6; ++i)
    {
        pattern = page.addTilingPattern("/Pattern cs " + pattern + " scn 5 0 9 9 re f", QRectF(0, 0, 5, 5), 5, 5);
    }
    page.add("/Pattern cs " + pattern + " scn 6 0 9 9 re f 0 g " + mask + " gs 7 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors.size(), 1);
    QCOMPARE(describeNested(recorded, 0), QString("6(5(5(5(5(5(5(3(0) 4(3(0))))))))) 7(3(0 2(1)))"));
}

void RasterSceneTest::depthOfPaints_data()
{
    QTest::addColumn<int>("level");
    QTest::addColumn<QByteArray>("paint");
    QTest::newRow("fill") << 0 << QByteArray("/Pattern cs PATTERN scn 9 0 9 9 re f");
    QTest::newRow("stroke") << 0 << QByteArray("/Pattern CS PATTERN SCN 9 0 9 9 re S");
    QTest::newRow("soft mask") << 0 << QByteArray("MASK gs 9 0 9 9 re f");
    QTest::newRow("group") << 0 << QByteArray("GROUP Do");
    // The text object is one more level, but only while it is recorded: a single run needs no group
    QTest::newRow("text") << 1 << QByteArray("BT FONT 9 Tf /Pattern cs PATTERN scn (A) Tj ET");
    QTest::newRow("glyph of a Type 3 font") << 2 << QByteArray("BT TYPE3 9 Tf (A) Tj ET");
}

void RasterSceneTest::depthOfPaints()
{
    // An object, which has a group inside, is recorded on the page and then used in a group, where it does not fit any more
    QFETCH(int, level);
    QFETCH(QByteArray, paint);
    RasterTestPage page;
    paint.replace("FONT", page.addOutlineFont());
    const QByteArray inner = page.addGroup("1 0 9 9 re f", true, false);
    const QByteArray outer = page.addGroup(inner + " Do", true, false);
    const QByteArray pattern = page.addTilingPattern(inner + " Do", QRectF(0, 0, 5, 5), 5, 5);
    paint.replace("PATTERN", pattern);
    paint.replace("TYPE3", page.addType3Font({ "1 0 d0 /Pattern cs " + pattern + " scn 0 0 1 1 re f" }));
    paint.replace("MASK", page.addMaskState(page.createSoftMask("Alpha", outer)));
    paint.replace("GROUP", outer);
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("4 0 9 9 re f " + paint, true, false)));
    const QByteArray masked = "q " + mask + " gs 0 0 9 9 re f Q ";
    QByteArray group = page.addGroup(masked + "2 0 9 9 re f", true, false);
    QString expected = "group(0 2)";
    for (int i = 0; i < level; ++i)
    {
        group = page.addGroup(group + " Do", true, false);
        expected = "group(" + expected + ")";
    }
    page.add(masked + group + " Do 3 0 9 9 re f");
    const PDFDocument document = page.build();

    // The page, the mask, the object, its group: 4 levels; 5 in the group
    PDFRasterSceneLimits limits;
    limits.maximumDepth = 5 + level;
    QVERIFY(RecordedScene::record(document, nullptr, limits).errors.isEmpty());
    limits.maximumDepth = 4 + level;
    const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(recorded.errors.size(), 1);
    QVERIFY2(recorded.violation.isEmpty(), qPrintable(recorded.violation));
    QCOMPARE(describe(recorded, 0), "0 " + expected + " 3");
    // The mask in the group is another one, without the innermost group
    const PDFRasterItem* item = &recorded.getItem(0, 1);
    while (item->group >= 0)
    {
        item = &recorded.getItem(size_t(item->group), 0);
    }
    QVERIFY(recorded.getItem(0, 0).state.softMask != item->state.softMask);
}

size_t RasterSceneTest::getSceneSize(const PDFRasterScene& scene)
{
    // What the objects of the scene really take, without the unused memory of the containers
    std::set<const void*> geometries;
    size_t size = 0;
    auto addGeometry = [&](const PDFRasterGeometryPointer& geometry)
    {
        if (geometry && geometries.insert(geometry.get()).second)
        {
            size += sizeof(PDFRasterGeometry) + geometry->elements.size() * sizeof(PDFRasterGeometry::Element) + geometry->points.size() * sizeof(QPointF);
        }
    };
    auto addGlyphs = [&](const std::vector<PDFRasterGlyph>& glyphs)
    {
        size += glyphs.size() * sizeof(PDFRasterGlyph);
        for (const PDFRasterGlyph& glyph : glyphs)
        {
            addGeometry(glyph.outline);
        }
    };
    for (const PDFRasterItem& item : scene.items)
    {
        size += sizeof(PDFRasterItem) + item.stroke.dash.getDashArray().size() * sizeof(PDFReal);
        addGeometry(item.path);
        addGlyphs(item.glyphs);
    }
    for (size_t i = 1; i < scene.clips.size(); ++i)
    {
        size += sizeof(PDFRasterClipNode);
        addGeometry(scene.clips[i].path);
        addGlyphs(scene.clips[i].glyphs);
    }
    for (size_t i = 1; i < scene.groups.size(); ++i)
    {
        size += sizeof(PDFRasterGroup) + scene.groups[i].items.size() * sizeof(int);
    }
    for (const PDFDecodedImagePointer& image : scene.images)
    {
        size += sizeof(PDFDecodedImage) + size_t(image->getImageData().getData().size()) + size_t(image->getMaskData().getData().size());
    }
    size += scene.softMasks.size() * sizeof(PDFRasterSoftMask) + scene.tilings.size() * sizeof(PDFRasterTiling) + scene.shadings.size() * sizeof(PDFRasterShading);
    return size;
}

void RasterSceneTest::depthOfMaskedText()
{
    // A soft mask is set before the text object, whose group is one level deeper: the page, the text, the mask, its group
    RasterTestPage page;
    const QByteArray mask = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(page.addGroup("1 0 9 9 re f", true, false) + " Do", true, false)));
    page.add(mask + " gs BT " + page.addOutlineFont() + " 9 Tf (AA) Tj 0.5 g (AA) Tj ET 9 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFRasterSceneLimits limits;
    limits.maximumDepth = 4;
    const RecordedScene whole = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(whole.errors, QStringList());
    QCOMPARE(describe(whole, 0), QString("text(AA AA) 9"));
    limits.maximumDepth = 3;
    const RecordedScene cut = RecordedScene::record(document, nullptr, limits);
    QCOMPARE(cut.errors, QStringList("Transparency groups are nested too deeply, the innermost ones were not painted."));
    QCOMPARE(describe(cut, 0), QString("9"));
}

void RasterSceneTest::exactMemory_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("needed");

    // What each object takes: a path of the processor has 5 points for a rectangle, each with its element
    auto getGeometrySize = [](size_t pointCount) { return sizeof(PDFRasterGeometry) + pointCount * (sizeof(QPointF) + sizeof(PDFRasterGeometry::Element)); };
    auto getGroupSize = [](size_t itemCount) { return sizeof(PDFRasterGroup) + itemCount * sizeof(int); };
    const size_t rectangle = getGeometrySize(5);
    const size_t item = sizeof(PDFRasterItem);
    const size_t glyph = sizeof(PDFRasterGlyph);
    const size_t boxOfForm = rectangle + sizeof(PDFRasterClipNode);     // A form is clipped by its /BBox

    QTest::newRow("path") << QByteArray("0 0 9 9 re f") << int(rectangle + item);
    QTest::newRow("dashes") << QByteArray("[1 2] 0 d 0 0 m 9 0 l S") << int(getGeometrySize(2) + item + 2 * sizeof(PDFReal));
    QTest::newRow("glyphs") << QByteArray("BT FONT 9 Tf (AA) Tj ET") << int(rectangle + 2 * glyph + item);
    QTest::newRow("glyphs of a clip") << QByteArray("BT FONT 9 Tf 7 Tr (AA) Tj ET 0 0 9 9 re f") << int(rectangle + 2 * glyph + sizeof(PDFRasterClipNode) + 2 * glyph + rectangle + item);
    QTest::newRow("shadings in a group") << QByteArray("SHADINGS Do") << int(boxOfForm + sizeof(PDFRasterShading) + 3 * item + getGroupSize(3) + item);
    QTest::newRow("text object") << QByteArray("BT FONT 9 Tf (A) Tj 0.5 g (A) Tj ET") << int(rectangle + 2 * (glyph + item) + getGroupSize(2) + item);
    QTest::newRow("soft mask") << QByteArray("MASK gs 0 0 9 9 re f") << int(boxOfForm + rectangle + item + getGroupSize(1) + sizeof(PDFRasterSoftMask) + rectangle + item);
    QTest::newRow("tiling") << QByteArray("/Pattern cs PATTERN scn 0 0 9 9 re f") << int(rectangle + item + getGroupSize(1) + sizeof(PDFRasterTiling) + rectangle + item);
    QTest::newRow("image with a soft mask") << QByteArray("IMAGE Do IMAGE Do") << int(sizeof(PDFDecodedImage) + 100 + 50 + 2 * item);
}

void RasterSceneTest::exactMemory()
{
    QFETCH(QByteArray, content);
    QFETCH(int, needed);

    RasterTestPage page;
    const QByteArray shading = page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 }));
    const QByteArray softMask = page.addImageObject({ 5, 10, 8, "/DeviceGray", std::vector<unsigned int>(50, 1), QByteArray() });
    const std::vector<std::pair<QByteArray, QByteArray>> names = { { "FONT", page.addOutlineFont() }, { "SHADINGS", page.addGroup((shading + " sh ").repeated(3), true, false) },
        { "MASK", page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false))) }, { "PATTERN", page.addTilingPattern("0 0 9 9 re f", QRectF(0, 0, 9, 9), 9, 9) },
        { "IMAGE", page.addImage({ 10, 10, 8, "/DeviceGray", std::vector<unsigned int>(100, 1), "/SMask " + softMask }) } };
    for (const auto& [name, resource] : names)
    {
        content.replace(name, resource);
    }
    page.add(content);
    const PDFDocument document = page.build();

    PDFRasterSceneLimits limits;
    for (const int difference : { -1, 0, 1 })
    {
        limits.maximumMemory = size_t(needed + difference);
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        QVERIFY2(recorded.scene && recorded.violation.isEmpty(), qPrintable(recorded.violation));
        QCOMPARE(recorded.errors, difference < 0 ? QStringList("The page needs too much memory, the rest of it is not painted.") : QStringList());
    }
}

void RasterSceneTest::memoryOfImages()
{
    // An image is the first and the last object under the limit
    RasterTestPage page;
    for (int i = 0; i < 2; ++i)
    {
        page.add(page.addImage({ 10, 10, 8, "/DeviceGray", std::vector<unsigned int>(100, 1), QByteArray() }) + " Do ");
    }
    const PDFDocument document = page.build();
    const size_t first = sizeof(PDFDecodedImage) + 100;
    const size_t second = first + sizeof(PDFRasterItem) + first;
    const std::vector<std::pair<size_t, size_t>> counts = { { 0, 0 }, { first - 1, 0 }, { first, 1 }, { second - 1, 1 }, { second, 2 } };
    for (const auto& [memory, imageCount] : counts)
    {
        PDFRasterSceneLimits limits;
        limits.maximumMemory = memory;
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        QCOMPARE(recorded.scene->images.size(), imageCount);
        QCOMPARE(recorded.scene->items.size(), size_t(memory < first + sizeof(PDFRasterItem) ? 0 : 1));
    }
}

void RasterSceneTest::memoryLimit_data()
{
    QTest::addColumn<QByteArray>("content");
    // Many times the same kind of object, so that one, which is not counted, is seen
    QTest::newRow("paths") << QByteArray("0 0 9 9 re f ");
    QTest::newRow("long paths") << QByteArray("0 0 9 9 re 0 0 9 9 re 0 0 9 9 re 0 0 9 9 re 0 0 9 9 re 0 0 9 9 re 0 0 9 9 re 0 0 9 9 re f ");
    QTest::newRow("dashes") << QByteArray("[1 2 3 4 5 6 7 8 9 1 2 3 4 5 6 7 8 9 1 2 3 4 5 6 7 8] 0 d 0 0 m 9 0 l S ");
    QTest::newRow("glyphs") << QByteArray("BT FONT 9 Tf (AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA) Tj ET ");
    QTest::newRow("text clips") << QByteArray("BT FONT 9 Tf 7 Tr INDEX 0 Td (AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA) Tj ET 0 0 9 9 re f 0 Tr ");
    QTest::newRow("clips") << QByteArray("INDEX 0 9 9 re W n 0 0 9 9 re f ");
    QTest::newRow("groups") << QByteArray("GROUP Do ");
    QTest::newRow("images") << QByteArray("BI /W 16 /H 16 /BPC 8 /CS /G ID " + QByteArray(256, 'x') + " EI ");
    QTest::newRow("soft masks") << QByteArray("1 0 0 1 1 0 cm MASK gs 0 0 9 9 re f ");
    QTest::newRow("tilings") << QByteArray("1 0 0 1 INDEX 0 cm FORM Do ");
    QTest::newRow("shadings") << QByteArray("1 0 0 1 INDEX 0 cm SHADING sh ");
}

void RasterSceneTest::memoryLimit()
{
    QFETCH(QByteArray, content);
    constexpr int COUNT = 20;

    RasterTestPage page;
    const QByteArray group = page.addGroup("0 0 9 9 re f", true, false);
    const std::vector<std::pair<QByteArray, QByteArray>> names = { { "FONT", page.addOutlineFont() }, { "GROUP", group }, { "MASK", page.addMaskState(page.createSoftMask("Alpha", group)) },
        { "FORM", page.addForm("/Pattern cs " + page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) + " scn 0 0 9 9 re f") },
        { "SHADING", page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 })) } };
    for (const auto& [name, resource] : names)
    {
        content.replace(name, resource);
    }
    for (int i = 0; i < COUNT; ++i)
    {
        page.add(QByteArray(content).replace("INDEX", QByteArray::number(i)));
    }
    const PDFDocument document = page.build();
    const RecordedScene whole = RecordedScene::record(document);
    QVERIFY2(whole.errors.isEmpty(), qPrintable(whole.errors.join("; ")));
    const size_t size = getSceneSize(*whole.scene);

    // The least limit, for which the page is whole
    size_t tooSmall = 0;
    size_t enough = 4 * size;
    while (enough - tooSmall > 1)
    {
        PDFRasterSceneLimits limits;
        limits.maximumMemory = (tooSmall + enough) / 2;
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        QVERIFY2(recorded.scene && recorded.violation.isEmpty(), qPrintable(recorded.violation));
        // Nothing over the limit is in the scene
        QVERIFY(getSceneSize(*recorded.scene) <= limits.maximumMemory + sizeof(PDFRasterItem) + 2 * sizeof(PDFRasterGroup));
        (recorded.errors.isEmpty() ? enough : tooSmall) = limits.maximumMemory;
    }

    // The estimate has everything of the scene. It is a bit larger: a rectangle has one more point in the path of the processor, and the
    // glyphs of a clip are counted, when they are collected, and in the clip.
    size_t clipGlyphCount = 0;
    for (const PDFRasterClipNode& clip : whole.scene->clips)
    {
        clipGlyphCount += clip.glyphs.size();
    }
    const size_t maximum = size + size / 5 + clipGlyphCount * sizeof(PDFRasterGlyph);
    QVERIFY2(enough >= size && enough <= maximum, qPrintable(QString("%1, the scene has %2").arg(enough).arg(size)));
    PDFRasterSceneLimits limits;
    limits.maximumMemory = enough;
    QCOMPARE(RecordedScene::record(document, nullptr, limits).scene->items.size(), whole.scene->items.size());
}

void RasterSceneTest::limitBoundaries_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<int>("needed");
    QTest::addColumn<QByteArray>("content");

    // The page of the content needs exactly this number: items with those of the groups, 5 points of each rectangle in the path of the
    // processor (the last one is the end of h) and one for each glyph, clips with the root, soft masks, operators and levels
    QTest::newRow("items") << 0 << 6 << QByteArray("0 0 9 9 re f GROUP Do 0 0 9 9 re f 0 0 9 9 re f BT FONT 9 Tf (AA) Tj ET");
    QTest::newRow("clips") << 0 << 4 << QByteArray("0 0 9 9 re W n 0 0 8 8 re W n 0 0 7 7 re W n 0 0 9 9 re f");
    QTest::newRow("soft masks") << 0 << 3 << QByteArray("MASK1 gs MASK2 gs MASK3 gs");
    QTest::newRow("points") << 1 << 3 * 5 + 2 << QByteArray("0 0 9 9 re W f 0 0 9 9 re f 0 0 m 9 9 l S");
    QTest::newRow("points of one path") << 1 << 5 << QByteArray("0 0 9 9 re f");
    QTest::newRow("glyphs") << 1 << 5 + 3 << QByteArray("BT FONT 9 Tf (AA) Tj 0.5 g (A) Tj ET");
    QTest::newRow("glyphs of a clip") << 1 << 5 + 2 * 2 + 5 << QByteArray("BT FONT 9 Tf 4 Tr (AA) Tj ET 0 0 9 9 re f");
    QTest::newRow("operators") << 2 << 7 << QByteArray("0 0 9 9 re f q Q FORM Do");
    QTest::newRow("operators of a soft mask") << 2 << 5 << QByteArray("MASK4 gs 0 0 9 9 re f");
    QTest::newRow("inline images") << 2 << 1 << QByteArray("BI /IM true /W 8 /H 1 /BPC 1 ID \x55 EI");
    QTest::newRow("levels") << 3 << 3 << QByteArray("OUTER Do BT FONT 9 Tf (A) Tj 0.5 g (A) Tj ET");
    QTest::newRow("levels of a soft mask") << 3 << 2 << QByteArray("MASK4 gs 0 0 9 9 re f");
    QTest::newRow("levels of a cell") << 3 << 2 << QByteArray("/Pattern cs PATTERN scn 0 0 9 9 re f");
}

void RasterSceneTest::limitBoundaries()
{
    // For every limit from 0 to the needed one and over it: the scene is valid, it is whole and without an error from the needed one
    QFETCH(int, kind);
    QFETCH(int, needed);
    QFETCH(QByteArray, content);

    RasterTestPage page;
    const QByteArray group = page.addGroup("0 0 9 9 re f", true, false);
    for (int i = 1; i <= 3; ++i)
    {
        content.replace("MASK" + QByteArray::number(i), page.addMaskState(page.createSoftMask("Alpha", page.addGroup(QByteArray(), true, false))));
    }
    const std::vector<std::pair<QByteArray, QByteArray>> names = { { "FONT", page.addOutlineFont() }, { "GROUP", group }, { "MASK4", page.addMaskState(page.createSoftMask("Alpha", group)) },
        { "OUTER", page.addGroup(group + " Do", true, false) }, { "FORM", page.addForm("0 0 9 9 re f") }, { "PATTERN", page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) } };
    for (const auto& [name, resource] : names)
    {
        content.replace(name, resource);
    }
    page.add(content);
    const PDFDocument document = page.build();
    const RecordedScene whole = RecordedScene::record(document);
    QVERIFY2(whole.errors.isEmpty(), qPrintable(whole.errors.join("; ")));

    size_t itemCount = 0;
    // The page itself is the level 1
    for (int limit = kind == 3 ? 1 : 0; limit <= needed + 2; ++limit)
    {
        PDFRasterSceneLimits limits;
        switch (kind)
        {
            case 0:
                limits.maximumItemCount = size_t(limit);
                break;
            case 1:
                limits.maximumPointCount = size_t(limit);
                break;
            case 2:
                limits.maximumOperatorCount = size_t(limit);
                break;
            default:
                limits.maximumDepth = limit;
                break;
        }
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        const QByteArray text = "limit " + QByteArray::number(limit);
        QVERIFY2(recorded.scene && recorded.violation.isEmpty(), text);
        // The processor stopped inside of q and Q reports them too
        QVERIFY2(recorded.errors.isEmpty() == (limit >= needed), qPrintable(text + ": " + recorded.errors.join("; ")));
        QVERIFY2(recorded.scene->items.size() >= itemCount, text);
        QVERIFY2((dump(*recorded.scene, 0) == dump(*whole.scene, 0)) == (limit >= needed) || kind == 0, text);
        itemCount = recorded.scene->items.size();
    }
    QCOMPARE(itemCount, whole.scene->items.size());
}

void RasterSceneTest::inheritedColors_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QByteArray>("color");
    QTest::addColumn<bool>("isShared");

    QTest::newRow("inherited fill color") << QByteArray("0 0 9 9 re f") << QByteArray("0.75 g") << false;
    QTest::newRow("inherited stroke color") << QByteArray("0 0 9 9 re S") << QByteArray("0.75 G") << false;
    QTest::newRow("own fill color") << QByteArray("0.25 g 0 0 9 9 re f") << QByteArray("0.75 g") << true;
    QTest::newRow("own stroke color") << QByteArray("0.25 G 0 0 9 9 re S") << QByteArray("0.75 G") << true;
    QTest::newRow("own fill color space") << QByteArray("/CALGRAY cs 0.5 scn 0 0 9 9 re f") << QByteArray("0.75 g") << true;
    QTest::newRow("own stroke color space") << QByteArray("/CALGRAY CS 0.5 SCN 0 0 9 9 re S") << QByteArray("0.75 G") << true;
    QTest::newRow("image") << QByteArray("/IMAGE Do") << QByteArray("0.75 g 0.75 G") << true;
    QTest::newRow("stencil mask") << QByteArray("/STENCIL Do") << QByteArray("0.75 g") << false;
    // The color is inherited by a mask inside of the mask
    QTest::newRow("fill color of a mask inside") << QByteArray("0.25 G /FILLMASK gs 0.25 g 0 0 9 9 re f") << QByteArray("0.75 g") << false;
    QTest::newRow("stroke color of a mask inside") << QByteArray("0.25 g /STROKEMASK gs 0.25 G 0 0 9 9 re S") << QByteArray("0.75 G") << false;
    QTest::newRow("own colors with a mask inside") << QByteArray("0.25 g 0.25 G /FILLMASK gs 0 0 9 9 re f") << QByteArray("0.75 g 0.75 G") << true;
}

void RasterSceneTest::inheritedColors()
{
    // A soft mask depends on the colors of the page only if something in it is painted by them
    QFETCH(QByteArray, content);
    QFETCH(QByteArray, color);
    QFETCH(bool, isShared);

    RasterTestPage page;
    content.replace("/CALGRAY", page.addColorSpace("[/CalGray << /WhitePoint [0.95 1 1.09] >>]"));
    content.replace("/IMAGE", page.addImage({ 1, 1, 8, "/DeviceGray", { 0 }, QByteArray() }));
    content.replace("/STENCIL", page.addImage({ 1, 1, 1, QByteArray(), { 0 }, "/ImageMask true" }));
    content.replace("/FILLMASK", page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false))));
    content.replace("/STROKEMASK", page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re S", true, false))));
    const QByteArray use = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(content, true, false))) + " gs 0 0 9 9 re f Q ";
    page.add("0.5 g 0.5 G q " + use + "q " + color + " " + use + "q " + use);
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.getItem(0, 2).state.softMask, recorded.getItem(0, 0).state.softMask);
    QCOMPARE(recorded.getItem(0, 1).state.softMask == recorded.getItem(0, 0).state.softMask, isShared);
}

void RasterSceneTest::repeatedSoftMask_data()
{
    QTest::addColumn<QByteArray>("mask");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QByteArrayList>("colors");     // Of the mask of each painted rectangle
    QTest::addColumn<int>("maskCount");

    const QByteArray fill = "0 0 9 9 re f";
    QTest::newRow("fill color") << fill << QByteArray("0.2 g /MASK gs RECT 0.8 g /MASK gs RECT") << QByteArrayList{ "0.2", "0.8" } << 2;
    QTest::newRow("stroke color") << QByteArray("0 0 9 9 re S") << QByteArray("0.2 G /MASK gs RECT 0.8 G /MASK gs RECT") << QByteArrayList{ "0.2", "0.8" } << 2;
    QTest::newRow("first color again") << fill << QByteArray("0.2 g /MASK gs RECT 0.8 g /MASK gs RECT 0.2 g /MASK gs RECT") << QByteArrayList{ "0.2", "0.8", "0.2" } << 2;
    QTest::newRow("own color") << QByteArray("0.6 g 0 0 9 9 re f") << QByteArray("0.2 g /MASK gs RECT 0.8 g /MASK gs RECT") << QByteArrayList{ "0.6", "0.6" } << 1;
    QTest::newRow("line width") << QByteArray("0.6 G 0 0 9 9 re S") << QByteArray("2 w /MASK gs RECT 3 w /MASK gs RECT") << QByteArrayList{ "0.6", "0.6" } << 2;
    QTest::newRow("matrix") << QByteArray("0.6 g 0 0 9 9 re f") << QByteArray("/MASK gs RECT 2 0 0 2 0 0 cm /MASK gs RECT") << QByteArrayList{ "0.6", "0.6" } << 2;
    QTest::newRow("color without gs") << fill << QByteArray("0.2 g /MASK gs RECT 0.8 g RECT") << QByteArrayList{ "0.2", "0.2" } << 1;
    QTest::newRow("another gs") << fill << QByteArray("0.2 g /MASK gs RECT 0.8 g /WIDTH gs RECT") << QByteArrayList{ "0.2", "0.2" } << 1;
    QTest::newRow("restored state") << fill << QByteArray("0.2 g /MASK gs q 0.8 g /MASK gs RECT Q RECT /MASK gs RECT") << QByteArrayList{ "0.8", "0.2", "0.2" } << 2;
    QTest::newRow("in a form") << fill << QByteArray("0.2 g /MASK gs RECT 0.8 g /FORM Do RECT") << QByteArrayList{ "0.2", "0.8", "0.2" } << 2;
    QTest::newRow("repeated") << fill << QByteArray("0.2 g " + QByteArray("/MASK gs ").repeated(1000) + "RECT") << QByteArrayList{ "0.2" } << 1;
    QTest::newRow("repeated in q and Q") << fill << QByteArray("0.2 g " + QByteArray("q /MASK gs Q ").repeated(1000) + "/MASK gs RECT") << QByteArrayList{ "0.2" } << 1;
}

void RasterSceneTest::repeatedSoftMask()
{
    // 11.6.5.1, 11.6.6: each gs sets the mask again with the state of this moment, also when it is the same mask with the same matrix
    QFETCH(QByteArray, mask);
    QFETCH(QByteArray, content);
    QFETCH(QByteArrayList, colors);
    QFETCH(int, maskCount);

    RasterTestPage page;
    const QByteArray maskState = page.addMaskState(page.createSoftMask("Alpha", page.addGroup(mask, true, false)));
    const QByteArray rectangle = "0 0 9 9 re f ";
    content.replace("/FORM", page.addForm(maskState + " gs " + rectangle)).replace("/MASK", maskState).replace("RECT", rectangle).replace("/WIDTH", page.addState("/LW 1"));
    page.add(content);
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    QCOMPARE(scene.groups.front().items.size(), size_t(colors.size()));
    QCOMPARE(scene.softMasks.size(), size_t(maskCount));
    for (size_t i = 0; i < size_t(colors.size()); ++i)
    {
        const PDFRasterItem& item = recorded.getItem(size_t(scene.softMasks.at(size_t(recorded.getItem(0, i).state.softMask)).group), 0);
        QCOMPARE(describe(item.fill.type == PDFRasterPaint::Type::Color ? item.fill : item.strokePaint), "Gray " + QString::fromLatin1(colors[qsizetype(i)]));
    }
}

void RasterSceneTest::repeatedInvalidSoftMask()
{
    // A mask without a group is reported once for the page, however many times it is set
    RasterTestPage page;
    page.add((page.addState("/SMask << /S /Alpha /G 5 >>") + " gs ").repeated(100) + "0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.errors, QStringList("Invalid soft mask."));
    QCOMPARE(recorded.getItem(0, 0).state.softMask, -1);
}

void RasterSceneTest::inheritedColorsOfNestedMasks()
{
    // A mask is used twice inside of another one, painted by another color each time
    RasterTestPage page;
    const QByteArray inner = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("0 0 9 9 re f", true, false)));
    const QByteArray outer = page.addMaskState(page.createSoftMask("Alpha", page.addGroup("q 0.2 g " + inner + " gs 1 0 9 9 re f Q q 0.8 g " + inner + " gs 2 0 9 9 re f Q", true, false)));
    page.add(outer + " gs 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const auto getMaskGroup = [&recorded](const PDFRasterItem& item) { return size_t(recorded.scene->softMasks.at(size_t(item.state.softMask)).group); };
    const size_t outerGroup = getMaskGroup(recorded.getItem(0, 0));
    QCOMPARE(describe(recorded.getItem(getMaskGroup(recorded.getItem(outerGroup, 0)), 0).fill), QString("Gray 0.2"));
    QCOMPARE(describe(recorded.getItem(getMaskGroup(recorded.getItem(outerGroup, 1)), 0).fill), QString("Gray 0.8"));
}

void RasterSceneTest::fillAndStrokeByPatterns()
{
    // One object filled and stroked by two patterns of the same kind: each has its own one
    RasterTestPage page;
    const QByteArray first = page.addTilingPattern("1 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const QByteArray second = page.addTilingPattern("2 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2);
    const auto addShading = [&page](const QByteArray& end) { return page.addShadingPattern("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 " + end + " 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 })); };
    const QByteArray firstShading = addShading("1");
    const QByteArray secondShading = addShading("2");
    page.add("/Pattern cs /Pattern CS " + first + " scn " + second + " SCN 0 0 9 9 re B " + firstShading + " scn " + secondShading + " SCN 0 0 9 9 re B");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    const PDFRasterScene& scene = *recorded.scene;
    const PDFRasterItem& tilings = recorded.getItem(0, 0);
    QCOMPARE(describe(recorded, size_t(scene.tilings.at(size_t(tilings.fill.pattern)).cell)), QString("1"));
    QCOMPARE(describe(recorded, size_t(scene.tilings.at(size_t(tilings.strokePaint.pattern)).cell)), QString("2"));
    QCOMPARE(scene.shadings.size(), size_t(2));
    QVERIFY(recorded.getItem(0, 1).fill.pattern != recorded.getItem(0, 1).strokePaint.pattern);
}

void RasterSceneTest::inlineImages_data()
{
    QTest::addColumn<QByteArray>("image");
    QTest::addColumn<bool>("isShared");

    QTest::newRow("same") << QByteArray("/IM true /W 8 /H 1 /BPC 1 /L 2 ID UU") << true;
    QTest::newRow("width") << QByteArray("/IM true /W 7 /H 1 /BPC 1 /L 2 ID UU") << false;
    QTest::newRow("height") << QByteArray("/IM true /W 8 /H 2 /BPC 1 /L 2 ID UU") << false;
    QTest::newRow("decode") << QByteArray("/IM true /W 8 /H 1 /BPC 1 /D [1 0] /L 2 ID UU") << false;
    QTest::newRow("interpolation") << QByteArray("/IM true /W 8 /H 1 /BPC 1 /I true /L 2 ID UU") << false;
    QTest::newRow("samples") << QByteArray("/IM true /W 8 /H 1 /BPC 1 /L 2 ID VU") << false;
}

void RasterSceneTest::inlineImages()
{
    // The same stencil masks in the content are one image. The members of the image, which differ, make another one.
    QFETCH(QByteArray, image);
    QFETCH(bool, isShared);

    RasterTestPage page;
    page.add("BI /IM true /W 8 /H 1 /BPC 1 /L 2 ID UU EI BI " + image + " EI ");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(recorded.scene->groups.front().items.size(), size_t(2));
    QCOMPARE(recorded.scene->images.size(), size_t(isShared ? 1 : 2));
    QCOMPARE(recorded.getItem(0, 0).image == recorded.getItem(0, 1).image, isShared);
}

void RasterSceneTest::inlineImagesOfColorSpaces()
{
    // Two images with the same samples in two color spaces are never one image
    RasterTestPage page;
    const QByteArray ink = page.addColorSpace(RasterTestPage::createSeparation("Ink", "/DeviceGray", { 1 }, { 0 }));
    page.add("BI /W 1 /H 1 /BPC 8 /CS /G ID U EI BI /W 1 /H 1 /BPC 8 /CS " + ink + " ID U EI");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    auto getSpace = [&recorded](size_t index) { return recorded.scene->images.at(size_t(recorded.getItem(0, index).image))->getColorSpace()->getColorSpace(); };
    QVERIFY(getSpace(0) == PDFAbstractColorSpace::ColorSpace::DeviceGray);
    QVERIFY(getSpace(1) == PDFAbstractColorSpace::ColorSpace::Separation);
}

void RasterSceneTest::subpaths()
{
    // Each subpath is closed at its own beginning; the box is of all points, the first one is the largest here
    RasterTestPage page;
    page.add("40 30 m 20 0 l 10 9 l h 9 9 m 0 5 l 5 1 l h f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterGeometry& path = *recorded.getItem(0, 0).path;
    using Element = PDFRasterGeometry::Element;
    QVERIFY(path.elements == std::vector<Element>({ Element::Move, Element::Line, Element::Line, Element::Close, Element::Move, Element::Line, Element::Line, Element::Close }));
    QVERIFY(path.points == std::vector<QPointF>({ { 40, 30 }, { 20, 0 }, { 10, 9 }, { 9, 9 }, { 0, 5 }, { 5, 1 } }));
    QCOMPARE(path.bounds, QRectF(0, 0, 40, 30));

    // All coordinates under zero
    RasterTestPage negativePage;
    negativePage.add("-40 -30 m -20 -5 l -10 -9 l h f");
    const PDFDocument negativeDocument = negativePage.build();
    const RecordedScene negative = RecordedScene::record(negativeDocument);
    QCOMPARE(negative.getItem(0, 0).path->bounds, QRectF(QPointF(-40, -30), QPointF(-10, -5)));
}

void RasterSceneTest::groupInsideOfText()
{
    // Do is not allowed in a text object, but the text goes on after it
    RasterTestPage page;
    const QByteArray group = page.addGroup("1 0 9 9 re f", true, false);
    page.add("BT " + page.addOutlineFont() + " 9 Tf (A) Tj " + group + " Do (A) Tj ET 2 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(describe(recorded, 0), QString("text(A group(1) A) 2"));
}

void RasterSceneTest::matricesOfTextClips()
{
    // The glyphs of a clip are in the space of the page, also when the matrix is changed inside of the text object
    RasterTestPage page;
    page.add("2 0 0 2 10 20 cm BT " + page.addOutlineFont() + " 5 Tf 7 Tr (A) Tj 1 0 0 1 100 0 cm (A) Tj ET 0 0 9 9 re f");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    const PDFRasterClipNode& node = recorded.scene->clips.at(size_t(recorded.getItem(0, 0).state.clip));
    QCOMPARE(node.glyphs.size(), size_t(2));
    // The square of 5 units; the second one is after the advance of the first one
    const QRectF expected[] = { QRectF(10, 20, 10, 10), QRectF(220, 20, 10, 10) };
    for (size_t i = 0; i < 2; ++i)
    {
        const QRectF square = (node.glyphs[i].matrix * node.matrix).mapRect(node.glyphs[i].outline->bounds);
        QVERIFY(QLineF(square.topLeft(), expected[i].topLeft()).length() < 1e-3 && QLineF(square.bottomRight(), expected[i].bottomRight()).length() < 1e-3);
    }
}

void RasterSceneTest::invalidGlyphsOfTextClips()
{
    // One glyph of the clip has no known place, so everything is hidden, whatever comes after it in the text object
    const QByteArray larger = "1" + QByteArray(200, '0');
    for (const QByteArray& next : { "7 Tr (A) Tj", "0 Tr (A) Tj", "1 0 0 1 0 0 Tm 7 Tr (A) Tj" })
    {
        RasterTestPage page;
        page.add(larger + " 0 0 " + larger + " 0 0 cm BT " + page.addOutlineFont() + " 1 Tf " + larger + " 0 0 " + larger + " 0 0 Tm 7 Tr (A) Tj " + next + " ET 0 0 1 1 re f");
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document);
        QCOMPARE(describeClip(*recorded.scene, recorded.getItem(0, 0).state.clip), QString("everything"));
    }
}

void RasterSceneTest::cancellation()
{
    class Control : public PDFOperationControl
    {
    public:
        virtual bool isOperationCanceled() const override { return ++count > 20; }
        mutable int count = 0;
    };

    RasterTestPage page;
    for (int i = 0; i < 100; ++i)
    {
        page.add("0 0 9 9 re f ");
    }
    const PDFDocument document = page.build();
    const Control control;
    QVERIFY(!RecordedScene::record(document, &control).scene);
    QVERIFY(control.count < 30);
}

void RasterSceneTest::appearanceStreams()
{
    // Another content can be added to the page before the end (12.5.5), it begins with the initial state
    RasterTestPage page;
    page.add("1 0 0 rg q 0 0 50 50 re W n 1 0 9 9 re f");
    const PDFDocument document = page.build();
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    const PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    fontCache.setDocument(modifiedDocument);
    PDFCMSGeneric cms;

    PDFRasterSceneRecorder recorder(document.getCatalog()->getPage(0), &document, &fontCache, nullptr, &cms, &activity, nullptr, PDFRasterSceneLimits());
    recorder.processContents();
    recorder.initializeProcessor();
    recorder.processForm(QTransform(2, 0, 0, 2, 0, 0), QRectF(0, 0, 20, 20), PDFObject(), PDFObject(), "2 0 9 9 re f", 0);
    RecordedScene recorded;
    recorded.scene = recorder.finish(nullptr);
    QCOMPARE(describe(recorded, 0), QString("1 2"));
    QCOMPARE(describe(recorded.getItem(0, 1).fill), QString("Gray 0"));
    QCOMPARE(recorded.getItem(0, 1).matrix, QTransform(2, 0, 0, 2, 0, 0));
    QCOMPARE(describeClip(*recorded.scene, recorded.getItem(0, 1).state.clip), QString("[0 0 20 20]*2"));
}

void RasterSceneTest::randomContents()
{
    // Any sequence of operators gives a valid scene (RecordedScene::record checks it) and no crash
    const int count = RasterRandomPages::getCount(400);
    const quint64 firstSeed = RasterRandomPages::getFirstSeed(1);
    for (int i = 0; i < count; ++i)
    {
        std::mt19937_64 generator(firstSeed + quint64(i));
        auto getRandom = [&generator](size_t maximum) { return size_t(generator() % maximum); };

        RasterTestPage page;
        QByteArrayList operators = { "q ", "Q ", "BT ", "ET ", "0 0 9 9 re f ", "5 5 20 20 re W n ", "3 3 m W* n ", "0 0 9 9 re B ", "(AB) Tj ", "2 Tr ", "7 Tr ", "0 Tr ", "3 Tr ",
                                     "2 0 0 1 3 3 cm ", "1 1 1 1 0 0 cm ", "0.5 g ", "1 0 0 rg ", "0 1 0 0 K ", "/Pattern cs ", "/Pattern CS ", "[0 0] 0 d ", "-3 w ", "1 0 d0 ",
                                     "1 0 0 0 1 1 d1 ", "EMC ", "1" + QByteArray(200, '0') + " 0 0 1 0 0 cm ", "BI /IM true /W 8 /H 1 ID \x55 EI ", "f ", "S ", "h ", "1 2 3 4 5 6 c ", "Do " };
        operators << page.addOutlineFont() + " 9 Tf " << page.addLayer(false).prepend("/OC ") + " BDC " << page.addState("/ca 0.5 /TK false ") + " gs " << page.addState("/SMask /None /TK true") + " gs ";
        operators << page.addShading("/ShadingType 2 /ColorSpace /DeviceGray /Coords [0 0 1 0] /Function " + RasterTestPage::createExponentialFunction({ 0 }, { 1 })) + " sh ";

        // The names are given in advance, so every content can use every other one, also itself
        auto createContent = [&]()
        {
            QByteArray content;
            for (size_t j = 0, length = 5 + getRandom(25); j < length; ++j)
            {
                content += operators[qsizetype(getRandom(size_t(operators.size())))];
            }
            return content;
        };
        const int firstName = page.addState("/LW 1").mid(2).toInt() + 1;
        auto getName = [firstName](int index) { return "/R" + QByteArray::number(firstName + index); };
        operators << getName(0) + " Do " << getName(1) + " Do " << getName(2) + " scn " << getName(2) + " SCN " << getName(3) + " 9 Tf " << getName(5) + " gs " << getName(5) + " gs ";
        QCOMPARE(page.addForm(createContent()), getName(0));
        QCOMPARE(page.addGroup(createContent(), getRandom(2) == 0, getRandom(2) == 0, "/DeviceRGB"), getName(1));
        QCOMPARE(page.addTilingPattern(createContent(), QRectF(0, 0, 5, 5), 5, 5), getName(2));
        QCOMPARE(page.addType3Font({ createContent(), createContent() }), getName(3));
        const QByteArray maskGroup = page.addGroup(createContent(), true, false);
        QCOMPARE(page.addMaskState(page.createSoftMask(getRandom(2) == 0 ? "Alpha" : "Luminosity", maskGroup)), getName(5));
        page.add(createContent() + createContent());

        PDFRasterSceneLimits limits;
        limits.maximumDepth = 4 + int(getRandom(20));
        limits.maximumOperatorCount = 20000;
        limits.maximumItemCount = 1 + getRandom(2000);
        limits.maximumPointCount = getRandom(2) == 0 ? limits.maximumPointCount : getRandom(300);
        limits.maximumMemory = getRandom(2) == 0 ? limits.maximumMemory : getRandom(100000);
        const PDFDocument document = page.build();
        const RecordedScene recorded = RecordedScene::record(document, nullptr, limits);
        QVERIFY2(recorded.scene && recorded.violation.isEmpty(), qPrintable(QString("seed %1: %2").arg(firstSeed + quint64(i)).arg(recorded.violation)));
    }
}

QString RasterSceneTest::compare(const RasterReferenceCompositor::Result& result, const RasterReferenceCompositor::Result& expected, double tolerance)
{
    if (!(std::abs(result.alpha - expected.alpha) <= tolerance) || !(std::abs(result.shape - expected.shape) <= tolerance))
    {
        return QString("alpha %1, shape %2, expected %3, %4").arg(result.alpha).arg(result.shape).arg(expected.alpha).arg(expected.shape);
    }

    RasterColorValues color = result.process;
    RasterColorValues expectedColor = expected.process;
    color.insert(color.end(), result.spots.cbegin(), result.spots.cend());
    expectedColor.insert(expectedColor.end(), expected.spots.cbegin(), expected.spots.cend());
    if (color.size() != expectedColor.size())
    {
        return QString("%1 components, expected %2").arg(color.size()).arg(expectedColor.size());
    }
    for (size_t i = 0; i < color.size() && expected.alpha > 0.0; ++i)
    {
        if (!(std::abs(color[i] - expectedColor[i]) * expected.alpha <= tolerance))
        {
            return QString("component %1 is %2, expected %3 (alpha %4)").arg(i).arg(color[i]).arg(expectedColor[i]).arg(expected.alpha);
        }
    }
    return QString();
}

RasterReferenceCompositor RasterSceneTest::createCompositor(const PDFRasterScene& scene, const RasterColorSpace& defaultSpace, const std::vector<QByteArray>& inks)
{
    RasterScene settings;
    const PDFColorSpacePointer& colorSpace = scene.groups.front().colorSpace;
    settings.pageSpace = colorSpace ? SceneInterpreter::getSpace(colorSpace.data()) : defaultSpace;
    return settings.createCompositor(inks);
}

void RasterSceneTest::catalogScenes_data()
{
    QTest::addColumn<int>("index");

    const std::vector<RasterTestCase>& cases = RasterTestCatalog::getCases();
    for (size_t i = 0; i < cases.size(); ++i)
    {
        QTest::newRow(cases[i].name.constData()) << int(i);
    }
}

void RasterSceneTest::catalogScenes()
{
    // The recorded scene describes the page, when its colors are those computed from the description of the page
    QFETCH(int, index);

    const RasterTestCase& testCase = RasterTestCatalog::getCases().at(size_t(index));
    if (testCase.name.startsWith("model-coverage-") || testCase.name == "defect-25-zero-width")
    {
        QSKIP("The interpreter of the scene does not smooth edges");
    }
    if (testCase.name == "model-intent-of-object" || testCase.name == "model-intent-of-group")
    {
        QSKIP("The color depends on the conversion by a profile, the intents are tested by states, formsAndGroups and images");
    }

    const PDFDocument document = testCase.createDocument();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY(recorded.scene);
    QVERIFY2(testCase.isErrorAllowed || recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));

    const RasterReferenceCompositor compositor = createCompositor(*recorded.scene, testCase.options.pageSpace, testCase.options.spotInks);
    const SceneInterpreter interpreter(*recorded.scene);
    for (const RasterTestArea& area : testCase.areas)
    {
        if (area.isIllConditioned)
        {
            continue;
        }
        QVERIFY(area.pageGroup.has_value());
        const RasterReferenceCompositor::Result result = compositor.compositePage(interpreter.getPageElements(area.rect.center()), recorded.scene->groups.front().knockout);
        const QString difference = compare(result, *area.pageGroup, testCase.groupTolerance);
        QVERIFY2(difference.isEmpty(), qPrintable(QString("area [%1 %2 %3 %4] %5: %6").arg(area.rect.left()).arg(area.rect.top()).arg(area.rect.right()).arg(area.rect.bottom()).arg(area.description, difference)));
    }
}

void RasterSceneTest::randomScenes()
{
    auto check = [](const RasterScene& scene)
    {
        const PDFDocument document = scene.createPage();
        const RecordedScene recorded = RecordedScene::record(document);
        if (!recorded.scene || !recorded.errors.isEmpty())
        {
            return QString("Errors: %1").arg(recorded.errors.join("; "));
        }

        const RasterReferenceCompositor compositor = createCompositor(*recorded.scene, scene.pageSpace, scene.getInks());
        const SceneInterpreter interpreter(*recorded.scene);
        for (const RasterTestArea& area : scene.getAreas())
        {
            const RasterReferenceCompositor::Result result = compositor.compositePage(interpreter.getPageElements(area.rect.center()), recorded.scene->groups.front().knockout);
            const QString difference = area.isIllConditioned ? QString() : compare(result, *area.pageGroup, RasterTestComparison::TOLERANCE_PAGE_GROUP);
            if (!difference.isEmpty())
            {
                return QString("point (%1, %2): %3").arg(area.rect.center().x()).arg(area.rect.center().y()).arg(difference);
            }
        }
        return QString();
    };

    const quint64 seed = RasterRandomPages::getFirstSeed(4711);
    for (const RasterSceneOptions& options : RasterSceneOptions::getRandomSets())
    {
        const QString failure = RasterRandomPages::run(seed, RasterRandomPages::getCount(60), options, check);
        QVERIFY2(failure.isEmpty(), qPrintable(failure));
    }
}

QTEST_MAIN(RasterSceneTest)

#include "tst_rasterscenetest.moc"
