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

#include "pdfrasterscenerecorder.h"
#include "pdfdocument.h"
#include "pdfexception.h"
#include "pdfimage.h"
#include "pdfpainterutils.h"
#include "pdfpattern.h"

#include <QHashFunctions>
#include <QScopeGuard>

#include <algorithm>
#include <cmath>
#include <functional>
#include <type_traits>
#include <utility>

#include "pdfdbgheap.h"

namespace pdf
{

/// Conversions and comparisons without a state
class PDFRasterSceneRecorderHelper
{
public:
    PDFRasterSceneRecorderHelper() = delete;

    /// Changes of the graphic state, which change neither the paint nor the state of a run of glyphs
    static constexpr uint64_t GLYPH_RUN_FLAGS = PDFPageContentProcessorState::StateTextMatrix |
                                                PDFPageContentProcessorState::StateTextLineMatrix |
                                                PDFPageContentProcessorState::StateTextCharacterSpacing |
                                                PDFPageContentProcessorState::StateTextWordSpacing |
                                                PDFPageContentProcessorState::StateTextHorizontalScaling |
                                                PDFPageContentProcessorState::StateTextLeading |
                                                PDFPageContentProcessorState::StateTextFont |
                                                PDFPageContentProcessorState::StateTextFontSize |
                                                PDFPageContentProcessorState::StateTextRise;

    /// Appends the bytes of the value to a key
    template<typename T>
    static void append(QByteArray* key, const T& value)
    {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T> || std::is_pointer_v<T>);
        key->append(reinterpret_cast<const char*>(&value), qsizetype(sizeof(T)));
    }

    static void append(QByteArray* key, const QTransform& matrix)
    {
        for (const qreal value : { matrix.m11(), matrix.m12(), matrix.m13(), matrix.m21(), matrix.m22(), matrix.m23(), matrix.m31(), matrix.m32(), matrix.m33() })
        {
            append(key, value);
        }
    }

    static void append(QByteArray* key, const PDFColor& color)
    {
        append(key, color.size());
        for (size_t i = 0; i < color.size(); ++i)
        {
            append(key, color[i]);
        }
    }

    static void append(QByteArray* key, PDFObjectReference reference)
    {
        append(key, reference.objectNumber);
        append(key, reference.generation);
    }

    /// Appends the parameters, which a nested content (a soft mask, a cell of a pattern) inherits, except of the colors and of AIS,
    /// which has its initial value in a cell
    /// (PDFPageContentProcessorState::isSoftMaskContentStateEqual has the same parameters)
    static void appendState(QByteArray* key, const PDFPageContentProcessorState& state)
    {
        append(key, state.getLineWidth());
        append(key, state.getLineCapStyle());
        append(key, state.getLineJoinStyle());
        append(key, state.getMitterLimit());
        append(key, state.getLineDashPattern().getDashOffset());
        append(key, state.getLineDashPattern().getDashArray().size());
        for (const PDFReal value : state.getLineDashPattern().getDashArray())
        {
            append(key, value);
        }
        append(key, state.getRenderingIntent());
        append(key, state.getBlackPointCompensationMode());
        append(key, state.getOverprintMode().overprintStroking);
        append(key, state.getOverprintMode().overprintFilling);
        append(key, state.getOverprintMode().overprintMode);
        append(key, state.getTextCharacterSpacing());
        append(key, state.getTextWordSpacing());
        append(key, state.getTextHorizontalScaling());
        append(key, state.getTextLeading());
        append(key, state.getTextFont().data());
        append(key, state.getTextFontSize());
        append(key, state.getTextRenderingMode());
        append(key, state.getTextRise());
        append(key, state.getTextKnockout());
    }

    static void appendColors(QByteArray* key, const PDFPageContentProcessorState& state)
    {
        append(key, state.getFillColorSpace());
        append(key, state.getFillColorOriginal());
        append(key, state.getStrokeColorSpace());
        append(key, state.getStrokeColorOriginal());
    }

    /// Appends the identity of a pattern: every operator scn creates a new object of the same pattern
    static void appendPattern(QByteArray* key, const PDFPattern* pattern, PDFObjectReference reference)
    {
        append(key, reference);
        append(key, reference.isValid() ? nullptr : pattern);
    }

    static bool isFinite(const QTransform& matrix)
    {
        const qreal sum = matrix.m11() + matrix.m12() + matrix.m13() + matrix.m21() + matrix.m22() + matrix.m23() + matrix.m31() + matrix.m32() + matrix.m33();
        return std::isfinite(sum);
    }

    /// Can the area of the box in the space of the matrix be painted?
    static bool isValid(const QRectF& box, const QTransform& matrix)
    {
        return isFinite(matrix) && PDFDeviceGeometry::getRange(matrix.mapRect(box)) != PDFDeviceGeometry::Range::Invalid;
    }

    static PDFReal getAlpha(PDFReal alpha)
    {
        // A value, which is not a number, is 0
        return alpha > 0.0 ? qMin(alpha, PDFReal(1.0)) : PDFReal(0.0);
    }

    static RenderingIntent getRenderingIntent(RenderingIntent renderingIntent)
    {
        // ISO 32000-2, 8.6.5.8: an unknown intent is RelativeColorimetric
        return renderingIntent == RenderingIntent::Auto || renderingIntent == RenderingIntent::Unknown ? RenderingIntent::RelativeColorimetric : renderingIntent;
    }

    /// Largest component of a color. It is far out of the range of every color space, so a larger one has the same color.
    static constexpr PDFColorComponent MAXIMUM_COLOR_COMPONENT = 1.0e6f;

    /// Returns the limited components of the color
    /// \tparam Color PDFColor or PDFRasterColor
    template<typename Color>
    static Color getColor(const PDFColor& color)
    {
        Color result;
        result.resize(color.size());
        for (size_t i = 0; i < color.size(); ++i)
        {
            result[i] = qBound(-MAXIMUM_COLOR_COMPONENT, color[i], MAXIMUM_COLOR_COMPONENT);
        }
        return result;
    }

    static bool isEqual(const PDFRasterPaint& left, const PDFRasterPaint& right)
    {
        return left.type == right.type && left.pattern == right.pattern && left.colorSpace == right.colorSpace && left.color == right.color;
    }

    static bool isEqual(const PDFRasterStroke& left, const PDFRasterStroke& right)
    {
        return left.width == right.width && left.cap == right.cap && left.join == right.join && left.miterLimit == right.miterLimit &&
               left.dash == right.dash && left.isFilledToo == right.isFilledToo;
    }

    /// Do the glyphs of both items of one text object belong to one run? (The items without their glyphs are compared. The text knockout is the
    /// same in the whole object, but the left item can be from a text object inside of a glyph of a Type 3 font.)
    static bool isSameRun(const PDFRasterItem& left, const PDFRasterItem& right)
    {
        return left.type == right.type && left.isTextKnockout == right.isTextKnockout && left.state == right.state && left.matrix == right.matrix &&
               isEqual(left.fill, right.fill) && isEqual(left.strokePaint, right.strokePaint) && isEqual(left.stroke, right.stroke);
    }

    static bool isEqual(const PDFRasterGeometry& left, const PDFRasterGeometry& right)
    {
        return left.fillRule == right.fillRule && left.elements == right.elements && left.points == right.points;
    }

    static bool isEqual(const PDFRasterClipNode& left, const PDFRasterClipNode& right)
    {
        auto isGlyphEqual = [](const PDFRasterGlyph& leftGlyph, const PDFRasterGlyph& rightGlyph)
        {
            return leftGlyph.outline == rightGlyph.outline && leftGlyph.matrix == rightGlyph.matrix;
        };

        return left.type == right.type && left.matrix == right.matrix && bool(left.path) == bool(right.path) && (!left.path || isEqual(*left.path, *right.path)) &&
               std::equal(left.glyphs.cbegin(), left.glyphs.cend(), right.glyphs.cbegin(), right.glyphs.cend(), isGlyphEqual);
    }

