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

#include "pdfrasterpattern.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfrastersink.h"
#include "pdftilerenderer.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace pdf
{

/// Places of the cells of a tiling pattern in the pixels (8.7.3.1). The cell [column, row] is the cell [0, 0] moved by a vector, which depends only
/// on the two numbers. If only the rows of the pattern have no common area, its axes are swapped: the columns are the rows of the lattice then. The order of
/// the cells with a common area stays.
class PDFRasterLattice
{
public:
    /// \param tiling Pattern with a positive size of the cell and positive steps
    /// \param patternToDevice From the space of the pattern to the pixels
    explicit PDFRasterLattice(const PDFRasterTiling& tiling, const QTransform& patternToDevice);

    /// Pixels, whose repetition covers the whole plane: the pixel [x, y] is the same as [x - shift * n, y - height * n] and [x + width, y]
    struct Period
    {
        int width = 0;
        int height = 0;
        int shift = 0;
    };

    /// Are all numbers finite and has the cell an area?
    bool isValid() const { return m_isValid; }

    /// Finds the period, if the cells come to whole pixels after a few steps. The places are adjusted to it then: they differ by less than
    /// MAXIMUM_ERROR in the area.
    /// \param area Pixels where the cells are drawn
    /// \param maximumSize Largest width and height
    std::optional<Period> findPeriod(const QRect& area, int maximumSize);

    /// The vector from the cell [0, 0] to the cell
    QPointF getOffset(qint64 column, qint64 row) const;

    /// Box of the cell [0, 0]
    const QRectF& getDeviceBox() const { return m_deviceBox; }

    /// Which cells have a common area? A narrow strip (\sa isDisjoint) is not one.
    enum class Overlap
    {
        None,           ///< No cells
        Rows,           ///< Only those of different rows
        Everything
    };

    Overlap getOverlap() const { return m_overlap; }

    /// Is there a narrow common strip of the cells that have no common area?
    bool hasStrip() const { return m_hasStrip; }

    /// Estimated number of the cells in the area, from the area where the corner of such a cell can be
    double getCellCount(const QSizeF& area) const;

    /// Mean number of the cells for one pixel
    double getCellDensity() const { return 1.0 / std::abs(getCross(m_column.vector, m_row.vector)); }

    /// Calls the function (column, row, pixels of the cell in the area) for all the cells that can touch the pixels, always in the same order. It ends
    /// when the function returns false.
    /// \param offset The lattice is moved by this vector
    template<typename Function>
    void forEachCell(const QRect& area, const QPointF& offset, const Function& function) const;

private:
    static constexpr double MAXIMUM_ERROR = 1e-6;

    /// The widest strip that is not a common area, in pixels, and as a part of the step of the cells smaller than a pixel. If the next cell begins at
    /// the part f of a pixel and the strip has the width s, then cells painted over each other cover 1 - f * (1 - f - s) of it: a line up to 1/4
    /// lighter, for the most ((1 - s) / 2)^2. The sum of the cells is larger by the part s at most, which is less up to s = 0.17. Where the strips of
    /// both directions meet, it is (1 + s)^2.
    static constexpr double MAXIMUM_STRIP = 0.125;

    /// A smaller strip, as a part of the step, comes from the arithmetic and is not visible
    static constexpr double ROUNDING = 1e-9;

    /// Most steps, after which a cell is at whole pixels
    static constexpr int MAXIMUM_STEPS = 16;

    /// Steps in one direction
    struct Step
    {
        QPointF vector;             ///< Of one step
        int count = 0;              ///< Steps to whole pixels, 0 = not known
        QPoint whole;               ///< Of these steps

        QPointF getOffset(qint64 index) const;
        bool findWhole(double maximumIndex);
    };

    static double getCross(const QPointF& first, const QPointF& second) { return first.x() * second.y() - first.y() * second.x(); }

    /// Have the cells beside each other no common area, or only a narrow strip? The numbers of a document are rounded, so a box can be larger than
    /// the step by 0.001 or 0.01. The answer depends only on the pattern and its matrix without the translation.
    /// \param size Size of the box in the direction of the step
    /// \param step The step
    /// \param vector Pixels of the unit in this direction
    /// \param otherVector Pixels of the unit in the direction of the common side
    static bool isDisjoint(double size, double step, const QPointF& vector, const QPointF& otherVector);

    QRectF m_box;
    double m_xStep = 0.0;
    double m_yStep = 0.0;
    QTransform m_toPattern;
    QRectF m_deviceBox;
    QPointF m_width;                ///< Sides of the cell
    QPointF m_height;
    Step m_column;
    Step m_row;
    bool m_isValid = false;
    Overlap m_overlap = Overlap::Everything;
    bool m_hasStrip = false;
};

bool PDFRasterLattice::isDisjoint(double size, double step, const QPointF& vector, const QPointF& otherVector)
{
    // The distance of two parallel sides in the pixels, the cells can be turned and skewed
    const double scale = std::abs(getCross(vector, otherVector)) / std::hypot(otherVector.x(), otherVector.y());
    return (size - step) * scale <= MAXIMUM_STRIP * std::min(step * scale, 1.0);
}

PDFRasterLattice::PDFRasterLattice(const PDFRasterTiling& tiling, const QTransform& patternToDevice) :
    m_box(tiling.boundingBox),
    m_xStep(tiling.xStep),
    m_yStep(tiling.yStep)
{
    const QPointF xUnit(patternToDevice.m11(), patternToDevice.m12());
    const QPointF yUnit(patternToDevice.m21(), patternToDevice.m22());
    const bool isRowDisjoint = isDisjoint(m_box.width(), m_xStep, xUnit, yUnit);
    const bool isColumnDisjoint = isDisjoint(m_box.height(), m_yStep, yUnit, xUnit);
    m_overlap = isRowDisjoint && isColumnDisjoint ? Overlap::None : isRowDisjoint || isColumnDisjoint ? Overlap::Rows : Overlap::Everything;
    m_hasStrip = (isRowDisjoint && m_box.width() > m_xStep * (1.0 + ROUNDING)) || (isColumnDisjoint && m_box.height() > m_yStep * (1.0 + ROUNDING));
    QTransform toDevice = patternToDevice;
    if (isColumnDisjoint && !isRowDisjoint)
    {
        m_box = QRectF(m_box.top(), m_box.left(), m_box.height(), m_box.width());
        std::swap(m_xStep, m_yStep);
        toDevice = QTransform(0.0, 1.0, 1.0, 0.0, 0.0, 0.0) * patternToDevice;
    }

    const QPointF xVector(toDevice.m11(), toDevice.m12());
    const QPointF yVector(toDevice.m21(), toDevice.m22());
    m_width = xVector * m_box.width();
    m_height = yVector * m_box.height();
    m_column.vector = xVector * m_xStep;
    m_row.vector = yVector * m_yStep;
    m_deviceBox = toDevice.mapRect(m_box);

    bool isInvertible = false;
    m_toPattern = toDevice.inverted(&isInvertible);
    const double area = std::abs(getCross(m_column.vector, m_row.vector));
    const double sum = m_deviceBox.left() + m_deviceBox.top() + m_deviceBox.right() + m_deviceBox.bottom() + m_toPattern.dx() + m_toPattern.dy();
    m_isValid = isInvertible && std::isfinite(sum) && std::isfinite(1.0 / area) && area > 0.0 && std::isfinite(area) && m_box.width() > 0.0 && m_box.height() > 0.0;
}

QPointF PDFRasterLattice::Step::getOffset(qint64 index) const
{
    if (count == 0)
    {
        return vector * double(index);
    }
    const qint64 rest = ((index % count) + count) % count;
    const qint64 wholeCount = (index - rest) / count;
    return QPointF(double(whole.x()) * double(wholeCount), double(whole.y()) * double(wholeCount)) + vector * double(rest);
}

bool PDFRasterLattice::Step::findWhole(double maximumIndex)
{
    for (int steps = 1; steps <= MAXIMUM_STEPS; ++steps)
    {
        const QPointF sum = vector * double(steps);
        const QPointF rounded(std::round(sum.x()), std::round(sum.y()));
        const double error = std::max(std::abs(sum.x() - rounded.x()), std::abs(sum.y() - rounded.y()));
        if (error * maximumIndex <= MAXIMUM_ERROR * steps && std::max(std::abs(rounded.x()), std::abs(rounded.y())) < 1.0e6)
        {
            count = steps;
            whole = rounded.toPoint();
            return true;
        }
    }
    return false;
}

std::optional<PDFRasterLattice::Period> PDFRasterLattice::findPeriod(const QRect& area, int maximumSize)
{
    // The largest numbers of the cells in the area
    double maximumColumn = 1.0;
    double maximumRow = 1.0;
    const QRectF rect(area.left(), area.top(), area.width(), area.height());
    for (const QPointF& corner : { rect.topLeft(), rect.topRight(), rect.bottomLeft(), rect.bottomRight() })
    {
        const QPointF point = m_toPattern.map(corner);
        maximumColumn = std::max(maximumColumn, (std::abs(point.x()) + std::abs(m_box.left()) + std::abs(m_box.right())) / m_xStep);
        maximumRow = std::max(maximumRow, (std::abs(point.y()) + std::abs(m_box.top()) + std::abs(m_box.bottom())) / m_yStep);
    }

    Step column = m_column;
    Step row = m_row;
    if (!column.findWhole(maximumColumn) || !row.findWhole(maximumRow))
    {
        return std::nullopt;
    }

    // The rows of the lattice of whole vectors are apart by the greatest common divisor of their y. The vector with this y is found by the
    // algorithm of Euclid, the rest are the vectors with y = 0.
    qint64 x1 = column.whole.x();
    qint64 y1 = column.whole.y();
    qint64 x2 = row.whole.x();
    qint64 y2 = row.whole.y();
    const qint64 determinant = std::abs(x1 * y2 - x2 * y1);
    while (y2 != 0)
    {
        const qint64 quotient = y1 / y2;
        x1 = std::exchange(x2, x1 - quotient * x2);
        y1 = std::exchange(y2, y1 - quotient * y2);
    }
    const qint64 height = std::abs(y1);
    if (determinant == 0 || height > maximumSize || determinant / height > maximumSize)
    {
        return std::nullopt;
    }

    m_column = column;
    m_row = row;
    const qint64 width = determinant / height;
    const qint64 shift = y1 < 0 ? -x1 : x1;
    return Period{ int(width), int(height), int(((shift % width) + width) % width) };
}

QPointF PDFRasterLattice::getOffset(qint64 column, qint64 row) const
{
    return m_column.getOffset(column) + m_row.getOffset(row);
}

double PDFRasterLattice::getCellCount(const QSizeF& area) const
{
    // The sum of two parallelograms has the area of all pairs of their four sides
    const QPointF width(area.width(), 0.0);
    const QPointF height(0.0, area.height());
    const std::array<QPointF, 4> sides = { width, height, m_width, m_height };
    double sum = 0.0;
    for (size_t i = 0; i < sides.size(); ++i)
    {
        for (size_t j = i + 1; j < sides.size(); ++j)
        {
            sum += std::abs(getCross(sides[i], sides[j]));
        }
    }
    return sum / std::abs(getCross(m_column.vector, m_row.vector)) + 1.0;
}

template<typename Function>
void PDFRasterLattice::forEachCell(const QRect& area, const QPointF& offset, const Function& function) const
{
    // The area in the space of the pattern
    const QRectF rect(area.left() - offset.x(), area.top() - offset.y(), area.width(), area.height());
    const std::array<QPointF, 4> corners = { m_toPattern.map(rect.topLeft()), m_toPattern.map(rect.topRight()), m_toPattern.map(rect.bottomRight()), m_toPattern.map(rect.bottomLeft()) };
    const auto [itTop, itBottom] = std::minmax_element(corners.cbegin(), corners.cend(), [](const QPointF& left, const QPointF& right) { return left.y() < right.y(); });

    // A cell that only touches the area can be here too, it is thrown away by its pixels
    constexpr double MARGIN = 1e-6;
    const auto getFirst = [](double start, double end, double step) { return qint64(std::ceil((start - end) / step - MARGIN)); };
    const auto getLast = [](double start, double end, double step) { return qint64(std::floor((start - end) / step + MARGIN)); };
    const qint64 lastRow = getLast(itBottom->y(), m_box.top(), m_yStep);
    for (qint64 row = getFirst(itTop->y(), m_box.bottom(), m_yStep); row <= lastRow; ++row)
    {
        // The part of the area between the lines of the row
        const double top = m_box.top() + double(row) * m_yStep - MARGIN * m_yStep;
        const double bottom = m_box.bottom() + double(row) * m_yStep + MARGIN * m_yStep;
        double left = std::numeric_limits<double>::infinity();
        double right = -left;
        for (size_t i = 0; i < corners.size(); ++i)
        {
            QPointF start = corners[i];
            QPointF end = corners[(i + 1) % corners.size()];
            if (start.y() > end.y())
            {
                std::swap(start, end);
            }
            if (end.y() < top || start.y() > bottom)
            {
                continue;
            }
            const double height = end.y() - start.y();
            const auto getX = [&](double y) { return height > 0.0 ? start.x() + (end.x() - start.x()) * std::clamp((y - start.y()) / height, 0.0, 1.0) : start.x(); };
            for (const double x : { getX(top), getX(bottom), height > 0.0 ? getX(top) : end.x() })
            {
                left = std::min(left, x);
                right = std::max(right, x);
            }
        }
        if (left > right)
        {
            continue;
        }

        const qint64 lastColumn = getLast(right, m_box.left(), m_xStep);
        for (qint64 column = getFirst(left, m_box.right(), m_xStep); column <= lastColumn; ++column)
        {
            const QPointF cellOffset = getOffset(column, row) + offset;
            const QPoint topLeft(qFloor(std::max(m_deviceBox.left() + cellOffset.x(), double(area.left()))), qFloor(std::max(m_deviceBox.top() + cellOffset.y(), double(area.top()))));
            const QPoint bottomRight(qCeil(std::min(m_deviceBox.right() + cellOffset.x(), area.left() + double(area.width()))) - 1, qCeil(std::min(m_deviceBox.bottom() + cellOffset.y(), area.top() + double(area.height()))) - 1);
            const QRect pixels(topLeft, bottomRight);
            if (!pixels.isEmpty() && !function(column, row, pixels))
            {
                return;
            }
        }
    }
}

/// Tiling pattern (8.7.3, 11.6.7): all its cells are one non-isolated and non-knockout group, its color, shape and alpha are those of the source.
///
/// - The cell is prepared once and drawn moved to each visible place. If something in it cannot be moved by a part of a pixel, or it is
///   larger than the picture, it is prepared for each visible place.
/// - Cells that have no common area cover different parts of a pixel at their common edge, so there their colors and alphas are
///   added: two halves are a whole pixel and nothing is visible between the cells. Overlapping cells are painted over each other by the rows and in
///   them by the columns (the order is not defined, 8.7.3.1). If they overlap only in one direction, the cells beside each other in the other one are
///   added first. Each cell is painted as a group cut by its box once, so the result does not depend on the elements inside of it.
/// - Cells with a narrow common strip are added too, and a pixel, whose sum is over 1, gets the mean of its cells by their areas.
/// - If the cells come to whole pixels after a few steps and need no backdrop, the pattern has a small period, which is computed once in the
///   preparation and copied then.
class PDFRasterTilingSource : public PDFRasterSource
{
public:
    explicit PDFRasterTilingSource(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling);

    virtual PDFRasterComponents::Mask getComponents() const override { return m_components; }
    virtual bool hasShape() const override { return true; }
    virtual bool hasOpacity() const override { return false; }
    virtual bool hasAlpha() const override { return m_isAlphaUsed; }
    virtual QRect getBounds() const override { return m_cells.empty() ? QRect() : PDFRasterSource::getBounds(); }
    virtual bool isMovable() const override { return m_isMoved || m_cells.empty(); }
    virtual bool isBackdropUsed() const override { return m_isBackdropUsed; }
    virtual qint64 getWork(const QRect& bounds) const override;
    virtual qint64 getLimitedWork(const QRect& bounds) const override;
    virtual qint64 getMemorySize(int tileSize) const override;
    virtual void addDrawing(const PDFRasterDrawing& drawing) const override;
    virtual void finishDrawings(PDFRasterPreparation& preparation) const override;
    virtual void getRows(const Rows& rows, PDFTileRenderer& renderer) const override;

private:
    /// Largest width and height of a period, the same for all sizes of tiles
    static constexpr int MAXIMUM_PERIOD = 64;

    /// Cells drawn between two questions for the cancellation
    static constexpr int CONTROL_PERIOD = 16;

    using Mask = PDFRasterComponents::Mask;

    /// The prepared cell, at its place, if it is not moved
    struct Cell
    {
        std::unique_ptr<PDFRasterDrawList> drawList;
        qint64 row = 0;         ///< Of the lattice
    };

    /// Takes the memory for the drawing of the period
    class PeriodSink : public PDFRasterSink
    {
    public:
        explicit PeriodSink(qint64 memorySize) : m_memorySize(memorySize) { }

        virtual qint64 getMemorySize(int tileSize) const override { Q_UNUSED(tileSize); return m_memorySize; }
        virtual void addTile(const PDFRasterTile& tile) override { Q_UNUSED(tile); }

    private:
        qint64 m_memorySize;
    };

    /// Prepares the cell for one place
    /// \param toDevice From the space of the pattern to the pixels of the list
    /// \param isMoved The cell is for all places. The cells of more places have different contents, so each one gives its shape.
    std::unique_ptr<PDFRasterDrawList> createCell(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling, const QTransform& toDevice, QSize size, bool isMoved) const;

    /// Prepares the cell for all places
    /// \returns false, if there are too many of them
    bool createCells(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling, const QTransform& toDevice);

    /// Estimated number of the drawn cells
    double getCellCount(const QSizeF& area) const;

    /// The work of the drawing of one cell in an area (PDFRasterSource::getWork). Its pixels count too: overlapping cells can paint each pixel
    /// thousands of times.
    double getCellWork(const QSizeF& area) const;

    /// Bytes of the period
    qint64 getPeriodSize(int tileSize) const { return qint64(m_period.width + tileSize) * m_period.height * (std::popcount(m_components) + 2) * qint64(sizeof(float)); }

    /// Finds what the prepared cells have in common, and leaves out the empty ones
    void summarizeCells();
    void createPeriod(const PDFRasterDrawListSettings& settings, PDFRasterPreparation& preparation);

    /// Counts the pixels of the cells drawn in the area
    void addCells(const PDFRasterDrawing& drawing) const;

    void drawRows(const Rows& rows, PDFTileRenderer& renderer) const;
    void copyRows(const Rows& rows) const;

    PDFRasterLattice m_lattice;
    std::vector<Cell> m_cells;
    QPointF m_origin;                       ///< Place of the moved cell [0, 0] in the picture
    bool m_isMoved = false;                 ///< There is only one cell, which is moved to all places
    Mask m_components = 0;
    bool m_isAlphaUsed = false;
    bool m_isBackdrop = false;              ///< Can the group with the painted object have something under it?
    bool m_isBackdropUsed = false;
    bool m_isCellBackdropUsed = false;      ///< Does a cell see what is under it? It can be another cell too.
    qint64 m_cellWork = 0;                  ///< Of the most complicated cell
    qint64 m_cellLimitedWork = 0;
    qint64 m_cellMemorySize = 0;

    PDFRasterLattice::Period m_period;      ///< The width 0 = none
    int m_periodRowLength = 0;              ///< Each row is so many times in the memory, that a row of a tile can be copied from any place
    std::array<std::vector<float>, PDFRasterComponents::MAXIMUM> m_periodColors;
    std::vector<float> m_periodShape;
    std::vector<float> m_periodAlpha;

    mutable QRect m_drawnArea;                  ///< What is drawn of the cells, in the pixels of their lists
    mutable double m_drawnPixelCount = 0.0;     ///< The same pixels in all their places
};

PDFRasterTilingSource::PDFRasterTilingSource(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling) :
    m_lattice(tiling, tiling.matrix * request.settings->toDevice),
    m_isBackdrop(request.isBackdrop)
{
    const PDFRasterDrawListSettings& settings = *request.settings;
    if (!m_lattice.isValid() || tiling.cell < 0 || size_t(tiling.cell) >= request.scene->groups.size())
    {
        // Nothing has an area
        return;
    }
    if (request.nesting.depth > settings.maximumDepth)
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The soft masks and patterns are nested too deeply."));
        return;
    }

    const QTransform toDevice = tiling.matrix * settings.toDevice;
    const QRect page(QPoint(0, 0), settings.size);
    if (settings.shortcuts.testFlag(PDFRasterDrawListSettings::RepeatCells))
    {
        m_period = m_lattice.findPeriod(page, MAXIMUM_PERIOD).value_or(PDFRasterLattice::Period());
    }

    // One cell for all places, with one free pixel around
    const QRectF& box = m_lattice.getDeviceBox();
    if (box.width() <= settings.size.width() && box.height() <= settings.size.height())
    {
        m_origin = QPointF(std::floor(box.left()) - 1.0, std::floor(box.top()) - 1.0);
        const QSize size(qCeil(box.right() - m_origin.x()) + 1, qCeil(box.bottom() - m_origin.y()) + 1);
        Cell cell;
        cell.drawList = createCell(request, tiling, toDevice * QTransform::fromTranslate(-m_origin.x(), -m_origin.y()), size, true);
        if (!cell.drawList->isValid())
        {
            return;
        }
        m_isMoved = cell.drawList->isMovable();
        if (m_isMoved)
        {
            m_cells.push_back(std::move(cell));
        }
    }
    if (!m_isMoved && !createCells(request, tiling, toDevice))
    {
        m_cells.clear();
        return;
    }
    summarizeCells();

    if (m_period.width > 0)
    {
        // The pattern is not repeated, if its cells depend on the backdrop. A period with too many cells is not better than the drawing.
        constexpr double MAXIMUM_WORK = 1 << 29;
        const QSizeF size(m_period.width, m_period.height);
        const double work = getCellCount(size) * getCellWork(size);
        if (m_isBackdropUsed || work > MAXIMUM_WORK || !request.nesting.preparation->takeBudget(qint64(work), getPeriodSize(settings.tileSize)))
        {
            m_period = PDFRasterLattice::Period();
            if (!m_isMoved)
            {
                // The cells were prepared only for the period
                m_cells.clear();
                if (!createCells(request, tiling, toDevice))
                {
                    m_cells.clear();
                    return;
                }
                summarizeCells();
            }
        }
        else
        {
            createPeriod(settings, *request.nesting.preparation);
        }
    }
}

