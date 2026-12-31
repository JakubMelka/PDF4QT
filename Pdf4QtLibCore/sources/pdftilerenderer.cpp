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

#include "pdftilerenderer.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfoperationcontrol.h"
#include "pdfrasterimage.h"
#include "pdfrastersink.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <optional>

namespace pdf
{

/// Help for the choice of the kernels
class PDFTileRendererHelper
{
public:
    PDFTileRendererHelper() = delete;

    static bool isNonseparable(BlendMode blendMode)
    {
        return blendMode == BlendMode::Hue || blendMode == BlendMode::Saturation || blendMode == BlendMode::Color || blendMode == BlendMode::Luminosity;
    }

    /// Can spot inks be blended by the mode? It has to be separable and white-preserving (11.7.4.2).
    static bool isInkMode(BlendMode blendMode)
    {
        return !isNonseparable(blendMode) && blendMode != BlendMode::Difference && blendMode != BlendMode::Exclusion;
    }

    static int getKernelMode(BlendMode blendMode)
    {
        switch (blendMode)
        {
            case BlendMode::Multiply:
                return int(PDFGraphicsKernelBlendMode::Multiply);
            case BlendMode::Screen:
                return int(PDFGraphicsKernelBlendMode::Screen);
            case BlendMode::Overlay:
                return int(PDFGraphicsKernelBlendMode::Overlay);
            case BlendMode::Darken:
                return int(PDFGraphicsKernelBlendMode::Darken);
            case BlendMode::Lighten:
                return int(PDFGraphicsKernelBlendMode::Lighten);
            case BlendMode::ColorDodge:
                return int(PDFGraphicsKernelBlendMode::ColorDodge);
            case BlendMode::ColorBurn:
                return int(PDFGraphicsKernelBlendMode::ColorBurn);
            case BlendMode::HardLight:
                return int(PDFGraphicsKernelBlendMode::HardLight);
            case BlendMode::SoftLight:
                return int(PDFGraphicsKernelBlendMode::SoftLight);
            case BlendMode::Difference:
                return int(PDFGraphicsKernelBlendMode::Difference);
            case BlendMode::Exclusion:
                return int(PDFGraphicsKernelBlendMode::Exclusion);
            case BlendMode::Hue:
                return int(PDFGraphicsKernelNonseparableBlendMode::Hue);
            case BlendMode::Saturation:
                return int(PDFGraphicsKernelNonseparableBlendMode::Saturation);
            case BlendMode::Color:
                return int(PDFGraphicsKernelNonseparableBlendMode::Color);
            default:
                Q_ASSERT(blendMode == BlendMode::Luminosity);
                return int(PDFGraphicsKernelNonseparableBlendMode::Luminosity);
        }
    }
};

PDFTileRenderer::PDFTileRenderer(const PDFRasterDrawList& drawList, PDFRasterSink& sink) :
    m_drawList(drawList),
    m_sink(sink),
    m_kernel(PDFGraphicsKernelAccess::get()),
    m_ownMemory(std::make_unique<PDFGraphicsKernelMemory>()),
    m_ownWorkspace(std::make_unique<PDFRasterShape::Workspace>()),
    m_memory(m_ownMemory.get()),
    m_workspace(m_ownWorkspace.get()),
    m_firstMark(0),
    m_rowLength(drawList.getTileSize()),
    m_elements(m_ownElements)
{
    if (!m_drawList.isValid())
    {
        return;
    }

    // The buffers of the groups are taken from the memory as from a stack, so its size is known in advance
    const qint64 planeSize = qint64(m_rowLength) * m_rowLength * qint64(sizeof(float));
    const qint64 fixedSize = RowCount * qint64(m_rowLength) * qint64(sizeof(float)) + (m_drawList.getClipPlaneCount() + m_drawList.getMaskPlaneCount()) * planeSize;
    m_memory->allocate(PDFGraphicsKernelMemory::Mark(fixedSize + m_drawList.getMemorySize() + m_sink.getMemorySize(m_rowLength)));

    m_rows = m_memory->takeFloats(PDFGraphicsKernelMemory::Mark(RowCount) * PDFGraphicsKernelMemory::Mark(m_rowLength));
    m_kernel.fill(getRow(RowOne), 1.0f, m_rowLength);
    m_kernel.fill(getRow(RowZero), 0.0f, m_rowLength);
    takeCachedPlanes();
}

PDFTileRenderer::PDFTileRenderer(const PDFRasterDrawList& drawList, PDFTileRenderer& outer) :
    m_drawList(drawList),
    m_sink(outer.m_sink),
    m_outer(&outer),
    m_kernel(outer.m_kernel),
    m_memory(outer.m_memory),
    m_workspace(outer.m_workspace),
    m_firstMark(outer.m_memory->getMark()),
    m_rowLength(outer.m_rowLength),
    m_rows(outer.m_rows),
    m_operationControl(outer.m_operationControl),
    m_elements(outer.m_elements)
{
    Q_ASSERT(m_drawList.isValid() && m_drawList.getTileSize() == m_rowLength);
    takeCachedPlanes();
}

PDFTileRenderer::~PDFTileRenderer()
{
    if (!m_outer)
    {
        return;
    }

    m_memory->release(m_firstMark);
    if (m_errors.empty() && m_drawList.getClips().hasMissing())
    {
        m_errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("A clipping path of the page was not prepared, some objects can be missing.")));
    }
    if (m_outer->m_errors.empty())
    {
        m_outer->m_errors = std::move(m_errors);
    }
}

void PDFTileRenderer::takeCachedPlanes()
{
    m_clips.resize(size_t(m_drawList.getClipPlaneCount()));
    m_masks.resize(size_t(m_drawList.getMaskPlaneCount()));
    for (CachedPlanes* planes : { &m_clips, &m_masks })
    {
        for (CachedPlane& plane : *planes)
        {
            plane.data = takePlane();
        }
    }
    m_boxPlane = m_drawList.getClips().getBoxClip() != 0 ? takePlane() : nullptr;
}

void PDFTileRenderer::resetCachedPlanes()
{
    for (CachedPlanes* planes : { &m_clips, &m_masks })
    {
        for (CachedPlane& plane : *planes)
        {
            plane.index = -1;
        }
    }
}

bool PDFTileRenderer::isCanceled()
{
    if (m_outer)
    {
        return m_outer->isCanceled();
    }
    m_isCanceled = m_isCanceled || PDFOperationControl::isOperationCanceled(m_operationControl);
    return m_isCanceled;
}

QRect PDFTileRenderer::getMovedRect(const QRect& rect) const
{
    if ((m_offset.x() == 0.0 && m_offset.y() == 0.0) || rect.isEmpty())
    {
        return rect;
    }
    return QRect(QPoint(rect.left() + qFloor(m_offset.x()), rect.top() + qFloor(m_offset.y())), QPoint(rect.right() + qCeil(m_offset.x()), rect.bottom() + qCeil(m_offset.y())));
}

float* PDFTileRenderer::takePlane()
{
    float* plane = m_memory->takeFloats(PDFGraphicsKernelMemory::Mark(m_rowLength) * PDFGraphicsKernelMemory::Mark(m_rowLength));
    Q_ASSERT(plane);
    return plane;
}