    static size_t getHash(const PDFRasterClipNode& node)
    {
        QByteArray key;
        append(&key, node.type);
        append(&key, node.parent);
        size_t hash = qHash(node.matrix, qHash(key, QHashSeed::globalSeed()));
        if (node.path)
        {
            hash = qHashMulti(hash, int(node.path->fillRule), node.path->elements.size());
            for (const QPointF& point : node.path->points)
            {
                hash = qHashMulti(hash, point.x(), point.y());
            }
        }
        for (const PDFRasterGlyph& glyph : node.glyphs)
        {
            hash = qHashMulti(hash, glyph.outline.get(), glyph.matrix);
        }
        return hash;
    }

    static bool isEqual(const PDFDecodedImage& left, const PDFImage& right)
    {
        const PDFImageData& leftData = left.getImageData();
        const PDFImageData& rightData = right.getImageData();
        return leftData.getWidth() == rightData.getWidth() && leftData.getHeight() == rightData.getHeight() && leftData.getStride() == rightData.getStride() &&
               leftData.getMaskingType() == rightData.getMaskingType() && leftData.getDecode() == rightData.getDecode() &&
               left.isInterpolated() == right.isInterpolated() && leftData.getData() == rightData.getData();
    }
};

PDFRasterSceneRecorder::PDFRasterSceneRecorder(const PDFPage* page,
                                               const PDFDocument* document,
                                               const PDFFontCache* fontCache,
                                               const PDFICCProfileCache* iccProfileCache,
                                               const PDFCMS* cms,
                                               const PDFOptionalContentActivity* optionalContentActivity,
                                               const PDFOperationControl* operationControl,
                                               const PDFRasterSceneLimits& limits) :
    BaseClass(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, QTransform(), PDFMeshQualitySettings()),
    m_scene(std::make_shared<PDFRasterScene>()),
    m_limits(limits)
{
    m_control.operationControl = operationControl;
    setOperationControl(&m_control);

    m_scene->groups.emplace_back();
    m_scene->clips.emplace_back();
    m_scene->pageBox = page->getMediaBox();
    m_groupHeights.push_back(0);

    Level level;
    level.group.kind = PDFRasterGroup::Kind::Page;
    level.group.isolated = true;
    pushLevel(std::move(level));
}

PDFRasterSceneRecorder::~PDFRasterSceneRecorder() = default;

PDFRasterScenePointer PDFRasterSceneRecorder::record(const PDFPage* page,
                                                     const PDFDocument* document,
                                                     const PDFFontCache* fontCache,
                                                     const PDFICCProfileCache* iccProfileCache,
                                                     const PDFCMS* cms,
                                                     const PDFOptionalContentActivity* optionalContentActivity,
                                                     const PDFOperationControl* operationControl,
                                                     QList<PDFRenderError>* errors,
                                                     const PDFRasterSceneLimits& limits)
{
    PDFRasterSceneRecorder recorder(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, operationControl, limits);
    recorder.processContents();
    return recorder.finish(errors);
}

PDFRasterScenePointer PDFRasterSceneRecorder::finish(QList<PDFRenderError>* errors)
{
    closeTextLevels();
    Q_ASSERT(m_levels.size() == 1);

    PDFRasterGroup group = std::move(m_levels.front().group);
    const PDFObject groupObject = getPage()->getTransparencyGroup(&getDocument()->getStorage());
    if (isTransparencyGroup(groupObject))
    {
        // ISO 32000-2, 11.4.7, Table 145: the page group is always isolated, so its /CS is valid also without /I
        PDFTransparencyGroup transparencyGroup = parseTransparencyGroup(groupObject);
        group.knockout = transparencyGroup.knockout;
        group.colorSpace = transparencyGroup.colorSpacePointer;
    }
    m_scene->groups.front() = std::move(group);
    removeUnusedClips();

    if (errors)
    {
        errors->append(getRenderErrors());
    }

    PDFRasterScenePointer scene = std::exchange(m_scene, nullptr);
    return PDFOperationControl::isOperationCanceled(m_control.operationControl) ? nullptr : scene;
}

void PDFRasterSceneRecorder::stop(const QString& message)
{
    if (!m_control.isStopped)
    {
        m_control.isStopped = true;
        reportRenderError(RenderErrorType::Error, message);
    }
}

bool PDFRasterSceneRecorder::allocate(size_t memory)
{
    if (isStopped())
    {
        return false;
    }

    // The sum cannot overflow, the counted memory is under the limit and the new one exists already or is limited by the document
    if (memory > m_limits.maximumMemory || m_memory > m_limits.maximumMemory - memory)
    {
        stop(PDFTranslationContext::tr("The page needs too much memory, the rest of it is not painted."));
        return false;
    }
    m_memory += memory;
    return true;
}

bool PDFRasterSceneRecorder::allocatePoints(size_t count, size_t memory)
{
    if (count > m_limits.maximumPointCount || m_pointCount > m_limits.maximumPointCount - count)
    {
        stop(PDFTranslationContext::tr("The shapes of the page are too complex, the rest of the page is not painted."));
        return false;
    }
    m_pointCount += count;
    return allocate(memory);
}

void PDFRasterSceneRecorder::pushLevel(Level level)
{
    m_isGlyphRunValid = false;
    level.isDiscarded = !m_levels.empty() && m_levels.back().isDiscarded;
    if (!level.isDiscarded && m_levels.size() >= size_t(m_limits.maximumDepth))
    {
        level.isDiscarded = true;
        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Transparency groups are nested too deeply, the innermost ones were not painted."));
    }
    m_levels.push_back(std::move(level));
}

void PDFRasterSceneRecorder::closeTextLevels()
{
    while (m_levels.back().type == Level::Type::Text)
    {
        closeTextLevel();
    }
}

void PDFRasterSceneRecorder::closeTextLevel()
{
    Q_ASSERT(m_levels.size() > 1 && m_levels.back().type == Level::Type::Text);

    m_isGlyphRunValid = false;
    Level level = std::move(m_levels.back());
    m_levels.pop_back();

    std::vector<int>& itemIndices = level.group.items;
    if (itemIndices.empty())
    {
        return;
    }

    if (itemIndices.size() == 1 || !level.group.knockout)
    {
        // ISO 32000-2, 9.3.8: without the knockout, the glyphs are elements of the parent; a single one needs no group
        Level& parent = m_levels.back();
        parent.group.items.insert(parent.group.items.end(), itemIndices.cbegin(), itemIndices.cend());
        parent.height = qMax(parent.height, level.height);
        return;
    }

    // The clip belongs to the whole object. It cannot change inside of a valid text object; if it does, then each item keeps its own.
    const int clip = m_scene->items[size_t(itemIndices.front())].state.clip;
    if (std::all_of(itemIndices.cbegin(), itemIndices.cend(), [this, clip](int index) { return m_scene->items[size_t(index)].state.clip == clip; }))
    {
        for (const int index : itemIndices)
        {
            m_scene->items[size_t(index)].state.clip = 0;
        }
        level.item.state.clip = clip;
    }

    m_levels.push_back(std::move(level));
    PDFRasterItem item = m_levels.back().item;
    item.group = closeGroupLevel();
    addItem(std::move(item));
}

void PDFRasterSceneRecorder::closeEndedTextLevels()
{
    while (m_levels.back().type == Level::Type::Text && m_levels.back().isEnded)
    {
        closeTextLevel();
    }
}