void PDFRasterTilingSource::summarizeCells()
{
    std::erase_if(m_cells, [](const Cell& cell) { return cell.drawList->getElementCount() == 0; });
    if (m_cells.empty())
    {
        // Nothing is painted
        m_isMoved = false;
        m_period = PDFRasterLattice::Period();
    }
    m_components = 0;
    m_isAlphaUsed = false;
    m_isCellBackdropUsed = false;
    m_cellWork = 0;
    m_cellLimitedWork = 0;
    m_cellMemorySize = 0;
    for (const Cell& cell : m_cells)
    {
        const PDFRasterDrawList& drawList = *cell.drawList;
        m_components |= drawList.getGroup(0).components;
        m_isAlphaUsed = m_isAlphaUsed || !drawList.isOpaque();
        m_isCellBackdropUsed = m_isCellBackdropUsed || drawList.getGroup(0).isBackdropUsed;
        m_cellWork = std::max(m_cellWork, drawList.getWork());
        m_cellLimitedWork = std::max(m_cellLimitedWork, drawList.getLimitedWork());
        m_cellMemorySize = std::max(m_cellMemorySize, drawList.getNestedMemorySize());
    }
    m_isBackdropUsed = m_isBackdrop && m_isCellBackdropUsed;
}

std::unique_ptr<PDFRasterDrawList> PDFRasterTilingSource::createCell(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling, const QTransform& toDevice, QSize size, bool isMoved) const
{
    PDFRasterDrawListSettings settings = *request.settings;
    settings.toDevice = toDevice;
    settings.size = size;

    PDFRasterDrawListRoot root;
    root.kind = PDFRasterDrawListRoot::Kind::Cell;
    root.group = tiling.cell;
    root.groupColors = request.groupColors;
    root.isBackdrop = request.isBackdrop || m_lattice.getOverlap() != PDFRasterLattice::Overlap::None;
    root.isShapeNeeded = !isMoved;
    root.boundingBox = tiling.boundingBox;
    root.clips = request.clips;
    root.nesting = request.nesting;
    return std::make_unique<PDFRasterDrawList>(*request.scene, settings, root);
}