PDFTileRenderer::Region PDFTileRenderer::getRegion(const QRect& rect, const QRect& area) const
{
    Region region;
    const QRect visibleRect = rect.intersected(area);
    if (visibleRect.isEmpty())
    {
        return region;
    }

    // The size of a tile is a multiple of 16, so the pixels can be aligned from the edge of the page. All pixels computed by the
    // kernels are in the area (a full coverage is that of all of them), except of those behind the right edge of the page.
    constexpr int ALIGNMENT = 16;
    region.area = visibleRect;
    region.area.setLeft(visibleRect.left() / ALIGNMENT * ALIGNMENT);
    region.count = (region.area.width() + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    region.area.setRight(std::min(region.area.left() + region.count - 1, area.right()));
    region.offset = qsizetype(region.area.top() - area.top()) * m_rowLength + region.area.left() - area.left();
    region.rows = region.area.height();
    return region;
}

void PDFTileRenderer::clearRegion(float* plane, const Region& region) const
{
    for (int row = 0; row < region.rows; ++row)
    {
        m_kernel.fill(plane + region.offset + qsizetype(row) * m_rowLength, 0.0f, region.count);
    }
}

bool PDFTileRenderer::draw(const QRect& part, const PDFOperationControl* operationControl)
{
    for (const int tile : m_drawList.getTiles(part))
    {
        if (PDFOperationControl::isOperationCanceled(operationControl))
        {
            return false;
        }
        if (!drawTile(tile, operationControl))
        {
            return false;
        }
    }
    return m_drawList.isValid();
}

bool PDFTileRenderer::drawTile(int tile, const PDFOperationControl* operationControl)
{
    if (!m_drawList.isValid() || tile < 0 || tile >= m_drawList.getTileCount())
    {
        return false;
    }

    m_tile = tile;
    m_operationControl = operationControl;
    m_tileRect = m_drawList.getTileRect(tile);
    m_drawnRect = m_tileRect;
    m_isCanceled = false;
    resetCachedPlanes();

    const PDFGraphicsKernelMemory::Mark mark = m_memory->getMark();

    // The planes of the page group are used by the sink too, so they are initialized as a whole
    Buffers page;
    page.group = &m_drawList.getGroup(0);
    page.region = getRegion(m_tileRect);
    page.region.count = m_rowLength;
    m_drawList.addTileElements(0, m_tile, m_elements);
    drawElements(page, 0);
    if (m_workspace->takeCanceled() || m_isCanceled)
    {
        // A clip or a cell is missing
        m_memory->release(mark);
        return false;
    }
    if (m_errors.empty() && m_drawList.getClips().hasMissing())
    {
        m_errors.push_back(PDFRenderError(RenderErrorType::Error, PDFTranslationContext::tr("A clipping path of the page was not prepared, some objects can be missing.")));
    }
    const bool isEmpty = page.isEmpty;
    initialize(page);

    // The rows of the elements begin and end at a multiple of 16, so they can reach over the sides of the visible box
    const QRect visibleArea = m_tileRect.intersected(page.group->bounds);
    if (!isEmpty && visibleArea.width() < m_tileRect.width())
    {
        const auto clearSides = [this, &visibleArea](float* plane)
        {
            const int left = visibleArea.left() - m_tileRect.left();
            for (int y = 0; y < m_tileRect.height(); ++y)
            {
                float* row = plane + qsizetype(y) * m_rowLength;
                std::fill(row, row + left, 0.0f);
                std::fill(row + left + visibleArea.width(), row + m_rowLength, 0.0f);
            }
        };
        clearSides(page.alpha);
        if (page.shape)
        {
            clearSides(page.shape);
        }
        for (Mask remaining = page.painted; remaining != 0; remaining &= remaining - 1)
        {
            clearSides(page.colors[size_t(std::countr_zero(remaining))]);
        }
    }

    PDFRasterTile result;
    result.rect = m_tileRect;
    result.rowLength = m_rowLength;
    result.componentCount = m_drawList.getSpaceComponentCount(page.group->space);
    result.inkCount = int(m_drawList.getInks().size());
    std::array<const float*, PDFRasterComponents::MAXIMUM> colors = { };
    for (size_t i = 0; i < colors.size(); ++i)
    {
        colors[i] = (page.painted & PDFRasterComponents::getMask(int(i))) ? page.colors[i] : nullptr;
    }
    result.colors = colors.data();
    result.alpha = page.alpha;
    result.shape = page.shape;
    result.isEmpty = isEmpty;
    result.memory = m_memory;
    m_sink.addTile(result);

    m_memory->release(mark);
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Nested lists
// ---------------------------------------------------------------------------------------------------------------------

PDFTileRenderer::GroupPlanes PDFTileRenderer::takePlanes(const QRect& area, Mask components, bool isShape)
{
    Q_ASSERT(area.left() % 16 == 0 && area.width() <= m_rowLength && area.height() <= m_rowLength);
    GroupPlanes planes;
    planes.area = area;
    for (Mask remaining = components; remaining != 0; remaining &= remaining - 1)
    {
        planes.colors[size_t(std::countr_zero(remaining))] = takePlane();
    }
    planes.alpha = takePlane();
    planes.shape = isShape ? takePlane() : nullptr;
    return planes;
}

bool PDFTileRenderer::isInside(const QRect& area, const QPointF& offset) const
{
    const QRect& bounds = m_drawList.getGroup(0).bounds;
    return QRect(QPoint(bounds.left() + qCeil(offset.x()), bounds.top() + qCeil(offset.y())), QPoint(bounds.right() + qFloor(offset.x()), bounds.bottom() + qFloor(offset.y()))).contains(area);
}

void PDFTileRenderer::clearPlanes(GroupPlanes& planes) const
{
    const size_t count = size_t(planes.area.height()) * size_t(m_rowLength);
    planes.isEmpty = false;
    planes.painted = 0;
    std::fill_n(planes.alpha, count, 0.0f);
    if (planes.shape)
    {
        std::fill_n(planes.shape, count, 0.0f);
    }
    for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
    {
        if (float* plane = planes.colors[size_t(i)])
        {
            std::fill_n(plane, count, 0.0f);
            planes.painted |= PDFRasterComponents::getMask(i);
        }
    }
}

void PDFTileRenderer::clearPixels(GroupPlanes& planes, const QRect& pixels) const
{
    const Region region = getRegion(pixels, planes.area);
    clearRegion(planes.alpha, region);
    if (planes.shape)
    {
        clearRegion(planes.shape, region);
    }
    for (Mask remaining = planes.painted; remaining != 0; remaining &= remaining - 1)
    {
        clearRegion(planes.colors[size_t(std::countr_zero(remaining))], region);
    }
}

QRect PDFTileRenderer::drawNested(GroupPlanes& planes, const QRect& part, const QPointF& offset)
{
    Q_ASSERT((offset.x() == 0.0 && offset.y() == 0.0) || m_drawList.isMovable());
    m_tileRect = planes.area;
    m_offset = offset;
    resetCachedPlanes();

    Buffers buffers;
    buffers.group = &m_drawList.getGroup(0);
    buffers.region = getRegion(part.intersected(getMovedRect(buffers.group->bounds)));
    const size_t first = m_elements.size();
    if (!buffers.region.isEmpty())
    {
        addElements(0, buffers.region.area);
    }
    if (m_elements.size() == first)
    {
        return QRect();
    }
    m_drawnRect = buffers.region.area;
    if (!prepareBox(buffers.region, first))
    {
        m_elements.resize(first);
        return QRect();
    }

    buffers.colors = planes.colors;
    buffers.painted = planes.painted;
    buffers.isEmpty = planes.isEmpty;
    buffers.alpha = planes.alpha;
    buffers.shape = planes.shape;
    if (buffers.group->isBackdropUsed)
    {
        buffers.backdropColors = planes.backdropColors;
        buffers.backdropAlpha = planes.backdropAlpha;
    }
    paintElements(buffers, first);
    planes.painted = buffers.painted;
    planes.isEmpty = buffers.isEmpty;

    if (m_isBoxPartial && m_drawList.isBoxApplied() && !buffers.isEmpty)
    {
        // The planes have only this cell
        const auto applyBox = [this, &buffers](float* plane)
        {
            for (int y = 0; y < buffers.region.rows; ++y)
            {
                const qsizetype rowOffset = buffers.region.offset + qsizetype(y) * m_rowLength;
                m_kernel.multiplyBy(plane + rowOffset, m_boxPlane + rowOffset, buffers.region.count);
            }
        };
        applyBox(buffers.alpha);
        if (buffers.shape)
        {
            applyBox(buffers.shape);
        }
        for (Mask remaining = buffers.painted; remaining != 0; remaining &= remaining - 1)
        {
            applyBox(buffers.colors[size_t(std::countr_zero(remaining))]);
        }
    }
    return buffers.region.area;
}

bool PDFTileRenderer::prepareBox(const Region& region, size_t first)
{
    m_isBoxPartial = false;
    if (!m_boxPlane)
    {
        return true;
    }

    const PDFRasterClips& clips = m_drawList.getClips();
    m_boxPixels = clips.getFullPixels(clips.getBoxClip(), m_offset);
    const auto isInside = [this, &region](int index)
    {
        // An area without a shape (the operator sh), also in a group, is painted in the whole aligned rows
        const PDFRasterDrawElement& element = m_drawList.getElement(index);
        const QRect bounds = getMovedRect(element.bounds).intersected(region.area);
        return m_boxPixels.contains(element.group < 0 && element.partCount > 0 ? bounds : getRegion(bounds).area);
    };
    if (m_boxPixels.contains(region.area) || std::all_of(m_elements.cbegin() + qsizetype(first), m_elements.cend(), isInside))
    {
        return true;
    }

    PDFRasterPlane plane;
    plane.data = m_boxPlane + region.offset;
    plane.rowLength = m_rowLength;
    plane.area = region.area;
    const PDFRasterFill fill = clips.getCoverage(clips.getBoxClip(), plane, m_offset, *m_workspace);
    m_isBoxPartial = fill == PDFRasterFill::Partial;
    for (int y = 0; y < region.rows && m_isBoxPartial; ++y)
    {
        // Behind the right edge of the picture
        float* row = plane.data + qsizetype(y) * m_rowLength;
        std::fill(row + region.area.width(), row + region.count, 0.0f);
    }
    return fill != PDFRasterFill::Empty;
}

void PDFTileRenderer::divideByBox(float* plane, const Region& region) const
{
    if (!m_isBoxPartial || m_boxPixels.contains(region.area))
    {
        return;
    }
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        m_kernel.unpremultiplyBy(plane + offset, m_boxPlane + offset, region.count);
    }
}

void PDFTileRenderer::addPlanes(GroupPlanes& target, const GroupPlanes& source, const QRect& pixels) const
{
    const Region region = getRegion(pixels, target.area);
    const auto addPlane = [this, &region](float* targetPlane, const float* sourcePlane)
    {
        for (int y = 0; y < region.rows; ++y)
        {
            const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
            m_kernel.addScaled(targetPlane + offset, sourcePlane + offset, 1.0f, region.count);
        }
    };
    addPlane(target.alpha, source.alpha);
    if (target.shape)
    {
        addPlane(target.shape, source.shape);
    }
    for (Mask remaining = source.painted; remaining != 0; remaining &= remaining - 1)
    {
        const size_t component = size_t(std::countr_zero(remaining));
        addPlane(target.colors[component], source.colors[component]);
    }
}

void PDFTileRenderer::limitPlanes(GroupPlanes& planes, const QRect& pixels) const
{
    const Region region = getRegion(pixels, planes.area);
    float* divisor = getRow(RowMix);
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        m_kernel.clamp(divisor, (planes.shape ? planes.shape : planes.alpha) + offset, 1.0f, std::numeric_limits<float>::max(), region.count);
        for (Mask remaining = planes.painted; remaining != 0; remaining &= remaining - 1)
        {
            m_kernel.unpremultiplyBy(planes.colors[size_t(std::countr_zero(remaining))] + offset, divisor, region.count);
        }
        m_kernel.unpremultiplyBy(planes.alpha + offset, divisor, region.count);
        if (planes.shape)
        {
            // A shape over 1 would take away more than there is under the group (paintPlanes)
            m_kernel.unpremultiplyBy(planes.shape + offset, divisor, region.count);
        }
    }
}