int PDFRasterSceneRecorder::closeGroupLevel()
{
    m_isGlyphRunValid = false;
    Level level = std::move(m_levels.back());
    m_levels.pop_back();

    // The group is stored also after the recording is stopped, so the recorded items are not lost
    allocate(sizeof(PDFRasterGroup) + level.group.items.size() * sizeof(int));
    m_scene->groups.push_back(std::move(level.group));
    m_groupHeights.push_back(level.height);
    return int(m_scene->groups.size()) - 1;
}

int PDFRasterSceneRecorder::getItemHeight(const PDFRasterItem& item) const
{
    int height = item.group >= 0 ? m_groupHeights[size_t(item.group)] : 0;
    if (item.state.softMask >= 0)
    {
        height = qMax(height, m_groupHeights[size_t(m_scene->softMasks[size_t(item.state.softMask)].group)]);
    }
    for (const PDFRasterPaint* paint : { &item.fill, &item.strokePaint })
    {
        if (paint->type == PDFRasterPaint::Type::Tiling)
        {
            height = qMax(height, m_groupHeights[size_t(m_scene->tilings[size_t(paint->pattern)].cell)]);
        }
    }
    return height;
}

void PDFRasterSceneRecorder::addItem(PDFRasterItem item)
{
    // Nothing is painted in a discarded level
    Q_ASSERT(!m_levels.back().isDiscarded);
    m_isGlyphRunValid = false;

    // A soft mask can be set before a text object and used inside of it, which is one level deeper
    const int height = getItemHeight(item);
    if (m_levels.size() + size_t(height) > size_t(m_limits.maximumDepth))
    {
        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Transparency groups are nested too deeply, the innermost ones were not painted."));
        return;
    }

    if (m_scene->items.size() >= m_limits.maximumItemCount)
    {
        stop(PDFTranslationContext::tr("The page has too many objects, the rest of it is not painted."));
    }
    allocate(sizeof(PDFRasterItem) + item.stroke.dash.getDashArray().size() * sizeof(PDFReal));

    // The groups open at the moment, when the recording is stopped, are kept with their content
    if (!isStopped() || item.type == PDFRasterItem::Type::Group)
    {
        Level& level = m_levels.back();
        level.group.items.push_back(int(m_scene->items.size()));
        level.height = qMax(level.height, height + 1);
        m_scene->items.push_back(std::move(item));
    }
}

PDFRasterState PDFRasterSceneRecorder::createState() const
{
    const PDFPageContentProcessorState& graphicState = *getGraphicState();

    PDFRasterState state;
    state.clip = m_state.clip;
    state.softMask = m_state.softMask;
    state.fillAlpha = PDFRasterSceneRecorderHelper::getAlpha(graphicState.getAlphaFilling());
    state.strokeAlpha = PDFRasterSceneRecorderHelper::getAlpha(graphicState.getAlphaStroking());
    state.blendMode = graphicState.getBlendMode() == BlendMode::Compatible ? BlendMode::Normal : graphicState.getBlendMode();
    state.alphaIsShape = graphicState.getAlphaIsShape();
    state.overprint = graphicState.getOverprintMode();
    state.renderingIntent = PDFRasterSceneRecorderHelper::getRenderingIntent(graphicState.getRenderingIntent());
    state.blackPointCompensation = graphicState.getBlackPointCompensationMode();
    return state;
}

PDFRasterItem PDFRasterSceneRecorder::createItem(PDFRasterItem::Type type) const
{
    PDFRasterItem item;
    item.type = type;
    item.state = createState();
    item.matrix = getCurrentWorldMatrix();
    return item;
}

bool PDFRasterSceneRecorder::isPaintingIgnored() const
{
    return isStopped() || m_levels.back().isDiscarded || isContentSuppressed();
}

void PDFRasterSceneRecorder::checkInheritedColor(const PDFPageContentProcessorState& state, bool isFill, bool isStroke)
{
    if (m_maskStack.empty())
    {
        return;
    }

    MaskContext& context = m_maskStack.back();
    const PDFPageContentProcessorState& initialState = context.initialState;
    if ((isFill && state.getFillColorSpace() == initialState.getFillColorSpace() && state.getFillColorOriginal() == initialState.getFillColorOriginal()) ||
        (isStroke && state.getStrokeColorSpace() == initialState.getStrokeColorSpace() && state.getStrokeColorOriginal() == initialState.getStrokeColorOriginal()))
    {
        context.isColorInherited = true;
    }
}

PDFRasterPaint PDFRasterSceneRecorder::createPaint(bool isStroke)
{
    PDFRasterPaint paint;

    // The color space is held, because the recording of a cell changes the graphic state
    const PDFPageContentProcessorState& state = *getGraphicState();
    const PDFColorSpacePointer colorSpace = isStroke ? state.getStrokeColorSpacePointer() : state.getFillColorSpacePointer();
    checkInheritedColor(state, !isStroke, isStroke);

    const PDFPatternColorSpace* patternColorSpace = colorSpace->asPatternColorSpace();
    if (!patternColorSpace)
    {
        if (!isNoneColorSpace(colorSpace.data()))
        {
            paint.type = PDFRasterPaint::Type::Color;
            paint.colorSpace = colorSpace;
            paint.isDefaultCmyk = isDefaultCmykColorSpace(colorSpace.data());
            paint.color = PDFRasterSceneRecorderHelper::getColor<PDFRasterColor>(isStroke ? state.getStrokeColorOriginal() : state.getFillColorOriginal());
        }
        return paint;
    }

    const PDFObjectReference reference = isStroke ? state.getStrokePatternReference() : state.getFillPatternReference();
    const PDFPatternSourcePointer source = isStroke ? state.getStrokePatternSource() : state.getFillPatternSource();
    const PDFPattern* pattern = patternColorSpace->getPattern();
    switch (pattern && source ? pattern->getType() : PatternType::Invalid)
    {
        case PatternType::Tiling:
        {
            paint.pattern = getTiling(patternColorSpace, colorSpace, reference, *source);
            paint.type = paint.pattern >= 0 ? PDFRasterPaint::Type::Tiling : PDFRasterPaint::Type::None;
            break;
        }

        case PatternType::Shading:
        {
            paint.pattern = getShading(colorSpace, reference, *source);
            paint.type = paint.pattern >= 0 ? PDFRasterPaint::Type::Shading : PDFRasterPaint::Type::None;
            break;
        }

        default:
            throw PDFException(PDFTranslationContext::tr("Invalid pattern."));
    }

    return paint;
}

PDFRasterStroke PDFRasterSceneRecorder::createStroke(bool isFilledToo) const
{
    const PDFPageContentProcessorState& state = *getGraphicState();

    PDFRasterStroke stroke;
    stroke.width = state.getLineWidth();
    stroke.cap = state.getLineCapStyle();
    stroke.join = state.getLineJoinStyle() == Qt::MiterJoin ? Qt::SvgMiterJoin : state.getLineJoinStyle();   // 8.4.3.5: a miter over the limit is a bevel
    stroke.miterLimit = std::isfinite(state.getMitterLimit()) ? state.getMitterLimit() : stroke.miterLimit;
    stroke.isFilledToo = isFilledToo;

    // A negative length is zero, as in PDFDeviceGeometry. A pattern of zeros only (ISO 32000-2, 8.4.3.6) or a too long one is no pattern.
    std::vector<PDFReal> dashArray = state.getLineDashPattern().getDashArray();
    PDFReal length = 0.0;
    for (PDFReal& value : dashArray)
    {
        value = qMax(value, PDFReal(0.0));
        length += value;
    }
    if (length > 0.0 && std::isfinite(length + state.getLineDashPattern().getDashOffset()))
    {
        stroke.dash = PDFLineDashPattern(dashArray, state.getLineDashPattern().getDashOffset());
    }
    return stroke;
}