bool PDFRasterTilingSource::createCells(const PDFRasterSourceFactory::Request& request, const PDFRasterTiling& tiling, const QTransform& toDevice)
{
    // Only the period needs the cells, if there is one
    const PDFRasterDrawListSettings& settings = *request.settings;
    const QSize size = m_period.width > 0 ? QSize(m_period.width, m_period.height) : settings.size;
    const QRect area(QPoint(0, 0), size);

    // The page has to have objects for the rest of its content too
    const PDFRasterPreparation& preparation = *request.nesting.preparation;
    const double cellCost = double(PDFRasterPreparation::LIST_COST) + double(request.scene->groups[size_t(tiling.cell)].items.size()) + double(request.scene->clips.size() / PDFRasterPreparation::CLIPS_OF_ELEMENT);
    if (m_lattice.getCellCount(size) * cellCost > 0.5 * double(settings.maximumElementCount - preparation.elementCount))
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The cells of a tiling pattern are repeated too many times, the pattern is not painted."));
        return false;
    }

    bool isValid = true;
    m_lattice.forEachCell(area, QPointF(), [&](qint64 column, qint64 row, const QRect&)
    {
        const QPointF offset = m_lattice.getOffset(column, row);
        Cell cell;
        cell.drawList = createCell(request, tiling, toDevice * QTransform::fromTranslate(offset.x(), offset.y()), size, false);
        cell.row = row;
        isValid = cell.drawList->isValid();
        m_cells.push_back(std::move(cell));
        return isValid;
    });
    return isValid;
}

