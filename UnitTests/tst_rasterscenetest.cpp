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

#include <QPainterPath>
#include <QPainterPathStroker>
#include <QTest>

#include <cmath>
#include <random>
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

    const PDFImage& image = *m_scene.images.at(size_t(item.image)).image;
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
        const PDFImageData& maskData = image.getSoftMaskData();
        const double value = getDecoded(maskData, getSample(maskData, getColumn(maskData), getRow(maskData), 0), 0, 0.0, 1.0);
        if (m_scene.images.at(size_t(item.image)).isExplicitMask)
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
    void patternsInOtherContents();
    void recursivePatterns();
    void shadings();
    void images();
    void masksOfImages();
    void optionalContent();
    void directObjects();
    void invalidPaints();
    void extremeColors();
    void singularMatrix();
    void hugeNumbers();
    void limits_data();
    void limits();
    void depth();
    void depthOfCellsAndMasks();
    void nestedPatterns();
    void depthOfSharedObjects();
    void cancellation();
    void appearanceStreams();
    void randomContents();
    void catalogScenes_data();
    void catalogScenes();
    void randomScenes();

private:
    /// The state of an object, which is painted without any gs and ri. The initial intent is Perceptual (NOTES.txt, 8.6.5.8).
    static PDFRasterState createInitialState();

    /// "Gray 0.5", "RGB 1 0 0", "CMYK 0 0 0 1", "tiling", "shading" or "none"
    static QString describe(const PDFRasterPaint& paint);

    /// The items of the group: a path by the left side of its box in its own space, a glyph as A
    static QString describe(const RecordedScene& recorded, int group);

    /// The clips from the outer one: a path by its box in its own space [x y width height], with the scale of its matrix
    static QString describeClip(const PDFRasterScene& scene, int clip);

    /// Compares the results of the page group. The color is undefined for the alpha 0.
    static QString compare(const RasterReferenceCompositor::Result& result, const RasterReferenceCompositor::Result& expected, double tolerance);

    static RasterReferenceCompositor createCompositor(const PDFRasterScene& scene, const RasterColorSpace& defaultSpace, const std::vector<QByteArray>& inks);
};

PDFRasterState RasterSceneTest::createInitialState()
{
    PDFRasterState state;
    state.renderingIntent = RenderingIntent::Perceptual;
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
    page.add("[" + large + " " + large + "] 0 d 0 0 m 9 0 l S");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QCOMPARE(recorded.scene->items.size(), size_t(6));
    QVERIFY(recorded.getItem(0, 4).stroke.dash == PDFLineDashPattern({ 0.0, 5.0 }, 0.0));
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
    page.add(none + " cs 1 scn 0 0 9 9 re f 0 0 9 9 re B " + none + " CS 1 SCN 0 0 9 9 re B");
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
    QTest::newRow("same pattern") << QByteArray("/Pattern cs /FIRST scn") << QByteArray("/SECOND scn /FIRST scn") << true;
    QTest::newRow("path") << QByteArray() << QByteArray("0 0 9 9 re f") << false;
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
        { "/ALPHA", page.addState("/ca 0.5") }, { "/OPAQUE", page.addState("/ca 1") },
        { "/FIRST", page.addTilingPattern("0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2) }, { "/SECOND", page.addTilingPattern("0 0 1 2 re f", QRectF(0, 0, 2, 2), 2, 2) },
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
    const QByteArray pattern = page.addTilingPattern("1 0 0 rg 0 0 1 1 re f", QRectF(0, 0, 2, 2), 2, 2, QTransform(), false);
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
    QCOMPARE(describe(recorded.getItem(size_t(getCell(1)), 0).fill), QString("RGB 0 0 1"));
    QCOMPARE(getCell(2), getCell(0));
    QCOMPARE(scene.tilings.size(), size_t(2));
    QCOMPARE(describe(recorded.getItem(0, 3).fill), QString("Gray 0"));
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
    QVERIFY(!patternShading.isOperator && patternShading.renderingIntent == RenderingIntent::Perceptual);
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
    const PDFImageData& data = scene.images.at(size_t(image.image)).image->getImageData();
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

    using MaskingType = PDFImageData::MaskingType;
    const std::vector<std::pair<MaskingType, bool>> expected = { { MaskingType::SoftMask, false }, { MaskingType::SoftMask, true }, { MaskingType::SoftMask, false },
                                                                 { MaskingType::ColorKeyMasking, false }, { MaskingType::None, false }, { MaskingType::SoftMask, false } };
    for (size_t i = 0; i < expected.size(); ++i)
    {
        const PDFRasterImage& image = recorded.scene->images.at(size_t(recorded.getItem(0, i).image));
        QVERIFY2(image.image->getImageData().getMaskingType() == expected[i].first && image.isExplicitMask == expected[i].second, qPrintable(QString::number(i)));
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
    page.add("/OC " + hidden + " BDC " + group + " Do 2 0 9 9 re f q /Pattern cs " + pattern + " scn 0 0 9 9 re f Q BT " + font + " 9 Tf (A) Tj ET " + mask + " gs EMC ");
    page.add("/OC " + visible + " BDC 3 0 9 9 re f EMC");
    const PDFDocument document = page.build();
    const RecordedScene recorded = RecordedScene::record(document);
    QVERIFY2(recorded.errors.isEmpty(), qPrintable(recorded.errors.join("; ")));
    QCOMPARE(describe(recorded, 0), QString("3"));
    QVERIFY(recorded.scene->tilings.empty());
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
    limits.maximumMemory = 5000;
    QTest::newRow("memory of an image") << limits << QByteArray("1 0 9 9 re f IMAGE Do 2 0 9 9 re f") << QString("1") << tooLarge;

    limits = PDFRasterSceneLimits();
    limits.maximumOperatorCount = 5;
    QTest::newRow("operators") << limits << QByteArray("1 0 9 9 re f 2 0 9 9 re f q Q 3 0 9 9 re f") << QString("1 2") << QString("The page has too many operators, the rest of it is not painted.");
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