bool PDFRasterSceneRecorder::setPaints(PDFRasterItem* item, bool isStroked, bool isFilled)
{
    if (isFilled)
    {
        item->fill = createPaint(false);
    }
    if (isStroked && std::isfinite(getGraphicState()->getLineWidth()))
    {
        item->strokePaint = createPaint(true);
        if (item->strokePaint.type != PDFRasterPaint::Type::None)
        {
            item->stroke = createStroke(isFilled);
        }
    }
    return item->fill.type != PDFRasterPaint::Type::None || item->strokePaint.type != PDFRasterPaint::Type::None;
}

PDFRasterGeometryPointer PDFRasterSceneRecorder::createGeometry(const QPainterPath& path, Qt::FillRule fillRule)
{
    const int elementCount = path.elementCount();
    if (!allocatePoints(size_t(elementCount), sizeof(PDFRasterGeometry) + size_t(elementCount) * (sizeof(QPointF) + sizeof(PDFRasterGeometry::Element))))
    {
        return nullptr;
    }

    std::shared_ptr<PDFRasterGeometry> geometry = std::make_shared<PDFRasterGeometry>();
    geometry->fillRule = fillRule;
    std::vector<PDFRasterGeometry::Element>& elements = geometry->elements;
    std::vector<QPointF>& points = geometry->points;
    elements.reserve(size_t(elementCount));
    points.reserve(size_t(elementCount));

    size_t subpathElement = 0;
    size_t subpathPoint = 0;
    auto finishSubpath = [&]()
    {
        if (elements.size() == subpathElement + 1)
        {
            // Only a point
            elements.pop_back();
            points.pop_back();
        }
        else if (elements.size() > subpathElement && points.back() == points[subpathPoint])
        {
            // QPainterPath closes a subpath by a line to its beginning, an open one never ends there (separateOpenEnds of the processor)
            if (elements.back() == PDFRasterGeometry::Element::Line)
            {
                elements.back() = PDFRasterGeometry::Element::Close;
                points.pop_back();
            }
            else
            {
                elements.push_back(PDFRasterGeometry::Element::Close);
            }
        }
    };

    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                finishSubpath();
                subpathElement = elements.size();
                subpathPoint = points.size();
                elements.push_back(PDFRasterGeometry::Element::Move);
                break;

            case QPainterPath::LineToElement:
                elements.push_back(PDFRasterGeometry::Element::Line);
                break;

            case QPainterPath::CurveToElement:
                elements.push_back(PDFRasterGeometry::Element::Cubic);
                break;

            case QPainterPath::CurveToDataElement:
                break;
        }
        points.push_back(element);
    }
    finishSubpath();

    PDFReal minimumX = 0.0;
    PDFReal minimumY = 0.0;
    PDFReal maximumX = 0.0;
    PDFReal maximumY = 0.0;
    PDFReal sum = 0.0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const QPointF& point = points[i];
        minimumX = i == 0 ? point.x() : qMin(minimumX, point.x());
        minimumY = i == 0 ? point.y() : qMin(minimumY, point.y());
        maximumX = i == 0 ? point.x() : qMax(maximumX, point.x());
        maximumY = i == 0 ? point.y() : qMax(maximumY, point.y());
        sum += 0.0 * point.x() + 0.0 * point.y();
    }

    geometry->bounds = QRectF(QPointF(minimumX, minimumY), QPointF(maximumX, maximumY));
    const bool isFinite = sum == 0.0 && std::isfinite(geometry->bounds.width()) && std::isfinite(geometry->bounds.height());
    return isFinite && !geometry->isEmpty() ? geometry : nullptr;
}

PDFRasterGeometryPointer PDFRasterSceneRecorder::getGlyphGeometry(const PDFGlyphOutline& outline)
{
    auto it = m_glyphs.find(outline.getId());
    if (it == m_glyphs.end())
    {
        const QPainterPath path = outline.createPath(QTransform());
        it = m_glyphs.emplace(outline.getId(), createGeometry(path, path.fillRule())).first;
    }
    return it->second;
}

void PDFRasterSceneRecorder::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_UNUSED(text);

    if (isPaintingIgnored())
    {
        return;
    }

    PDFRasterItem item = createItem(PDFRasterItem::Type::Path);
    if (!setPaints(&item, stroke, fill))
    {
        return;
    }

    item.path = createGeometry(path, fillRule);
    if (item.path && PDFRasterSceneRecorderHelper::isValid(item.path->bounds, item.matrix))
    {
        addItem(std::move(item));
    }
}

bool PDFRasterSceneRecorder::performGlyphPainting(const PDFGlyphOutline& outline, const QTransform& matrix, bool fill, bool stroke, bool clip)
{
    if (isStopped() || m_levels.back().isDiscarded)
    {
        return true;
    }

    PDFRasterGlyph glyph;
    glyph.outline = getGlyphGeometry(outline);
    glyph.matrix = matrix;
    const QTransform pageMatrix = matrix * getCurrentWorldMatrix();
    const bool isClip = clip && m_levels.back().type == Level::Type::Text;
    if (!glyph.outline || !PDFRasterSceneRecorderHelper::isFinite(matrix) || !PDFRasterSceneRecorderHelper::isValid(glyph.outline->bounds, pageMatrix))
    {
        m_levels.back().isClipInvalid = m_levels.back().isClipInvalid || isClip;
        return true;
    }

    if ((fill || stroke) && !isContentSuppressed())
    {
        PDFRasterItem item;
        bool isPainted = m_isGlyphRunValid;
        if (!m_isGlyphRunValid)
        {
            item = createItem(PDFRasterItem::Type::Glyphs);
            isPainted = setPaints(&item, stroke, fill);

            // A text out of a text object is not allowed, its glyphs are not joined with those of the text objects before it
            const bool isTextObject = m_levels.back().type == Level::Type::Text;
            item.isTextKnockout = isTextObject ? m_levels.back().group.knockout : getGraphicState()->getTextKnockout();
            const std::vector<int>& items = m_levels.back().group.items;
            m_isGlyphRunValid = isPainted && isTextObject && !items.empty() && PDFRasterSceneRecorderHelper::isSameRun(m_scene->items[size_t(items.back())], item);
        }

        // A new run is added with its first glyph, so no run in the scene is empty
        if (isPainted && allocatePoints(1, sizeof(PDFRasterGlyph)))
        {
            if (m_isGlyphRunValid)
            {
                m_scene->items[size_t(m_levels.back().group.items.back())].glyphs.push_back(glyph);
            }
            else
            {
                const size_t itemCount = m_levels.back().group.items.size();
                item.glyphs.push_back(glyph);
                addItem(std::move(item));
                m_isGlyphRunValid = m_levels.back().group.items.size() > itemCount;
            }
        }
    }

    if (isClip && allocatePoints(1, sizeof(PDFRasterGlyph)))
    {
        glyph.matrix = pageMatrix;
        m_levels.back().clipGlyphs.push_back(std::move(glyph));
    }

    return true;
}