double PDFRasterTilingSource::getCellCount(const QSizeF& area) const
{
    const double count = m_lattice.getCellCount(area);
    return m_isMoved ? count : std::min(count, double(m_cells.size()));
}

double PDFRasterTilingSource::getCellWork(const QSizeF& area) const
{
    const QSizeF size = m_lattice.getDeviceBox().size().boundedTo(area);
    return double(m_cellWork) + double(PDFRasterPreparation::ELEMENT_WORK) + size.width() * size.height();
}

qint64 PDFRasterTilingSource::getWork(const QRect& bounds) const
{
    if (m_cells.empty() || m_period.width > 0)
    {
        return 0;
    }
    return qint64(std::min(getCellCount(bounds.size()) * getCellWork(bounds.size()), double(PDFRasterPreparation::UNLIMITED_WORK)));
}

qint64 PDFRasterTilingSource::getLimitedWork(const QRect& bounds) const
{
    if (m_cells.empty() || m_period.width > 0)
    {
        return 0;
    }

    // One cell is as the content of the page, which is limited by the number of its elements
    const double work = std::max(getCellCount(bounds.size()) - 1.0, 0.0) * getCellWork(bounds.size()) + double(m_cellLimitedWork);
    return qint64(std::min(work, double(PDFRasterPreparation::UNLIMITED_WORK)));
}