void PDFTileRenderer::paintPlanes(GroupPlanes& target, const GroupPlanes& source, const QRect& pixels) const
{
    const Region region = getRegion(pixels, target.area);
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        const float* alpha = source.alpha + offset;
        for (Mask remaining = target.painted; remaining != 0; remaining &= remaining - 1)
        {
            // Also a component that the source does not have is covered by it
            const size_t component = size_t(std::countr_zero(remaining));
            const bool isPainted = source.painted & PDFRasterComponents::getMask(int(component));
            m_kernel.accumulatePremultiplied(target.colors[component] + offset, alpha, isPainted ? source.colors[component] + offset : getRow(RowZero), region.count);
        }
        m_kernel.accumulatePremultiplied(target.alpha + offset, alpha, alpha, region.count);
        if (target.shape)
        {
            const float* shape = source.shape + offset;
            m_kernel.accumulatePremultiplied(target.shape + offset, shape, shape, region.count);
        }
    }
}

void PDFTileRenderer::setBackdrop(GroupPlanes& planes, const GroupPlanes& parent, const GroupPlanes& united, const QRect& pixels) const
{
    if (!parent.backdropAlpha)
    {
        std::copy(parent.colors.cbegin(), parent.colors.cend(), planes.backdropColors.begin());
        planes.backdropAlpha = parent.alpha;
        return;
    }

    const Region region = getRegion(pixels, planes.area);
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        m_kernel.unite(united.alpha + offset, parent.backdropAlpha + offset, parent.alpha + offset, region.count);
        for (Mask remaining = parent.painted; remaining != 0; remaining &= remaining - 1)
        {
            const size_t component = size_t(std::countr_zero(remaining));
            const float* initial = parent.backdropColors[component] ? parent.backdropColors[component] + offset : getRow(RowZero);
            m_kernel.over(united.colors[component] + offset, parent.colors[component] + offset, parent.alpha + offset, initial, region.count);
        }
    }
    std::copy(united.colors.cbegin(), united.colors.cend(), planes.backdropColors.begin());
    planes.backdropAlpha = united.alpha;
}

