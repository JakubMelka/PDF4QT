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

    /// The nearest side of a pixel, a middle of a pixel to the right. A small error of the matrix must not divide two strips.
    static double getRoundedSide(double side)
    {
        constexpr double TOLERANCE = 1e-6;
        return std::floor(side + 0.5 + TOLERANCE);
    }

    /// Rounds the sides, unless nothing would be left
    static std::pair<double, double> getRoundedSides(double begin, double end)
    {
        return isMiddleInside(begin, end) ? std::pair<double, double>(getRoundedSide(begin), getRoundedSide(end)) : std::pair<double, double>(begin, end);
    }

    /// Contains the interval the middle of a pixel?
    static bool isMiddleInside(double begin, double end) { return getRoundedSide(begin) < getRoundedSide(end); }

    /// The area of an image parallel to the axes, else nothing
    static std::optional<QRectF> getParallelBox(const QTransform& toDevice)
    {
        const bool isParallel = PDFRasterImageSampler::isInvertible(toDevice) && PDFRasterImageSampler::getDirection(toDevice) != PDFRasterImageSampler::Direction::Other;
        return isParallel ? std::optional<QRectF>(toDevice.mapRect(QRectF(0.0, 0.0, 1.0, 1.0))) : std::nullopt;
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

    static PDFRasterShape createRoundedRectangle(const QRectF& box, const QRect& page)
    {
        const std::pair<double, double> x = getRoundedSides(box.left(), box.right());
        const std::pair<double, double> y = getRoundedSides(box.top(), box.bottom());
        return createRectangle(QRectF(QPointF(x.first, y.first), QPointF(x.second, y.second)), QTransform(), page);
    }
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageSampler
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterImageSampler::Direction PDFRasterImageSampler::getDirection(const QTransform& toDevice)
{
    if (std::max(std::abs(toDevice.m12()), std::abs(toDevice.m21())) < PARALLEL_TOLERANCE)
    {
        return Direction::Rows;
    }
    return std::max(std::abs(toDevice.m11()), std::abs(toDevice.m22())) < PARALLEL_TOLERANCE ? Direction::Columns : Direction::Other;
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

PDFImageAxis PDFRasterImageSampler::createPixelAxis(const Axis& axis, double extent, int planeScale) const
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

void PDFRasterImageSampler::getPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    switch (m_direction)
    {
        case Direction::Rows:
            getRowPixels(area, count, targets, weights, memory);
            break;
        case Direction::Columns:
            getColumnPixels(area, count, targets, weights, memory);
            break;
        case Direction::Other:
            getOtherPixels(area, count, targets, weights, memory);
            break;
    }
    memory.release(mark);
    PDFDecodedImagePlane::finishRow(targets, m_plane->getComponentCount(), weights, count * area.height(), memory);
}

void PDFRasterImageSampler::getRowPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    const PDFImageAxis axisX = createPixelAxis(m_x, m_plane->getWidth(), m_plane->getScaleX());
    const PDFImageAxis axisY = createPixelAxis(m_y, m_plane->getHeight(), m_plane->getScaleY());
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

void PDFRasterImageSampler::getColumnPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    // A row of the image is a column of the device
    const PDFImageAxis axisX = createPixelAxis(m_x, m_plane->getWidth(), m_plane->getScaleX());
    const PDFImageAxis axisY = createPixelAxis(m_y, m_plane->getHeight(), m_plane->getScaleY());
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

void PDFRasterImageSampler::getOtherPixels(const QRect& area, int count, float* const* targets, float* weights, PDFGraphicsKernelMemory& memory) const
{
    using Mode = PDFImageAxis::Mode;

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const QRect pixels(area.topLeft(), QSize(count, area.height()));
    const Range rangeX = getCellRange(m_x, pixels);
    const Range rangeY = getCellRange(m_y, pixels);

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
    PDFDecodedImagePlane::Columns columns = m_plane->createColumns(createCellAxis(m_x, m_plane->getWidth()), rangeX.begin, stride, memory);
    const PDFImageAxis axisY = createCellAxis(m_y, m_plane->getHeight());
    PDFImageFilter filterY = axisY.createFilter(rangeY.begin, PDFRasterImageHelper::KERNEL_COUNT, memory);
    for (int y = 0; y < rangeY.count; ++y)
    {
        const int filterRow = y % PDFRasterImageHelper::KERNEL_COUNT;
        if (filterRow == 0)
        {
            axisY.updateFilter(filterY, rangeY.begin + y);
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
    const bool isSmoothX = m_x.mode != Mode::Nearest && m_x.cellCount > 1;
    const bool isSmoothY = m_y.mode != Mode::Nearest && m_y.cellCount > 1;
    const auto getPositions = [&kernel, &area, count](const Axis& axis, bool isSmooth, int y, int* indices, float* fractions)
    {
        // In the middle of the pixel; the middle of a cell is at a half too
        const double start = (axis.origin + axis.stepX * 0.5 + axis.stepY * (y + 0.5)) * axis.scale - (isSmooth ? 0.5 : 0.0);
        const int last = axis.cellCount - 1;
        kernel.imagePositions(indices, fractions, start, axis.stepX * axis.scale, area.left(), last, isSmooth ? last - 1 : last, count);
    };
    for (int y = 0; y < area.height(); ++y)
    {
        getPositions(m_x, isSmoothX, area.top() + y, index, fractionX);
        getPositions(m_y, isSmoothY, area.top() + y, rowIndex, fractionY);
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
    virtual qint64 getWork(const QRect& bounds) const override { return qint64(bounds.width()) * bounds.height() * m_pixelWork + (m_paintSource ? m_paintSource->getWork(bounds) : 0); }
    virtual qint64 getLimitedWork(const QRect& bounds) const override { return m_paintSource ? m_paintSource->getLimitedWork(bounds) : 0; }
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

private:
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

    void getPaintRows(const Rows& rows, const Region& region, const float* mask, PDFTileRenderer& renderer) const;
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
    std::optional<PDFRasterObjectColorConversion> m_conversion;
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

    const PDFRasterState& state = request.item->state;
    const PDFColorSpacePointer& colorSpace = m_image->getSampleColorSpace();
    m_conversion.emplace(colorSpace, request.groupColors, PDFRasterConversionMode(state.renderingIntent, state.blackPointCompensation));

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
}

PDFRasterComponents::Mask PDFRasterImageSource::getComponents() const
{
    if (m_paintSource)
    {
        return m_paintSource->getComponents();
    }
    return m_conversion ? m_conversion->getComponents() : 0;
}

QRect PDFRasterImageSource::getBounds() const
{
    if (m_paintSource)
    {
        return m_paintSource->getBounds();
    }

    // The colorant /None paints nothing (8.6.6.4)
    return m_conversion && !m_conversion->isPainted() ? QRect() : PDFRasterSource::getBounds();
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
        size += (2 * componentCount + 1 + std::popcount(m_conversion->getComponents())) * planeSize + PDFRasterImageHelper::getRowSize(componentCount * pixelCount);
        innerSize = std::max({ innerSize, m_colors->getMemorySize(tileSize), m_conversion->getMemorySize(pixelCount) });
    }
    if (m_paintSource)
    {
        innerSize = std::max(innerSize, m_paintSource->getMemorySize(tileSize));
    }
    return size + innerSize;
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
        m_mask->getPixels(region.area, region.count, &mask, nullptr, memory);
        if (!m_paintSource && mask != target)
        {
            copyRows(target, rows.rowLength, mask, region.count, region.area.height());
        }
    }

    if (m_paintSource)
    {
        getPaintRows(rows, region, mask, renderer);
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

void PDFRasterImageSource::getPaintRows(const Rows& rows, const Region& region, const float* mask, PDFTileRenderer& renderer) const
{
    // The shape and the alpha of the pattern times the stencil
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const bool hasPaintShape = m_paintSource->hasShape();
    Rows paintRows = rows;
    paintRows.shape = hasPaintShape ? rows.shape : nullptr;
    m_paintSource->getRows(paintRows, renderer);
    if (!hasPaintShape)
    {
        copyRows(rows.shape, rows.rowLength, mask, region.count, region.area.height());
    }
    for (float* plane : { hasPaintShape ? rows.shape : nullptr, rows.alpha })
    {
        for (int y = 0; plane && y < region.area.height(); ++y)
        {
            kernel.multiplyBy(plane + qsizetype(y) * rows.rowLength, mask + qsizetype(y) * region.count, region.count);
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

    // The nearest sample has its own color, whatever its weight is
    const bool isWeighted = m_isColorKey || (m_colors->getPlane()->isWeighted() && !m_colors->isNearest());
    float* weights = isWeighted ? takePlane() : nullptr;
    m_colors->getPixels(region.area, region.count, values.data(), weights, memory);
    if (m_isColorKey)
    {
        copyRows(rows.shape, rows.rowLength, weights, region.count, region.area.height());
    }

    for (size_t i = 0; i < componentCount; ++i)
    {
        const Component& component = m_components[i];
        decoded[i] = values[i];
        if (component.offset == 0.0f && component.factor == 1.0f && !m_hasMatte)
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
            applyLinear(values[i], plane, component.minimum, component.length, pixelCount);
            decoded[i] = values[i];
            memory.release(mark);
        }
    }

    float* colors = memory.takeFloats(PDFGraphicsKernelMemory::Mark(pixelCount) * componentCount);
    kernel.interleave(colors, decoded.data(), int(componentCount), 1.0f, pixelCount);
    std::array<float*, PDFRasterComponents::MAXIMUM> planes = { };
    for (size_t i = 0; i < planes.size(); ++i)
    {
        planes[i] = rows.colors[i] && !region.isContinuous ? takePlane() : rows.colors[i];
    }
    m_conversion->convert(colors, planes.data(), pixelCount, memory);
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

bool PDFRasterImageStrips::isEqual(const PDFRasterItem& item) const
{
    // Each strip can have a clip by its own outline, the clips are checked by the draw list
    PDFRasterState state = item.state;
    state.clip = m_first->state.clip;
    if (item.type != m_first->type || !(state == m_first->state))
    {
        return false;
    }
    if (item.type == PDFRasterItem::Type::StencilMask)
    {
        return item.fill.colorSpace == m_first->fill.colorSpace && item.fill.color == m_first->fill.color && item.fill.isDefaultCmyk == m_first->fill.isDefaultCmyk;
    }
    if (!m_settings.isOverprintUsed || !item.state.overprint.overprintFilling)
    {
        return true;
    }

    // With the overprint the kept components have to be the same
    const auto getSpace = [this](const PDFRasterItem& image) { return m_scene.images[size_t(image.image)]->getSampleColorSpace()->getColorSpace(); };
    const PDFAbstractColorSpace::ColorSpace space = getSpace(item);
    const bool isDevice = space == PDFAbstractColorSpace::ColorSpace::DeviceGray || space == PDFAbstractColorSpace::ColorSpace::DeviceRGB || space == PDFAbstractColorSpace::ColorSpace::DeviceCMYK;
    return isDevice && space == getSpace(*m_first);
}

bool PDFRasterImageStrips::join(const QRectF& box, Axis axis)
{
    // The numbers of the matrices are rounded by the producers. The common side is not found by a distance, which is a large part of a strip.
    constexpr double TOLERANCE = 0.05;
    constexpr double RELATIVE_TOLERANCE = 0.25;
    using Sides = std::pair<double, double>;
    const auto getRows = [](const QRectF& rectangle) { return Sides(rectangle.top(), rectangle.bottom()); };
    const auto getColumns = [](const QRectF& rectangle) { return Sides(rectangle.left(), rectangle.right()); };
    const bool isRowAxis = axis == Axis::Row;
    const Sides last = isRowAxis ? getRows(m_last) : getColumns(m_last);
    const Sides next = isRowAxis ? getRows(box) : getColumns(box);
    const Sides common = isRowAxis ? getColumns(m_box) : getRows(m_box);
    const Sides nextCommon = isRowAxis ? getColumns(box) : getRows(box);
    const double tolerance = std::min(TOLERANCE, RELATIVE_TOLERANCE * std::min(last.second - last.first, next.second - next.first));
    if (std::max(std::abs(common.first - nextCommon.first), std::abs(common.second - nextCommon.second)) >= TOLERANCE)
    {
        return false;
    }

    const bool isBehind = std::abs(next.first - last.second) < tolerance;
    const bool isBefore = std::abs(next.second - last.first) < tolerance;
    if (m_axis == Axis::Unknown ? !isBehind && !isBefore : !(m_isReversed ? isBefore : isBehind))
    {
        return false;
    }
    m_isReversed = m_axis == Axis::Unknown ? isBefore : m_isReversed;
    m_axis = axis;
    return true;
}

bool PDFRasterImageStrips::add(const PDFRasterItem& item)
{
    using Helper = PDFRasterImageHelper;

    const bool isImage = item.type == PDFRasterItem::Type::Image && item.image >= 0 && size_t(item.image) < m_scene.images.size() && m_scene.images[size_t(item.image)]->getMaskType() == PDFDecodedImage::MaskType::None;
    const bool isStencil = item.type == PDFRasterItem::Type::StencilMask && item.fill.type == PDFRasterPaint::Type::Color;
    const std::optional<QRectF> box = isImage || isStencil ? Helper::getParallelBox(item.matrix * m_settings.toDevice) : std::nullopt;
    if (!box)
    {
        return false;
    }
    if (m_first && (!isEqual(item) || !((m_axis != Axis::Column && join(*box, Axis::Row)) || (m_axis != Axis::Row && join(*box, Axis::Column)))))
    {
        return false;
    }

    m_isThinRow = (m_isThinRow || !Helper::isMiddleInside(box->top(), box->bottom())) && m_axis != Axis::Column;
    m_isThinColumn = (m_isThinColumn || !Helper::isMiddleInside(box->left(), box->right())) && m_axis != Axis::Row;
    m_box = m_first ? m_box.united(*box) : *box;
    m_firstBox = m_first ? m_firstBox : *box;
    m_last = *box;
    m_first = m_first ? m_first : &item;
    return true;
}

QRectF PDFRasterImageStrips::getBox() const
{
    using Helper = PDFRasterImageHelper;

    std::pair<double, double> rows = Helper::getRoundedSides(m_box.top(), m_box.bottom());
    std::pair<double, double> columns = Helper::getRoundedSides(m_box.left(), m_box.right());
    const QRectF& before = m_isReversed ? m_last : m_firstBox;
    const QRectF& behind = m_isReversed ? m_firstBox : m_last;
    constexpr double TOLERANCE = 1e-6;
    if (m_axis == Axis::Row)
    {
        rows.first = before.bottom() <= rows.first + TOLERANCE ? m_box.top() : rows.first;
        rows.second = behind.top() >= rows.second - TOLERANCE ? m_box.bottom() : rows.second;
    }
    else
    {
        columns.first = before.right() <= columns.first + TOLERANCE ? m_box.left() : columns.first;
        columns.second = behind.left() >= columns.second - TOLERANCE ? m_box.right() : columns.second;
    }
    return QRectF(QPointF(columns.first, rows.first), QPointF(columns.second, rows.second));
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterImageStripSource
// ---------------------------------------------------------------------------------------------------------------------

/// Joined images as one source: a pixel is the mean of the strips by their parts in it
class PDFRasterImageStripSource : public PDFRasterSource
{
public:
    explicit PDFRasterImageStripSource(const PDFRasterSourceFactory::Request& request);

    /// False for a canceled operation
    bool isComplete() const { return m_isComplete; }

    virtual PDFRasterComponents::Mask getComponents() const override { return m_components; }
    virtual PDFRasterComponents::Mask getPaintedComponents() const override { return m_strips.front().source->getPaintedComponents(); }
    virtual bool hasShape() const override { return m_hasShape; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return false; }
    virtual qint64 getWork(const QRect& bounds) const override;
    virtual qint64 getLimitedWork(const QRect& bounds) const override { Q_UNUSED(bounds); return 0; }
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

private:
    struct Strip
    {
        std::shared_ptr<const PDFRasterImageSource> source;
        double begin = 0.0;         ///< Sides on the device
        double end = 0.0;
    };

    /// Pixels touched by a strip between the two pixels
    static std::pair<int, int> getPixels(const Strip& strip, int begin, int end) { return { std::max(int(std::floor(std::max(strip.begin, double(begin)))), begin), std::min(int(std::ceil(std::min(strip.end, double(end)))), end) }; }

    /// Calls the function for the strips that touch the pixels
    template<typename Function>
    void visitStrips(int begin, int end, Function function) const;

    std::vector<Strip> m_strips;    ///< Sorted by their beginning
    double m_maximumLength = 0.0;
    bool m_isRow = true;
    bool m_hasShape = false;
    bool m_isComplete = true;
    PDFRasterComponents::Mask m_components = 0;
};

PDFRasterImageStripSource::PDFRasterImageStripSource(const PDFRasterSourceFactory::Request& request)
{
    PDFRasterImageStrips strips(*request.scene, *request.settings);
    std::for_each(request.strips.cbegin(), request.strips.cend(), [&strips](const PDFRasterItem* item) { strips.add(*item); });
    m_isRow = strips.isRow();
    m_strips.reserve(request.strips.size());
    PDFRasterSourceFactory::Request stripRequest = request;
    stripRequest.strips.clear();
    for (const PDFRasterItem* item : request.strips)
    {
        const QTransform toDevice = item->matrix * request.settings->toDevice;
        const QRectF box = toDevice.mapRect(QRectF(0.0, 0.0, 1.0, 1.0));
        stripRequest.item = item;
        Strip strip;
        strip.source = std::make_shared<const PDFRasterImageSource>(stripRequest, toDevice);
        strip.begin = m_isRow ? box.top() : box.left();
        strip.end = m_isRow ? box.bottom() : box.right();
        m_isComplete = m_isComplete && strip.source->isComplete();
        m_hasShape = m_hasShape || strip.source->hasShape();
        m_components |= strip.source->getComponents();
        m_maximumLength = std::max(m_maximumLength, strip.end - strip.begin);
        m_strips.push_back(std::move(strip));
    }
    std::stable_sort(m_strips.begin(), m_strips.end(), [](const Strip& first, const Strip& second) { return first.begin < second.begin; });
}

template<typename Function>
void PDFRasterImageStripSource::visitStrips(int begin, int end, Function function) const
{
    // A strip that ends in the pixels begins at most the longest one before them
    const double first = begin - m_maximumLength;
    auto it = std::partition_point(m_strips.cbegin(), m_strips.cend(), [first](const Strip& strip) { return strip.begin < first; });
    for (; it != m_strips.cend() && it->begin < end; ++it)
    {
        const std::pair<int, int> pixels = getPixels(*it, begin, end);
        if (it->end > begin && pixels.first < pixels.second)
        {
            function(*it, pixels.first, pixels.second);
        }
    }
}

qint64 PDFRasterImageStripSource::getWork(const QRect& bounds) const
{
    qint64 work = 0;
    visitStrips(m_isRow ? bounds.top() : bounds.left(), m_isRow ? bounds.top() + bounds.height() : bounds.left() + bounds.width(), [&](const Strip& strip, int first, int last)
    {
        work += strip.source->getWork(m_isRow ? QRect(bounds.left(), first, bounds.width(), last - first) : QRect(first, bounds.top(), last - first, bounds.height()));
    });
    return work;
}

qint64 PDFRasterImageStripSource::getMemorySize(int tileSize) const
{
    // The colors and the shape of a strip, the parts of the strips and their sums
    qint64 size = 0;
    for (const Strip& strip : m_strips)
    {
        size = std::max(size, strip.source->getMemorySize(tileSize));
    }
    return size + (std::popcount(m_components) + 1) * PDFRasterImageHelper::getRowSize(qint64(tileSize) * tileSize) + 2 * PDFRasterImageHelper::getRowSize(tileSize);
}

void PDFRasterImageStripSource::getRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    using Mark = PDFGraphicsKernelMemory::Mark;

    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const Mark mark = memory.getMark();
    const int count = PDFRasterImageHelper::getPaddedCount(rows.area.width());
    const int height = rows.area.height();
    const int sideCount = m_isRow ? height : count;
    float* parts = memory.takeFloats(Mark(count));
    float* sums = memory.takeFloats(Mark(sideCount));
    std::fill_n(sums, sideCount, 0.0f);

    // Planes of the target and of a strip
    constexpr size_t PLANE_COUNT = size_t(PDFRasterComponents::MAXIMUM) + 1;
    constexpr size_t SHAPE = PLANE_COUNT - 1;
    std::array<float*, PLANE_COUNT> targets = { };
    std::array<float*, PLANE_COUNT> planes = { };
    for (size_t i = 0; i < PLANE_COUNT; ++i)
    {
        targets[i] = i == SHAPE ? rows.shape : rows.colors[i];
        planes[i] = targets[i] ? memory.takeFloats(Mark(count) * Mark(height)) : nullptr;
        for (int y = 0; y < height && targets[i]; ++y)
        {
            kernel.fill(targets[i] + qsizetype(y) * rows.rowLength, 0.0f, count);
        }
    }

    const int origin = m_isRow ? rows.area.top() : rows.area.left();
    visitStrips(origin, origin + sideCount, [&](const Strip& strip, int first, int last)
    {
        // The left side of an area is a multiple of 16
        const int begin = m_isRow ? first : origin + (first - origin) / PDFRasterImageHelper::KERNEL_COUNT * PDFRasterImageHelper::KERNEL_COUNT;
        Rows stripRows;
        stripRows.area = m_isRow ? QRect(rows.area.left(), first, rows.area.width(), last - first) : QRect(begin, rows.area.top(), last - begin, height);
        stripRows.rowLength = PDFRasterImageHelper::getPaddedCount(stripRows.area.width());
        const PDFRasterComponents::Mask components = strip.source->getComponents();
        std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
        for (size_t i = 0; i < colors.size(); ++i)
        {
            colors[i] = (components >> i) & 1 ? planes[i] : nullptr;
        }
        stripRows.colors = colors.data();
        stripRows.shape = planes[SHAPE];
        strip.source->getRows(stripRows, renderer);

        const auto getPart = [&strip](int pixel) { return float(std::max(std::min(strip.end, pixel + 1.0) - std::max(strip.begin, double(pixel)), 0.0)); };
        std::fill_n(parts, stripRows.rowLength, 0.0f);
        for (int pixel = first; pixel < last; ++pixel)
        {
            const float part = getPart(pixel);
            sums[pixel - origin] += part;
            parts[m_isRow ? 0 : pixel - begin] = part;
        }
        for (size_t i = 0; i < PLANE_COUNT; ++i)
        {
            if (!targets[i] || (i != SHAPE && !colors[i]))
            {
                continue;
            }
            for (int y = 0; y < stripRows.area.height(); ++y)
            {
                float* plane = planes[i] + qsizetype(y) * stripRows.rowLength;
                float* target = targets[i] + qsizetype(stripRows.area.top() - rows.area.top() + y) * rows.rowLength + (stripRows.area.left() - rows.area.left());
                if (!m_isRow)
                {
                    kernel.multiplyBy(plane, parts, stripRows.rowLength);
                }
                kernel.addScaled(target, plane, m_isRow ? getPart(first + y) : 1.0f, stripRows.rowLength);
            }
        }
    });

    // The mean. A side of the joined images is rounded, so the pixels at the sides are only partly under the strips.
    for (size_t i = 0; i < PLANE_COUNT; ++i)
    {
        for (int y = 0; y < height && targets[i]; ++y)
        {
            for (int x = 0; x < count && (y == 0 || m_isRow); ++x)
            {
                const float sum = sums[m_isRow ? y : x];
                parts[x] = sum > 0.0f ? 1.0f / sum : 0.0f;
            }
            kernel.multiplyBy(targets[i] + qsizetype(y) * rows.rowLength, parts, count);
        }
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
        PDFRasterShape shape = PDFRasterImageHelper::createRectangle(box, QTransform(), page);
        if (clips.intersect(&shape, clip) && (shape.isEmpty() || shape.isRectangle()))
        {
            clip = 0;
            return shape.isEmpty() ? shape : PDFRasterImageHelper::createRoundedRectangle(shape.getBox(), page);
        }
    }

    PDFRasterShape shape = PDFRasterImageHelper::createRoundedRectangle(box, page);
    clip = clip != 0 && clips.intersect(&shape, clip) ? 0 : clip;
    return shape;
}

PDFRasterShape PDFRasterImageFactory::createExactShape(const QTransform& toDevice, const QRect& page)
{
    return PDFRasterImageSampler::isInvertible(toDevice) ? PDFRasterImageHelper::createRectangle(QRectF(0.0, 0.0, 1.0, 1.0), toDevice, page) : PDFRasterShape();
}

}   // namespace pdf