qint64 PDFRasterTilingSource::getMemorySize(int tileSize) const
{
    if (m_cells.empty())
    {
        return 0;
    }

    // The sum of the cells, one cell and one row of cells: the colors, the alpha and the shape. The backdrop has no shape.
    const PDFRasterLattice::Overlap overlap = m_lattice.getOverlap();
    const qint64 planeSize = qint64(tileSize) * tileSize * qint64(sizeof(float));
    const qint64 groupCount = overlap == PDFRasterLattice::Overlap::Rows ? 3 : 2;
    const qint64 backdropCount = overlap != PDFRasterLattice::Overlap::None && m_isBackdropUsed ? 1 : 0;
    return (groupCount + backdropCount) * (std::popcount(m_components) + 2) * planeSize + m_cellMemorySize;
}

void PDFRasterTilingSource::addDrawing(const PDFRasterDrawing& drawing) const
{
    // The period has been drawn already, see getRows
    if (m_period.width == 0 || drawing.isMoved)
    {
        addCells(drawing);
    }
}

void PDFRasterTilingSource::addCells(const PDFRasterDrawing& drawing) const
{
    if (m_cells.empty() || drawing.area.isEmpty())
    {
        return;
    }
    const auto addArea = [this, &drawing](const QRect& area, double count)
    {
        m_drawnArea |= area;
        m_drawnPixelCount += drawing.count * count * area.width() * area.height();
    };
    if (!m_isMoved)
    {
        // Each cell is at its place
        addArea(drawing.area, 1.0);
        return;
    }

    // A few cells can be mostly cut away, or much smaller than the steps between them. Many of them have the mean number of repetitions.
    constexpr double MAXIMUM_VISITED_COUNT = 16.0;
    const QRect cellArea(QPoint(0, 0), m_cells.front().drawList->getSize());
    if (m_lattice.getCellCount(drawing.area.size()) > MAXIMUM_VISITED_COUNT)
    {
        addArea(cellArea, m_lattice.getCellDensity() * drawing.area.width() * drawing.area.height());
        return;
    }
    m_lattice.forEachCell(drawing.area, QPointF(), [&](qint64 column, qint64 row, const QRect& pixels)
    {
        const QRect area = QRectF(pixels).translated(-m_lattice.getOffset(column, row) - m_origin).toAlignedRect().intersected(cellArea);
        if (!area.isEmpty())
        {
            addArea(area, 1.0);
        }
        return true;
    });
}