void PDFTileRenderer::addElements(int group, const QRect& area)
{
    if (m_outer)
    {
        m_drawList.addElements(group, area, m_offset, m_elements);
    }
    else
    {
        m_drawList.addTileElements(group, m_tile, m_elements);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Groups
// ---------------------------------------------------------------------------------------------------------------------

void PDFTileRenderer::initialize(Buffers& buffers) const
{
    if (!buffers.isEmpty)
    {
        return;
    }

    buffers.isEmpty = false;
    clearRegion(buffers.alpha, buffers.region);
    if (buffers.shape)
    {
        clearRegion(buffers.shape, buffers.region);
    }
}

void PDFTileRenderer::drawElements(Buffers& buffers, size_t first)
{
    // All planes are taken now, because the planes of the children lie behind them. They cost nothing until they are painted.
    const PDFRasterDrawGroup& group = *buffers.group;
    for (size_t i = 0; i < buffers.colors.size(); ++i)
    {
        buffers.colors[i] = (group.components & PDFRasterComponents::getMask(int(i))) ? takePlane() : nullptr;
    }
    buffers.alpha = takePlane();
    buffers.shape = group.isShapeUsed ? takePlane() : nullptr;
    paintElements(buffers, first);
}

void PDFTileRenderer::paintElements(Buffers& buffers, size_t first)
{
    const size_t last = m_elements.size();
    for (size_t i = getFirstVisible(buffers, first, last); i < last; ++i)
    {
        const PDFRasterDrawElement& element = m_drawList.getElement(m_elements[i]);
        if (element.group >= 0)
        {
            drawGroup(buffers, element);
        }
        else
        {
            drawObject(buffers, element);
        }
    }
    m_elements.resize(first);
}

size_t PDFTileRenderer::getFirstVisible(const Buffers& buffers, size_t first, size_t last)
{
    if (!m_drawList.getShortcuts().testFlag(PDFRasterDrawListSettings::SkipCovered))
    {
        return first;
    }

    // An opaque rectangle over the whole region gives G = Cs, a = 1, f = 1 whatever is under it
    for (size_t i = last; i > first; --i)
    {
        const PDFRasterDrawElement& element = m_drawList.getElement(m_elements[i - 1]);
        const QRect visibleArea = buffers.region.area.intersected(getMovedRect(buffers.group->bounds));
        if (!element.isCover || !getMovedRect(element.bounds).contains(visibleArea))
        {
            continue;
        }

        const PDFGraphicsKernelMemory::Mark mark = m_memory->getMark();
        const PDFRasterDrawPart& part = m_drawList.getPart(element.firstPart);
        float* coverage = takePlane();
        getCoverage(std::max(part.fill, part.stroke), buffers.region, coverage);
        m_memory->release(mark);
        if (!coverage)
        {
            return i - 1;
        }
    }
    return first;
}

void PDFTileRenderer::createBackdrop(Buffers& parent, Buffers& buffers)
{
    // Pb and ab of the element of the parent: P0, a0 in a knockout group, else G + (1 - a) * P0 and the union of a0 and a.
    // Without an own backdrop of the parent they are its planes, which do not change until the child is finished.
    if (parent.group->isKnockout)
    {
        buffers.backdropColors = parent.backdropColors;
        buffers.backdropAlpha = parent.backdropAlpha;
        return;
    }

    initialize(parent);
    if (!parent.backdropAlpha)
    {
        for (size_t i = 0; i < parent.colors.size(); ++i)
        {
            buffers.backdropColors[i] = (parent.painted & PDFRasterComponents::getMask(int(i))) ? parent.colors[i] : nullptr;
        }
        buffers.backdropAlpha = parent.alpha;
        return;
    }

    const Region& region = buffers.region;
    float* backdropAlpha = takePlane();
    for (int row = 0; row < region.rows; ++row)
    {
        const qsizetype offset = region.offset + qsizetype(row) * m_rowLength;
        m_kernel.unite(backdropAlpha + offset, parent.backdropAlpha + offset, parent.alpha + offset, region.count);
    }
    buffers.backdropAlpha = backdropAlpha;

    for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
    {
        const bool isPainted = parent.painted & PDFRasterComponents::getMask(i);
        if (!isPainted && !parent.backdropColors[size_t(i)])
        {
            continue;
        }

        float* backdropColor = takePlane();
        for (int row = 0; row < region.rows; ++row)
        {
            const qsizetype offset = region.offset + qsizetype(row) * m_rowLength;
            const float* color = getBackdropRow(parent, i, backdropColor + offset, offset, region.count);
            if (color != backdropColor + offset)
            {
                m_kernel.scale(backdropColor + offset, color, 1.0f, region.count);
            }
        }
        buffers.backdropColors[size_t(i)] = backdropColor;
    }
}

void PDFTileRenderer::drawGroup(Buffers& parent, const PDFRasterDrawElement& element)
{
    Buffers buffers;
    buffers.group = &m_drawList.getGroup(element.group);
    buffers.region = getRegion(getMovedRect(element.bounds).intersected(parent.region.area));
    if (buffers.region.isEmpty() || isMaskedOut(parent, buffers.region, element))
    {
        return;
    }

    // A group can be large and have nothing in most of the tiles. Its alpha and shape are zero there, so by the formulas nothing changes,
    // also in a knockout group.
    const size_t first = m_elements.size();
    addElements(element.group, buffers.region.area);
    if (m_elements.size() == first)
    {
        return;
    }

    const PDFGraphicsKernelMemory::Mark mark = m_memory->getMark();
    if (buffers.group->isBackdropUsed)
    {
        createBackdrop(parent, buffers);
    }
    drawElements(buffers, first);

    const Region& region = buffers.region;
    ObjectMasks masks;
    if (!buffers.isEmpty && getMasks(parent, element, masks))
    {
        // The color of the group times its alpha is painted by Normal as it is. Otherwise its color is needed.
        const bool isPremultiplied = buffers.group->conversion < 0 && element.blendMode == BlendMode::Normal;
        Layer layer;
        for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
        {
            layer.planes[size_t(i)] = (buffers.painted & PDFRasterComponents::getMask(i)) ? buffers.colors[size_t(i)] : nullptr;
        }

        if (buffers.group->conversion >= 0)
        {
            const PDFRasterColorConversion& conversion = m_drawList.getConversion(buffers.group->conversion);
            std::array<const float*, PDFRasterComponents::MAXIMUM_PROCESS> colors = { };
            std::array<float*, PDFRasterComponents::MAXIMUM_PROCESS> converted = { };
            for (int i = 0; i < conversion.getSourceCount(); ++i)
            {
                colors[size_t(i)] = layer.planes[size_t(i)] ? layer.planes[size_t(i)] + region.offset : nullptr;
            }
            std::fill_n(layer.planes.begin(), PDFRasterComponents::MAXIMUM_PROCESS, nullptr);
            for (int i = 0; i < conversion.getTargetCount(); ++i)
            {
                float* plane = takePlane();
                layer.planes[size_t(i)] = plane;
                converted[size_t(i)] = plane + region.offset;
            }
            conversion.convert(colors.data(), buffers.alpha + region.offset, converted.data(), m_rowLength, region.count, region.rows, *m_memory);
        }
        if (!isPremultiplied)
        {
            // The spot inks are the same in every space
            for (int i = buffers.group->conversion >= 0 ? PDFRasterComponents::MAXIMUM_PROCESS : 0; i < PDFRasterComponents::MAXIMUM; ++i)
            {
                // The color replaces the color times alpha, which is not needed any more
                if (const float* source = layer.planes[size_t(i)])
                {
                    float* row = getRow(RowMix);
                    for (int y = 0; y < region.rows; ++y)
                    {
                        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
                        m_kernel.unpremultiply(row, source + offset, buffers.alpha + offset, region.count);
                        m_kernel.scale(buffers.colors[size_t(i)] + offset, row, 1.0f, region.count);
                    }
                }
            }
        }

        // Shape and alpha of the group as an element: its own ones times the clip, the mask and the constant alpha
        float* weight = getRow(RowWeight);
        float* shape = getRow(RowShape);
        float* alpha = getRow(RowAlpha);
        const float groupAlpha = element.fill.alpha;
        for (int y = 0; y < region.rows; ++y)
        {
            const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
            const float* clip = applyClips(getRow(RowClip), getRow(RowOne), masks, offset, region.count);
            m_kernel.scale(weight, clip, groupAlpha, region.count);
            if (masks.mask)
            {
                m_kernel.multiplyBy(weight, masks.mask + offset, region.count);
            }

            m_kernel.multiply(alpha, buffers.alpha + offset, weight, region.count);
            const float* elementShape = nullptr;
            if (buffers.shape)
            {
                m_kernel.multiply(shape, buffers.shape + offset, element.isAlphaShape ? weight : clip, region.count);
                elementShape = shape;
            }
            layer.weight = isPremultiplied ? weight : alpha;
            compositeRow(parent, element.blendMode, elementShape, alpha, &layer, 1, offset, region.count);
        }
    }

    m_memory->release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  Clips, masks, coverage
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterFill PDFTileRenderer::getCachedPlane(CachedPlanes& planes, int index, bool isClip, const float*& data)
{
    auto it = std::find_if(planes.begin(), planes.end(), [index](const CachedPlane& plane) { return plane.index == index; });
    if (it == planes.end())
    {
        // An element needs at most two clips, so the oldest plane is not used by it
        it = std::min_element(planes.begin(), planes.end(), [](const CachedPlane& left, const CachedPlane& right) { return left.lastUse < right.lastUse; });
        const Region region = getRegion(isClip ? m_drawnRect.intersected(getMovedRect(m_drawList.getClips().getBounds(index))) : m_drawnRect);
        it->index = index;
        PDFRasterPlane plane;
        plane.data = it->data + region.offset;
        plane.rowLength = m_rowLength;
        plane.area = region.area;
        const bool isMoved = m_offset.x() != 0.0 || m_offset.y() != 0.0;
        it->fill = !isClip   ? m_drawList.getMask(index).getValues(plane, m_offset, *this)
                   : isMoved ? m_drawList.getClips().getCoverage(index, plane, m_offset, *m_workspace)
                             : m_drawList.getClips().getCoverage(index, plane, *m_workspace, m_operationControl);
        if (it->fill == PDFRasterFill::Partial)
        {
            // Behind the right edge of the picture
            for (int y = 0; y < region.rows; ++y)
            {
                float* row = plane.data + qsizetype(y) * m_rowLength;
                std::fill(row + region.area.width(), row + region.count, 0.0f);
            }
            if (isClip)
            {
                divideByBox(it->data, region);
            }
        }
        else if (it->fill == PDFRasterFill::Empty && !isClip)
        {
            // Zeros of a mask do not mean that nothing is changed: in a knockout group the shape still erases
            clearRegion(it->data, region);
        }
    }

    it->lastUse = ++m_useCounter;
    data = it->fill == PDFRasterFill::Full ? nullptr : it->data;
    return it->fill;
}

bool PDFTileRenderer::isMaskedOut(const Buffers& buffers, const Region& region, const PDFRasterDrawElement& element) const
{
    if (element.mask < 0 || !isMaskSkipped(buffers, element))
    {
        return false;
    }
    const std::optional<float> value = m_drawList.getMask(element.mask).getConstant(region.area, m_offset);
    return value && *value == 0.0f;
}

bool PDFTileRenderer::isMaskSkipped(const Buffers& buffers, const PDFRasterDrawElement& element) const
{
    // Without AIS, the shape stays under the mask 0
    const bool isShapeUsed = buffers.group->isKnockout || buffers.shape;
    return m_drawList.getShortcuts().testFlag(PDFRasterDrawListSettings::SkipMasked) && (element.isAlphaShape || !isShapeUsed);
}

bool PDFTileRenderer::getMasks(const Buffers& buffers, const PDFRasterDrawElement& element, ObjectMasks& masks)
{
    for (size_t i = 0; i < element.clips.size(); ++i)
    {
        if (element.clips[i] != 0 && getCachedPlane(m_clips, element.clips[i], true, masks.clips[i]) == PDFRasterFill::Empty)
        {
            return false;
        }
    }

    if (element.mask >= 0 && getCachedPlane(m_masks, element.mask, false, masks.mask) == PDFRasterFill::Empty)
    {
        return !isMaskSkipped(buffers, element);
    }
    return true;
}

bool PDFTileRenderer::getCoverage(int shape, const Region& region, float*& data)
{
    PDFRasterPlane plane;
    plane.data = data + region.offset;
    plane.rowLength = m_rowLength;
    plane.area = region.area;
    const PDFRasterImageArea* imageArea = m_drawList.getImageArea(shape);
    const PDFRasterFill fill = imageArea ? PDFRasterShape::createRectangle(PDFRasterImageFactory::getPaintedArea(*imageArea, m_offset), region.area).getCoverage(plane, *m_workspace)
                                         : m_drawList.getShape(shape).getCoverage(plane, m_offset, *m_workspace);
    if (fill == PDFRasterFill::Empty)
    {
        return false;
    }
    if (fill == PDFRasterFill::Full)
    {
        data = nullptr;
    }
    else if (!imageArea || imageArea->cell)
    {
        // An image in a turned box is not cut by it. It has whole pixels, so it has all of their parts inside of the box.
        divideByBox(data, region);
    }
    return true;
}

PDFTileRenderer::SourcePlanes PDFTileRenderer::getSourcePlanes(Buffers& buffers, const PDFRasterDrawPaint& paint, const Region& region)
{
    SourcePlanes result;
    result.paint = &paint;
    if (paint.source < 0)
    {
        return result;
    }

    const PDFRasterSource& source = m_drawList.getSource(paint.source);
    std::array<float*, PDFRasterComponents::MAXIMUM> targets = { };
    for (size_t i = 0; i < targets.size(); ++i)
    {
        if (paint.color < 0 && (source.getComponents() & buffers.group->components & PDFRasterComponents::getMask(int(i))))
        {
            result.colors[i] = takePlane();
            targets[i] = result.colors[i] + region.offset;
        }
    }
    result.shape = source.hasShape() ? takePlane() : nullptr;
    result.opacity = source.hasOpacity() ? takePlane() : nullptr;
    result.alpha = source.hasAlpha() ? takePlane() : nullptr;

    PDFRasterSource::Rows rows;
    rows.area = region.area;
    rows.rowLength = m_rowLength;
    rows.colors = targets.data();
    rows.shape = result.shape ? result.shape + region.offset : nullptr;
    rows.opacity = result.opacity ? result.opacity + region.offset : nullptr;
    rows.alpha = result.alpha ? result.alpha + region.offset : nullptr;
    rows.offset = m_offset;

    std::array<const float*, PDFRasterComponents::MAXIMUM> backdropColors = { };
    if (source.isBackdropUsed())
    {
        // The same backdrop as a group in the place of the object has
        Buffers child;
        child.region = region;
        createBackdrop(buffers, child);
        for (size_t i = 0; i < backdropColors.size(); ++i)
        {
            backdropColors[i] = child.backdropColors[i] ? child.backdropColors[i] + region.offset : nullptr;
        }
        rows.backdropColors = backdropColors.data();
        rows.backdropAlpha = child.backdropAlpha ? child.backdropAlpha + region.offset : nullptr;
    }
    source.getRows(rows, *this);
    return result;
}

PDFTileRenderer::Layer PDFTileRenderer::getLayer(const SourcePlanes& source) const
{
    Layer layer;
    layer.kept = source.paint->kept;
    if (source.paint->color >= 0)
    {
        layer.constants = m_drawList.getColor(source.paint->color);
    }
    std::copy(source.colors.cbegin(), source.colors.cend(), layer.planes.begin());
    return layer;
}

// ---------------------------------------------------------------------------------------------------------------------
//  Objects
// ---------------------------------------------------------------------------------------------------------------------

void PDFTileRenderer::drawObject(Buffers& buffers, const PDFRasterDrawElement& element)
{
    const Region region = getRegion(getMovedRect(element.bounds).intersected(buffers.region.area));
    ObjectMasks masks;
    if (region.isEmpty() || !getMasks(buffers, element, masks))
    {
        return;
    }

    const PDFGraphicsKernelMemory::Mark mark = m_memory->getMark();
    if (element.fill.isPainted && element.stroke.isPainted)
    {
        drawFillStroke(buffers, element, region, masks);
    }
    else
    {
        drawSingle(buffers, element, region, masks);
    }
    m_memory->release(mark);
}

const float* PDFTileRenderer::applyOpacity(float* target, const float* coverage, const float* factors, const SourcePlanes& source, const ObjectMasks& masks, qsizetype offset, int count) const
{
    if (source.paint->alpha == 1.0f && !factors && !masks.mask && !source.opacity)
    {
        return coverage;
    }

    m_kernel.scale(target, coverage, source.paint->alpha, count);
    for (const float* plane : { factors, masks.mask, static_cast<const float*>(source.opacity) })
    {
        if (plane)
        {
            m_kernel.multiplyBy(target, plane + offset, count);
        }
    }
    return target;
}

PDFTileRenderer::ShapeAlpha PDFTileRenderer::getShapeAlpha(float* shapeTarget, float* alphaTarget, const float* coverage, const PDFRasterDrawElement& element, const SourcePlanes& source, const ObjectMasks& masks, qsizetype offset, int count) const
{
    ShapeAlpha result;
    result.shape = coverage;
    if (element.isAlphaShape)
    {
        // The constant alpha and the mask are a part of the shape
        result.shape = applyOpacity(shapeTarget, coverage, source.shape, source, masks, offset, count);
    }
    else if (source.shape)
    {
        m_kernel.multiply(shapeTarget, coverage, source.shape + offset, count);
        result.shape = shapeTarget;
    }

    if (source.alpha)
    {
        // The object alpha of a pattern is not a part of the shape, whatever AIS is
        result.alpha = applyOpacity(alphaTarget, coverage, source.alpha, source, masks, offset, count);
    }
    else
    {
        result.alpha = element.isAlphaShape ? result.shape : applyOpacity(alphaTarget, result.shape, nullptr, source, masks, offset, count);
    }
    return result;
}

const float* PDFTileRenderer::applyClips(float* target, const float* source, const ObjectMasks& masks, qsizetype offset, int count) const
{
    const float* result = source;
    for (const float* clip : masks.clips)
    {
        if (!clip)
        {
            continue;
        }
        if (result == target)
        {
            m_kernel.multiplyBy(target, clip + offset, count);
        }
        else
        {
            m_kernel.multiply(target, source, clip + offset, count);
            result = target;
        }
    }
    return result;
}

void PDFTileRenderer::drawSingle(Buffers& buffers, const PDFRasterDrawElement& element, const Region& region, const ObjectMasks& masks)
{
    const PDFRasterDrawPaint& paint = element.fill.isPainted ? element.fill : element.stroke;
    const auto getShape = [&element](const PDFRasterDrawPart& part) { return element.fill.isPainted ? part.fill : part.stroke; };

    // One shape has its coverage, a run of glyphs their union. An object without a shape is painted in the whole region, it has
    // the shape of its source.
    float* coverage = nullptr;
    float* unitedAlpha = nullptr;
    SourcePlanes source;
    if (element.partCount <= 1)
    {
        if (element.partCount == 1)
        {
            coverage = takePlane();
            if (!getCoverage(getShape(m_drawList.getPart(element.firstPart)), region, coverage))
            {
                return;
            }
        }
        source = getSourcePlanes(buffers, paint, region);
    }
    else
    {
        source = getSourcePlanes(buffers, paint, region);

        // Each glyph knocks out the previous ones: f = f + fs - f * fs, a = (1 - fs) * a + as
        float* unitedShape = takePlane();
        unitedAlpha = takePlane();
        float* glyphPlane = takePlane();
        clearRegion(unitedShape, region);
        clearRegion(unitedAlpha, region);
        bool isVisible = false;
        for (int i = element.firstPart; i < element.firstPart + element.partCount; ++i)
        {
            const PDFRasterDrawPart& part = m_drawList.getPart(i);
            const int shape = getShape(part);
            const Region glyphRegion = getRegion(getMovedRect(part.bounds).intersected(region.area));
            float* glyphCoverage = glyphPlane;
            if (glyphRegion.isEmpty() || !getCoverage(shape, glyphRegion, glyphCoverage))
            {
                continue;
            }

            for (int y = 0; y < glyphRegion.rows; ++y)
            {
                const qsizetype offset = glyphRegion.offset + qsizetype(y) * m_rowLength;
                const ShapeAlpha glyph = getShapeAlpha(getRow(RowShape), getRow(RowAlpha), glyphCoverage ? glyphCoverage + offset : getRow(RowOne), element, source, masks, offset, glyphRegion.count);
                m_kernel.uniteWith(unitedShape + offset, glyph.shape, glyphRegion.count);
                m_kernel.accumulatePremultiplied(unitedAlpha + offset, glyph.shape, glyph.alpha, glyphRegion.count);
            }
            isVisible = true;
        }
        if (!isVisible)
        {
            return;
        }
        coverage = unitedShape;
    }

    Layer layer = getLayer(source);
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        ShapeAlpha row;
        if (unitedAlpha)
        {
            row.shape = applyClips(getRow(RowShape), coverage + offset, masks, offset, region.count);
            row.alpha = applyClips(getRow(RowAlpha), unitedAlpha + offset, masks, offset, region.count);
        }
        else
        {
            const float* clipped = applyClips(getRow(RowClip), coverage ? coverage + offset : getRow(RowOne), masks, offset, region.count);
            row = getShapeAlpha(getRow(RowShape), getRow(RowAlpha), clipped, element, source, masks, offset, region.count);
        }
        layer.weight = row.alpha;
        compositeRow(buffers, element.blendMode, row.shape, row.alpha, &layer, 1, offset, region.count);
    }
}

void PDFTileRenderer::drawFillStroke(Buffers& buffers, const PDFRasterDrawElement& element, const Region& region, const ObjectMasks& masks)
{
    const SourcePlanes fillSource = getSourcePlanes(buffers, element.fill, region);
    const SourcePlanes strokeSource = getSourcePlanes(buffers, element.stroke, region);

    // The knockout group of the fill and of the stroke: the color is fillWeight * S1 + strokeWeight * S2 and the alpha is the
    // sum of the weights. Each glyph of a run knocks out both parts of the previous ones.
    float* fillWeights = takePlane();
    float* strokeWeights = takePlane();
    float* shapes = takePlane();
    float* fillPlane = takePlane();
    float* strokePlane = takePlane();
    clearRegion(fillWeights, region);
    clearRegion(strokeWeights, region);
    clearRegion(shapes, region);
    bool isVisible = false;
    for (int i = element.firstPart; i < element.firstPart + element.partCount; ++i)
    {
        const PDFRasterDrawPart& part = m_drawList.getPart(i);
        const Region partRegion = getRegion(getMovedRect(part.bounds).intersected(region.area));
        if (partRegion.isEmpty())
        {
            continue;
        }

        float* fillCoverage = fillPlane;
        float* strokeCoverage = strokePlane;
        const bool isFilled = part.fill >= 0 && getCoverage(part.fill, partRegion, fillCoverage);
        const bool isStroked = part.stroke >= 0 && getCoverage(part.stroke, partRegion, strokeCoverage);
        if (!isFilled && !isStroked)
        {
            continue;
        }

        for (int y = 0; y < partRegion.rows; ++y)
        {
            const qsizetype offset = partRegion.offset + qsizetype(y) * m_rowLength;
            const auto getCoverageRow = [this, offset](bool isPainted, const float* plane) { return !isPainted ? getRow(RowZero) : plane ? plane + offset : getRow(RowOne); };
            float* unitedShape = getRow(RowMix);
            float* fillWeight = getRow(RowWeight);
            float* alpha = getRow(RowWeight2);
            const ShapeAlpha fill = getShapeAlpha(getRow(RowShape), getRow(RowAlpha), getCoverageRow(isFilled, fillCoverage), element, fillSource, masks, offset, partRegion.count);
            const ShapeAlpha stroke = getShapeAlpha(getRow(RowShape2), getRow(RowAlpha2), getCoverageRow(isStroked, strokeCoverage), element, strokeSource, masks, offset, partRegion.count);

            m_kernel.fillStrokeAlpha(fillWeight, alpha, fill.alpha, stroke.shape, stroke.alpha, partRegion.count);
            m_kernel.unite(unitedShape, fill.shape, stroke.shape, partRegion.count);
            m_kernel.accumulatePremultiplied(fillWeights + offset, unitedShape, fillWeight, partRegion.count);
            m_kernel.accumulatePremultiplied(strokeWeights + offset, unitedShape, stroke.alpha, partRegion.count);
            m_kernel.uniteWith(shapes + offset, unitedShape, partRegion.count);
        }
        isVisible = true;
    }
    if (!isVisible)
    {
        return;
    }

    std::array<Layer, 2> layers = { getLayer(fillSource), getLayer(strokeSource) };
    for (int y = 0; y < region.rows; ++y)
    {
        const qsizetype offset = region.offset + qsizetype(y) * m_rowLength;
        layers[0].weight = applyClips(getRow(RowWeight), fillWeights + offset, masks, offset, region.count);
        layers[1].weight = applyClips(getRow(RowWeight2), strokeWeights + offset, masks, offset, region.count);
        const float* shape = applyClips(getRow(RowShape), shapes + offset, masks, offset, region.count);
        m_kernel.mixConstant(getRow(RowAlpha), layers[0].weight, 1.0f, layers[1].weight, 1.0f, region.count);
        compositeRow(buffers, element.blendMode, shape, getRow(RowAlpha), layers.data(), int(layers.size()), offset, region.count);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  Compositing
// ---------------------------------------------------------------------------------------------------------------------

float* PDFTileRenderer::getPaintedPlane(Buffers& buffers, int component)
{
    float* plane = buffers.colors[size_t(component)];
    const Mask mask = PDFRasterComponents::getMask(component);
    if (!(buffers.painted & mask))
    {
        clearRegion(plane, buffers.region);
        buffers.painted |= mask;
    }
    return plane;
}

const float* PDFTileRenderer::getBackdropRow(const Buffers& buffers, int component, float* target, qsizetype offset, int count) const
{
    const float* initial = buffers.backdropColors[size_t(component)];
    if (buffers.group->isKnockout)
    {
        return initial ? initial + offset : getRow(RowZero);
    }

    const bool isPainted = buffers.painted & PDFRasterComponents::getMask(component);
    const float* color = isPainted ? buffers.colors[size_t(component)] + offset : getRow(RowZero);
    if (!initial)
    {
        return color;
    }
    m_kernel.over(target, color, buffers.alpha + offset, initial + offset, count);
    return target;
}

const float* PDFTileRenderer::getLayerRow(const Layer& layer, int component, const float* backdrop, float* target, qsizetype offset, int count) const
{
    if (layer.isKept(component))
    {
        return backdrop;
    }
    if (layer.constants)
    {
        m_kernel.fill(target, layer.constants[component], count);
        return target;
    }
    const float* plane = layer.planes[size_t(component)];
    return plane ? plane + offset : getRow(RowZero);
}

void PDFTileRenderer::accumulateRow(Buffers& buffers, int component, const float* keep, const Layer* layers, int layerCount, const float* const* rows, qsizetype offset, int count)
{
    float* group = getPaintedPlane(buffers, component) + offset;
    float* color = getRow(RowMix);
    if (layerCount == 1)
    {
        const float* source = rows[0];
        if (source == group)
        {
            // The source of a kept component is the backdrop, which is the plane of the group itself, when the group has no initial backdrop
            m_kernel.scale(color, group, 1.0f, count);
            source = color;
        }
        m_kernel.accumulate(group, keep, layers[0].weight, source, count);
        return;
    }
    m_kernel.mix(color, layers[0].weight, rows[0], layers[1].weight, rows[1], count);
    m_kernel.accumulatePremultiplied(group, keep, color, count);
}

void PDFTileRenderer::keepRow(Buffers& buffers, int component, const float* keep, const Layer& layer, qsizetype offset, int count)
{
    // The color of the source is Pb, the color of the backdrop times its alpha
    const float* initial = buffers.backdropColors[size_t(component)];
    if (buffers.group->isKnockout)
    {
        // G = (1 - fs) * G + as * P0
        if (initial)
        {
            m_kernel.accumulate(getPaintedPlane(buffers, component) + offset, keep, layer.weight, initial + offset, count);
        }
        else if (buffers.painted & PDFRasterComponents::getMask(component))
        {
            m_kernel.accumulateConstant(getPaintedPlane(buffers, component) + offset, keep, layer.weight, 0.0f, count);
        }
        return;
    }

    // G = (1 - as) * G + as * (G + (1 - a) * P0) = G + as * (1 - a) * P0. Nothing changes without a backdrop, and a backdrop that is
    // zero gives the same bits.
    if (initial)
    {
        float* row = getRow(RowSource);
        float* rest = getRow(RowMix);
        m_kernel.complement(rest, buffers.alpha + offset, count);
        m_kernel.multiply(row, layer.weight, initial + offset, count);
        m_kernel.multiplyBy(row, rest, count);
        m_kernel.addScaled(getPaintedPlane(buffers, component) + offset, row, 1.0f, count);
    }
}

void PDFTileRenderer::compositeRow(Buffers& buffers, BlendMode blendMode, const float* shape, const float* alpha, const Layer* layers, int layerCount, qsizetype offset, int count)
{
    initialize(buffers);
    const float* keep = buffers.group->isKnockout ? shape : alpha;
    if (blendMode != BlendMode::Normal)
    {
        blendRow(buffers, blendMode, keep, layers, layerCount, offset, count);
    }
    else
    {
        for (Mask remaining = buffers.group->components; remaining != 0; remaining &= remaining - 1)
        {
            const int i = std::countr_zero(remaining);
            if (layerCount == 1 && layers[0].isKept(i))
            {
                keepRow(buffers, i, keep, layers[0], offset, count);
                continue;
            }

            const bool isZero = std::all_of(layers, layers + layerCount, [i](const Layer& layer) { return layer.isZero(i); });
            if (isZero && !(buffers.painted & PDFRasterComponents::getMask(i)))
            {
                // Zero painted over zero is zero
                continue;
            }

            if (layerCount == 1 && (isZero || layers[0].constants))
            {
                m_kernel.accumulateConstant(getPaintedPlane(buffers, i) + offset, keep, layers[0].weight, isZero ? 0.0f : layers[0].constants[i], count);
                continue;
            }

            const bool isKept = std::any_of(layers, layers + layerCount, [i](const Layer& layer) { return layer.isKept(i); });
            const float* backdrop = isKept ? getBackdropRow(buffers, i, getRow(RowBackdrop), offset, count) : nullptr;
            std::array<const float*, 2> rows = { };
            for (int layer = 0; layer < layerCount; ++layer)
            {
                rows[size_t(layer)] = getLayerRow(layers[layer], i, backdrop, getRow(RowSource + layer), offset, count);
            }
            accumulateRow(buffers, i, keep, layers, layerCount, rows.data(), offset, count);
        }
    }

    m_kernel.accumulatePremultiplied(buffers.alpha + offset, keep, alpha, count);
    if (buffers.shape)
    {
        m_kernel.uniteWith(buffers.shape + offset, shape, count);
    }
}

void PDFTileRenderer::blendRow(Buffers& buffers, BlendMode blendMode, const float* keep, const Layer* layers, int layerCount, qsizetype offset, int count)
{
    // The alpha of the backdrop: a0 in a knockout group, else the union of a0 and a
    const float* backdropAlpha = buffers.alpha + offset;
    if (buffers.group->isKnockout)
    {
        backdropAlpha = buffers.backdropAlpha ? buffers.backdropAlpha + offset : getRow(RowZero);
    }
    else if (buffers.backdropAlpha)
    {
        m_kernel.unite(getRow(RowBackdropAlpha), buffers.backdropAlpha + offset, buffers.alpha + offset, count);
        backdropAlpha = getRow(RowBackdropAlpha);
    }

    const int mode = PDFTileRendererHelper::getKernelMode(blendMode);
    const bool isNonseparable = PDFTileRendererHelper::isNonseparable(blendMode);
    const int processCount = m_drawList.getSpaceComponentCount(buffers.group->space);
    Mask remaining = buffers.group->components;
    if (isNonseparable && processCount >= 3)
    {
        // Red, green and blue, or cyan, magenta and yellow
        std::array<const float*, 3> backdrop = { };
        for (int i = 0; i < 3; ++i)
        {
            backdrop[size_t(i)] = getBackdropRow(buffers, i, getRow(RowBackdrop + i), offset, count);
        }
        for (int layer = 0; layer < layerCount; ++layer)
        {
            float* red = getRow(RowBlended + 3 * layer);
            float* green = getRow(RowBlended + 3 * layer + 1);
            float* blue = getRow(RowBlended + 3 * layer + 2);
            const float* constants = layers[layer].constants;
            if (constants && (layers[layer].kept & Mask(7)) == 0)
            {
                m_kernel.blendNonseparableConstant[mode](red, green, blue, backdrop[0], backdrop[1], backdrop[2], backdropAlpha, constants[0], constants[1], constants[2], count);
            }
            else
            {
                const float* sourceRed = getLayerRow(layers[layer], 0, backdrop[0], getRow(RowSource), offset, count);
                const float* sourceGreen = getLayerRow(layers[layer], 1, backdrop[1], getRow(RowSource + 1), offset, count);
                const float* sourceBlue = getLayerRow(layers[layer], 2, backdrop[2], getRow(RowSource + 2), offset, count);
                m_kernel.blendNonseparable[mode](red, green, blue, backdrop[0], backdrop[1], backdrop[2], backdropAlpha, sourceRed, sourceGreen, sourceBlue, count);
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            const std::array<const float*, 2> rows = { getRow(RowBlended + i), getRow(RowBlended + 3 + i) };
            accumulateRow(buffers, i, keep, layers, layerCount, rows.data(), offset, count);
        }
        remaining &= ~Mask(7);
    }

    for (; remaining != 0; remaining &= remaining - 1)
    {
        const int component = std::countr_zero(remaining);
        const float* backdrop = getBackdropRow(buffers, component, getRow(RowBackdrop), offset, count);
        if (component >= PDFRasterComponents::MAXIMUM_PROCESS && !PDFTileRendererHelper::isInkMode(blendMode))
        {
            // Normal is used for the spot inks (11.7.4.2)
            std::array<const float*, 2> sources = { };
            for (int layer = 0; layer < layerCount; ++layer)
            {
                sources[size_t(layer)] = getLayerRow(layers[layer], component, backdrop, getRow(RowSource + layer), offset, count);
            }
            accumulateRow(buffers, component, keep, layers, layerCount, sources.data(), offset, count);
            continue;
        }

        std::array<const float*, 2> rows = { };
        for (int layer = 0; layer < layerCount; ++layer)
        {
            float* result = getRow(RowBlended + layer);
            rows[size_t(layer)] = result;
            if (isNonseparable)
            {
                // The gray and the black ink: the color of the source for Luminosity, else that of the backdrop (11.3.5.3)
                const float* source = getLayerRow(layers[layer], component, backdrop, getRow(RowSource), offset, count);
                if (blendMode == BlendMode::Luminosity)
                {
                    m_kernel.scale(result, source, 1.0f, count);
                }
                else
                {
                    m_kernel.over(result, backdrop, backdropAlpha, source, count);
                }
            }
            else if (layers[layer].constants && !layers[layer].isKept(component))
            {
                m_kernel.blendConstant[int(PDFGraphicsKernelPlane::Tint)][mode](result, backdrop, backdropAlpha, layers[layer].constants[component], count);
            }
            else
            {
                const float* source = getLayerRow(layers[layer], component, backdrop, getRow(RowSource), offset, count);
                m_kernel.blend[int(PDFGraphicsKernelPlane::Tint)][mode](result, backdrop, backdropAlpha, source, count);
            }
        }
        accumulateRow(buffers, component, keep, layers, layerCount, rows.data(), offset, count);
    }
}

}   // namespace pdf