bool PDFRasterSceneRecorder::performShadingPainting(const std::shared_ptr<PDFPattern>& pattern, PDFObjectReference reference)
{
    if (isPaintingIgnored() || isNoneColorSpace(pattern->getShadingPattern()->getColorSpace()))
    {
        return true;
    }

    PDFRasterItem item = createItem(PDFRasterItem::Type::Shading);
    if (!PDFRasterSceneRecorderHelper::isFinite(item.matrix))
    {
        return true;
    }

    PDFRasterShading shading;
    shading.pattern = pattern;
    shading.matrix = item.matrix;
    shading.isOperator = true;
    shading.renderingIntent = item.state.renderingIntent;
    shading.blackPointCompensation = item.state.blackPointCompensation;

    item.fill.type = PDFRasterPaint::Type::Shading;
    item.fill.pattern = addShading(std::move(shading), reference, getColorSpaceDictionary());
    addItem(std::move(item));
    return true;
}

QByteArray PDFRasterSceneRecorder::getImageKey(PDFObjectReference reference) const
{
    QByteArray key;
    PDFRasterSceneRecorderHelper::append(&key, reference);
    PDFRasterSceneRecorderHelper::append(&key, getColorSpaceDictionary());
    PDFRasterSceneRecorderHelper::append(&key, getGraphicState()->getRenderingIntent());
    return key;
}

bool PDFRasterSceneRecorder::isOriginalImageRequired(const PDFStream* stream, PDFObjectReference reference)
{
    Q_UNUSED(stream);

    if (isPaintingIgnored())
    {
        return false;
    }

    if (reference.isValid())
    {
        auto it = m_images.find(getImageKey(reference));
        if (it != m_images.end())
        {
            paintImage(it->second.index);
            return false;
        }
    }
    return true;
}

bool PDFRasterSceneRecorder::performOriginalImagePainting(const PDFImage& image, const PDFStream*, PDFObjectReference reference)
{
    const PDFImageData& imageData = image.getImageData();
    if (!imageData.isValid())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Can't decode the image."));
    }

    // The glyphs of a scanned Type 3 font are the same inline images again and again
    const bool isInlineStencilMask = !reference.isValid() && imageData.getMaskingType() == PDFImageData::MaskingType::ImageMask;
    const size_t hash = isInlineStencilMask ? qHash(imageData.getData(), QHashSeed::globalSeed()) : 0;
    int imageIndex = -1;
    if (isInlineStencilMask)
    {
        const auto range = m_stencilMasks.equal_range(hash);
        const auto it = std::find_if(range.first, range.second, [this, &image](const auto& entry) { return PDFRasterSceneRecorderHelper::isEqual(*m_scene->images[size_t(entry.second)], image); });
        imageIndex = it != range.second ? it->second : -1;
    }

    if (imageIndex < 0)
    {
        if (!allocate(sizeof(PDFDecodedImage) + size_t(imageData.getData().size()) + size_t(image.getSoftMaskData().getData().size())))
        {
            return true;
        }

        // The levels of its mask are a part of the memory of the scene too
        const PDFDecodedImagePointer decodedImage = std::make_shared<const PDFDecodedImage>(image, qint64(m_limits.maximumMemory - m_memory));
        const qint64 levelMemory = decodedImage->getMemorySize() - imageData.getData().size() - image.getSoftMaskData().getData().size();
        if (!allocate(size_t(std::max(levelMemory, qint64(0)))))
        {
            return true;
        }
        if (decodedImage->isMatteInvalid())
        {
            reportRenderError(RenderErrorType::Warning, PDFTranslationContext::tr("The matte color of an image does not agree with its color space, it is not used."));
        }

        imageIndex = int(m_scene->images.size());
        m_scene->images.push_back(decodedImage);
        if (isInlineStencilMask)
        {
            m_stencilMasks.emplace(hash, imageIndex);
        }
        if (reference.isValid())
        {
            m_images[getImageKey(reference)].index = imageIndex;
        }
    }

    paintImage(imageIndex);
    return true;
}

void PDFRasterSceneRecorder::paintImage(int imageIndex)
{
    const PDFDecodedImagePointer image = m_scene->images[size_t(imageIndex)];
    const PDFImageData::MaskingType maskingType = image->getImageData().getMaskingType();
    const bool isStencilMask = maskingType == PDFImageData::MaskingType::ImageMask;

    PDFRasterItem item = createItem(isStencilMask ? PDFRasterItem::Type::StencilMask : PDFRasterItem::Type::Image);
    item.image = imageIndex;
    if (!PDFRasterSceneRecorderHelper::isValid(QRectF(0.0, 0.0, 1.0, 1.0), item.matrix))
    {
        return;
    }

    if (isStencilMask)
    {
        if (!setPaints(&item, false, true))
        {
            return;
        }
    }
    else
    {
        // ISO 32000-2, 8.6.6.4: an image in the color space /None has no effect
        if (isNoneColorSpace(image->getColorSpace().data()))
        {
            return;
        }

        item.state.renderingIntent = PDFRasterSceneRecorderHelper::getRenderingIntent(image->getRenderingIntent());
        if (maskingType != PDFImageData::MaskingType::None)
        {
            // ISO 32000-2, 11.6.4.3: any mask of the image is used in place of the soft mask of the graphic state
            item.state.softMask = -1;
        }
    }
    addItem(std::move(item));
}

void PDFRasterSceneRecorder::clipBy(PDFRasterClipNode node)
{
    m_isGlyphRunValid = false;
    node.parent = m_state.clip;
    m_state.clip = addClip(std::move(node));
}

int PDFRasterSceneRecorder::addClip(PDFRasterClipNode node)
{
    if (node.type == PDFRasterClipNode::Type::Everything || node.parent == m_clipEverything)
    {
        if (m_clipEverything < 0)
        {
            m_clipEverything = int(m_scene->clips.size());
            m_scene->clips.emplace_back();
            m_scene->clips.back().type = PDFRasterClipNode::Type::Everything;
        }
        return m_clipEverything;
    }

    // The same clip again changes nothing
    if (PDFRasterSceneRecorderHelper::isEqual(m_scene->clips[size_t(node.parent)], node))
    {
        return node.parent;
    }

    const size_t hash = PDFRasterSceneRecorderHelper::getHash(node);
    const auto range = m_clips.equal_range(hash);
    for (auto it = range.first; it != range.second; ++it)
    {
        const PDFRasterClipNode& clip = m_scene->clips[size_t(it->second)];
        if (clip.parent == node.parent && PDFRasterSceneRecorderHelper::isEqual(clip, node))
        {
            return it->second;
        }
    }

    if (m_scene->clips.size() >= m_limits.maximumItemCount)
    {
        stop(PDFTranslationContext::tr("The page has too many objects, the rest of it is not painted."));
    }
    allocate(sizeof(PDFRasterClipNode) + node.glyphs.size() * sizeof(PDFRasterGlyph));

    const int index = int(m_scene->clips.size());
    m_scene->clips.push_back(std::move(node));
    m_clips.emplace(hash, index);
    return index;
}

int PDFRasterSceneRecorder::moveClip(int clip, int parent)
{
    if (clip == 0 || parent == 0)
    {
        return clip == 0 ? parent : clip;
    }

    std::vector<int> chain;
    for (int index = clip; index != 0; index = m_scene->clips[size_t(index)].parent)
    {
        chain.push_back(index);
    }

    int result = parent;
    for (auto it = chain.crbegin(); it != chain.crend(); ++it)
    {
        PDFRasterClipNode node = m_scene->clips[size_t(*it)];
        node.parent = result;
        result = addClip(std::move(node));
    }
    return result;
}

