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

#include "pdfrasterimage.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdftilerenderer.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace pdf
{

/// Help for the images
class PDFRasterImageHelper
{
public:
    PDFRasterImageHelper() = delete;

    /// The kernels work with whole 16 pixels
    static constexpr int KERNEL_COUNT = 16;

    static int getPaddedCount(int count) { return (count + KERNEL_COUNT - 1) / KERNEL_COUNT * KERNEL_COUNT; }
    static qint64 getRowSize(qint64 count) { return (count * qint64(sizeof(float)) + 63) / 64 * 64; }

    /// Sides of an interval on one axis, also those of a picture or of the bounding box of a cell
    using Sides = std::pair<double, double>;

    /// A small error of the matrix or of the place of a cell (PDFRasterLattice) must not divide two strips
    static constexpr double SIDE_TOLERANCE = 2e-6;

    /// The sides of the box of a cell, without a cell the infinity
    static Sides getCellColumns(const std::optional<QRectF>& cellBox) { return cellBox ? Sides(cellBox->left(), cellBox->right()) : EVERYWHERE; }
    static Sides getCellRows(const std::optional<QRectF>& cellBox) { return cellBox ? Sides(cellBox->top(), cellBox->bottom()) : EVERYWHERE; }

    /// The nearest side of a pixel, a middle of a pixel to the right. Of a pixel at the side of a cell only the part inside of the cell counts: the image
    /// has all of it, or nothing, so a side of the image at the side of the cell or behind it is that of the whole pixel. The cell cuts it exactly then.
    static double getRoundedSide(double originalSide, const Sides& cell)
    {
        const double side = std::clamp(originalSide, cell.first, cell.second);
        const double pixel = std::floor(side + SIDE_TOLERANCE);
        const double middle = 0.5 * (std::max(pixel, cell.first) + std::min(pixel + 1.0, cell.second));
        return side >= middle - SIDE_TOLERANCE ? pixel + 1.0 : pixel;
    }

    /// Rounds the sides, unless nothing would be left
    static Sides getRoundedSides(const Sides& sides, const Sides& cell)
    {
        return isMiddleInside(sides, cell) ? Sides(getRoundedSide(sides.first, cell), getRoundedSide(sides.second, cell)) : sides;
    }

    /// The box of all the areas that are not empty
    static QRectF getBox(const std::vector<PDFRasterSourceFactory::Strip>& strips)
    {
        QRectF box;
        for (const PDFRasterSourceFactory::Strip& strip : strips)
        {
            box = strip.area.isEmpty() ? box : box.united(strip.area);
        }
        return box;
    }

    /// Contains the interval the middle of a pixel, or of its part inside of the cell? One of at least the length 1 does at any place.
    static bool isMiddleInside(const Sides& sides, const Sides& cell) { return getRoundedSide(sides.first, cell) < getRoundedSide(sides.second, cell); }

    /// Paints by the source of a pattern: its shape and its alpha times the stencil
    static void paintByStencil(const PDFRasterSource& paintSource, const PDFRasterSource::Rows& rows, const float* stencil, int stencilRowLength, PDFTileRenderer& renderer)
    {
        const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
        const int count = getPaddedCount(rows.area.width());
        const bool hasPaintShape = paintSource.hasShape();
        PDFRasterSource::Rows paintRows = rows;
        paintRows.shape = hasPaintShape ? rows.shape : nullptr;
        paintSource.getRows(paintRows, renderer);
        for (int y = 0; y < rows.area.height(); ++y)
        {
            const float* stencilRow = stencil + qsizetype(y) * stencilRowLength;
            float* shapeRow = rows.shape + qsizetype(y) * rows.rowLength;
            if (hasPaintShape)
            {
                kernel.multiplyBy(shapeRow, stencilRow, count);
            }
            else
            {
                std::copy_n(stencilRow, count, shapeRow);
            }
            if (rows.alpha)
            {
                kernel.multiplyBy(rows.alpha + qsizetype(y) * rows.rowLength, stencilRow, count);
            }
        }
    }

    static PDFRasterShape createRectangle(const QRectF& box, const QTransform& matrix, const QRect& page)
    {
        using Element = PDFRasterGeometry::Element;
        PDFRasterGeometry geometry;
        geometry.bounds = box;
        geometry.elements = { Element::Move, Element::Line, Element::Line, Element::Line, Element::Close };
        geometry.points = { box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft() };
        return PDFRasterShape::createFill(geometry, matrix, page, false);
    }

private:
    static constexpr Sides EVERYWHERE = Sides(-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity());
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageSampler
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterImageSampler::Direction PDFRasterImageSampler::getDirection(const QTransform& toDevice)
{
    // An image smaller than the tolerance has both under it
    const double rowSize = std::max(std::abs(toDevice.m11()), std::abs(toDevice.m22()));
    const double columnSize = std::max(std::abs(toDevice.m12()), std::abs(toDevice.m21()));
    if (columnSize < PARALLEL_TOLERANCE && columnSize <= rowSize)
    {
        return Direction::Rows;
    }
    return rowSize < PARALLEL_TOLERANCE ? Direction::Columns : Direction::Other;
}

bool PDFRasterImageSampler::isInvertible(const QTransform& toDevice)
{
    // A smaller image is not visible and its positions would overflow. Not a number is refused too.
    constexpr double MINIMUM_SIZE = 1e-6;
    constexpr double MAXIMUM_AREA = 1e200;
    const bool isFinite = toDevice.isAffine() && std::isfinite(toDevice.m11()) && std::isfinite(toDevice.m12()) && std::isfinite(toDevice.m21()) && std::isfinite(toDevice.m22()) && std::isfinite(toDevice.dx()) && std::isfinite(toDevice.dy());
    if (!isFinite)
    {
        return false;
    }
    switch (getDirection(toDevice))
    {
        case Direction::Rows:
            return std::min(std::abs(toDevice.m11()), std::abs(toDevice.m22())) > MINIMUM_SIZE;
        case Direction::Columns:
            return std::min(std::abs(toDevice.m12()), std::abs(toDevice.m21())) > MINIMUM_SIZE;
        default:
        {
            const double area = std::abs(toDevice.determinant());
            return area > MINIMUM_SIZE * MINIMUM_SIZE && area < MAXIMUM_AREA;
        }
    }
}

PDFRasterImageSampler::PDFRasterImageSampler(const QTransform& toDevice, QSize size, bool isSmooth) :
    m_direction(getDirection(toDevice))
{
    // The first row of the image is at the top of the unit square (8.9.5.1)
    const double width = size.width();
    const double height = size.height();
    switch (m_direction)
    {
        case Direction::Rows:
            m_x.origin = -width * toDevice.dx() / toDevice.m11();
            m_x.stepX = width / toDevice.m11();
            m_y.origin = height * (1.0 + toDevice.dy() / toDevice.m22());
            m_y.stepY = -height / toDevice.m22();
            break;

        case Direction::Columns:
            m_x.origin = -width * toDevice.dy() / toDevice.m12();
            m_x.stepY = width / toDevice.m12();
            m_y.origin = height * (1.0 + toDevice.dx() / toDevice.m21());
            m_y.stepX = -height / toDevice.m21();
            break;

        case Direction::Other:
        {
            const QTransform inverted = toDevice.inverted();
            m_x.origin = width * inverted.dx();
            m_x.stepX = width * inverted.m11();
            m_x.stepY = width * inverted.m21();
            m_y.origin = height * (1.0 - inverted.dy());
            m_y.stepX = -height * inverted.m12();
            m_y.stepY = -height * inverted.m22();
            break;
        }
    }
    for (Axis* axis : { &m_x, &m_y })
    {
        axis->reduction = std::hypot(axis->stepX, axis->stepY);
        axis->mode = PDFImageAxis::getMode(axis->reduction, isSmooth);
    }
}

void PDFRasterImageSampler::setPlane(PDFDecodedImagePlanePointer plane)
{
    m_plane = std::move(plane);
    if (m_plane && m_direction == Direction::Other)
    {
        initializeCells(m_x, m_plane->getWidth(), m_plane->getColumnCount(), m_plane->getScaleX());
        initializeCells(m_y, m_plane->getHeight(), m_plane->getRowCount(), m_plane->getScaleY());
    }
}

void PDFRasterImageSampler::initializeCells(Axis& axis, double extent, int sampleCount, int planeScale)
{
    axis.cellCount = sampleCount;
    axis.cellSize = 1.0;
    if (axis.mode == PDFImageAxis::Mode::Mean)
    {
        axis.cellCount = std::max(int(std::ceil(extent * planeScale / axis.reduction)), 1);
        axis.cellSize = extent / axis.cellCount;
    }
    axis.scale = 1.0 / (planeScale * axis.cellSize);
}

PDFRasterImageSampler::Axis PDFRasterImageSampler::getMoved(const Axis& axis, const QPointF& offset)
{
    Axis moved = axis;
    moved.origin -= axis.stepX * offset.x() + axis.stepY * offset.y();
    return moved;
}

PDFImageAxis PDFRasterImageSampler::createPixelAxis(const Axis& axis, double extent, int planeScale)
{
    // One of both steps is zero
    return PDFImageAxis(axis.origin / planeScale, (axis.stepX + axis.stepY) / planeScale, extent, axis.mode);
}

PDFImageAxis PDFRasterImageSampler::createCellAxis(const Axis& axis, double extent)
{
    return PDFImageAxis(0.0, axis.cellSize, extent, axis.mode == PDFImageAxis::Mode::Mean ? PDFImageAxis::Mode::Mean : PDFImageAxis::Mode::Nearest);
}

PDFRasterImageSampler::Range PDFRasterImageSampler::getCellRange(const Axis& axis, const QRect& area)
{
    // The cells under the middles of the pixels, one more on both sides for the interpolation and one for the rounding
    double minimum = std::numeric_limits<double>::max();
    double maximum = std::numeric_limits<double>::lowest();
    for (const double x : { area.left() + 0.5, area.left() + area.width() - 0.5 })
    {
        for (const double y : { area.top() + 0.5, area.top() + area.height() - 0.5 })
        {
            const double cell = (axis.origin + axis.stepX * x + axis.stepY * y) * axis.scale;
            minimum = std::min(minimum, cell);
            maximum = std::max(maximum, cell);
        }
    }

    const double last = axis.cellCount - 1.0;
    Range range;
    range.begin = int(std::clamp(std::floor(minimum) - 2.0, 0.0, last));
    range.count = int(std::clamp(std::floor(maximum) + 2.0, 0.0, last)) - range.begin + 1;
    return range;
}

qint64 PDFRasterImageSampler::getMaximumCellCount(const Axis& axis, int tileSize)
{
    const double length = (std::abs(axis.stepX) + std::abs(axis.stepY)) * axis.scale * tileSize;
    return qint64(std::min(std::ceil(length) + 6.0, double(axis.cellCount)));
}

qint64 PDFRasterImageSampler::getMemorySize(int tileSize) const
{
    using Helper = PDFRasterImageHelper;

    const qint64 planeCount = m_plane->getComponentCount() + 1;
    const qint64 filterSize = PDFImageAxis::getFilterMemorySize(Helper::KERNEL_COUNT);

    const auto getRowMemorySize = [this](qint64 sampleCount, int pixelCount) { return m_plane->getColumnsMemorySize(sampleCount, pixelCount) + m_plane->getRowMemorySize(sampleCount, pixelCount); };

    // PDFDecodedImagePlane::finishRow for all the pixels at once
    const qint64 finishSize = 2 * Helper::getRowSize(qint64(tileSize) * tileSize);
    qint64 size = 0;
    if (m_direction == Direction::Other)
    {
        // The cells with a margin of a column and of a row; a filter for them; the positions of a row of pixels
        const int columnCount = Helper::getPaddedCount(int(getMaximumCellCount(m_x, tileSize)) + 1);
        const qint64 rowCount = getMaximumCellCount(m_y, tileSize) + 1;
        size = planeCount * Helper::getRowSize(columnCount * rowCount);
        size += std::max(filterSize + PDFImageAxis::getFilterMemorySize(columnCount) + getRowMemorySize(createCellAxis(m_x, m_plane->getWidth()).getMaximumSampleCount(columnCount), columnCount),
                         4 * Helper::getRowSize(tileSize));
    }
    else
    {
        const PDFImageAxis axis = createPixelAxis(m_x, m_plane->getWidth(), m_plane->getScaleX());
        size = filterSize + PDFImageAxis::getFilterMemorySize(tileSize) + getRowMemorySize(axis.getMaximumSampleCount(tileSize), tileSize) + planeCount * Helper::getRowSize(tileSize);
    }
    return std::max(size, finishSize);
}

void PDFRasterImageSampler::getPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory, const QPointF& offset) const
{
    const Axis axisX = getMoved(m_x, offset);
    const Axis axisY = getMoved(m_y, offset);
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    switch (m_direction)
    {
        case Direction::Rows:
            getRowPixels(axisX, axisY, area, count, targets, weights, memory);
            break;
        case Direction::Columns:
            getColumnPixels(axisX, axisY, area, count, targets, weights, memory);
            break;
        case Direction::Other:
            getOtherPixels(axisX, axisY, area, count, targets, weights, memory);
            break;
    }
    memory.release(mark);
    PDFDecodedImagePlane::finishRow(targets, m_plane->getComponentCount(), weights, count * area.height(), memory);
}

void PDFRasterImageSampler::getRowPixels(const Axis& deviceX, const Axis& deviceY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFImageAxis axisX = createPixelAxis(deviceX, m_plane->getWidth(), m_plane->getScaleX());
    const PDFImageAxis axisY = createPixelAxis(deviceY, m_plane->getHeight(), m_plane->getScaleY());
    PDFDecodedImagePlane::Columns columns = m_plane->createColumns(axisX, area.left(), count, memory);
    PDFImageFilter filterY = axisY.createFilter(area.top(), PDFRasterImageHelper::KERNEL_COUNT, memory);
    const size_t componentCount = size_t(m_plane->getComponentCount());
    std::array<float*, PDFColor::MAXIMUM_SIZE> rows = { };
    int previousSample = -1;
    for (int y = 0; y < area.height(); ++y)
    {
        const int filterRow = y % PDFRasterImageHelper::KERNEL_COUNT;
        if (filterRow == 0)
        {
            axisY.updateFilter(filterY, area.top() + y);
        }

        const qsizetype offset = qsizetype(y) * count;
        for (size_t i = 0; i < componentCount; ++i)
        {
            rows[i] = targets[i] + offset;
        }
        float* weightRow = weights ? weights + offset : nullptr;

        // The rows of an enlarged image are repeated
        const int sample = filterY.start[filterRow];
        if (filterY.isNearest && sample == previousSample)
        {
            for (size_t i = 0; i < componentCount; ++i)
            {
                std::copy_n(rows[i] - count, count, rows[i]);
            }
            if (weightRow)
            {
                std::copy_n(weightRow - count, count, weightRow);
            }
            continue;
        }
        previousSample = sample;
        m_plane->getRow(columns, filterY, filterRow, rows.data(), weightRow, memory);
    }
}

void PDFRasterImageSampler::getColumnPixels(const Axis& deviceX, const Axis& deviceY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    // A row of the image is a column of the device
    const PDFImageAxis axisX = createPixelAxis(deviceX, m_plane->getWidth(), m_plane->getScaleX());
    const PDFImageAxis axisY = createPixelAxis(deviceY, m_plane->getHeight(), m_plane->getScaleY());
    const int height = area.height();
    const int columnSize = PDFRasterImageHelper::getPaddedCount(height);
    PDFDecodedImagePlane::Columns columns = m_plane->createColumns(axisX, area.top(), columnSize, memory);
    PDFImageFilter filterY = axisY.createFilter(area.left(), PDFRasterImageHelper::KERNEL_COUNT, memory);
    const size_t componentCount = size_t(m_plane->getComponentCount());
    std::array<float*, PDFColor::MAXIMUM_SIZE + 1> values = { };
    for (size_t i = 0; i <= componentCount; ++i)
    {
        values[i] = memory.takeFloats(PDFGraphicsKernelMemory::Mark(columnSize));
    }

    int previousSample = -1;
    for (int x = 0; x < count; ++x)
    {
        const int filterRow = x % PDFRasterImageHelper::KERNEL_COUNT;
        if (filterRow == 0)
        {
            axisY.updateFilter(filterY, area.left() + x);
        }

        const int sample = filterY.start[filterRow];
        if (!filterY.isNearest || sample != previousSample)
        {
            m_plane->getRow(columns, filterY, filterRow, values.data(), weights ? values[componentCount] : nullptr, memory);
        }
        previousSample = sample;
        for (size_t i = 0; i < componentCount + (weights ? 1 : 0); ++i)
        {
            float* target = (i < componentCount ? targets[i] : weights) + x;
            const float* column = values[i];
            for (int y = 0; y < height; ++y)
            {
                target[qsizetype(y) * count] = column[y];
            }
        }
    }
}

void PDFRasterImageSampler::getOtherPixels(const Axis& axisX, const Axis& axisY, const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    using Mode = PDFImageAxis::Mode;

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const QRect pixels(area.topLeft(), QSize(count, area.height()));
    const Range rangeX = getCellRange(axisX, pixels);
    const Range rangeY = getCellRange(axisY, pixels);

    // The cells with one column and row more, which are read with the weight 0
    const int stride = PDFRasterImageHelper::getPaddedCount(rangeX.count + 1);
    const size_t componentCount = size_t(m_plane->getComponentCount());
    const size_t planeCount = componentCount + (weights ? 1 : 0);
    std::array<float*, PDFColor::MAXIMUM_SIZE + 1> cells = { };
    std::array<float*, PDFColor::MAXIMUM_SIZE + 1> rows = { };
    const PDFGraphicsKernelMemory::Mark planeSize = PDFGraphicsKernelMemory::Mark(stride) * PDFGraphicsKernelMemory::Mark(rangeY.count + 1);
    for (size_t i = 0; i < planeCount; ++i)
    {
        cells[i] = memory.takeFloats(planeSize);
        std::fill_n(cells[i] + qsizetype(rangeY.count) * stride, stride, 0.0f);
    }
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    PDFDecodedImagePlane::Columns columns = m_plane->createColumns(createCellAxis(axisX, m_plane->getWidth()), rangeX.begin, stride, memory);
    const PDFImageAxis cellAxisY = createCellAxis(axisY, m_plane->getHeight());
    PDFImageFilter filterY = cellAxisY.createFilter(rangeY.begin, PDFRasterImageHelper::KERNEL_COUNT, memory);
    for (int y = 0; y < rangeY.count; ++y)
    {
        const int filterRow = y % PDFRasterImageHelper::KERNEL_COUNT;
        if (filterRow == 0)
        {
            cellAxisY.updateFilter(filterY, rangeY.begin + y);
        }
        for (size_t i = 0; i < planeCount; ++i)
        {
            rows[i] = cells[i] + qsizetype(y) * stride;
        }
        m_plane->getRow(columns, filterY, filterRow, rows.data(), weights ? rows[componentCount] : nullptr, memory);
    }
    memory.release(mark);

    int* index = memory.takeIntegers(PDFGraphicsKernelMemory::Mark(count));
    int* rowIndex = memory.takeIntegers(PDFGraphicsKernelMemory::Mark(count));
    float* fractionX = memory.takeFloats(PDFGraphicsKernelMemory::Mark(count));
    float* fractionY = memory.takeFloats(PDFGraphicsKernelMemory::Mark(count));
    const bool isSmoothX = axisX.mode != Mode::Nearest && axisX.cellCount > 1;
    const bool isSmoothY = axisY.mode != Mode::Nearest && axisY.cellCount > 1;
    const auto getPositions = [&kernel, &area, count](const Axis& axis, bool isSmooth, int y, int* indices, float* fractions)
    {
        // In the middle of the pixel; the middle of a cell is at a half too
        const double start = (axis.origin + axis.stepX * 0.5 + axis.stepY * (y + 0.5)) * axis.scale + (isSmooth ? -0.5 : PDFImageAxis::SIDE_TOLERANCE);
        const int last = axis.cellCount - 1;
        kernel.imagePositions(indices, fractions, start, axis.stepX * axis.scale, area.left(), last, isSmooth ? last - 1 : last, count);
    };
    for (int y = 0; y < area.height(); ++y)
    {
        getPositions(axisX, isSmoothX, area.top() + y, index, fractionX);
        getPositions(axisY, isSmoothY, area.top() + y, rowIndex, fractionY);
        for (int i = 0; i < count; ++i)
        {
            index[i] -= rangeX.begin;
            rowIndex[i] -= rangeY.begin;
        }
        kernel.addRowOffset(index, rowIndex, stride, count);
        for (size_t i = 0; i < planeCount; ++i)
        {
            float* target = (i < componentCount ? targets[i] : weights) + qsizetype(y) * count;
            if (isSmoothX || isSmoothY)
            {
                // The fractions of a direction with the nearest cells are not used
                kernel.sampleBilinear(target, cells[i], index, isSmoothX ? 1 : 0, isSmoothY ? stride : 0, fractionX, fractionY, count);
            }
            else
            {
                kernel.gather(target, cells[i], index, count);
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageColors
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterImageColors::PDFRasterImageColors(const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor) :
    m_space(space),
    m_group(group),
    m_mode(mode),
    m_conversion(space, group, mode),
    m_offset(offset),
    m_factor(factor)
{
    for (int i = 0; i < PDFRasterComponents::MAXIMUM; ++i)
    {
        if (m_conversion.getComponents() & PDFRasterComponents::getMask(i))
        {
            m_planes.push_back(i);
        }
    }
}

std::shared_ptr<PDFRasterImageColors> PDFRasterImageColors::create(PDFRasterPreparation& preparation, const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor)
{
    // The function of the other spaces is applied before the conversion
    const bool isSingle = space->getColorComponentCount() == 1;
    offset = isSingle ? offset : 0.0f;
    factor = isSingle ? factor : 1.0f;
    PDFRasterPreparation::ImageColors& entry = preparation.imageColors[{ space.data(), group.get(), mode, offset, factor }];
    if (!entry.colors)
    {
        // Another object of the same space. A document can have many different ones, so only the first of them are compared.
        constexpr size_t MAXIMUM_COMPARED_COUNT = 32;
        std::vector<std::shared_ptr<PDFRasterImageColors>>& different = preparation.differentImageColors;
        const auto it = std::find_if(different.cbegin(), different.cend(), [&](const std::shared_ptr<PDFRasterImageColors>& colors) { return colors->isEqual(space, group, mode, offset, factor); });
        entry = { space, group, it != different.cend() ? *it : std::make_shared<PDFRasterImageColors>(space, group, mode, offset, factor) };
        if (it == different.cend() && different.size() < MAXIMUM_COMPARED_COUNT)
        {
            different.push_back(entry.colors);
        }
    }
    return entry.colors;
}

bool PDFRasterImageColors::isSameSpace(const PDFAbstractColorSpace* first, const PDFAbstractColorSpace* second)
{
    if (first == second)
    {
        return true;
    }
    if (!first || !second || PDFRasterColorSpaceHelper::hasNextSpace(first) || !first->equals(second))
    {
        return false;
    }
    if (first->getColorSpace() != PDFAbstractColorSpace::ColorSpace::ICCBased)
    {
        return true;
    }

    // The alternate space is used for a profile that the color management refuses
    return isSameSpace(static_cast<const PDFICCBasedColorSpace*>(first)->getAlternateColorSpace(), static_cast<const PDFICCBasedColorSpace*>(second)->getAlternateColorSpace());
}

bool PDFRasterImageColors::isEqual(const PDFColorSpacePointer& space, const PDFRasterGroupColorsPointer& group, PDFRasterConversionMode mode, float offset, float factor) const
{
    return m_group == group && m_mode == mode && m_offset == offset && m_factor == factor && isSameSpace(m_space.data(), space.data());
}

void PDFRasterImageColors::createTable(PDFRasterPreparation& preparation)
{
    const size_t size = size_t(VALUE_COUNT) * m_planes.size();
    if (!m_table && isPossible() && m_pixelCount >= MINIMUM_PIXEL_COUNT && preparation.takeOptionalMemory(qint64(size * sizeof(std::atomic<quint32>))))
    {
        m_table = std::make_unique<std::atomic<quint32>[]>(size);
    }
}

qint64 PDFRasterImageColors::getMemorySize(int count) const
{
    // The numbers of the values and those to be computed; their colors and tints
    const qint64 size = m_conversion.getMemorySize(count);
    return isPossible() ? size + (4 + qint64(m_planes.size())) * PDFRasterImageHelper::getRowSize(count) : size;
}

void PDFRasterImageColors::computeValues(const int* values, int count, PDFGraphicsKernelMemory& memory) const
{
    // The same steps as for the pixels of an image without the table. The last value is repeated up to whole 16 colors.
    using Mark = PDFGraphicsKernelMemory::Mark;
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const Mark mark = memory.getMark();
    const int paddedCount = PDFRasterImageHelper::getPaddedCount(count);
    unsigned short* numbers = memory.takeShorts(Mark(paddedCount));
    std::transform(values, values + count, numbers, [](int value) { return static_cast<unsigned short>(value); });
    std::fill(numbers + count, numbers + paddedCount, numbers[count - 1]);
    float* colors = memory.takeFloats(Mark(paddedCount));
    kernel.convertFromUInt16(colors, numbers, 1.0f / 65535.0f, 0.0f, paddedCount);
    if (m_offset != 0.0f || m_factor != 1.0f)
    {
        float* results = memory.takeFloats(Mark(paddedCount));
        kernel.fill(results, m_offset, paddedCount);
        kernel.addScaled(results, colors, m_factor, paddedCount);
        colors = results;
    }

    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    for (const int plane : m_planes)
    {
        planes[size_t(plane)] = memory.takeFloats(Mark(paddedCount));
    }
    m_conversion.convert(colors, planes.data(), paddedCount, memory);
    const size_t planeCount = m_planes.size();
    for (int i = 0; i < count; ++i)
    {
        std::atomic<quint32>* tints = m_table.get() + size_t(values[i]) * planeCount;
        for (size_t j = planeCount; j-- > 0;)
        {
            tints[j].store(std::bit_cast<quint32>(planes[size_t(m_planes[j])][i]) + 1, j > 0 ? std::memory_order_relaxed : std::memory_order_release);
        }
    }
    memory.release(mark);
}

void PDFRasterImageColors::convert(const float* values, float* const* planes, int count, PDFGraphicsKernelMemory& memory) const
{
    using Mark = PDFGraphicsKernelMemory::Mark;
    const Mark mark = memory.getMark();
    const size_t planeCount = m_planes.size();
    const std::atomic<quint32>* table = m_table.get();
    unsigned short* numbers = memory.takeShorts(Mark(count));
    PDFGraphicsKernelAccess::get().convertToUInt16(numbers, values, count);

    // The values that no tile has computed
    int* missing = memory.takeIntegers(Mark(count));
    int missingCount = 0;
    for (int i = 0; i < count; ++i)
    {
        if (table[numbers[i] * planeCount].load(std::memory_order_acquire) == 0)
        {
            missing[missingCount++] = numbers[i];
        }
    }
    if (missingCount > 0)
    {
        std::sort(missing, missing + missingCount);
        computeValues(missing, int(std::unique(missing, missing + missingCount) - missing), memory);
    }

    for (size_t j = 0; j < planeCount; ++j)
    {
        float* plane = planes[m_planes[j]];
        for (int i = 0; plane && i < count; ++i)
        {
            plane[i] = std::bit_cast<float>(table[numbers[i] * planeCount + j].load(std::memory_order_relaxed) - 1);
        }
    }
    memory.release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageSource
// ---------------------------------------------------------------------------------------------------------------------

/// Colors, shape and opacity of an image for one matrix and one group. A stencil mask has only the shape, or the colors of the pattern that
/// paints it.
class PDFRasterImageSource : public PDFRasterSource
{
public:
    explicit PDFRasterImageSource(const PDFRasterSourceFactory::Request& request, const QTransform& toDevice);

    /// False for an operation that was canceled during the creation of a level
    bool isComplete() const { return m_isComplete; }

    virtual PDFRasterComponents::Mask getComponents() const override;
    virtual PDFRasterComponents::Mask getPaintedComponents() const override { return m_paintSource ? m_paintSource->getPaintedComponents() : getComponents(); }
    virtual bool hasShape() const override { return m_isColorKey || (m_mask && !m_isMaskOpacity); }
    virtual bool hasOpacity() const override { return m_paintSource ? m_paintSource->hasOpacity() : m_mask && m_isMaskOpacity; }
    virtual bool hasAlpha() const override { return m_paintSource && m_paintSource->hasAlpha(); }
    virtual QRect getBounds() const override;
    virtual bool isBackdropUsed() const override { return m_paintSource && m_paintSource->isBackdropUsed(); }
    virtual bool isMovable() const override { return !m_paintSource || m_paintSource->isMovable(); }
    virtual qint64 getWork(const QRect& bounds) const override { return getPixelWork(bounds) + DRAWING_WORK + (m_paintSource ? m_paintSource->getWork(bounds) : 0); }
    virtual qint64 getLimitedWork(const QRect& bounds) const override { return m_paintSource ? m_paintSource->getLimitedWork(bounds) : 0; }
    virtual void addObject(const QRect& bounds) const override;
    virtual void finishObjects(PDFRasterPreparation& preparation) const override;
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

    /// Work of the pixels without that of the pattern. The rows are read by whole 16 pixels.
    qint64 getPixelWork(const QRect& bounds) const { return qint64(PDFRasterImageHelper::getPaddedCount(bounds.width())) * bounds.height() * m_pixelWork; }

    qint64 getPixelWork() const { return m_pixelWork; }

private:
    /// Measured: preparation of the filters and of the conversion for each drawing. It is most of the time of an image in a small cell of a pattern.
    static constexpr qint64 DRAWING_WORK = 500;

    /// The linear functions of the values of a component
    struct Component
    {
        float offset = 0.0f;        ///< /Decode; with a matte color to a part of the range of the component
        float factor = 1.0f;
        float matte = 0.0f;         ///< Part of the range
        float minimum = 0.0f;       ///< Range of the component
        float length = 1.0f;
    };

    /// Pixels of the rows computed at once, one row after another
    struct Region
    {
        QRect area;
        int count = 0;              ///< Pixels of a row, a multiple of 16
        int pixelCount = 0;
        bool isContinuous = false;  ///< Are the rows of the target one after another too?
    };

    void getColorRows(const Rows& rows, const Region& region, const float* mask, PDFGraphicsKernelMemory& memory) const;

    static void clearColors(const Rows& rows, const Region& region);

    /// Measured: four samples need the time of a filled pixel, the rest of the drawing that of eight
    static qint64 getSamplerWork(const PDFRasterImageSampler& sampler) { return 8 + qint64(std::min(sampler.getReadCount(), 1.0e9)) / 4; }
    static void copyRows(float* target, int rowLength, const float* source, int count, int rowCount);

    /// target = offset + source * factor
    static void applyLinear(float* target, const float* source, float offset, float factor, int count);

    PDFDecodedImagePointer m_image;
    std::shared_ptr<const PDFRasterSource> m_paintSource;
    std::optional<PDFRasterImageSampler> m_colors;
    std::optional<PDFRasterImageSampler> m_mask;    ///< Mask with samples of its own
    bool m_isMaskOpacity = false;
    bool m_isColorKey = false;
    bool m_isComplete = true;
    qint64 m_pixelWork = 0;                         ///< Estimated time of a pixel in filled pixels
    bool m_hasMatte = false;
    std::vector<Component> m_components;
    std::shared_ptr<PDFRasterImageColors> m_imageColors;    ///< nullptr for a stencil mask
};

PDFRasterImageSource::PDFRasterImageSource(const PDFRasterSourceFactory::Request& request, const QTransform& toDevice) :
    m_image(request.scene->images[size_t(request.item->image)]),
    m_paintSource(request.paintSource)
{
    const PDFRasterDrawListSettings& settings = *request.settings;
    const PDFDecodedImage::MaskType maskType = m_image->getMaskType();
    m_isColorKey = maskType == PDFDecodedImage::MaskType::ColorKey;
    m_isMaskOpacity = maskType == PDFDecodedImage::MaskType::Soft;

    // The levels are a part of the budget of the page. An image without a level is not left out, all its samples are read in the drawing: a page
    // with many photographs stays visible, only slower.
    const auto takeBudget = [&request](const PDFDecodedImage::LevelCost& cost) { return cost.memory == 0 || request.nesting.preparation->takeBudget(cost.work, cost.memory); };

    // The mask has its own resolution and its own levels
    const PDFImageData& maskData = m_image->isStencilMask() ? m_image->getImageData() : m_image->getMaskData();
    if (maskData.isValid())
    {
        PDFRasterImageSampler sampler(toDevice, QSize(int(maskData.getWidth()), int(maskData.getHeight())), settings.smoothImages || (m_image->isStencilMask() ? m_image->isInterpolated() : m_image->isMaskInterpolated()));
        const double reductionX = sampler.getReductionX();
        const double reductionY = sampler.getReductionY();
        const bool isLevel = takeBudget(m_image->getMaskCost(reductionX, reductionY));
        sampler.setPlane(m_image->getMask(isLevel ? reductionX : 1.0, isLevel ? reductionY : 1.0, settings.operationControl));
        if (sampler.getPlane())
        {
            m_pixelWork += getSamplerWork(sampler);
            m_mask = std::move(sampler);
        }
    }
    if (m_image->isStencilMask())
    {
        m_isComplete = m_mask.has_value();
        return;
    }

    const PDFImageData& imageData = m_image->getImageData();
    m_colors.emplace(toDevice, QSize(int(imageData.getWidth()), int(imageData.getHeight())), settings.smoothImages || m_image->isInterpolated());
    const double reductionX = m_colors->getReductionX();
    const double reductionY = m_colors->getReductionY();
    const bool isLevel = takeBudget(m_image->getColorsCost(reductionX, reductionY));
    m_colors->setPlane(m_image->getColors(isLevel ? reductionX : 1.0, isLevel ? reductionY : 1.0, settings.operationControl));
    m_isComplete = bool(m_colors->getPlane());
    m_pixelWork += m_isComplete ? getSamplerWork(*m_colors) : 0;

    const PDFColorSpacePointer& colorSpace = m_image->getSampleColorSpace();
    const std::vector<float>& decode = m_image->getDecode();
    const std::vector<float>& matte = m_image->getMatte();
    m_hasMatte = !matte.empty() && m_mask;
    for (size_t i = 0; 2 * i < decode.size(); ++i)
    {
        Component component;
        component.offset = decode[2 * i];
        component.factor = decode[2 * i + 1] - decode[2 * i];
        if (m_hasMatte)
        {
            // The matte color is removed from the parts of the range of the component
            const std::pair<PDFColorComponent, PDFColorComponent> range = colorSpace->getColorComponentRange(i);
            const float length = range.second > range.first ? range.second - range.first : 1.0f;
            component.minimum = range.first;
            component.length = length;
            component.offset = (component.offset - range.first) / length;
            component.factor /= length;
            component.matte = (matte[i] - range.first) / length;
        }
        m_components.push_back(component);
    }

    // Without the matte color the last function of a value is /Decode, with it the way back to the range
    const PDFRasterState& state = request.item->state;
    const Component first = m_components.empty() ? Component() : m_components.front();
    m_imageColors = PDFRasterImageColors::create(*request.nesting.preparation, colorSpace, request.groupColors, PDFRasterConversionMode(state.renderingIntent, state.blackPointCompensation),
                                                 m_hasMatte ? first.minimum : first.offset, m_hasMatte ? first.length : first.factor);
    for (const QString& error : m_imageColors->getConversion().getErrors())
    {
        request.reportError(RenderErrorType::Error, error);
    }
}

PDFRasterComponents::Mask PDFRasterImageSource::getComponents() const
{
    if (m_paintSource)
    {
        return m_paintSource->getComponents();
    }
    return m_imageColors ? m_imageColors->getConversion().getComponents() : 0;
}

QRect PDFRasterImageSource::getBounds() const
{
    if (m_paintSource)
    {
        return m_paintSource->getBounds();
    }

    // The colorant /None paints nothing (8.6.6.4)
    return m_imageColors && !m_imageColors->getConversion().isPainted() ? QRect() : PDFRasterSource::getBounds();
}

void PDFRasterImageSource::copyRows(float* target, int rowLength, const float* source, int count, int rowCount)
{
    for (int y = 0; y < rowCount; ++y)
    {
        std::copy_n(source + qsizetype(y) * count, count, target + qsizetype(y) * rowLength);
    }
}

void PDFRasterImageSource::applyLinear(float* target, const float* source, float offset, float factor, int count)
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    kernel.fill(target, offset, count);
    kernel.addScaled(target, source, factor, count);
}

qint64 PDFRasterImageSource::getMemorySize(int tileSize) const
{
    const int pixelCount = tileSize * tileSize;
    const qint64 planeSize = PDFRasterImageHelper::getRowSize(pixelCount);

    // The mask; the values with their weights, the values after /Decode, the colors one after another, the planes of the result
    qint64 size = m_mask ? planeSize : 0;
    qint64 innerSize = m_mask ? m_mask->getMemorySize(tileSize) : 0;
    if (m_colors)
    {
        const qint64 componentCount = qint64(m_components.size());
        size += (2 * componentCount + 1 + std::popcount(getComponents())) * planeSize + PDFRasterImageHelper::getRowSize(componentCount * pixelCount);
        innerSize = std::max({ innerSize, m_colors->getMemorySize(tileSize), m_imageColors->getMemorySize(pixelCount) });
    }
    if (m_paintSource)
    {
        innerSize = std::max(innerSize, m_paintSource->getMemorySize(tileSize));
    }
    return size + innerSize;
}

void PDFRasterImageSource::addObject(const QRect& bounds) const
{
    // The source of the pattern is in the list too, so its finishObjects is called
    if (m_paintSource)
    {
        m_paintSource->addObject(bounds);
    }
    if (m_imageColors)
    {
        m_imageColors->addPixels(qint64(bounds.width()) * bounds.height());
    }
}

void PDFRasterImageSource::finishObjects(PDFRasterPreparation& preparation) const
{
    if (m_imageColors)
    {
        m_imageColors->createTable(preparation);
    }
}

void PDFRasterImageSource::getRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();

    Region region;
    region.area = rows.area;
    region.count = PDFRasterImageHelper::getPaddedCount(rows.area.width());
    region.pixelCount = region.count * rows.area.height();
    region.isContinuous = rows.rowLength == region.count;

    float* mask = nullptr;
    if (m_mask)
    {
        float* target = m_isMaskOpacity ? rows.opacity : rows.shape;
        mask = region.isContinuous && !m_paintSource ? target : memory.takeFloats(PDFGraphicsKernelMemory::Mark(region.pixelCount));
        m_mask->getPixels(region.area, region.count, &mask, nullptr, memory, rows.offset);
        if (!m_paintSource && mask != target)
        {
            copyRows(target, rows.rowLength, mask, region.count, region.area.height());
        }
    }

    if (m_paintSource)
    {
        PDFRasterImageHelper::paintByStencil(*m_paintSource, rows, mask, region.count, renderer);
    }
    else if (m_colors && (m_isColorKey || std::any_of(rows.colors, rows.colors + PDFRasterComponents::MAXIMUM, [](const float* plane) { return plane; })))
    {
        if (mask && std::all_of(mask, mask + region.pixelCount, [](float value) { return value == 0.0f; }))
        {
            // Nothing of the image is visible here, its colors have no effect
            clearColors(rows, region);
        }
        else
        {
            getColorRows(rows, region, mask, memory);
        }
    }
    memory.release(mark);
}

void PDFRasterImageSource::clearColors(const Rows& rows, const Region& region)
{
    for (size_t i = 0; i < size_t(PDFRasterComponents::MAXIMUM); ++i)
    {
        for (int y = 0; rows.colors[i] && y < region.area.height(); ++y)
        {
            std::fill_n(rows.colors[i] + qsizetype(y) * rows.rowLength, region.count, 0.0f);
        }
    }
}

void PDFRasterImageSource::getColorRows(const Rows& rows, const Region& region, const float* mask, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int pixelCount = region.pixelCount;
    const auto takePlane = [&memory, pixelCount]() { return memory.takeFloats(PDFGraphicsKernelMemory::Mark(pixelCount)); };
    const size_t componentCount = m_components.size();
    std::array<float*, PDFColor::MAXIMUM_SIZE> values = { };
    std::array<const float*, PDFColor::MAXIMUM_SIZE> decoded = { };
    std::generate_n(values.begin(), componentCount, takePlane);

    // With the table only the values without the last function are needed
    const bool hasTable = m_imageColors->hasTable();

    // The nearest sample has its own color, whatever its weight is
    const bool isWeighted = m_isColorKey || (m_colors->getPlane()->isWeighted() && !m_colors->isNearest());
    float* weights = isWeighted ? takePlane() : nullptr;
    m_colors->getPixels(region.area, region.count, values.data(), weights, memory, rows.offset);
    if (m_isColorKey)
    {
        copyRows(rows.shape, rows.rowLength, weights, region.count, region.area.height());
    }

    for (size_t i = 0; i < componentCount; ++i)
    {
        const Component& component = m_components[i];
        decoded[i] = values[i];
        if (!m_hasMatte && (hasTable || (component.offset == 0.0f && component.factor == 1.0f)))
        {
            continue;
        }

        float* plane = takePlane();
        applyLinear(plane, values[i], component.offset, component.factor, pixelCount);
        decoded[i] = plane;
        if (m_hasMatte)
        {
            // 11.6.5.2: c' = m + a * (c - m), so c = (c' - (1 - a) * m) / a
            const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
            kernel.overConstant(values[i], plane, mask, -component.matte, pixelCount);
            kernel.unpremultiply(plane, values[i], mask, pixelCount);
            PDFDecodedImagePlane::finishRow(&plane, 1, nullptr, pixelCount, memory);
            if (!hasTable)
            {
                applyLinear(values[i], plane, component.minimum, component.length, pixelCount);
                decoded[i] = values[i];
            }
            memory.release(mark);
        }
    }

    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    for (size_t i = 0; i < planes.size(); ++i)
    {
        planes[i] = rows.colors[i] && !region.isContinuous ? takePlane() : rows.colors[i];
    }
    if (hasTable)
    {
        m_imageColors->convert(decoded.front(), planes.data(), pixelCount, memory);
    }
    else
    {
        float* colors = memory.takeFloats(PDFGraphicsKernelMemory::Mark(pixelCount) * componentCount);
        kernel.interleave(colors, decoded.data(), int(componentCount), 1.0f, pixelCount);
        m_imageColors->getConversion().convert(colors, planes.data(), pixelCount, memory);
    }
    for (size_t i = 0; i < planes.size(); ++i)
    {
        if (planes[i] != rows.colors[i])
        {
            copyRows(rows.colors[i], rows.rowLength, planes[i], region.count, region.area.height());
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageStrips
// ---------------------------------------------------------------------------------------------------------------------

bool PDFRasterImageStrips::add(Bands& bands, const Sides& across, const Sides& along) const
{
    // The numbers of the matrices are rounded by the producers, but the difference must not be a large part of a strip
    const auto getTolerance = [](const Sides& first, const Sides& second)
    {
        constexpr double TOLERANCE = 0.05;
        constexpr double RELATIVE_TOLERANCE = 0.25;
        return std::min(TOLERANCE, RELATIVE_TOLERANCE * std::min(first.second - first.first, second.second - second.first));
    };
    const auto isSame = [&getTolerance](const Sides& first, const Sides& second)
    {
        const double tolerance = getTolerance(first, second);
        return std::abs(first.first - second.first) < tolerance && std::abs(first.second - second.second) < tolerance;
    };
    const auto isBeside = [&getTolerance](const Sides& first, const Sides& second)
    {
        return std::min(std::abs(first.first - second.second), std::abs(first.second - second.first)) < getTolerance(first, second);
    };
    const auto unite = [](const Sides& first, const Sides& second) { return Sides(std::min(first.first, second.first), std::max(first.second, second.second)); };

    if (bands.isEmpty)
    {
        bands.isEmpty = false;
        bands.all = across;
        bands.band = along;
        bands.bandSides = across;
    }
    else if (isSame(across, bands.bandSides) && isBeside(along, bands.band))
    {
        bands.band = unite(bands.band, along);
    }
    else if (isBeside(across, bands.all) && (bands.isFirstBand || isSame(bands.band, bands.length)))
    {
        bands.length = bands.isFirstBand ? bands.band : bands.length;
        bands.isFirstBand = false;
        bands.all = unite(bands.all, across);
        bands.band = along;
        bands.bandSides = across;
    }
    else
    {
        return false;
    }
    if (bands.isFirstBand || isSame(bands.band, bands.length))
    {
        bands.completeCount = m_count;
    }
    return true;
}

bool PDFRasterImageStrips::add(const QRectF& area)
{
    ++m_count;
    if (area.isEmpty())
    {
        // It belongs to the images that are complete with it
        for (Bands* bands : { &m_rows, &m_columns })
        {
            bands->completeCount = bands->completeCount + 1 == m_count ? m_count : bands->completeCount;
        }
        return true;
    }
    const Sides columns(area.left(), area.right());
    const Sides rows(area.top(), area.bottom());
    m_rows.isPossible = m_rows.isPossible && add(m_rows, rows, columns);
    m_columns.isPossible = m_columns.isPossible && add(m_columns, columns, rows);
    return m_rows.isPossible || m_columns.isPossible;
}

bool PDFRasterImageStrips::isThin(const QRectF& area)
{
    using Helper = PDFRasterImageHelper;
    return !area.isEmpty() && (!Helper::isMiddleInside(Helper::Sides(area.left(), area.right()), Helper::getCellColumns(std::nullopt)) ||
                               !Helper::isMiddleInside(Helper::Sides(area.top(), area.bottom()), Helper::getCellRows(std::nullopt)));
}

bool PDFRasterImageStrips::isThinSomewhere(const QRectF& area)
{
    constexpr double PIXEL = 1.0 + PDFRasterImageHelper::SIDE_TOLERANCE;
    return !area.isEmpty() && (area.width() < PIXEL || area.height() < PIXEL);
}

bool PDFRasterImageStrips::isEqual(const PDFRasterItem& first, const PDFRasterItem& second, const PDFRasterScene& scene, const PDFRasterDrawListSettings& settings)
{
    const bool isImage = first.type == PDFRasterItem::Type::Image;
    PDFRasterState state = second.state;
    state.clip = first.state.clip;
    state.fillAlpha = first.state.fillAlpha;
    state.strokeAlpha = first.state.strokeAlpha;
    if (isImage)
    {
        // The colors are converted before they are added
        state.renderingIntent = first.state.renderingIntent;
        state.blackPointCompensation = first.state.blackPointCompensation;
    }
    if (first.type != second.type || !(state == first.state))
    {
        return false;
    }
    if (!isImage)
    {
        // The opacity belongs to the pattern, not to the stencil
        const bool isAlphaEqual = first.fill.type == PDFRasterPaint::Type::Color || first.state.fillAlpha == second.state.fillAlpha;
        return isAlphaEqual && first.fill.type == second.fill.type && first.fill.pattern == second.fill.pattern && first.fill.color == second.fill.color &&
               first.fill.isDefaultCmyk == second.fill.isDefaultCmyk && PDFRasterImageColors::isSameSpace(first.fill.colorSpace.data(), second.fill.colorSpace.data());
    }

    // With the overprint the components that are kept have to be the same
    const auto getImage = [&scene](const PDFRasterItem& item) { return item.image >= 0 && size_t(item.image) < scene.images.size() ? scene.images[size_t(item.image)] : PDFDecodedImagePointer(); };
    const PDFDecodedImagePointer image = getImage(first);
    const PDFDecodedImagePointer other = getImage(second);
    const bool isOverprinted = settings.isOverprintUsed && first.state.overprint.overprintFilling;
    return image && other && (!isOverprinted || PDFRasterImageColors::isSameSpace(image->getSampleColorSpace().data(), other->getSampleColorSpace().data()));
}

PDFRasterImageArea PDFRasterImageStrips::createArea(const std::vector<PDFRasterSourceFactory::Strip>& strips)
{
    PDFRasterImageArea result = PDFRasterImageFactory::createArea(PDFRasterImageHelper::getBox(strips));
    for (const PDFRasterSourceFactory::Strip& strip : strips)
    {
        // The images of the size zero are not there
        const QRectF& area = strip.area;
        if (!area.isEmpty())
        {
            result.firstRight = std::min(result.firstRight, area.right());
            result.lastLeft = std::max(result.lastLeft, area.left());
            result.firstBottom = std::min(result.firstBottom, area.bottom());
            result.lastTop = std::max(result.lastTop, area.top());
        }
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageStripSource
// ---------------------------------------------------------------------------------------------------------------------

/// Images beside each other as one source. For the part w of the area of an image in the pixel, its shape s, its opacity q and its color c:
///
///     shape = sum(w s) / sum(w),   opacity = sum(w s q) / sum(w s),   color = sum(w s q c) / sum(w s q).
///
/// The images fill their box, so sum(w) is the part of the pixel in it. The coverage of the box is the shape of the object.
///
/// The areas are read by rows, a narrow column would need 16 pixels in each of them. So a source of columns works with swapped axes of the device: the
/// matrices and the areas of the images are transposed, and the planes of a tile are transposed at its end.
class PDFRasterImageStripSource : public PDFRasterSource
{
public:
    explicit PDFRasterImageStripSource(const PDFRasterSourceFactory::Request& request);

    /// False for a canceled operation
    bool isComplete() const { return m_isComplete; }

    virtual PDFRasterComponents::Mask getComponents() const override { return m_paintSource ? m_paintSource->getComponents() : m_components; }
    virtual PDFRasterComponents::Mask getPaintedComponents() const override { return m_paintSource ? m_paintSource->getPaintedComponents() : m_strips.front().source->getPaintedComponents(); }
    virtual bool hasShape() const override { return m_hasShape; }
    virtual bool hasOpacity() const override { return m_paintSource ? m_paintSource->hasOpacity() : m_hasOpacity; }
    virtual bool hasAlpha() const override { return m_paintSource && m_paintSource->hasAlpha(); }
    virtual QRect getBounds() const override { return m_paintSource ? m_paintSource->getBounds() : PDFRasterSource::getBounds(); }
    virtual bool isBackdropUsed() const override { return m_paintSource && m_paintSource->isBackdropUsed(); }
    virtual bool isMovable() const override { return !m_paintSource || m_paintSource->isMovable(); }
    virtual void addObject(const QRect& bounds) const override;
    virtual void finishObjects(PDFRasterPreparation& preparation) const override;
    virtual qint64 getWork(const QRect& bounds) const override;
    virtual qint64 getLimitedWork(const QRect& bounds) const override;
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

private:
    struct Strip
    {
        std::shared_ptr<const PDFRasterImageSource> source;
        QRectF area;
        float alpha = 1.0f;
    };

    static constexpr size_t COLOR_COUNT = size_t(PDFRasterComponents::MAXIMUM);

    /// Sums of the numbers of the strips in a part of the target
    struct Sums
    {
        QRect area;
        int rowLength = 0;
        float* part = nullptr;                              ///< Sum of w
        float* shape = nullptr;                             ///< Sum of w s; nullptr, if all s are 1
        float* opacity = nullptr;                           ///< Sum of w s q; nullptr, if all q are 1
        std::array<float*, COLOR_COUNT> colors = { };       ///< Sums of w s q c

        float* getRow(float* plane, int x, int y) const { return plane + qsizetype(y - area.top()) * rowLength + (x - area.left()); }
    };

    /// Part of a pixel of a row or a column in the interval
    static double getPart(double begin, double end, int pixel) { return std::max(std::min(end, pixel + 1.0) - std::max(begin, double(pixel)), 0.0); }

    /// The area in the axes of the source and back
    QRect getOriented(const QRect& area) const { return m_isTransposed ? QRect(area.top(), area.left(), area.height(), area.width()) : area; }

    static void copyTransposed(float* target, int targetRowLength, const float* source, int sourceRowLength, int width, int height);

    /// Is the work smaller with swapped axes?
    static bool isTransposed(const std::vector<PDFRasterSourceFactory::Strip>& strips);

    /// Calls the function for the strips that touch the area and for the touched pixels
    /// \param offset The strips are moved by this vector, in the axes of the source
    template<typename Function>
    void visitStrips(const QRect& area, const QPointF& offset, Function function) const;

    /// Work for all the touched pixels, without that of the pattern
    qint64 getStripWork(const QRect& bounds) const;

    void addStrip(const Strip& strip, const QPointF& offset, const QRect& pixels, const Sums& sums, PDFTileRenderer& renderer) const;
    void getSums(const Sums& sums, const QPointF& offset, PDFTileRenderer& renderer) const;

    std::vector<Strip> m_strips;    ///< Sorted by their top
    bool m_isTransposed = false;    ///< The areas and the matrices of the strips have swapped axes
    qint64 m_pixelWork = 0;         ///< The largest one of the strips
    std::shared_ptr<const PDFRasterSource> m_paintSource;   ///< Pattern of stencil masks
    double m_maximumHeight = 0.0;
    bool m_hasShape = false;
    bool m_hasOpacity = false;
    bool m_isComplete = true;
    PDFRasterComponents::Mask m_components = 0;
};

PDFRasterImageStripSource::PDFRasterImageStripSource(const PDFRasterSourceFactory::Request& request) :
    m_paintSource(request.paintSource)
{
    // The question for the cancellation is quick, but there can be a hundred thousand strips
    constexpr size_t CONTROL_PERIOD = 64;
    m_isTransposed = isTransposed(request.strips);
    const QTransform axes = m_isTransposed ? QTransform(0.0, 1.0, 1.0, 0.0, 0.0, 0.0) : QTransform();
    const QTransform toDevice = request.settings->toDevice * axes;
    m_strips.reserve(request.strips.size());
    PDFRasterSourceFactory::Request stripRequest = request;
    stripRequest.strips.clear();
    stripRequest.paintSource.reset();
    for (size_t i = 0; i < request.strips.size() && m_isComplete; ++i)
    {
        const PDFRasterSourceFactory::Strip& requestStrip = request.strips[i];
        stripRequest.item = requestStrip.item;
        Strip strip;
        strip.source = std::make_shared<const PDFRasterImageSource>(stripRequest, requestStrip.item->matrix * toDevice);
        strip.area = axes.mapRect(requestStrip.area);
        strip.alpha = float(requestStrip.alpha);
        m_isComplete = strip.source->isComplete() && (i % CONTROL_PERIOD != 0 || !PDFOperationControl::isOperationCanceled(request.settings->operationControl));
        m_hasShape = m_hasShape || strip.source->hasShape();
        m_hasOpacity = m_hasOpacity || strip.source->hasOpacity() || strip.alpha != 1.0f;
        m_components |= strip.source->getComponents();
        m_maximumHeight = std::max(m_maximumHeight, strip.area.height());
        m_pixelWork = std::max(m_pixelWork, strip.source->getPixelWork());
        m_strips.push_back(std::move(strip));
    }
    std::stable_sort(m_strips.begin(), m_strips.end(), [](const Strip& first, const Strip& second) { return first.area.top() < second.area.top(); });
}

bool PDFRasterImageStripSource::isTransposed(const std::vector<PDFRasterSourceFactory::Strip>& strips)
{
    // Read pixels of the rows and of the columns
    double rowPixels = 0.0;
    double columnPixels = 0.0;
    for (const PDFRasterSourceFactory::Strip& strip : strips)
    {
        const double width = strip.area.width() + 1.0;
        const double height = strip.area.height() + 1.0;
        rowPixels += std::max(width, double(PDFRasterImageHelper::KERNEL_COUNT)) * height;
        columnPixels += std::max(height, double(PDFRasterImageHelper::KERNEL_COUNT)) * width;
    }
    return columnPixels < rowPixels;
}

void PDFRasterImageStripSource::copyTransposed(float* target, int targetRowLength, const float* source, int sourceRowLength, int width, int height)
{
    // By blocks, which are whole in the cache
    constexpr int BLOCK_SIZE = PDFRasterImageHelper::KERNEL_COUNT;
    for (int blockY = 0; blockY < height; blockY += BLOCK_SIZE)
    {
        const int endY = std::min(blockY + BLOCK_SIZE, height);
        for (int blockX = 0; blockX < width; blockX += BLOCK_SIZE)
        {
            const int endX = std::min(blockX + BLOCK_SIZE, width);
            for (int y = blockY; y < endY; ++y)
            {
                for (int x = blockX; x < endX; ++x)
                {
                    target[qsizetype(y) * targetRowLength + x] = source[qsizetype(x) * sourceRowLength + y];
                }
            }
        }
    }
}

template<typename Function>
void PDFRasterImageStripSource::visitStrips(const QRect& area, const QPointF& offset, Function function) const
{
    // A strip that ends in the area begins at most the highest one before it
    const QRectF movedArea = QRectF(area).translated(-offset);
    const double first = movedArea.top() - m_maximumHeight;
    const double end = movedArea.bottom();
    auto it = std::partition_point(m_strips.cbegin(), m_strips.cend(), [first](const Strip& strip) { return strip.area.top() < first; });
    for (; it != m_strips.cend() && it->area.top() < end; ++it)
    {
        const QRectF common = it->area.translated(offset).intersected(QRectF(area));
        if (common.width() > 0.0 && common.height() > 0.0)
        {
            const QPoint corner(int(std::floor(common.left())), int(std::floor(common.top())));
            function(*it, QRect(corner, QPoint(int(std::ceil(common.right())) - 1, int(std::ceil(common.bottom())) - 1)));
        }
    }
}

qint64 PDFRasterImageStripSource::getStripWork(const QRect& bounds) const
{
    qint64 work = 0;
    visitStrips(getOriented(bounds), QPointF(), [&work](const Strip& strip, const QRect& pixels) { work += strip.source->getWork(QRect(QPoint(0, 0), pixels.size())); });
    return work;
}

qint64 PDFRasterImageStripSource::getWork(const QRect& bounds) const
{
    return (m_paintSource ? m_paintSource->getWork(bounds) : 0) + getStripWork(bounds);
}

qint64 PDFRasterImageStripSource::getLimitedWork(const QRect& bounds) const
{
    // Only what is above one image over all the pixels, which is not limited
    const qint64 imageWork = qint64(bounds.width()) * bounds.height() * m_pixelWork;
    return (m_paintSource ? m_paintSource->getLimitedWork(bounds) : 0) + std::max(getStripWork(bounds) - imageWork, qint64(0));
}

qint64 PDFRasterImageStripSource::getMemorySize(int tileSize) const
{
    qint64 size = m_paintSource ? m_paintSource->getMemorySize(tileSize) : 0;
    for (const Strip& strip : m_strips)
    {
        size = std::max(size, strip.source->getMemorySize(tileSize));
    }

    // The planes of a strip with its shape and its opacity, the parts, the shape of stencils under a pattern, the transposed planes; three rows
    const qint64 colorCount = std::popcount(m_components);
    const qint64 rowLength = tileSize + (m_isTransposed ? PDFRasterImageHelper::KERNEL_COUNT : 0);
    const qint64 planeCount = colorCount + 4 + (m_isTransposed ? colorCount + 2 : 0);
    return size + planeCount * PDFRasterImageHelper::getRowSize(rowLength * tileSize) + 3 * PDFRasterImageHelper::getRowSize(rowLength);
}

void PDFRasterImageStripSource::addStrip(const Strip& strip, const QPointF& offset, const QRect& pixels, const Sums& sums, PDFTileRenderer& renderer) const
{
    using Mark = PDFGraphicsKernelMemory::Mark;
    using Helper = PDFRasterImageHelper;

    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const Mark mark = memory.getMark();

    // The left side of the area of a source is a multiple of 16
    const int left = sums.area.left() + (pixels.left() - sums.area.left()) / Helper::KERNEL_COUNT * Helper::KERNEL_COUNT;
    const int count = Helper::getPaddedCount(pixels.left() + pixels.width() - left);
    const auto takePlane = [&]() { return memory.takeFloats(Mark(count) * Mark(pixels.height())); };
    Rows rows;
    rows.area = QRect(left, pixels.top(), pixels.left() + pixels.width() - left, pixels.height());
    rows.rowLength = count;
    rows.shape = strip.source->hasShape() ? takePlane() : nullptr;
    rows.opacity = strip.source->hasOpacity() ? takePlane() : nullptr;
    std::array<float*, COLOR_COUNT> colors = { };
    const PDFRasterComponents::Mask components = strip.source->getComponents();
    for (size_t i = 0; i < COLOR_COUNT; ++i)
    {
        colors[i] = ((components >> i) & 1) && sums.colors[i] ? takePlane() : nullptr;
    }
    rows.colors = colors.data();
    rows.offset = offset;
    strip.source->getRows(rows, renderer);

    // Parts of the area in the pixels: of a column times of a row
    const QRectF area = strip.area.translated(offset);
    float* parts = memory.takeFloats(Mark(count));
    float* weights = memory.takeFloats(Mark(count));
    for (int i = 0; i < count; ++i)
    {
        parts[i] = float(getPart(area.left(), area.right(), left + i));
    }
    for (int y = pixels.top(); y < pixels.top() + pixels.height(); ++y)
    {
        const qsizetype rowOffset = qsizetype(y - pixels.top()) * count;
        kernel.scale(weights, parts, float(getPart(area.top(), area.bottom(), y)), count);
        kernel.addScaled(sums.getRow(sums.part, left, y), weights, 1.0f, count);
        if (rows.shape)
        {
            kernel.multiplyBy(weights, rows.shape + rowOffset, count);
        }
        if (sums.shape)
        {
            kernel.addScaled(sums.getRow(sums.shape, left, y), weights, 1.0f, count);
        }
        if (rows.opacity)
        {
            kernel.multiplyBy(weights, rows.opacity + rowOffset, count);
        }
        if (sums.opacity)
        {
            kernel.addScaled(sums.getRow(sums.opacity, left, y), weights, strip.alpha, count);
        }
        for (size_t i = 0; i < COLOR_COUNT; ++i)
        {
            if (colors[i])
            {
                kernel.multiplyBy(colors[i] + rowOffset, weights, count);
                kernel.addScaled(sums.getRow(sums.colors[i], left, y), colors[i] + rowOffset, strip.alpha, count);
            }
        }
    }
    memory.release(mark);
}

void PDFRasterImageStripSource::getSums(const Sums& sums, const QPointF& stripOffset, PDFTileRenderer& renderer) const
{
    using Mark = PDFGraphicsKernelMemory::Mark;

    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const Mark mark = memory.getMark();
    const int count = PDFRasterImageHelper::getPaddedCount(sums.area.width());
    std::array<float*, COLOR_COUNT + 3> planes = { };
    std::copy(sums.colors.cbegin(), sums.colors.cend(), planes.begin());
    planes[COLOR_COUNT] = sums.shape;
    planes[COLOR_COUNT + 1] = sums.opacity;
    planes[COLOR_COUNT + 2] = sums.part;
    for (float* plane : planes)
    {
        for (int y = 0; plane && y < sums.area.height(); ++y)
        {
            kernel.fill(plane + qsizetype(y) * sums.rowLength, 0.0f, count);
        }
    }
    visitStrips(sums.area, stripOffset, [&](const Strip& strip, const QRect& pixels) { addStrip(strip, stripOffset, pixels, sums, renderer); });

    // From the sums to the means
    float* row = memory.takeFloats(Mark(count));
    const auto divide = [&](float* plane, const float* divisor)
    {
        std::copy_n(plane, count, row);
        kernel.unpremultiply(plane, row, divisor, count);
    };
    for (int y = 0; y < sums.area.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * sums.rowLength;
        const float* partRow = sums.part + offset;
        float* shapeRow = sums.shape ? sums.shape + offset : nullptr;
        float* opacityRow = sums.opacity ? sums.opacity + offset : nullptr;
        for (float* plane : sums.colors)
        {
            if (plane)
            {
                divide(plane + offset, opacityRow ? opacityRow : shapeRow ? shapeRow : partRow);
            }
        }
        if (opacityRow)
        {
            divide(opacityRow, shapeRow ? shapeRow : partRow);
        }
        if (shapeRow)
        {
            divide(shapeRow, partRow);
            std::copy_n(shapeRow, count, row);
            kernel.clamp(shapeRow, row, 0.0f, 1.0f, count);
        }
    }
    memory.release(mark);
}

void PDFRasterImageStripSource::addObject(const QRect& bounds) const
{
    if (m_paintSource)
    {
        m_paintSource->addObject(bounds);
    }
    visitStrips(getOriented(bounds), QPointF(), [](const Strip& strip, const QRect& pixels) { strip.source->addObject(pixels); });
}

void PDFRasterImageStripSource::finishObjects(PDFRasterPreparation& preparation) const
{
    std::for_each(m_strips.cbegin(), m_strips.cend(), [&preparation](const Strip& strip) { strip.source->finishObjects(preparation); });
}

void PDFRasterImageStripSource::getRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    using Mark = PDFGraphicsKernelMemory::Mark;
    using Helper = PDFRasterImageHelper;

    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const Mark mark = memory.getMark();
    const int count = Helper::getPaddedCount(rows.area.width());
    const int height = rows.area.height();

    // The left side of the area is a multiple of 16 in both axes
    Sums sums;
    sums.area = rows.area;
    int skippedCount = 0;
    if (m_isTransposed)
    {
        skippedCount = rows.area.top() & (Helper::KERNEL_COUNT - 1);
        sums.area = QRect(rows.area.top() - skippedCount, rows.area.left(), height + skippedCount, count);
    }
    sums.rowLength = m_isTransposed ? Helper::getPaddedCount(sums.area.width()) : rows.rowLength;

    // The sums are in the target, unless they are transposed. The shape of stencil masks painted by a pattern is multiplied by that of the pattern.
    const auto takeSum = [&](float* target) { return m_isTransposed && target ? memory.takeFloats(Mark(sums.rowLength) * Mark(sums.area.height())) : target; };
    float* shape = m_paintSource ? memory.takeFloats(Mark(rows.rowLength) * Mark(height)) : rows.shape;
    float* opacity = m_hasOpacity ? rows.opacity : nullptr;
    sums.part = memory.takeFloats(Mark(sums.rowLength) * Mark(sums.area.height()));
    sums.shape = takeSum(shape);
    sums.opacity = takeSum(opacity);
    for (size_t i = 0; i < COLOR_COUNT; ++i)
    {
        sums.colors[i] = m_paintSource ? nullptr : takeSum(rows.colors[i]);
    }
    getSums(sums, m_isTransposed ? QPointF(rows.offset.y(), rows.offset.x()) : rows.offset, renderer);

    if (m_isTransposed)
    {
        const auto copy = [&](float* target, const float* source)
        {
            if (source)
            {
                copyTransposed(target, rows.rowLength, source + skippedCount, sums.rowLength, count, height);
            }
        };
        copy(shape, sums.shape);
        copy(opacity, sums.opacity);
        for (size_t i = 0; i < COLOR_COUNT; ++i)
        {
            copy(rows.colors[i], sums.colors[i]);
        }
    }
    if (m_paintSource)
    {
        Helper::paintByStencil(*m_paintSource, rows, shape, rows.rowLength, renderer);
    }
    memory.release(mark);
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageFactory
// ---------------------------------------------------------------------------------------------------------------------

std::shared_ptr<const PDFRasterSource> PDFRasterImageFactory::createSource(const PDFRasterSourceFactory::Request& request)
{
    const PDFRasterItem& item = *request.item;
    if (item.image < 0 || size_t(item.image) >= request.scene->images.size())
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("An image is not valid."));
        return nullptr;
    }

    if (!request.strips.empty())
    {
        const std::shared_ptr<const PDFRasterImageStripSource> strips = std::make_shared<const PDFRasterImageStripSource>(request);
        return strips->isComplete() ? strips : nullptr;
    }

    const std::shared_ptr<const PDFRasterImageSource> source = std::make_shared<const PDFRasterImageSource>(request, item.matrix * request.settings->toDevice);
    return source->isComplete() ? source : nullptr;
}

PDFRasterShape PDFRasterImageFactory::createShape(const QTransform& toDevice, const QRect& page, const PDFRasterClips& clips, int& clip)
{
    if (!PDFRasterImageSampler::isInvertible(toDevice))
    {
        return PDFRasterShape();
    }

    const QRectF unitSquare(0.0, 0.0, 1.0, 1.0);
    if (PDFRasterImageSampler::getDirection(toDevice) == PDFRasterImageSampler::Direction::Other)
    {
        PDFRasterShape shape = PDFRasterImageHelper::createRectangle(unitSquare, toDevice, page);
        clip = clip != 0 && clips.intersect(&shape, clip) ? 0 : clip;
        return shape;
    }

    const QRectF box = toDevice.mapRect(unitSquare);
    if (clip != 0)
    {
        PDFRasterShape shape = PDFRasterShape::createRectangle(box, page);
        if (clips.intersect(&shape, clip) && (shape.isEmpty() || shape.isRectangle()))
        {
            clip = 0;
            return shape.isEmpty() ? shape : PDFRasterShape::createRectangle(getPaintedArea(createArea(shape.getBox()), QPointF()), page);
        }
    }

    PDFRasterShape shape = PDFRasterShape::createRectangle(getPaintedArea(createArea(box), QPointF()), page);
    clip = clip != 0 && clips.intersect(&shape, clip) ? 0 : clip;
    return shape;
}

PDFRasterImageArea PDFRasterImageFactory::createArea(const QRectF& box)
{
    PDFRasterImageArea area;
    area.box = box;
    area.firstRight = box.right();
    area.lastLeft = box.left();
    area.firstBottom = box.bottom();
    area.lastTop = box.top();
    return area;
}

QRectF PDFRasterImageFactory::getPaintedArea(const PDFRasterImageArea& area, const QPointF& offset)
{
    using Helper = PDFRasterImageHelper;

    const QRectF box = area.box.translated(offset);
    const std::optional<QRectF> cell = area.cell ? std::optional<QRectF>(area.cell->translated(offset)) : std::nullopt;
    const auto getSides = [](const Helper::Sides& sides, const Helper::Sides& cellSides, double firstEnd, double lastBegin)
    {
        // An image at a side that is wholly out of the rounded sides must not disappear
        const Helper::Sides rounded = Helper::getRoundedSides(sides, cellSides);
        return Helper::Sides(firstEnd <= rounded.first + Helper::SIDE_TOLERANCE ? sides.first : rounded.first, lastBegin >= rounded.second - Helper::SIDE_TOLERANCE ? sides.second : rounded.second);
    };
    const Helper::Sides columns = getSides(Helper::Sides(box.left(), box.right()), Helper::getCellColumns(cell), area.firstRight + offset.x(), area.lastLeft + offset.x());
    const Helper::Sides rows = getSides(Helper::Sides(box.top(), box.bottom()), Helper::getCellRows(cell), area.firstBottom + offset.y(), area.lastTop + offset.y());
    const QRectF rounded(QPointF(columns.first, rows.first), QPointF(columns.second, rows.second));
    return cell ? rounded.intersected(*cell) : rounded;
}

std::optional<QRectF> PDFRasterImageFactory::getParallelBox(const QTransform& toDevice)
{
    const bool isParallel = PDFRasterImageSampler::isInvertible(toDevice) && PDFRasterImageSampler::getDirection(toDevice) != PDFRasterImageSampler::Direction::Other;
    return isParallel ? std::optional<QRectF>(toDevice.mapRect(QRectF(0.0, 0.0, 1.0, 1.0))) : std::nullopt;
}

PDFRasterShape PDFRasterImageFactory::createExactShape(const QTransform& toDevice, const QRect& page)
{
    return PDFRasterImageSampler::isInvertible(toDevice) ? PDFRasterImageHelper::createRectangle(QRectF(0.0, 0.0, 1.0, 1.0), toDevice, page) : PDFRasterShape();
}

}   // namespace pdf