void PDFRasterTilingSource::finishDrawings(PDFRasterPreparation& preparation) const
{
    if (m_drawnArea.isEmpty())
    {
        return;
    }
    PDFRasterDrawing drawing;
    drawing.area = std::exchange(m_drawnArea, QRect());
    drawing.count = std::exchange(m_drawnPixelCount, 0.0) / (double(drawing.area.width()) * drawing.area.height());
    drawing.isMoved = m_isMoved;
    for (const Cell& cell : m_cells)
    {
        cell.drawList->addDrawing(drawing, preparation);
    }
}

void PDFRasterTilingSource::createPeriod(const PDFRasterDrawListSettings& settings, PDFRasterPreparation& preparation)
{
    addCells(PDFRasterDrawing{ QRect(0, 0, m_period.width, m_period.height) });
    finishDrawings(preparation);

    // The rows are drawn as for a tile, always at the same place
    const int tileSize = settings.tileSize;
    const size_t planeSize = size_t(tileSize) * size_t(tileSize);
    PeriodSink sink(getMemorySize(tileSize));
    PDFTileRenderer renderer(*m_cells.front().drawList, sink);

    PDFGraphicsKernelMemory memory;
    memory.allocate(PDFGraphicsKernelMemory::Mark(std::popcount(m_components) + 2) * planeSize * sizeof(float));
    std::array<float*, PDFRasterComponents::MAXIMUM> colors = { };
    for (size_t i = 0; i < colors.size(); ++i)
    {
        colors[i] = (m_components & PDFRasterComponents::getMask(int(i))) ? memory.takeFloats(planeSize) : nullptr;
    }
    Rows rows;
    rows.area = QRect(0, 0, m_period.width, m_period.height);
    rows.rowLength = tileSize;
    rows.colors = colors.data();
    rows.shape = memory.takeFloats(planeSize);
    rows.alpha = m_isAlphaUsed ? memory.takeFloats(planeSize) : nullptr;
    drawRows(rows, renderer);

    m_periodRowLength = m_period.width + tileSize;
    const auto createRows = [this, tileSize](const float* source, std::vector<float>* target)
    {
        if (!source)
        {
            return;
        }
        target->resize(size_t(m_periodRowLength) * size_t(m_period.height));
        for (int y = 0; y < m_period.height; ++y)
        {
            const float* sourceRow = source + qsizetype(y) * tileSize;
            float* targetRow = target->data() + qsizetype(y) * m_periodRowLength;
            for (int x = 0; x < m_periodRowLength; ++x)
            {
                targetRow[x] = sourceRow[x % m_period.width];
            }
        }
    };
    for (size_t i = 0; i < colors.size(); ++i)
    {
        createRows(colors[i], &m_periodColors[i]);
    }
    createRows(rows.shape, &m_periodShape);
    createRows(rows.alpha, &m_periodAlpha);
}