void PDFRasterSceneRecorder::removeUnusedClips()
{
    std::vector<PDFRasterClipNode>& clips = m_scene->clips;
    std::vector<int> indices(clips.size(), -1);
    indices.front() = 0;
    for (const PDFRasterItem& item : m_scene->items)
    {
        indices[size_t(item.state.clip)] = 0;
    }

    // The parent of a node is always before it
    for (size_t i = clips.size(); i-- > 0;)
    {
        if (indices[i] == 0)
        {
            indices[size_t(clips[i].parent)] = 0;
        }
    }

    size_t count = 0;
    for (size_t i = 0; i < clips.size(); ++i)
    {
        if (indices[i] == 0)
        {
            PDFRasterClipNode node = std::move(clips[i]);
            node.parent = indices[size_t(node.parent)];
            indices[i] = int(count);
            clips[count++] = std::move(node);
        }
    }
    clips.resize(count);

    for (PDFRasterItem& item : m_scene->items)
    {
        item.state.clip = indices[size_t(item.state.clip)];
    }
}

void PDFRasterSceneRecorder::performClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    PDFRasterClipNode node;
    node.type = PDFRasterClipNode::Type::Path;
    node.matrix = getCurrentWorldMatrix();
    node.path = createGeometry(path, fillRule);
    if (!node.path || !PDFRasterSceneRecorderHelper::isValid(node.path->bounds, node.matrix))
    {
        performClipEverything();
        return;
    }
    clipBy(std::move(node));
}

void PDFRasterSceneRecorder::performClipEverything()
{
    PDFRasterClipNode node;
    node.type = PDFRasterClipNode::Type::Everything;
    clipBy(std::move(node));
}

void PDFRasterSceneRecorder::performUpdateGraphicsState(const PDFPageContentProcessorState& state)
{
    BaseClass::performUpdateGraphicsState(state);

    const PDFPageContentProcessorState::StateFlags flags = state.getStateFlags();
    if (uint64_t(flags) & ~PDFRasterSceneRecorderHelper::GLYPH_RUN_FLAGS)
    {
        m_isGlyphRunValid = false;
    }

    if (m_isStateRestored)
    {
        return;
    }

    if (flags.testFlag(PDFPageContentProcessorState::StateSoftMask))
    {
        // The mask is recorded now, because its content inherits the current graphic state and resources
        m_state.softMask = state.getSoftMask() ? getSoftMask(state) : -1;
    }
}

void PDFRasterSceneRecorder::performSaveGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::AfterOperation)
    {
        m_stateStack.push_back(m_state);
    }
}

void PDFRasterSceneRecorder::performRestoreGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::BeforeOperation)
    {
        Q_ASSERT(!m_stateStack.empty());
        m_state = std::move(m_stateStack.back());
        m_stateStack.pop_back();
        m_isGlyphRunValid = false;
    }
    m_isStateRestored = order == ProcessOrder::BeforeOperation;
}

void PDFRasterSceneRecorder::performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    if (order != ProcessOrder::BeforeOperation)
    {
        return;
    }

    // The parameters of the moment of Do belong to the group as a whole (ISO 32000-2, 11.6.6), so does the clip
    Level level;
    level.group.kind = PDFRasterGroup::Kind::Form;
    level.group.isolated = transparencyGroup.isolated;
    level.group.knockout = transparencyGroup.knockout;
    level.group.colorSpace = transparencyGroup.colorSpacePointer;
    level.item = createItem(PDFRasterItem::Type::Group);
    pushLevel(std::move(level));
    m_state.clip = 0;
}

void PDFRasterSceneRecorder::performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    Q_UNUSED(transparencyGroup);

    if (order != ProcessOrder::AfterOperation)
    {
        return;
    }

    closeTextLevels();
    if (m_levels.back().group.items.empty())
    {
        m_levels.pop_back();
    }
    else
    {
        PDFRasterItem item = std::move(m_levels.back().item);
        item.group = closeGroupLevel();
        addItem(std::move(item));
    }
    closeEndedTextLevels();
}

void PDFRasterSceneRecorder::performTextBegin(ProcessOrder order)
{
    if (order != ProcessOrder::AfterOperation)
    {
        return;
    }

    // ISO 32000-2, 9.3.8: the text knockout is taken at the beginning of the text object
    closeTextLevels();
    Level level;
    level.type = Level::Type::Text;
    level.group.kind = PDFRasterGroup::Kind::Text;
    level.group.knockout = getGraphicState()->getTextKnockout();
    level.item.type = PDFRasterItem::Type::Group;
    pushLevel(std::move(level));
}

void PDFRasterSceneRecorder::performTextEnd(ProcessOrder order)
{
    // The operator BT inside of a text object has been refused, but its ET comes
    if (order != ProcessOrder::AfterOperation || isTextProcessing())
    {
        return;
    }

    // A form without a balanced BT and ET can end the text object of the outer content, but a glyph, a cell and a soft mask cannot
    auto isSearchEnd = [](const Level& level)
    {
        return level.type == Level::Type::Text ? !level.isEnded : level.type == Level::Type::Glyph || level.group.kind != PDFRasterGroup::Kind::Form;
    };
    auto it = std::find_if(m_levels.rbegin(), m_levels.rend(), isSearchEnd);
    if (it->type != Level::Type::Text)
    {
        return;
    }

    it->isEnded = true;
    std::vector<PDFRasterGlyph> clipGlyphs = std::move(it->clipGlyphs);
    const bool isClipInvalid = it->isClipInvalid;
    closeEndedTextLevels();

    if (isClipInvalid)
    {
        performClipEverything();
    }
    else if (!clipGlyphs.empty())
    {
        PDFRasterClipNode node;
        node.type = PDFRasterClipNode::Type::Text;
        node.glyphs = std::move(clipGlyphs);
        clipBy(std::move(node));
    }
}

void PDFRasterSceneRecorder::performType3GlyphBegin(const PDFType3Font* font, unsigned int code, const QByteArray& content)
{
    Q_UNUSED(font);
    Q_UNUSED(code);
    Q_UNUSED(content);

    Level level;
    level.type = Level::Type::Glyph;
    level.group.kind = PDFRasterGroup::Kind::Form;
    level.item.type = PDFRasterItem::Type::Group;
    level.item.state.clip = m_state.clip;
    pushLevel(std::move(level));
    m_state.clip = 0;
}

void PDFRasterSceneRecorder::performType3GlyphEnd()
{
    closeTextLevels();
    Q_ASSERT(m_levels.back().type == Level::Type::Glyph);

    PDFRasterItem item = std::move(m_levels.back().item);
    const std::vector<int>& items = m_levels.back().group.items;
    if (items.size() > 1)
    {
        // ISO 32000-2, 9.3.8: the glyph is one element, with the text knockout and also without it
        item.group = closeGroupLevel();
        addItem(std::move(item));
        return;
    }

    m_isGlyphRunValid = false;
    const Level level = std::move(m_levels.back());
    m_levels.pop_back();
    if (!level.group.items.empty())
    {
        const int index = level.group.items.front();
        PDFRasterState& state = m_scene->items[size_t(index)].state;
        state.clip = moveClip(state.clip, item.state.clip);

        Level& parent = m_levels.back();
        parent.group.items.push_back(index);
        parent.height = qMax(parent.height, level.height);
    }
}

void PDFRasterSceneRecorder::performInterceptInstruction(Operator currentOperator, ProcessOrder processOrder, const QByteArray& operatorAsText)
{
    Q_UNUSED(currentOperator);
    Q_UNUSED(operatorAsText);

    if (processOrder == ProcessOrder::BeforeOperation && ++m_operatorCount > m_limits.maximumOperatorCount)
    {
        stop(PDFTranslationContext::tr("The page has too many operators, the rest of it is not painted."));
    }
}