void PDFRasterTilingSource::getRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    const bool isAtPixels = rows.offset.x() == std::floor(rows.offset.x()) && rows.offset.y() == std::floor(rows.offset.y());
    if (m_period.width > 0 && isAtPixels)
    {
        copyRows(rows);
    }
    else
    {
        drawRows(rows, renderer);
    }
}

void PDFRasterTilingSource::copyRows(const Rows& rows) const
{
    const auto getRest = [](int value, int divisor) { return ((value % divisor) + divisor) % divisor; };
    const size_t count = size_t(PDFGraphicsKernelMemory::getRowLength(rows.area.width(), sizeof(float)));
    for (int y = 0; y < rows.area.height(); ++y)
    {
        const int patternY = rows.area.top() + y - int(rows.offset.y());
        const int periodY = getRest(patternY, m_period.height);
        const int periodIndex = (patternY - periodY) / m_period.height;
        const int periodX = getRest(rows.area.left() - int(rows.offset.x()) - getRest(periodIndex, m_period.width) * m_period.shift, m_period.width);
        const size_t source = size_t(periodY) * size_t(m_periodRowLength) + size_t(periodX);
        const qsizetype target = qsizetype(y) * rows.rowLength;
        for (Mask remaining = m_components; remaining != 0; remaining &= remaining - 1)
        {
            const size_t component = size_t(std::countr_zero(remaining));
            if (rows.colors[component])
            {
                std::copy_n(m_periodColors[component].data() + source, count, rows.colors[component] + target);
            }
        }
        std::copy_n(m_periodShape.data() + source, count, rows.shape + target);
        if (rows.alpha)
        {
            std::copy_n(m_periodAlpha.data() + source, count, rows.alpha + target);
        }
    }
}

void PDFRasterTilingSource::drawRows(const Rows& rows, PDFTileRenderer& renderer) const
{
    PDFGraphicsKernelMemory& memory = renderer.getMemory();
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    PDFTileRenderer::GroupPlanes sum = renderer.takePlanes(rows.area, m_components, m_isAlphaUsed);
    renderer.clearPlanes(sum);
    if (m_isBackdropUsed)
    {
        std::copy_n(rows.backdropColors, sum.backdropColors.size(), sum.backdropColors.begin());
        sum.backdropAlpha = rows.backdropAlpha;
    }

    // Cells without a common area do not see each other, so each of them is painted over what is under all of them
    using Overlap = PDFRasterLattice::Overlap;
    const Overlap overlap = m_lattice.getOverlap();
    PDFTileRenderer::GroupPlanes cellPlanes = renderer.takePlanes(rows.area, m_components, m_isAlphaUsed);
    PDFTileRenderer::GroupPlanes united;
    if (overlap == Overlap::None)
    {
        cellPlanes.backdropColors = sum.backdropColors;
        cellPlanes.backdropAlpha = sum.backdropAlpha;
    }
    else if (m_isBackdropUsed)
    {
        united = renderer.takePlanes(rows.area, m_components, false);
    }

    // The sum of the cells of one row, where the rows are painted over each other
    PDFTileRenderer::GroupPlanes rowPlanes;
    if (overlap == Overlap::Rows)
    {
        rowPlanes = renderer.takePlanes(rows.area, m_components, m_isAlphaUsed);
        renderer.clearPlanes(rowPlanes);
    }
    qint64 currentRow = 0;
    QRect rowPixels;
    const auto finishRow = [&]()
    {
        if (!rowPixels.isEmpty())
        {
            if (m_lattice.hasStrip())
            {
                renderer.limitPlanes(rowPlanes, rowPixels);
            }
            renderer.paintPlanes(sum, rowPlanes, rowPixels);
            renderer.clearPixels(rowPlanes, rowPixels);
            rowPixels = QRect();
        }
    };
    const auto drawCell = [&](PDFTileRenderer& cellRenderer, qint64 row, const QRect& pixels, const QPointF& offset)
    {
        if (row != currentRow)
        {
            finishRow();
            currentRow = row;
        }
        if (overlap != Overlap::None && m_isCellBackdropUsed)
        {
            renderer.setBackdrop(cellPlanes, sum, united, pixels);
        }
        cellPlanes.painted = 0;
        cellPlanes.isEmpty = true;
        const QRect drawnPixels = cellRenderer.drawNested(cellPlanes, pixels, offset);
        if (cellPlanes.isEmpty)
        {
            return;
        }
        switch (overlap)
        {
            case Overlap::None:
                renderer.addPlanes(sum, cellPlanes, drawnPixels);
                break;
            case Overlap::Rows:
                renderer.addPlanes(rowPlanes, cellPlanes, drawnPixels);
                rowPixels = rowPixels.united(drawnPixels);
                break;
            case Overlap::Everything:
                renderer.paintPlanes(sum, cellPlanes, drawnPixels);
                break;
        }
    };

    if (m_isMoved)
    {
        PDFTileRenderer cellRenderer(*m_cells.front().drawList, renderer);
        const QPointF origin = m_origin + rows.offset;
        int cellCount = 0;
        m_lattice.forEachCell(rows.area, rows.offset, [&](qint64 column, qint64 row, const QRect& pixels)
        {
            drawCell(cellRenderer, row, pixels, m_lattice.getOffset(column, row) + origin);
            return ++cellCount % CONTROL_PERIOD != 0 || !renderer.isCanceled();
        });
    }
    else
    {
        for (const Cell& cell : m_cells)
        {
            const QRect pixels = cell.drawList->getGroup(0).bounds.intersected(rows.area);
            if (pixels.isEmpty())
            {
                continue;
            }
            if (renderer.isCanceled())
            {
                break;
            }
            PDFTileRenderer cellRenderer(*cell.drawList, renderer);
            drawCell(cellRenderer, cell.row, pixels, QPointF());
        }
    }
    finishRow();
    if (overlap == Overlap::None && m_lattice.hasStrip())
    {
        renderer.limitPlanes(sum, rows.area);
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int count = PDFGraphicsKernelMemory::getRowLength(rows.area.width(), sizeof(float));
    for (int y = 0; y < rows.area.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * rows.rowLength;
        for (Mask remaining = m_components; remaining != 0; remaining &= remaining - 1)
        {
            const size_t component = size_t(std::countr_zero(remaining));
            if (rows.colors[component])
            {
                kernel.unpremultiply(rows.colors[component] + offset, sum.colors[component] + offset, sum.alpha + offset, count);
            }
        }
        // The sum of rounded parts can be a little over 1
        kernel.clamp(rows.shape + offset, (sum.shape ? sum.shape : sum.alpha) + offset, 0.0f, 1.0f, count);
        if (rows.alpha)
        {
            kernel.clamp(rows.alpha + offset, sum.alpha + offset, 0.0f, 1.0f, count);
        }
    }
    memory.release(mark);
}

std::shared_ptr<const PDFRasterSource> PDFRasterPatternFactory::createSource(const PDFRasterSourceFactory::Request& request)
{
    const int index = (request.isStroke ? request.item->strokePaint : request.item->fill).pattern;
    if (index < 0 || size_t(index) >= request.scene->tilings.size())
    {
        request.reportError(RenderErrorType::Error, PDFTranslationContext::tr("The tiling pattern of an object is not valid."));
        return std::make_shared<PDFRasterTilingSource>(request, PDFRasterTiling());
    }
    return std::make_shared<PDFRasterTilingSource>(request, request.scene->tilings[size_t(index)]);
}

}   // namespace pdf