QByteArray PDFRasterSceneRecorder::getResourcesKey() const
{
    QByteArray key;
    for (const PDFDictionary* dictionary : { getColorSpaceDictionary(), getFontDictionary(), getXObjectDictionary(), getExtendedGraphicStateDictionary(),
                                             getPropertiesDictionary(), getShadingDictionary(), getPatternDictionary() })
    {
        PDFRasterSceneRecorderHelper::append(&key, dictionary);
    }
    return key;
}

int PDFRasterSceneRecorder::getSoftMask(const PDFPageContentProcessorState& state)
{
    if (isStopped() || m_levels.back().isDiscarded)
    {
        return -1;
    }

    const PDFDictionary* softMask = state.getSoftMask();
    const PDFObject& formObject = getDocument()->getObject(softMask->get("G"));
    if (!formObject.isStream())
    {
        // Not reportRenderErrorOnce of this class, it means that something is left out here because of the nesting
        BaseClass::reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Invalid soft mask."));
        return -1;
    }

    const PDFStream* form = formObject.getStream();
    if (std::any_of(m_maskStack.cbegin(), m_maskStack.cend(), [form](const MaskContext& context) { return context.form == form; }))
    {
        reportRenderErrorOnce(RenderErrorType::Error, PDFTranslationContext::tr("Soft mask uses itself, it was not used again."));
        return -1;
    }

    // The same mask at the same place is one object. Its content inherits the other parameters of the graphic state
    // (ISO 32000-2, 11.6.6), so they have to be the same too; the colors only when something is painted by them.
    QByteArray key;
    PDFRasterSceneRecorderHelper::append(&key, softMask);
    PDFRasterSceneRecorderHelper::append(&key, state.getSoftMaskMatrix());
    PDFRasterSceneRecorderHelper::append(&key, state.getAlphaIsShape());
    PDFRasterSceneRecorderHelper::appendState(&key, state);
    if (getDocument()->getObject(form->getDictionary()->get("Resources")).isNull())
    {
        key.append(getResourcesKey());
    }
    QByteArray colorKey = key;
    PDFRasterSceneRecorderHelper::appendColors(&colorKey, state);

    const CacheItem* foundItem = findCacheItem(m_softMasks, key);
    const bool isKeyFound = foundItem;
    if (foundItem && foundItem->isColorInherited)
    {
        foundItem = findCacheItem(m_softMasks, colorKey);
    }

    CacheItem item;
    if (foundItem)
    {
        item = *foundItem;
    }
    else
    {
        const size_t leftOutCount = m_leftOutCount;
        item.font = state.getTextFont();
        item.colorSpaces = { state.getFillColorSpacePointer(), state.getStrokeColorSpacePointer() };
        item.index = recordSoftMask(state, form, &item.isColorInherited);
        item.height = item.index >= 0 ? m_groupHeights[size_t(m_scene->softMasks[size_t(item.index)].group)] : 0;
        if (item.isColorInherited)
        {
            addCacheItem(&m_softMasks, colorKey, item, leftOutCount);
        }
        if (!isKeyFound)
        {
            addCacheItem(&m_softMasks, key, item, leftOutCount);
        }
    }

    if (item.isColorInherited)
    {
        // The mask, inside of which is this one, can depend on the same color
        checkInheritedColor(state, true, true);
    }
    return item.index;
}

void PDFRasterSceneRecorder::reportRenderErrorOnce(RenderErrorType type, QString message)
{
    if (type == RenderErrorType::Error)
    {
        ++m_leftOutCount;
    }
    BaseClass::reportRenderErrorOnce(type, message);
}

const PDFRasterSceneRecorder::CacheItem* PDFRasterSceneRecorder::findCacheItem(const NestedCache& cache, const QByteArray& key)
{
    const std::array<size_t, 3> nestingCounts = getNestingCounts();
    const CacheItem* incompleteItem = nullptr;
    const auto range = cache.equal_range(key);
    for (auto it = range.first; it != range.second; ++it)
    {
        const CacheItem& item = it->second;
        if (m_levels.size() + size_t(item.height) > size_t(m_limits.maximumDepth))
        {
            continue;
        }
        if (!item.isIncomplete)
        {
            return &item;
        }

        // Every place, where the object is recorded, has another level or is shallower in something than all the places before, so there
        // are only a few of them
        if (!incompleteItem && item.levelCount <= m_levels.size() && std::equal(nestingCounts.cbegin(), nestingCounts.cend(), item.nestingCounts.cbegin(), std::greater_equal<size_t>()))
        {
            incompleteItem = &item;
        }
    }

    if (incompleteItem)
    {
        // What uses it is not complete too
        ++m_leftOutCount;
    }
    return incompleteItem;
}

void PDFRasterSceneRecorder::addCacheItem(NestedCache* cache, const QByteArray& key, CacheItem item, size_t leftOutCount)
{
    item.isIncomplete = m_leftOutCount != leftOutCount;
    item.levelCount = m_levels.size();
    item.nestingCounts = getNestingCounts();
    cache->emplace(key, std::move(item));
}

int PDFRasterSceneRecorder::recordSoftMask(const PDFPageContentProcessorState& state, const PDFStream* form, bool* isColorInherited)
{
    PDFSoftMaskDefinition definition = PDFSoftMaskDefinition::parse(state.getSoftMask(), this);
    if (definition.getType() == PDFSoftMaskDefinition::Type::Invalid)
    {
        reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid soft mask type."));
        return -1;
    }

    PDFRasterSoftMask softMask;
    softMask.type = definition.getType() == PDFSoftMaskDefinition::Type::Alpha ? PDFRasterSoftMask::Type::Alpha : PDFRasterSoftMask::Type::Luminosity;
    softMask.transferFunction = definition.getTransferFunctionPointer();

    // A soft mask has no parent to inherit the color space from, so /CS is used also in a non-isolated group (Table 145). It is
    // required for a luminosity mask; without it DeviceRGB is used.
    Level level;
    level.group.kind = PDFRasterGroup::Kind::SoftMask;
    level.group.isolated = definition.getTransparencyGroup().isolated;
    level.group.knockout = definition.getTransparencyGroup().knockout;
    level.group.colorSpace = definition.getTransparencyGroup().colorSpacePointer;
    if (!level.group.colorSpace)
    {
        level.group.colorSpace.reset(new PDFDeviceRGBColorSpace());
    }

    if (softMask.type == PDFRasterSoftMask::Type::Luminosity && !definition.getBackdropColor().empty())
    {
        if (definition.getBackdropColor().size() == level.group.colorSpace->getColorComponentCount())
        {
            softMask.backdrop = PDFRasterSceneRecorderHelper::getColor<PDFColor>(definition.getBackdropColor());
        }
        else
        {
            reportRenderError(RenderErrorType::Error, PDFTranslationContext::tr("Invalid backdrop color of soft mask - it has %1 components, the color space of the group has %2.").arg(definition.getBackdropColor().size()).arg(level.group.colorSpace->getColorComponentCount()));
        }
    }

    const size_t levelCount = m_levels.size();
    const QTransform matrix = state.getSoftMaskMatrix();
    const State outerState = std::exchange(m_state, State());
    m_maskStack.push_back(MaskContext{ form, state, false });
    pushLevel(std::move(level));
    auto guard = qScopeGuard([&, this]()
    {
        m_levels.erase(m_levels.begin() + std::ptrdiff_t(levelCount), m_levels.end());
        m_maskStack.pop_back();
        m_state = outerState;
        m_isGlyphRunValid = false;
    });

    if (m_levels.back().isDiscarded)
    {
        return -1;
    }

    try
    {
        processSoftMaskForm(form, matrix);
    }
    catch (const PDFException& exception)
    {
        reportRenderError(RenderErrorType::Error, exception.getMessage());
        return -1;
    }

    *isColorInherited = m_maskStack.back().isColorInherited;
    closeTextLevels();
    softMask.group = closeGroupLevel();
    if (m_scene->softMasks.size() >= m_limits.maximumItemCount)
    {
        stop(PDFTranslationContext::tr("The page has too many objects, the rest of it is not painted."));
    }
    allocate(sizeof(PDFRasterSoftMask));
    m_scene->softMasks.push_back(std::move(softMask));
    return int(m_scene->softMasks.size()) - 1;
}

int PDFRasterSceneRecorder::getTiling(const PDFPatternColorSpace* colorSpace, const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source)
{
    const PDFTilingPattern* pattern = colorSpace->getPattern()->getTilingPattern();

    PDFRasterTiling tiling;
    tiling.matrix = pattern->getMatrix() * source.baseMatrix;
    tiling.boundingBox = pattern->getBoundingBox();
    tiling.xStep = std::abs(pattern->getXStep());
    tiling.yStep = std::abs(pattern->getYStep());
    if (!(tiling.boundingBox.width() > 0.0) || !(tiling.boundingBox.height() > 0.0) || !(tiling.xStep > 0.0) || !(tiling.yStep > 0.0) || !std::isfinite(tiling.xStep + tiling.yStep) ||
        !tiling.matrix.isInvertible() || !PDFRasterSceneRecorderHelper::isValid(tiling.boundingBox, tiling.matrix))
    {
        // The cells have no area
        return -1;
    }

    tiling.cell = getCell(colorSpace, colorSpacePointer, reference, source);
    if (tiling.cell < 0)
    {
        return -1;
    }

    QByteArray key;
    PDFRasterSceneRecorderHelper::append(&key, tiling.cell);
    PDFRasterSceneRecorderHelper::append(&key, tiling.matrix);
    CacheItem& item = m_tilings[key];
    if (item.index < 0)
    {
        allocate(sizeof(PDFRasterTiling));
        item.index = int(m_scene->tilings.size());
        m_scene->tilings.push_back(tiling);
    }
    return item.index;
}

int PDFRasterSceneRecorder::getCell(const PDFPatternColorSpace* colorSpace, const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source)
{
    const PDFTilingPattern* pattern = colorSpace->getPattern()->getTilingPattern();
    const bool isUncolored = pattern->getPaintingType() == PDFTilingPattern::PaintType::Uncolored;
    const PDFColorSpacePointer uncoloredColorSpace = colorSpace->getUncoloredPatternColorSpace();
    if (isUncolored && isNoneColorSpace(uncoloredColorSpace.data()))
    {
        return -1;
    }

    QByteArray key;
    PDFRasterSceneRecorderHelper::appendPattern(&key, pattern, reference);
    PDFRasterSceneRecorderHelper::appendState(&key, source.initialState);
    if (isUncolored)
    {
        PDFRasterSceneRecorderHelper::append(&key, uncoloredColorSpace.data());
        PDFRasterSceneRecorderHelper::append(&key, colorSpace->getUncoloredPatternColor());
    }
    if (pattern->getResources().isNull())
    {
        key.append(getResourcesKey());
    }

    if (const CacheItem* foundItem = findCacheItem(m_cells, key))
    {
        return foundItem->index;
    }

    const size_t leftOutCount = m_leftOutCount;
    const size_t levelCount = m_levels.size();
    const State outerState = std::exchange(m_state, State());
    Level level;
    level.group.kind = PDFRasterGroup::Kind::Cell;
    pushLevel(std::move(level));
    auto guard = qScopeGuard([&, this]()
    {
        m_levels.erase(m_levels.begin() + std::ptrdiff_t(levelCount), m_levels.end());
        m_state = outerState;
        m_isGlyphRunValid = false;
    });

    if (m_levels.back().isDiscarded || !processTilingPatternCell(pattern, reference, source.initialState, uncoloredColorSpace, colorSpace->getUncoloredPatternColor()))
    {
        return -1;
    }

    closeTextLevels();
    CacheItem item;
    item.font = source.initialState.getTextFont();
    item.colorSpaces = { colorSpacePointer };
    if (m_levels.back().group.items.empty())
    {
        m_levels.pop_back();
    }
    else
    {
        item.index = closeGroupLevel();
        item.height = m_groupHeights[size_t(item.index)];
    }
    addCacheItem(&m_cells, key, item, leftOutCount);
    return item.index;
}

int PDFRasterSceneRecorder::getShading(const PDFColorSpacePointer& colorSpacePointer, PDFObjectReference reference, const PDFPatternSource& source)
{
    // The pattern lives as long as its color space
    const PDFPattern* pattern = colorSpacePointer->asPatternColorSpace()->getPattern();
    const PDFShadingPattern* shadingPattern = pattern->getShadingPattern();
    if (isNoneColorSpace(shadingPattern->getColorSpace()))
    {
        return -1;
    }

    PDFRasterShading shading;
    shading.pattern = std::shared_ptr<const PDFPattern>(std::make_shared<PDFColorSpacePointer>(colorSpacePointer), pattern);
    shading.matrix = pattern->getMatrix() * source.baseMatrix;
    shading.renderingIntent = source.initialState.getRenderingIntent();
    shading.blackPointCompensation = source.initialState.getBlackPointCompensationMode();
    if (!shading.matrix.isInvertible() || !PDFRasterSceneRecorderHelper::isFinite(shading.matrix))
    {
        return -1;
    }

    // ISO 32000-2, 11.6.7: only the parameters, which have an effect on the operator sh, are used
    const PDFObject& graphicState = getDocument()->getObject(shadingPattern->getPatternGraphicState());
    if (graphicState.isDictionary())
    {
        const PDFDictionary* dictionary = graphicState.getDictionary();
        PDFDocumentDataLoaderDecorator loader(getDocument());
        const QByteArray renderingIntentName = loader.readNameFromDictionary(dictionary, "RI");
        if (!renderingIntentName.isEmpty())
        {
            shading.renderingIntent = getRenderingIntentByName(renderingIntentName);
        }
        if (dictionary->hasKey("UseBlackPtComp"))
        {
            shading.blackPointCompensation = readBlackPointCompensationMode(getDocument(), dictionary);
        }
    }
    else if (!graphicState.isNull())
    {
        throw PDFRendererException(RenderErrorType::Error, PDFTranslationContext::tr("Shading pattern graphic state is invalid."));
    }
    shading.renderingIntent = PDFRasterSceneRecorderHelper::getRenderingIntent(shading.renderingIntent);

    return addShading(std::move(shading), reference, source.colorSpaceDictionary);
}

int PDFRasterSceneRecorder::addShading(PDFRasterShading shading, PDFObjectReference reference, const PDFDictionary* colorSpaceDictionary)
{
    // Two objects of one shading differ, when their device color spaces are remapped by other resources (ISO 32000-2, 8.6.5.6)
    QByteArray key;
    PDFRasterSceneRecorderHelper::appendPattern(&key, shading.pattern.get(), reference);
    PDFRasterSceneRecorderHelper::append(&key, shading.matrix);
    PDFRasterSceneRecorderHelper::append(&key, shading.isOperator);
    PDFRasterSceneRecorderHelper::append(&key, shading.renderingIntent);
    PDFRasterSceneRecorderHelper::append(&key, shading.blackPointCompensation);
    PDFRasterSceneRecorderHelper::append(&key, colorSpaceDictionary);

    CacheItem& item = m_shadings[key];
    if (item.index < 0)
    {
        allocate(sizeof(PDFRasterShading));
        item.index = int(m_scene->shadings.size());
        m_scene->shadings.push_back(std::move(shading));
    }
    return item.index;
}

}   // namespace pdf
