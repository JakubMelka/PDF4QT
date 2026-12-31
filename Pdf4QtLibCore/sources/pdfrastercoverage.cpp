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

#include "pdfrastercoverage.h"
#include "pdfgraphicskernel.h"
#include "pdfgraphicskernelaccess.h"
#include "pdfgraphicskernelmemory.h"
#include "pdfoperationcontrol.h"
#include "pdfpainterutils.h"
#include "pdfrasterresolver.h"

#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "pdfdbgheap.h"

namespace pdf
{

/// Closed polygons of a flattened outline. The last point of a polygon is connected with the first one.
struct PDFRasterPolygons
{
    std::vector<QPointF> points;
    std::vector<size_t> ends;       ///< Index after the last point of each polygon
};

/// Index of a large outline by cells of the page. The outline is normalized by each cell alone, when the cell is drawn, so it is never done for
/// the whole outline.
///
/// The cells are at the multiples of their size, their content does not depend on anything else than the shape: the
/// result is the same bits for every drawn part. What is on the left side of a cell is known from the changes of the winding number
/// along its left side: these are the lines, which cross it.
///
/// Where an edge crosses the left side of a column, is computed at one place only (getRightPart). The changes, the list of the edges of a cell and the
/// parts of the edges in a cell have to use this value: another way to the same number can differ by its rounding, and an edge would then
/// be neither on the left side nor in the cell, or in both. The winding number would be wrong in the whole row up to the next vertex.
class PDFRasterCellGrid
{
public:
    static constexpr int CELL_WIDTH = 128;
    static constexpr int CELL_HEIGHT = 64;

    /// A cell is normalized exactly, if it has up to 131072 crossings (16 in each pixel) more than any outline can have, unless it has too many edges.
    /// It is a hatch with the distance of a half of a pixel in two directions.
    static constexpr size_t EXACT_CROSSINGS = size_t(1) << 17;
    static constexpr size_t MAXIMUM_EXACT_EDGES = 2048;

    /// The others are computed from horizontal lines in the middles of the equal parts of each row of pixels: so many of them, the largest power of two, that
    /// all the lines of the row go through at most so many edges. Only the edges in the row count, so 1024 of them have 32 lines and 128 have 256.
    ///
    /// The covered part of a line in a pixel changes with its height by V together over the pixel: at most by the widths of all the parts of the edges
    /// in the pixel (a horizontal one counts with its whole width, a vertical one with nothing). The mean of L lines differs from the exact coverage by at
    /// most V / (2 L). An edge, which goes through the whole pixel nearly horizontally, is 1/512 with 256 lines and 1/64 with 32. Many of them mostly
    /// compensate each other, but it is not sure: over 32768 edges in one row, the pixel has the value of its middle line.
    static constexpr int MAXIMUM_SAMPLED_LINES = 256;
    static constexpr size_t MAXIMUM_SAMPLED_EDGES = size_t(1) << 15;
    static constexpr size_t SAMPLED_EDGE_WORK = 1;  ///< One edge and one line, in the units of PDFRasterResolver::getWork

    /// Change of the winding number on the left side of a column under the position \p y
    struct Change
    {
        double y = 0.0;
        int winding = 0;

        bool operator<(const Change& other) const { return y < other.y; }
    };

    template<typename T>
    struct Range
    {
        const T* first = nullptr;
        const T* last = nullptr;

        const T* begin() const { return first; }
        const T* end() const { return last; }
    };

    /// \param polygons Polygons in the device
    /// \param edges Their edges
    /// \returns nullptr, if there are too many cells, or if the edges are in too many of them
    static std::unique_ptr<const PDFRasterCellGrid> create(const PDFRasterPolygons& polygons, const std::vector<PDFRasterEdge>& edges);

    /// Edges, which go through the cell (indices)
    Range<unsigned int> getEdges(int column, int row) const;

    /// Changes along the left side of the column, sorted
    Range<Change> getChanges(int column) const;

    static int getColumn(double x) { return getCell(x, CELL_WIDTH); }
    static int getRow(double y) { return getCell(y, CELL_HEIGHT); }

    /// Vertical part of an edge
    struct Part
    {
        double top = 0.0;
        double bottom = 0.0;

        bool isEmpty() const { return !(top < bottom); }
    };

    /// Part of the edge on the right side of the vertical line at \p x. A point on the line is on the right side.
    static Part getRightPart(const PDFRasterEdge& edge, double x)
    {
        return Part{ edge.x1 < x ? (edge.x2 < x ? edge.y2 : edge.getY(x)) : edge.y1, edge.x2 < x ? (edge.x1 < x ? edge.y2 : edge.getY(x)) : edge.y2 };
    }

    /// The rest of the edge, on the left side of the line
    static Part getLeftPart(const PDFRasterEdge& edge, double x)
    {
        const Part right = getRightPart(edge, x);
        return edge.x1 < x ? Part{ edge.y1, right.top } : Part{ right.bottom, edge.y2 };
    }

    size_t getDataSize() const
    {
        return (m_cellBegins.capacity() + m_edges.capacity() + m_columnBegins.capacity()) * sizeof(unsigned int) + m_changes.capacity() * sizeof(Change);
    }

    /// Number of the edges of all cells together
    size_t getEdgeCount() const { return m_edges.size(); }

private:
    /// Limits of the number of the cells of all edges together
    static constexpr size_t BASE_ITEMS = size_t(1) << 22;
    static constexpr size_t ITEMS_PER_EDGE = 16;

    /// The division of the smallest numbers is not exact
    static int getCell(double value, int size)
    {
        const int cell = int(std::floor(value / size));
        return value < double(cell) * size ? cell - 1 : cell;
    }

    /// Calls the function for each cell of the edge
    template<typename Function>
    void visitCells(const PDFRasterEdge& edge, Function function) const;

    int m_firstColumn = 0;
    int m_firstRow = 0;
    int m_columnCount = 0;
    int m_rowCount = 0;
    std::vector<unsigned int> m_cellBegins;     ///< Positions in m_edges, by rows, one more at the end
    std::vector<unsigned int> m_edges;
    std::vector<unsigned int> m_columnBegins;   ///< Positions in m_changes, one more at the end
    std::vector<Change> m_changes;
};

PDFRasterCellGrid::Range<unsigned int> PDFRasterCellGrid::getEdges(int column, int row) const
{
    column -= m_firstColumn;
    row -= m_firstRow;
    if (column < 0 || column >= m_columnCount || row < 0 || row >= m_rowCount)
    {
        return Range<unsigned int>();
    }
    const size_t cell = size_t(row) * size_t(m_columnCount) + size_t(column);
    return Range<unsigned int>{ m_edges.data() + m_cellBegins[cell], m_edges.data() + m_cellBegins[cell + 1] };
}

PDFRasterCellGrid::Range<PDFRasterCellGrid::Change> PDFRasterCellGrid::getChanges(int column) const
{
    column -= m_firstColumn;
    if (column < 0 || column >= m_columnCount)
    {
        return Range<Change>();
    }
    return Range<Change>{ m_changes.data() + m_columnBegins[size_t(column)], m_changes.data() + m_columnBegins[size_t(column) + 1] };
}

template<typename Function>
void PDFRasterCellGrid::visitCells(const PDFRasterEdge& edge, Function function) const
{
    const int lastColumn = getColumn(std::max(edge.x1, edge.x2));
    for (int column = getColumn(std::min(edge.x1, edge.x2)); column <= lastColumn; ++column)
    {
        // The part between both sides of the column: what is on the right side of the first one and on the left side of the second one
        const double right = double(column + 1) * CELL_WIDTH;
        const Part part = getRightPart(edge, double(column) * CELL_WIDTH);
        const double top = edge.x1 < right ? part.top : std::max(part.top, getLeftPart(edge, right).top);
        const double bottom = edge.x2 < right ? part.bottom : std::min(part.bottom, getLeftPart(edge, right).bottom);
        const int lastRow = getRow(bottom);
        for (int row = getRow(top); row <= lastRow; ++row)
        {
            function(size_t(row - m_firstRow) * size_t(m_columnCount) + size_t(column - m_firstColumn));
        }
    }
}

std::unique_ptr<const PDFRasterCellGrid> PDFRasterCellGrid::create(const PDFRasterPolygons& polygons, const std::vector<PDFRasterEdge>& edges)
{
    std::unique_ptr<PDFRasterCellGrid> grid = std::make_unique<PDFRasterCellGrid>();

    double left = polygons.points.front().x();
    double top = polygons.points.front().y();
    double right = left;
    double bottom = top;
    for (const QPointF& point : polygons.points)
    {
        left = std::min(left, point.x());
        top = std::min(top, point.y());
        right = std::max(right, point.x());
        bottom = std::max(bottom, point.y());
    }
    grid->m_firstColumn = getColumn(left);
    grid->m_firstRow = getRow(top);
    grid->m_columnCount = getColumn(right) - grid->m_firstColumn + 1;
    grid->m_rowCount = getRow(bottom) - grid->m_firstRow + 1;

    // The edges of each cell: first their number, then they are written behind each other
    const size_t cellCount = size_t(grid->m_columnCount) * size_t(grid->m_rowCount);
    const size_t maximumItemCount = BASE_ITEMS + ITEMS_PER_EDGE * edges.size();
    if (cellCount > maximumItemCount)
    {
        return nullptr;
    }
    size_t itemCount = 0;
    std::vector<unsigned int>& cellBegins = grid->m_cellBegins;
    cellBegins.assign(cellCount + 1, 0);
    for (const PDFRasterEdge& edge : edges)
    {
        grid->visitCells(edge, [&](size_t cell) { ++cellBegins[cell]; ++itemCount; });
        if (itemCount > maximumItemCount)
        {
            return nullptr;
        }
    }
    unsigned int position = 0;
    for (unsigned int& cellBegin : cellBegins)
    {
        position += cellBegin;
        cellBegin = position;
    }
    grid->m_edges.resize(itemCount);
    for (size_t i = edges.size(); i > 0; --i)
    {
        grid->visitCells(edges[i - 1], [&](size_t cell) { grid->m_edges[--cellBegins[cell]] = static_cast<unsigned int>(i - 1); });
    }

    // The lines crossing the left sides of the columns. A point exactly there is on the right side. The horizontal lines, which
    // are not among the edges, matter here.
    std::vector<std::pair<int, Change>> changes;
    size_t begin = 0;
    for (const size_t end : polygons.ends)
    {
        for (size_t i = begin; i < end; ++i)
        {
            const QPointF& start = polygons.points[i];
            const QPointF& next = polygons.points[i + 1 < end ? i + 1 : begin];
            const int firstColumn = getColumn(std::min(start.x(), next.x())) + 1;
            const int lastColumn = getColumn(std::max(start.x(), next.x()));
            if (firstColumn > lastColumn)
            {
                continue;
            }
            const PDFRasterEdge edge(start, next);
            for (int column = firstColumn; column <= lastColumn; ++column)
            {
                // The edge changes the side at the end of its part on the right side, or at the beginning of it
                double y = start.y();
                if (edge.y1 < edge.y2)
                {
                    const Part part = getRightPart(edge, double(column) * CELL_WIDTH);
                    y = edge.x1 < edge.x2 ? part.top : part.bottom;
                }
                changes.emplace_back(column - grid->m_firstColumn, Change{ y, start.x() < next.x() ? -1 : 1 });
            }
        }
        begin = end;
        if (changes.size() > maximumItemCount)
        {
            return nullptr;
        }
    }
    std::sort(changes.begin(), changes.end());
    grid->m_columnBegins.assign(size_t(grid->m_columnCount) + 1, 0);
    grid->m_changes.reserve(changes.size());
    for (const auto& [column, change] : changes)
    {
        ++grid->m_columnBegins[size_t(column) + 1];
        grid->m_changes.push_back(change);
    }
    for (size_t column = 0; column < size_t(grid->m_columnCount); ++column)
    {
        grid->m_columnBegins[column + 1] += grid->m_columnBegins[column];
    }
    return grid;
}

/// Immutable outline shared by the shapes, which differ only by their position
class PDFRasterOutline
{
public:
    using Edge = PDFRasterEdge;

    /// Number of the edges in one block of the index
    static constexpr size_t BLOCK_SIZE = 32;

    /// Outlines with less edges have no index: all their edges are usually in the drawn part
    static constexpr size_t MINIMUM_INDEXED_EDGES = 512;

    /// Larger outlines, which belong only to one shape, are normalized by cells (PDFRasterCellGrid)
    static constexpr size_t MAXIMUM_NORMALIZED_EDGES = 4096;

    std::vector<Edge> edges;                ///< With an index: sorted by y1
    std::vector<double> blockBottoms;       ///< Index: the largest y2 of each block of edges, empty for a few edges
    Qt::FillRule fillRule = Qt::WindingFill;///< Rule of the edges, when they are not normalized
    bool isNormalized = true;               ///< The edges are the boundary of the area, the winding number is 0 or 1. If not, it is done by cells.
    /// Other work than that of the sweep, in the units of PDFRasterResolver::getWork
    static constexpr size_t RESULT_EDGE_WORK = 18;  ///< One edge of an intersection for its next use, also for its 64 bytes in the memory
    static constexpr size_t GRID_EDGE_WORK = 2;     ///< One edge in one cell of the index
    static constexpr size_t DRAWN_EDGE_WORK = 2;    ///< One edge, which is normalized already, in one drawn part

    size_t work = 0;                        ///< Work of the creation in these units
    std::unique_ptr<const PDFRasterCellGrid> grid;  ///< Only for not normalized edges, it can be missing

    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;

    /// Computes the box and the index
    void finish();

    /// Size of the data in bytes
    size_t getDataSize() const
    {
        return sizeof(*this) + edges.capacity() * sizeof(Edge) + blockBottoms.capacity() * sizeof(double) + (grid ? grid->getDataSize() : 0);
    }
};

void PDFRasterOutline::finish()
{
    if (edges.empty())
    {
        return;
    }

    if (edges.capacity() > edges.size() + edges.size() / 4)
    {
        // The outline stays in the memory
        edges.shrink_to_fit();
    }

    left = right = edges.front().x1;
    top = edges.front().y1;
    bottom = edges.front().y2;
    for (const Edge& edge : edges)
    {
        const bool isToRight = edge.x1 < edge.x2;
        left = std::min(left, isToRight ? edge.x1 : edge.x2);
        right = std::max(right, isToRight ? edge.x2 : edge.x1);
        top = std::min(top, edge.y1);
        bottom = std::max(bottom, edge.y2);
    }

    if (edges.size() >= MINIMUM_INDEXED_EDGES && !grid)
    {
        auto isBefore = [](const Edge& first, const Edge& second) { return first.y1 < second.y1; };
        if (!std::is_sorted(edges.cbegin(), edges.cend(), isBefore))
        {
            std::sort(edges.begin(), edges.end(), isBefore);
        }

        blockBottoms.reserve(edges.size() / BLOCK_SIZE + 1);
        for (size_t begin = 0; begin < edges.size(); begin += BLOCK_SIZE)
        {
            const size_t end = std::min(begin + BLOCK_SIZE, edges.size());
            double blockBottom = edges[begin].y2;
            for (size_t i = begin + 1; i < end; ++i)
            {
                blockBottom = std::max(blockBottom, edges[i].y2);
            }
            blockBottoms.push_back(blockBottom);
        }
    }
}

/// Reads the elements of a geometry as subpaths. After an element Close, a new subpath begins at the beginning of the closed one, if there is
/// no element Move (ISO 32000-2, 8.5.2.1). Elements without their points and lines without a beginning are left out.
class PDFRasterGeometryReader
{
public:
    PDFRasterGeometryReader() = delete;

    /// Calls the functions of the handler: move(point), line(point), cubic(control1, control2, point), close()
    template<typename Handler>
    static void read(const PDFRasterGeometry& geometry, Handler& handler);
};

template<typename Handler>
void PDFRasterGeometryReader::read(const PDFRasterGeometry& geometry, Handler& handler)
{
    using Element = PDFRasterGeometry::Element;

    const QPointF* point = geometry.points.data();
    size_t remaining = geometry.points.size();
    QPointF start;
    bool hasStart = false;
    bool isClosed = false;

    for (const Element element : geometry.elements)
    {
        const size_t count = element == Element::Close ? 0 : (element == Element::Cubic ? 3 : 1);
        if (count > remaining)
        {
            return;
        }
        remaining -= count;
        const QPointF* points = point;
        point += count;

        if (element == Element::Move)
        {
            start = points[0];
            hasStart = true;
            isClosed = false;
            handler.move(start);
            continue;
        }
        if (!hasStart)
        {
            continue;
        }
        if (element == Element::Close)
        {
            if (!isClosed)
            {
                handler.close();
                isClosed = true;
            }
            continue;
        }
        if (isClosed)
        {
            handler.move(start);
            isClosed = false;
        }
        if (element == Element::Line)
        {
            handler.line(points[0]);
        }
        else
        {
            handler.cubic(points[0], points[1], points[2]);
        }
    }
}

/// Limit of the number of the points made from the curves. When a shape would have more of them, it is flattened again with a tolerance four times
/// larger, the last time each curve is one line.
class PDFRasterPointLimit
{
public:
    static constexpr int ATTEMPT_COUNT = 12;

    PDFRasterPointLimit(size_t elementCount, int attempt) :
        tolerance(PDFRasterShape::FLATTENING_TOLERANCE * std::ldexp(1.0, 2 * attempt)),
        maximumCount((size_t(1) << 20) + 16 * elementCount),
        isLast(attempt + 1 == ATTEMPT_COUNT)
    {

    }

    const double tolerance;
    const size_t maximumCount;
    const bool isLast;
};

/// Flattens a filled geometry to closed polygons in the device
class PDFRasterFillFlattener
{
public:
    /// \param matrix Linear part of the matrix is used, and the translation \p x, \p y
    /// \param page Curves outside of it are not divided; nullptr, if the shape is not much larger than the page
    PDFRasterFillFlattener(const QTransform& matrix, double x, double y, const QRectF* page, const PDFRasterPointLimit& limit, PDFRasterPolygons* polygons) :
        m_matrix(matrix),
        m_x(x),
        m_y(y),
        m_page(page),
        m_limit(limit),
        m_polygons(polygons)
    {

    }

    void move(const QPointF& point) { finish(); addPoint(map(point)); }
    void line(const QPointF& point) { addPoint(map(point)); }
    void cubic(const QPointF& control1, const QPointF& control2, const QPointF& point);
    void close() { }

    /// Ends the last polygon
    void finish();

    bool isOverflow() const { return !m_limit.isLast && m_polygons->points.size() > m_limit.maximumCount; }

    static QPointF mapLinear(const QTransform& matrix, const QPointF& point)
    {
        return QPointF(matrix.m11() * point.x() + matrix.m21() * point.y(), matrix.m12() * point.x() + matrix.m22() * point.y());
    }

    /// The usual vectors do not need the slow function, which does not overflow
    static double getLength(const QPointF& vector)
    {
        const double length = std::sqrt(vector.x() * vector.x() + vector.y() * vector.y());
        return length > 1e-100 && length < 1e100 ? length : std::hypot(vector.x(), vector.y());
    }

    static QPointF getCurvePoint(const std::array<QPointF, 4>& points, double t)
    {
        const double s = 1.0 - t;
        return points[0] * (s * s * s) + points[1] * (3.0 * s * s * t) + points[2] * (3.0 * s * t * t) + points[3] * (t * t * t);
    }

    /// The parts of a curve before and after a parameter
    static std::pair<std::array<QPointF, 4>, std::array<QPointF, 4>> divide(const std::array<QPointF, 4>& points, double t = 0.5)
    {
        // The parts before the sums, the largest numbers would overflow
        const double s = 1.0 - t;
        const QPointF p01 = points[0] * s + points[1] * t;
        const QPointF p12 = points[1] * s + points[2] * t;
        const QPointF p23 = points[2] * s + points[3] * t;
        const QPointF p012 = p01 * s + p12 * t;
        const QPointF p123 = p12 * s + p23 * t;
        const QPointF center = p012 * s + p123 * t;
        return { { points[0], p01, p012, center }, { center, p123, p23, points[3] } };
    }

private:
    /// Largest number of the parts of a curve, which is divided evenly without looking at the page
    static constexpr double MAXIMUM_EVEN_PARTS = 16.0;
    static constexpr int MAXIMUM_DEPTH = 64;

    QPointF map(const QPointF& point) const { return mapLinear(m_matrix, point) + QPointF(m_x, m_y); }
    void addPoint(const QPointF& point) { m_polygons->points.push_back(point); }
    void addCurve(const std::array<QPointF, 4>& points, int depth);

    const QTransform& m_matrix;
    const double m_x;
    const double m_y;
    const QRectF* m_page;
    const PDFRasterPointLimit& m_limit;
    PDFRasterPolygons* m_polygons;
};

void PDFRasterFillFlattener::finish()
{
    const size_t begin = m_polygons->ends.empty() ? 0 : m_polygons->ends.back();
    std::vector<QPointF>& points = m_polygons->points;
    while (points.size() > begin + 1 && points.back() == points[begin])
    {
        points.pop_back();
    }
    if (points.size() - begin >= 3)
    {
        m_polygons->ends.push_back(points.size());
    }
    else
    {
        // A subpath without an area
        points.resize(begin);
    }
}

void PDFRasterFillFlattener::cubic(const QPointF& control1, const QPointF& control2, const QPointF& point)
{
    if (isOverflow())
    {
        return;
    }
    const QPointF start = m_polygons->points.back();
    addCurve({ start, map(control1), map(control2), map(point) }, 0);
}

void PDFRasterFillFlattener::addCurve(const std::array<QPointF, 4>& points, int depth)
{
    // The distance of a curve from its chord is at most 1/8 of its largest second derivative, which is 6 times the larger second difference of the
    // control points. The points divided evenly in the parameter make it n * n times smaller.
    const QPointF first = points[0] - 2.0 * points[1] + points[2];
    const QPointF second = points[1] - 2.0 * points[2] + points[3];
    const double difference = std::max(getLength(first), getLength(second));
    const double partCount = m_limit.isLast ? 1.0 : std::ceil(std::sqrt(0.75 * difference / m_limit.tolerance));

    if (partCount <= MAXIMUM_EVEN_PARTS || !m_page)
    {
        const int count = std::max(int(partCount), 1);
        for (int i = 1; i < count; ++i)
        {
            addPoint(getCurvePoint(points, double(i) / count));
        }
        addPoint(points[3]);
        return;
    }

    bool isOutside = depth >= MAXIMUM_DEPTH || isOverflow();
    if (!isOutside)
    {
        const auto [minimumX, maximumX] = std::minmax({ points[0].x(), points[1].x(), points[2].x(), points[3].x() });
        const auto [minimumY, maximumY] = std::minmax({ points[0].y(), points[1].y(), points[2].y(), points[3].y() });
        isOutside = maximumX <= m_page->left() || minimumX >= m_page->right() || maximumY <= m_page->top() || minimumY >= m_page->bottom();
    }
    if (isOutside)
    {
        // Wherever is the line on this side of the page, the winding numbers in the page are the same
        addPoint(points[3]);
        return;
    }

    const auto [firstHalf, secondHalf] = divide(points);
    addCurve(firstHalf, depth + 1);
    addCurve(secondHalf, depth + 1);
}

/// Curves of a flattened path, for the directions of their tangents
struct PDFRasterFlattenedCurves
{
    using Curve = std::array<QPointF, 4>;

    /// Lines of a curve, which was divided evenly in its parameter
    struct Part
    {
        int element = 0;        ///< The first line in the path, which ends by this element; the others are after it
        int count = 1;          ///< Number of the lines
        int index = 0;          ///< Of the first line in the whole division
        int division = 1;       ///< Number of the lines, to which the curve was divided
        int curve = 0;          ///< Index of the curve
        bool isFirst = false;   ///< Does the curve of the document begin by the first line?
        bool isLast = false;
        bool isAfterInflection = false;     ///< Does the curve begin to turn to the other side by the first line?

        int getLastElement() const { return element + count - 1; }
    };

    std::vector<Part> parts;    ///< Sorted by their elements
    std::vector<Curve> curves;  ///< The parts, to which the curves of the document were divided

    /// Vector in the direction of the tangent; zero, if the curve has no direction there. At the ends it goes to the next control point that is another one.
    /// \param minimumLength Control points that are not farther from the end in the device are the same point
    static QPointF getDirection(const Curve& curve, double t, const QTransform& toDevice, double minimumLength);

    /// Legs of a control polygon that are not longer in the device have no direction: the ends of the leg are one point. Near a cusp the legs are short
    /// and their directions different, so the length is as small as the rounding allows; QPainterPath takes points nearer than 1e-12 of their coordinates
    /// as one point.
    static double getMinimumLegLength(const Curve& curve, const QTransform& toDevice, const PDFRasterPointLimit& limit)
    {
        return std::max(1e-7 * limit.tolerance, 4e-11 * PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(toDevice, curve[0])));
    }
};

/// Creates the outline of a line by polygons, whose union (nonzero rule) is the stroke: the area of each segment, the joins and the caps. No
/// winding number of them has the opposite sign than the others.
///
/// The line is flattened to segments so short, that both the center line and its sides are in the tolerance. The join of two segments
/// of one curve then does not depend on the style of the joins, so the segments of a curve need no marks. But the direction of a segment is not that
/// of the curve at its end: a wide pen would move the corner of a cap or of a join by much more than the tolerance. So the ends of a curve, and
/// those of a dash inside of it, have the direction of the tangent. So have the points where the curve is bent more than the pen: the ends of the
/// lines are not under the other lines there, and the pen, which is perpendicular to the curve, passes an area that they do not fill.
class PDFRasterStroker
{
public:
    /// \param pen Solid pen in the space of the center line
    /// \param matrix From this space to the device
    PDFRasterStroker(const QPen& pen, const QTransform& matrix, double maximumScale, const PDFRasterPointLimit& limit, PDFRasterPolygons* polygons);

    /// Adds the lines of a path without curves. A subpath is closed, if it ends at its first point.
    /// \param path Center line
    /// \param positions Where its elements are in the flattened path (PDFDeviceGeometry::Stroke::positions)
    /// \param curves Curves of the flattened path
    /// \param curvesToPen From the space of the flattened path to the space of the center line
    void addPath(const QPainterPath& path, const std::vector<double>& positions, const PDFRasterFlattenedCurves& curves, const QTransform& curvesToPen);

    bool isOverflow() const { return !m_limit.isLast && m_polygons->points.size() > m_limit.maximumCount; }

private:
    /// Segment of the center line
    struct Segment
    {
        QPointF start;
        QPointF end;
        QPointF direction;
        double length = 0.0;
        int point = 0;          ///< Index of the end in the points of the subpath
        int ends = -1;          ///< Index in m_ends, -1 = the ends have the direction of the segment
    };

    /// Directions of a curve at the ends of a segment, most segments do not have them
    struct Ends
    {
        QPointF start;
        QPointF end;
        bool hasStart = false;
        bool hasEnd = false;

        // The direction changes too much at the point (a cusp). It is not a join, the pen turns there and passes both sectors of its circle.
        bool isStartTurn = false;
        bool isEndTurn = false;

        bool isPart = false;    ///< Is the segment only a part of a line of the curve, at the end of a dash?
    };

    /// Has the segment no size in the device? The pen only turns there.
    bool isPoint(const Segment& segment) const { return PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(m_matrix, segment.end - segment.start)) < m_limit.tolerance; }

    bool hasStart(const Segment& segment) const { return segment.ends >= 0 && m_ends[size_t(segment.ends)].hasStart; }
    bool hasEnd(const Segment& segment) const { return segment.ends >= 0 && m_ends[size_t(segment.ends)].hasEnd; }
    const QPointF& getStartDirection(const Segment& segment) const { return hasStart(segment) ? m_ends[size_t(segment.ends)].start : segment.direction; }
    const QPointF& getEndDirection(const Segment& segment) const { return hasEnd(segment) ? m_ends[size_t(segment.ends)].end : segment.direction; }

    /// Vector on the left side of the direction, of the length of the radius of the pen
    QPointF getSide(const QPointF& direction) const { return QPointF(-direction.y() * m_radius, direction.x() * m_radius); }

    void addPoint(const QPointF& point) { m_polygons->points.push_back(m_matrix.map(point)); }
    void addSubpath(const std::vector<QPointF>& points, size_t firstElement, bool isClosed);
    void addSide(bool isClosed);
    void addJoin(const Segment& previous, const Segment& next);

    /// A join with a direction of a curve
    void addCurveJoin(const Segment& previous, const Segment& next);

    /// Can the ends of the left side of the segment cross each other, because their directions are not that of the segment?
    bool isSideTight(const Segment& segment) const { return segment.ends >= 0 && isSideOfEndsTight(segment); }
    bool isSideOfEndsTight(const Segment& segment) const;

    /// Adds the points between the ends of the left side of a tight segment. Where the perpendicular lines cross each other, the outline goes through
    /// their crossing, and the area behind it, which is passed in the opposite direction, is a polygon of its own.
    void addTightSide(const Segment& segment);

    /// Adds the left side of a segment that is a point, where the pen turns. \returns false, if it does not turn there.
    bool addTurn(const Segment& segment);

    /// Part of the first side, where it crosses the second one; nullopt, if they do not cross each other
    /// \param line From the beginning of the first side to that of the second one
    static std::optional<double> getCrossing(const QPointF& line, const QPointF& startSide, const QPointF& endSide);

    /// Adds the crossing of the perpendicular lines to the outline. If there is another one before it, the outline goes by the common line of both, so the
    /// point that was added between them is removed.
    void addCrossing(const QPointF& crossing, const QPointF& start, const QPointF& end, bool hasPointBefore);

    /// Ends the area behind the crossings
    void finishCrossedArea();

    /// Sector of the pen on the inner side of a turn
    struct TurnSector
    {
        QPointF center;
        QPointF side;           ///< From the center to the end of the arc
        double angle = 0.0;
    };
    void addTurnSector(const TurnSector& sector);

    void addCap(const Segment& last);
    void addArc(const QPointF& center, const QPointF& start, double angle);
    void finishPolygon() { m_polygons->ends.push_back(m_polygons->points.size()); }

    /// Sets the direction of the start or of the end of a segment to that of the curve
    /// \param segment Segment
    /// \param part The part of the curve with the segment
    /// \param element The line with the segment
    /// \param position Position between the ends of the line
    /// \param isStart Start, or end
    void setDirection(Segment& segment, const PDFRasterFlattenedCurves::Part& part, double element, double position, bool isStart)
    {
        setDirection(segment, getDirection(part, element, position), isStart);
    }
    void setDirection(Segment& segment, const QPointF& direction, bool isStart);

    /// Unit vector of the direction of the curve; zero, if it has none
    QPointF getDirection(const PDFRasterFlattenedCurves::Part& part, double element, double position) const;

    /// Visits the point between two segments of one curve. If the curve is bent there more than the pen, the segments get its direction at this point.
    /// \param index Index of the second segment
    /// \param isInflection Is it a point of inflection? The directions of the segments do not say how far the curve has turned there.
    void visitCurvePoint(size_t index, bool isInflection);
    Ends& getEnds(Segment& segment);

    /// Sets the directions of the segments of a dash, whose ends can be anywhere in the curves
    /// \param isClosed Is the dash a whole closed line?
    void setDirectionsOfDash(bool isClosed);

    /// The part of a curve with this line, nullptr = the line is not in a curve
    const PDFRasterFlattenedCurves::Part* findPart(double element) const;

    /// The line with the segment, if it is not the first or the last one of a dash
    double getElement(const Segment& segment) const { return m_positions->empty() ? double(m_firstElement + size_t(segment.point)) : (*m_positions)[m_firstElement + size_t(segment.point)]; }

    /// Sets the directions of the last segment at the ends of a curve, without dashes
    void setDirectionsOfLastSegment(int element);

    /// Turns the center line to the opposite direction
    void reverse();

    /// A larger angle between two lines of a curve is there only in a cusp, also when the pen is thin
    static constexpr double MINIMUM_COSINE = 0.8;

    /// The limit of the miter is exceeded only by more than the rounding of the directions (8.4.3.5)
    static constexpr double MITER_TOLERANCE = 1.0 + 1e-9;

    const QTransform m_matrix;
    const PDFRasterPointLimit& m_limit;
    PDFRasterPolygons* m_polygons;
    const double m_radius;
    const Qt::PenCapStyle m_cap;
    const Qt::PenJoinStyle m_join;
    const double m_miterLimit;
    double m_arcStep = 0.0;         ///< Largest angle of a part of an arc
    double m_smoothCosine = 0.0;    ///< Joins with a smaller angle (a larger cosine of its half) are the same for all styles
    double m_visibleTurnCosine = 0.0;   ///< A smaller angle moves the ends of the pen by less than the tolerance
    std::vector<Segment> m_segments;
    std::vector<Ends> m_ends;
    std::vector<QPointF> m_crossings;           ///< Of the present crossed area
    std::vector<QPointF> m_crossedSide;         ///< Its other side
    std::vector<QPointF> m_crossedPoints;       ///< The finished areas
    std::vector<size_t> m_crossedEnds;
    std::vector<TurnSector> m_turnSectors;
    const std::vector<double>* m_positions = nullptr;
    const PDFRasterFlattenedCurves* m_curves = nullptr;
    size_t m_firstElement = 0;      ///< Of the present subpath
    size_t m_partIndex = 0;         ///< The present part of a curve, or the next one
    bool m_isPartEntered = false;
    int m_nextElement = 0;          ///< Where the part begins, or ends
    bool m_isInsideCurve = false;   ///< Does the curve of the last segment continue?
    bool m_isInflection = false;    ///< Does the last segment begin at a point of inflection?
    QTransform m_curvesToPen;
    QTransform m_curvesToDevice;
};

PDFRasterStroker::PDFRasterStroker(const QPen& pen, const QTransform& matrix, double maximumScale, const PDFRasterPointLimit& limit, PDFRasterPolygons* polygons) :
    m_matrix(matrix),
    m_limit(limit),
    m_polygons(polygons),
    m_radius(0.5 * pen.widthF()),
    m_cap(pen.capStyle()),
    m_join(pen.joinStyle()),
    m_miterLimit(pen.miterLimit())
{
    // The distance of an arc from its chord is radius * (1 - cos(angle / 2)), the distance of the point of a miter from the arc is
    // radius * (1 / cos(angle / 2) - 1)
    const double deviceRadius = m_radius * maximumScale;
    const double ratio = limit.tolerance / deviceRadius;
    m_arcStep = 2.0 * std::acos(std::max(0.5, 1.0 - ratio));
    m_smoothCosine = std::max(0.9, 1.0 / (1.0 + ratio));
    m_visibleTurnCosine = std::cos(std::min(ratio, std::acos(-1.0)));
}

void PDFRasterStroker::addPath(const QPainterPath& path, const std::vector<double>& positions, const PDFRasterFlattenedCurves& curves, const QTransform& curvesToPen)
{
    m_positions = &positions;
    m_curves = &curves;
    m_partIndex = 0;
    m_isPartEntered = false;
    m_nextElement = curves.parts.empty() ? std::numeric_limits<int>::max() : curves.parts.front().element;
    m_curvesToPen = curvesToPen;
    m_curvesToDevice = curvesToPen * m_matrix;
    std::vector<QPointF> points;
    const int elementCount = path.elementCount();
    for (int i = 0; i <= elementCount; ++i)
    {
        if (i == elementCount || path.elementAt(i).isMoveTo())
        {
            const bool isClosed = points.size() > 2 && points.front() == points.back();
            addSubpath(points, size_t(i) - points.size(), isClosed);
            points.clear();
            if (isOverflow())
            {
                return;
            }
        }
        if (i < elementCount)
        {
            points.emplace_back(path.elementAt(i).x, path.elementAt(i).y);
        }
    }
}

QPointF PDFRasterFlattenedCurves::getDirection(const Curve& curve, double t, const QTransform& toDevice, double minimumLength)
{
    if (t > 0.0 && t < 1.0)
    {
        const double s = 1.0 - t;
        return (curve[1] - curve[0]) * (s * s) + (curve[2] - curve[1]) * (2.0 * s * t) + (curve[3] - curve[2]) * (t * t);
    }
    for (size_t i = 1; i < curve.size(); ++i)
    {
        const QPointF direction = t <= 0.0 ? curve[i] - curve[0] : curve[3] - curve[3 - i];
        if (PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(toDevice, direction)) > minimumLength)
        {
            return direction;
        }
    }
    return QPointF();
}

const PDFRasterFlattenedCurves::Part* PDFRasterStroker::findPart(double element) const
{
    const std::vector<PDFRasterFlattenedCurves::Part>& parts = m_curves->parts;
    if (m_isPartEntered && element >= parts[m_partIndex].element && element <= parts[m_partIndex].getLastElement())
    {
        return &parts[m_partIndex];
    }
    const auto isBefore = [](const PDFRasterFlattenedCurves::Part& part, double value) { return part.getLastElement() < value; };
    const auto it = std::lower_bound(parts.cbegin(), parts.cend(), element, isBefore);
    return it != parts.cend() && it->element <= element ? &*it : nullptr;
}

QPointF PDFRasterStroker::getDirection(const PDFRasterFlattenedCurves::Part& part, double element, double position) const
{
    const double t = (part.index + (element - part.element) + position) / part.division;
    const PDFRasterFlattenedCurves::Curve& curve = m_curves->curves[size_t(part.curve)];
    const double minimumLength = PDFRasterFlattenedCurves::getMinimumLegLength(curve, m_curvesToDevice, m_limit);
    const QPointF tangent = PDFRasterFlattenedCurves::getDirection(curve, t, m_curvesToDevice, minimumLength);
    const QPointF direction = PDFRasterFillFlattener::mapLinear(m_curvesToPen, tangent);
    const double length = PDFRasterFillFlattener::getLength(direction);
    return length > 0.0 ? direction / length : QPointF();
}

void PDFRasterStroker::setDirection(Segment& segment, const QPointF& direction, bool isStart)
{
    // A larger angle is not in a divided curve, but in one that is outside of the page or over the limits, or that is nearly a point
    if (direction.isNull() || (!(QPointF::dotProduct(direction, segment.direction) >= 0.5) && !isPoint(segment)))
    {
        return;
    }
    Ends& ends = getEnds(segment);
    (isStart ? ends.start : ends.end) = direction;
    (isStart ? ends.hasStart : ends.hasEnd) = true;
}

PDFRasterStroker::Ends& PDFRasterStroker::getEnds(Segment& segment)
{
    if (segment.ends < 0)
    {
        segment.ends = int(m_ends.size());
        m_ends.emplace_back();
    }
    return m_ends[size_t(segment.ends)];
}

void PDFRasterStroker::visitCurvePoint(size_t index, bool isInflection)
{
    // The same condition as in addJoin: the sides of the segments do not meet
    Segment& previous = m_segments[index - 1];
    Segment& next = m_segments[index];
    const auto isBentLittle = [&](const QPointF& direction)
    {
        const double sine = previous.direction.x() * direction.y() - previous.direction.y() * direction.x();
        return QPointF::dotProduct(previous.direction, direction) >= MINIMUM_COSINE && m_radius * std::abs(sine) <= 0.5 * std::min(previous.length, next.length);
    };
    const double element = getElement(previous);
    if (isBentLittle(next.direction))
    {
        const PDFRasterFlattenedCurves::Part* part = isInflection ? findPart(element) : nullptr;
        if (!part || isBentLittle(getDirection(*part, element, 1.0)))
        {
            return;
        }
    }

    const PDFRasterFlattenedCurves::Part* part = !hasEnd(previous) || !hasStart(next) ? findPart(element) : nullptr;
    if (part)
    {
        const QPointF direction = getDirection(*part, element, 1.0);
        if (!hasEnd(previous))
        {
            setDirection(previous, direction, false);
        }
        if (!hasStart(next))
        {
            // Another part of the curve has another direction only in a cusp
            const bool isInside = element < part->getLastElement();
            const PDFRasterFlattenedCurves::Part* nextPart = isInside ? part : findPart(element + 1.0);
            if (nextPart)
            {
                setDirection(next, isInside ? direction : getDirection(*nextPart, element + 1.0, 0.0), true);
            }
        }
    }
    Ends& previousEnds = getEnds(previous);
    if (!previousEnds.hasEnd)
    {
        previousEnds.end = previous.direction;
        previousEnds.hasEnd = true;
    }
    Ends& nextEnds = getEnds(next);
    if (!nextEnds.hasStart)
    {
        nextEnds.start = next.direction;
        nextEnds.hasStart = true;
    }
    const Ends& ends = m_ends[size_t(previous.ends)];
    const bool isTurn = QPointF::dotProduct(ends.end, nextEnds.start) < m_visibleTurnCosine;
    m_ends[size_t(previous.ends)].isEndTurn = isTurn;
    nextEnds.isStartTurn = isTurn;
}

void PDFRasterStroker::setDirectionsOfDash(bool isClosed)
{
    const size_t count = m_segments.size();
    const PDFRasterFlattenedCurves::Part* part = nullptr;
    for (size_t i = 0; i < count; ++i)
    {
        // The segment is in the line that ends by this element, the position of a point inside of the dash is the element itself. The end is not after the
        // start in a dash of zero length, and in the first segment after the beginning of a closed line, whose dash goes over it.
        Segment& segment = m_segments[i];
        const double start = (*m_positions)[m_firstElement + size_t(segment.point) - 1];
        const double end = (*m_positions)[m_firstElement + size_t(segment.point)];
        const bool isInside = i > 0 && i + 1 < count;
        const double element = isInside ? end : start == end ? std::floor(end) + 1.0 : std::ceil(end);
        if (!part || !(element >= part->element && element <= part->getLastElement()))
        {
            part = findPart(element);
        }
        if (!part)
        {
            continue;
        }
        const double startPosition = start <= end ? start - (element - 1.0) : 0.0;
        const double endPosition = end - (element - 1.0);
        const bool isFirstLine = element == part->element;
        const bool isLastLine = element == part->getLastElement();

        // Inside of a curve nothing is needed. But a dash can end as near to a point of the divided curve as it likes: the end of the next line, perpendicular
        // to that line, would go over the cap. So the first point and the last one have the direction of the curve too.
        const bool isStartNeeded = !isClosed && (i <= 1 || i + 1 == count);
        const bool isEndNeeded = !isClosed && (i == 0 || i + 2 >= count);
        if ((i == 0 && !isClosed) || (startPosition == 0.0 && (isStartNeeded || (isFirstLine && part->isFirst))))
        {
            setDirection(segment, *part, element, startPosition, true);
        }
        if ((i + 1 == count && !isClosed) || (endPosition == 1.0 && (isEndNeeded || (isLastLine && part->isLast))))
        {
            setDirection(segment, *part, element, endPosition, false);
        }
        if (segment.ends >= 0)
        {
            m_ends[size_t(segment.ends)].isPart = startPosition != 0.0 || endPosition != 1.0;
        }
        if (i > 0 && startPosition == 0.0 && !(isFirstLine && part->isFirst))
        {
            visitCurvePoint(i, isFirstLine && part->isAfterInflection);
        }
    }
}

void PDFRasterStroker::setDirectionsOfLastSegment(int element)
{
    // Some lines can be without a segment, if they have no length in the space of the pen
    const std::vector<PDFRasterFlattenedCurves::Part>& parts = m_curves->parts;
    while (m_nextElement <= element)
    {
        const PDFRasterFlattenedCurves::Part& part = parts[m_partIndex];
        if (!m_isPartEntered)
        {
            if (part.element == element && part.isFirst)
            {
                setDirection(m_segments.back(), part, element, 0.0, true);
            }
            m_isInflection = part.element == element && part.isAfterInflection;
            m_isInsideCurve = true;
            m_isPartEntered = true;
            m_nextElement = part.getLastElement();
            continue;
        }
        if (m_nextElement == element && part.isLast)
        {
            setDirection(m_segments.back(), part, element, 1.0, false);
        }
        m_isInsideCurve = !part.isLast;
        m_isPartEntered = false;
        ++m_partIndex;
        m_nextElement = m_partIndex < parts.size() ? parts[m_partIndex].element : std::numeric_limits<int>::max();
    }
}

void PDFRasterStroker::addSubpath(const std::vector<QPointF>& points, size_t firstElement, bool isClosed)
{
    m_segments.clear();
    m_ends.clear();
    m_crossedPoints.clear();
    m_crossedEnds.clear();
    m_turnSectors.clear();
    m_firstElement = firstElement;
    m_isInsideCurve = false;
    const bool isDash = !m_positions->empty();
    for (size_t i = 1; i < points.size(); ++i)
    {
        Segment segment;
        segment.start = m_segments.empty() ? points.front() : m_segments.back().end;
        segment.end = points[i];
        const QPointF difference = segment.end - segment.start;
        segment.length = PDFRasterFillFlattener::getLength(difference);
        if (segment.length > 0.0)
        {
            segment.direction = QPointF(difference.x() / segment.length, difference.y() / segment.length);
            segment.point = int(i);
            m_segments.push_back(segment);
            if (!isDash)
            {
                const bool isInsideCurve = m_isInsideCurve;
                m_isInflection = false;
                setDirectionsOfLastSegment(int(firstElement + i));
                if (isInsideCurve && m_segments.size() > 1)
                {
                    visitCurvePoint(m_segments.size() - 1, m_isInflection);
                }
            }
        }
    }
    if (m_segments.empty())
    {
        return;
    }
    if (isDash && !m_curves->parts.empty())
    {
        setDirectionsOfDash(isClosed);
    }

    addSide(isClosed);
    if (isClosed)
    {
        finishPolygon();
    }
    else
    {
        addCap(m_segments.back());
    }

    reverse();
    addSide(isClosed);
    if (!isClosed)
    {
        addCap(m_segments.back());
    }
    finishPolygon();
    size_t firstPoint = 0;
    for (const size_t lastPoint : m_crossedEnds)
    {
        std::for_each(std::next(m_crossedPoints.cbegin(), firstPoint), std::next(m_crossedPoints.cbegin(), lastPoint), [this](const QPointF& point) { addPoint(point); });
        finishPolygon();
        firstPoint = lastPoint;
    }
    std::for_each(m_turnSectors.cbegin(), m_turnSectors.cend(), [this](const TurnSector& sector) { addTurnSector(sector); });
}

void PDFRasterStroker::reverse()
{
    std::reverse(m_segments.begin(), m_segments.end());
    for (Segment& segment : m_segments)
    {
        std::swap(segment.start, segment.end);
        segment.direction = -segment.direction;
    }
    for (Ends& ends : m_ends)
    {
        ends = Ends{ -ends.end, -ends.start, ends.hasEnd, ends.hasStart, ends.isEndTurn, ends.isStartTurn, ends.isPart };
    }
}

bool PDFRasterStroker::isSideOfEndsTight(const Segment& segment) const
{
    // How far go the ends of the side along the segment to each other. More than a half of it could meet with the other end.
    const Ends& ends = m_ends[size_t(segment.ends)];
    const double half = 0.5 * segment.length;
    return (ends.hasStart && QPointF::dotProduct(getSide(ends.start), segment.direction) > half) || (ends.hasEnd && -QPointF::dotProduct(getSide(ends.end), segment.direction) > half);
}

std::optional<double> PDFRasterStroker::getCrossing(const QPointF& line, const QPointF& startSide, const QPointF& endSide)
{
    auto getCross = [](const QPointF& first, const QPointF& second) { return first.x() * second.y() - first.y() * second.x(); };
    const double cross = getCross(startSide, endSide);
    const double startPart = getCross(line, endSide);
    const double endPart = getCross(line, startSide);
    const bool isCrossing = cross != 0.0 && startPart / cross > 0.0 && startPart / cross < 1.0 && endPart / cross > 0.0 && endPart / cross < 1.0;
    return isCrossing ? std::make_optional(startPart / cross) : std::nullopt;
}

void PDFRasterStroker::addCrossing(const QPointF& crossing, const QPointF& start, const QPointF& end, bool hasPointBefore)
{
    if (m_crossings.empty())
    {
        m_crossedSide.push_back(start);
    }
    else if (hasPointBefore)
    {
        m_polygons->points.pop_back();
    }
    addPoint(crossing);
    m_crossings.push_back(crossing);
    m_crossedSide.push_back(end);
}

void PDFRasterStroker::finishCrossedArea()
{
    if (!m_crossings.empty())
    {
        m_crossedPoints.insert(m_crossedPoints.end(), m_crossings.cbegin(), m_crossings.cend());
        m_crossedPoints.insert(m_crossedPoints.end(), m_crossedSide.crbegin(), m_crossedSide.crend());
        m_crossedEnds.push_back(m_crossedPoints.size());
        m_crossings.clear();
        m_crossedSide.clear();
    }
}

void PDFRasterStroker::addTightSide(const Segment& segment)
{
    // The curve has the direction of its line in the middle, that can be the farthest one
    const Ends& ends = m_ends[size_t(segment.ends)];
    const QPointF& startDirection = getStartDirection(segment);
    const QPointF& endDirection = getEndDirection(segment);
    const QPointF sum = startDirection + endDirection;
    const QPointF startSide = getSide(startDirection);
    const QPointF endSide = getSide(endDirection);
    const QPointF middleSide = getSide(ends.isPart ? sum / PDFRasterFillFlattener::getLength(sum) : segment.direction);
    const QPointF line = 0.5 * (segment.end - segment.start);
    const QPointF middle = segment.start + line;
    const std::optional<double> startCrossing = getCrossing(line, startSide, middleSide);
    const std::optional<double> endCrossing = getCrossing(line, middleSide, endSide);
    if (startCrossing)
    {
        addCrossing(segment.start + startSide * *startCrossing, segment.start + startSide, middle + middleSide, true);
    }
    else
    {
        finishCrossedArea();
    }
    if (startCrossing.has_value() != endCrossing.has_value())
    {
        addPoint(middle + middleSide);
    }
    if (endCrossing)
    {
        addCrossing(middle + middleSide * *endCrossing, middle + middleSide, segment.end + endSide, false);
    }
    else
    {
        finishCrossedArea();
    }
}

void PDFRasterStroker::addTurnSector(const TurnSector& sector)
{
    addPoint(sector.center);
    addPoint(sector.center + sector.side);
    addArc(sector.center, sector.side, sector.angle);
    const double cosine = std::cos(sector.angle);
    const double sine = std::sin(sector.angle);
    addPoint(sector.center + QPointF(sector.side.x() * cosine - sector.side.y() * sine, sector.side.x() * sine + sector.side.y() * cosine));
    finishPolygon();
}

bool PDFRasterStroker::addTurn(const Segment& segment)
{
    const QPointF& startDirection = getStartDirection(segment);
    const QPointF& endDirection = getEndDirection(segment);
    const double cosine = QPointF::dotProduct(startDirection, endDirection);
    if (cosine >= m_visibleTurnCosine)
    {
        return false;
    }

    finishCrossedArea();
    const double angle = std::atan2(startDirection.x() * endDirection.y() - startDirection.y() * endDirection.x(), cosine);
    const QPointF startSide = getSide(startDirection);
    const QPointF endSide = getSide(endDirection);
    addPoint(segment.start + startSide);
    if (angle > 0.0)
    {
        // The inner side
        addPoint(segment.start);
        addPoint(segment.end);
        m_turnSectors.push_back(TurnSector{ segment.start, endSide, -angle });
    }
    else
    {
        addArc(segment.start, startSide, angle);
    }
    addPoint(segment.end + endSide);
    return true;
}

void PDFRasterStroker::addSide(bool isClosed)
{
    if (isClosed)
    {
        addJoin(m_segments.back(), m_segments.front());
    }
    else
    {
        addPoint(m_segments.front().start + getSide(getStartDirection(m_segments.front())));
    }
    for (size_t i = 0; i < m_segments.size(); ++i)
    {
        const Segment& segment = m_segments[i];
        if (i > 0)
        {
            addJoin(m_segments[i - 1], segment);
        }
        if (segment.ends >= 0 && isPoint(segment) && addTurn(segment))
        {
            continue;
        }
        if (isSideTight(segment))
        {
            addTightSide(segment);
        }
        else
        {
            finishCrossedArea();
        }
    }
    finishCrossedArea();
    if (!isClosed)
    {
        addPoint(m_segments.back().end + getSide(getEndDirection(m_segments.back())));
    }
}

void PDFRasterStroker::addCurveJoin(const Segment& previous, const Segment& next)
{
    // As addJoin, but the outline has the points at the ends of both directions, because the sides of the segments do not go in them
    const QPointF& center = next.start;
    const QPointF& previousDirection = getEndDirection(previous);
    const QPointF& nextDirection = getStartDirection(next);
    const QPointF previousSide = getSide(previousDirection);
    const QPointF nextSide = getSide(nextDirection);
    const double cosine = QPointF::dotProduct(previousDirection, nextDirection);
    const double sine = previousDirection.x() * nextDirection.y() - previousDirection.y() * nextDirection.x();
    const double halfCosine = std::sqrt(std::max(0.0, 0.5 * (1.0 + cosine)));
    const bool isSmooth = halfCosine >= m_smoothCosine;
    const bool isTurn = previous.ends >= 0 && m_ends[size_t(previous.ends)].isEndTurn;
    if (isTurn && sine >= 0.0)
    {
        // This side is the inner one, or both are, when the curve returns. The outer sector is an arc in the outline.
        const auto getTurn = [this](const Segment& segment)
        {
            const QPointF& start = getStartDirection(segment);
            const QPointF& end = getEndDirection(segment);
            return start.x() * end.y() - start.y() * end.x();
        };

        // Near a cusp the pen goes on turning to the side, to which it turned before. If this is the longer way between both directions, it paints the
        // whole circle.
        const double previousTurn = getTurn(previous);
        const bool isWhole = cosine < 0.0 && previousTurn * getTurn(next) > 0.0 && previousTurn * sine < 0.0;
        m_turnSectors.push_back(TurnSector{ center, nextSide, isWhole ? -2.0 * std::acos(-1.0) : -std::abs(std::atan2(sine, cosine)) });
    }
    if (isSmooth && !(isTurn && sine > 0.0))
    {
        // On the inner side of a turn the next line can be much shorter than the way between the ends of the pen, the outline would return there
        addPoint(center + (previousSide + nextSide) / (1.0 + cosine));
        return;
    }

    finishCrossedArea();
    addPoint(center + previousSide);
    if (sine > 0.0)
    {
        addPoint(center);
        addPoint(center + nextSide);
        return;
    }
    if (!isTurn && m_join != Qt::RoundJoin && m_join != Qt::BevelJoin && halfCosine > 0.0 && 1.0 / halfCosine <= m_miterLimit * MITER_TOLERANCE)
    {
        addPoint(center + (previousSide + nextSide) / (1.0 + cosine));
    }
    else if (m_join == Qt::RoundJoin || isTurn)
    {
        addArc(center, previousSide, std::atan2(sine, cosine) > 0.0 ? -std::acos(-1.0) : std::atan2(sine, cosine));
    }
    addPoint(center + nextSide);
}

void PDFRasterStroker::addJoin(const Segment& previous, const Segment& next)
{
    if ((previous.ends >= 0 || next.ends >= 0) && (hasEnd(previous) || hasStart(next) || isSideTight(previous) || isSideTight(next)))
    {
        addCurveJoin(previous, next);
        return;
    }

    const QPointF& center = next.start;
    const QPointF previousSide = getSide(previous.direction);
    const QPointF nextSide = getSide(next.direction);
    const double cosine = previous.direction.x() * next.direction.x() + previous.direction.y() * next.direction.y();
    const double sine = previous.direction.x() * next.direction.y() - previous.direction.y() * next.direction.x();

    // Point, where the sides of both segments meet: (previous + next) / (1 + cosine)
    auto getMeetingPoint = [&]() { return center + (previousSide + nextSide) / (1.0 + cosine); };

    if (sine > 0.0)
    {
        // The inner side. The sides meet, unless a segment is too short; then the center is between them, so the outline goes exactly around
        // the areas of both segments. The half of the length is for the join at the other end.
        if (cosine > 0.0 && m_radius * sine <= 0.5 * std::min(previous.length, next.length))
        {
            addPoint(getMeetingPoint());
        }
        else
        {
            addPoint(center + previousSide);
            addPoint(center);
            addPoint(center + nextSide);
        }
        return;
    }

    const double halfCosine = std::sqrt(std::max(0.0, 0.5 * (1.0 + cosine)));
    const bool isSmooth = halfCosine >= m_smoothCosine;
    if (isSmooth || (m_join != Qt::RoundJoin && m_join != Qt::BevelJoin && halfCosine > 0.0 && 1.0 / halfCosine <= m_miterLimit * MITER_TOLERANCE))
    {
        // The miter length divided by the line width is 1 / sin(half of the angle between the segments) (8.4.3.5)
        addPoint(getMeetingPoint());
        return;
    }

    addPoint(center + previousSide);
    if (m_join == Qt::RoundJoin)
    {
        addArc(center, previousSide, std::atan2(sine, cosine) > 0.0 ? -std::acos(-1.0) : std::atan2(sine, cosine));
    }
    addPoint(center + nextSide);
}

void PDFRasterStroker::addCap(const Segment& last)
{
    // The side was ended at the end of the segment, the other one begins there
    const QPointF side = getSide(getEndDirection(last));
    if (m_cap == Qt::SquareCap)
    {
        const QPointF forward = getEndDirection(last) * m_radius;
        addPoint(last.end + side + forward);
        addPoint(last.end - side + forward);
    }
    else if (m_cap == Qt::RoundCap)
    {
        addArc(last.end, side, -std::acos(-1.0));
    }
}

void PDFRasterStroker::addArc(const QPointF& center, const QPointF& start, double angle)
{
    // Only the points inside of the arc
    const double count = std::ceil(std::abs(angle) / m_arcStep);
    for (double i = 1.0; i < count; i += 1.0)
    {
        const double part = angle * i / count;
        const double cosine = std::cos(part);
        const double sine = std::sin(part);
        addPoint(center + QPointF(start.x() * cosine - start.y() * sine, start.x() * sine + start.y() * cosine));
    }
}

/// Creates the center line of a stroke in the user space (divided by the unit of the pen) from a geometry. The curves are divided to lines by
/// the size of the line and of its pen in the device.
class PDFRasterLineFlattener
{
public:
    /// \param matrix From the space of the created path to the device
    /// \param toPen From the space of the created path to a space where the pen is a circle: the angles are measured there
    /// \param scale Factor from the user space to the space of the created path
    /// \param radius Radius of the pen in the device
    /// \param visibleArea Curves outside of it are not divided; nullptr = the lengths of the curves matter (dashes)
    /// \param path The created path
    /// \param curves The curves with their lines
    PDFRasterLineFlattener(const QTransform& matrix, const QTransform& toPen, double scale, double radius, const QRectF* visibleArea, const PDFRasterPointLimit& limit, QPainterPath* path,
                           PDFRasterFlattenedCurves* curves) :
        m_matrix(matrix),
        m_toPen(toPen),
        m_scale(scale),
        m_radius(radius),
        m_visibleArea(visibleArea),
        m_limit(limit),
        m_path(path),
        m_curves(curves)
    {
        // The angle, which moves the sides of the line by the tolerance: radius * (1 - cos(angle / 2)) with cos(x) = 1 - x * x / 2
        const double angle = std::min(std::sqrt(8.0 * limit.tolerance / radius), 0.5);
        m_maximumTangent = std::tan(angle);
        m_visibleTangent = limit.tolerance / radius;
    }

    void move(const QPointF& point)
    {
        finish();
        m_start = m_current = point * m_scale;
        m_path->moveTo(m_start);
    }

    void line(const QPointF& point)
    {
        m_current = point * m_scale;
        m_path->lineTo(m_current);
        m_hasSegment = true;
    }

    void cubic(const QPointF& control1, const QPointF& control2, const QPointF& point);

    void close()
    {
        m_path->closeSubpath();
        m_isClosed = true;
        m_hasSegment = true;
    }

    /// Ends the last subpath
    void finish();

    bool isOverflow() const { return !m_limit.isLast && size_t(m_path->elementCount()) > m_limit.maximumCount; }

private:
    static constexpr int MAXIMUM_DEPTH = 40;
    static constexpr int MAXIMUM_DASHED_DEPTH = 12;
    static constexpr double MAXIMUM_EVEN_PARTS = 64.0;

    /// The largest length of a curve, which is nearly a point, as a part of the tolerance. It is less than 1: the stroker looks at the length of the line.
    static constexpr double MAXIMUM_POINT_LENGTH = 0.9;

    void addCurve(const std::array<QPointF, 4>& points, int depth);

    /// Adds the lines of a curve divided evenly in its parameter
    void addCurveLines(const std::array<QPointF, 4>& points, int count);

    /// Number of parts, to which the curve can be divided evenly in its parameter; infinity, if it has to be halved first
    double getPartCount(const std::array<QPointF, 4>& points) const;

    /// The parameters of the points of inflection, where the curve begins to turn to the other side; none, if it turns so little that it cannot be seen
    std::pair<double, double> getInflections(const std::array<QPointF, 4>& points) const;

    /// Does each line of a curve divided evenly in its parameter turn little and evenly?
    /// \param count Number of the lines
    /// \param tangent The change of the direction of the whole curve
    bool isDivisionEven(const std::array<QPointF, 4>& points, int count, double tangent) const;

    bool isOutside(const std::array<QPointF, 4>& points) const;

    const QTransform& m_matrix;
    const QTransform& m_toPen;
    const double m_scale;
    const double m_radius;
    const QRectF* m_visibleArea;
    const PDFRasterPointLimit& m_limit;
    QPainterPath* m_path;
    PDFRasterFlattenedCurves* m_curves;
    double m_maximumTangent = 0.0;
    double m_visibleTangent = 0.0;      ///< A smaller angle moves the ends of the pen by less than the tolerance
    QPointF m_start;
    QPointF m_current;
    bool m_hasSegment = false;
    bool m_isClosed = false;
};

void PDFRasterLineFlattener::cubic(const QPointF& control1, const QPointF& control2, const QPointF& point)
{
    std::vector<PDFRasterFlattenedCurves::Part>& parts = m_curves->parts;
    const size_t firstPart = parts.size();
    const std::array<QPointF, 4> points = { m_current, control1 * m_scale, control2 * m_scale, point * m_scale };

    // At a point of inflection the pen has turned the farthest to one side. If it was inside of a line, the area under this end of the pen would be missing.
    std::array<QPointF, 4> rest = points;
    double restStart = 0.0;
    size_t restPart = firstPart;
    const auto markInflection = [&parts](size_t part, double start)
    {
        if (part < parts.size())
        {
            parts[part].isAfterInflection = start > 0.0;
        }
    };
    const auto [firstInflection, secondInflection] = getInflections(points);
    for (const double inflection : { firstInflection, secondInflection })
    {
        if (inflection > restStart && inflection < 1.0)
        {
            const auto [begin, end] = PDFRasterFillFlattener::divide(rest, (inflection - restStart) / (1.0 - restStart));
            addCurve(begin, 0);
            markInflection(restPart, restStart);
            restPart = parts.size();
            rest = end;
            restStart = inflection;
        }
    }
    addCurve(rest, 0);
    markInflection(restPart, restStart);
    m_current = points[3];
    m_hasSegment = true;

    // QPainterPath leaves out lines of zero length, so a curve can have none
    if (firstPart < parts.size())
    {
        parts[firstPart].isFirst = true;
        parts.back().isLast = true;
    }
}

void PDFRasterLineFlattener::finish()
{
    if (m_hasSegment)
    {
        const int count = m_path->elementCount();
        if (count > 0 && m_path->elementAt(count - 1).isMoveTo())
        {
            // QPainterPath drops a segment of zero length, but the subpath has its caps (8.5.3.2)
            PDFDeviceGeometry::addZeroLengthSegment(m_path);
        }
        else if (!m_isClosed && m_path->currentPosition() == m_start)
        {
            // Only the operator h closes a subpath. A path is taken as closed, when its ends are the same point.
            const QPointF nearPoint = PDFDeviceGeometry::getNearPoint(m_start);
            m_path->setElementPositionAt(count - 1, nearPoint.x(), nearPoint.y());
        }
    }
    m_hasSegment = false;
    m_isClosed = false;
}

std::pair<double, double> PDFRasterLineFlattener::getInflections(const std::array<QPointF, 4>& points) const
{
    const auto getCross = [](const QPointF& first, const QPointF& second) { return first.x() * second.y() - first.y() * second.x(); };
    const auto isTurned = [&](const QPointF& first, const QPointF& second) { return std::abs(getCross(first, second)) > m_visibleTangent * QPointF::dotProduct(first, second); };
    std::array<QPointF, 3> legs;
    for (size_t i = 0; i < legs.size(); ++i)
    {
        legs[i] = PDFRasterFillFlattener::mapLinear(m_toPen, points[i + 1] - points[i]);
    }
    const std::pair<double, double> none(0.0, 0.0);
    if (m_limit.isLast || (!isTurned(legs[0], legs[1]) && !isTurned(legs[1], legs[2]) && !isTurned(legs[0], legs[2])))
    {
        return none;
    }

    // The cross product of the first and of the second derivative is zero: first * s * s + middle * s * t + last * t * t with s = 1 - t
    const double first = getCross(legs[0], legs[1]);
    const double middle = getCross(legs[0], legs[2]);
    const double last = getCross(legs[1], legs[2]);
    const double a = first - middle + last;
    const double b = middle - 2.0 * first;
    const double discriminant = b * b - 4.0 * a * first;
    if (!(discriminant >= 0.0))
    {
        return none;
    }
    const double q = -0.5 * (b + std::copysign(std::sqrt(discriminant), b));
    const double firstRoot = a != 0.0 ? q / a : 0.0;
    const double secondRoot = q != 0.0 ? first / q : 0.0;
    return std::minmax(firstRoot, secondRoot);
}

bool PDFRasterLineFlattener::isOutside(const std::array<QPointF, 4>& points) const
{
    if (!m_visibleArea)
    {
        return false;
    }
    std::array<QPointF, 4> mapped;
    std::transform(points.cbegin(), points.cend(), mapped.begin(), [this](const QPointF& point) { return m_matrix.map(point); });
    const auto [minimumX, maximumX] = std::minmax({ mapped[0].x(), mapped[1].x(), mapped[2].x(), mapped[3].x() });
    const auto [minimumY, maximumY] = std::minmax({ mapped[0].y(), mapped[1].y(), mapped[2].y(), mapped[3].y() });
    return maximumX < m_visibleArea->left() || minimumX > m_visibleArea->right() || maximumY < m_visibleArea->top() || minimumY > m_visibleArea->bottom();
}

double PDFRasterLineFlattener::getPartCount(const std::array<QPointF, 4>& points) const
{
    // Distance of the curve from its chord, see PDFRasterFillFlattener
    const double first = PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(m_matrix, points[0] - 2.0 * points[1] + points[2]));
    const double second = PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(m_matrix, points[1] - 2.0 * points[2] + points[3]));
    const double partCount = std::ceil(std::sqrt(0.75 * std::max(first, second) / m_limit.tolerance));
    if (!(partCount <= MAXIMUM_EVEN_PARTS))
    {
        return std::numeric_limits<double>::infinity();
    }

    // Change of the direction. The legs without a direction are left out (a cusp).
    const double minimumLength = PDFRasterFlattenedCurves::getMinimumLegLength(points, m_matrix, m_limit);
    std::array<QPointF, 3> legs;
    size_t legCount = 0;
    double length = 0.0;
    for (size_t i = 1; i < points.size(); ++i)
    {
        const QPointF difference = points[i] - points[i - 1];
        const double legLength = PDFRasterFillFlattener::getLength(PDFRasterFillFlattener::mapLinear(m_matrix, difference));
        if (legLength > minimumLength)
        {
            legs[legCount++] = PDFRasterFillFlattener::mapLinear(m_toPen, difference);
            length += legLength;
        }
    }
    const auto getCross = [](const QPointF& first, const QPointF& second) { return std::abs(first.x() * second.y() - first.y() * second.x()); };
    if (length < MAXIMUM_POINT_LENGTH * m_limit.tolerance)
    {
        // Nearly a point, the pen only turns there. The directions at both ends say how, unless it turns nearly back.
        constexpr double MAXIMUM_TURN = 2.8;
        double turn = 0.0;
        for (size_t i = 1; i < legCount; ++i)
        {
            turn += std::atan2(getCross(legs[i - 1], legs[i]), QPointF::dotProduct(legs[i - 1], legs[i]));
        }
        return turn < MAXIMUM_TURN ? 1.0 : std::numeric_limits<double>::infinity();
    }
    double tangent = 0.0;
    for (size_t i = 1; i < legCount; ++i)
    {
        const double cosine = QPointF::dotProduct(legs[i - 1], legs[i]);
        if (!(cosine > 0.0))
        {
            return std::numeric_limits<double>::infinity();
        }
        tangent += getCross(legs[i - 1], legs[i]) / cosine;
    }

    // The direction does not change evenly, but in a short piece of a curve nearly so
    constexpr double MAXIMUM_EVEN_TANGENT = 0.6;
    const double count = tangent <= m_maximumTangent ? std::max(partCount, 1.0) : std::max(partCount, std::ceil(1.5 * tangent / m_maximumTangent));
    return tangent <= MAXIMUM_EVEN_TANGENT && count <= MAXIMUM_EVEN_PARTS && isDivisionEven(points, int(count), tangent) ? count : std::numeric_limits<double>::infinity();
}

bool PDFRasterLineFlattener::isDivisionEven(const std::array<QPointF, 4>& points, int count, double tangent) const
{
    std::array<QPointF, 3> legs;
    std::array<QPointF, 3> deviceLegs;
    double shortestLeg = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < legs.size(); ++i)
    {
        legs[i] = PDFRasterFillFlattener::mapLinear(m_toPen, points[i + 1] - points[i]);
        deviceLegs[i] = PDFRasterFillFlattener::mapLinear(m_matrix, points[i + 1] - points[i]);
        shortestLeg = std::min(shortestLeg, PDFRasterFillFlattener::getLength(deviceLegs[i]));
    }
    if (tangent <= m_maximumTangent && m_radius * tangent <= shortestLeg)
    {
        return true;
    }

    // A line may turn a bit more than the others. The stroker takes the direction of a line for that in its middle. If the pen turns there by more than it
    // moves, the end of the pen goes along the curve with the place where the curve really has this direction.
    constexpr double TURN_TOLERANCE = 1.25;
    const double moveTolerance = 2.0 * m_limit.tolerance;
    const auto getDirection = [count](const std::array<QPointF, 3>& vectors, double position)
    {
        const double t = position / count;
        const double s = 1.0 - t;
        return vectors[0] * (s * s) + vectors[1] * (2.0 * s * t) + vectors[2] * (t * t);
    };
    const auto getTangent = [](const QPointF& first, const QPointF& second)
    {
        const double cosine = QPointF::dotProduct(first, second);
        return cosine > 0.0 ? std::abs(first.x() * second.y() - first.y() * second.x()) / cosine : 0.0;
    };
    QPointF start = legs[0];
    for (int i = 0; i < count; ++i)
    {
        const QPointF middle = getDirection(legs, i + 0.5);
        const QPointF end = getDirection(legs, i + 1.0);
        const double turn = getTangent(start, end);
        if (turn > TURN_TOLERANCE * m_maximumTangent)
        {
            return false;
        }
        const double length = 3.0 / count * PDFRasterFillFlattener::getLength(getDirection(deviceLegs, i + 0.5));
        if (m_radius * turn > 0.5 * length && std::abs(getTangent(start, middle) - 0.5 * turn) * length > moveTolerance * turn)
        {
            return false;
        }
        start = end;
    }
    return true;
}

void PDFRasterLineFlattener::addCurveLines(const std::array<QPointF, 4>& points, int count)
{
    using Part = PDFRasterFlattenedCurves::Part;
    std::vector<Part>& parts = m_curves->parts;
    const size_t firstPart = parts.size();
    const int curve = int(m_curves->curves.size());
    for (int i = 0; i < count; ++i)
    {
        const int element = m_path->elementCount();
        m_path->lineTo(i + 1 < count ? PDFRasterFillFlattener::getCurvePoint(points, double(i + 1) / count) : points[3]);
        if (m_path->elementCount() == element)
        {
            // The line has no length
            continue;
        }
        if (parts.size() > firstPart && parts.back().index + parts.back().count == i)
        {
            ++parts.back().count;
        }
        else
        {
            parts.push_back(Part{ element, 1, i, count, curve });
        }
    }
    if (parts.size() > firstPart)
    {
        m_curves->curves.push_back(points);
    }
}

void PDFRasterLineFlattener::addCurve(const std::array<QPointF, 4>& points, int depth)
{
    const int maximumDepth = m_visibleArea ? MAXIMUM_DEPTH : MAXIMUM_DASHED_DEPTH;
    const double partCount = m_limit.isLast ? 1.0 : getPartCount(points);
    if (partCount <= 1.0 || depth >= maximumDepth || isOverflow() || isOutside(points))
    {
        addCurveLines(points, 1);
        return;
    }
    if (partCount <= MAXIMUM_EVEN_PARTS)
    {
        addCurveLines(points, int(partCount));
        return;
    }

    const auto [first, second] = PDFRasterFillFlattener::divide(points);
    addCurve(first, depth + 1);
    addCurve(second, depth + 1);
}

struct PDFRasterOutlineCache::Data
{
    /// Geometry and the linear part of the matrix
    using Key = std::tuple<const PDFRasterGeometry*, double, double, double, double>;

    std::map<Key, std::shared_ptr<const PDFRasterOutline>> outlines;

    /// Work and size in bytes of all of them
    size_t work = 0;
    size_t size = 0;
};

PDFRasterOutlineCache::PDFRasterOutlineCache() :
    m_data(std::make_unique<Data>())
{

}

PDFRasterOutlineCache::~PDFRasterOutlineCache() = default;

/// Creates the shapes and cuts them
class PDFRasterShapeBuilder
{
public:
    PDFRasterShapeBuilder() = delete;

    using Edge = PDFRasterEdge;

    /// Rectangle by its sides. QRectF has a width: its right side would be another number than the side, from which it was created, and even zero with a
    /// very large left side.
    struct Box
    {
        double left = 0.0;
        double top = 0.0;
        double right = 0.0;
        double bottom = 0.0;

        /// Has it no common area with the page?
        bool isOutside(const QRectF& page) const { return right <= page.left() || left >= page.right() || bottom <= page.top() || top >= page.bottom(); }

        /// Is it in the page with its margin?
        bool isNearPage(const QRectF& page) const
        {
            return left >= page.left() - CUT_MARGIN && top >= page.top() - CUT_MARGIN && right <= page.right() + CUT_MARGIN && bottom <= page.bottom() + CUT_MARGIN;
        }
    };

    /// Shapes, which are out of the page by more pixels, are cut by the page. The others are as they are: then the
    /// outline of a glyph can be shared.
    static constexpr double CUT_MARGIN = 1024.0;

    static QRectF getPageRect(const QRect& page) { return QRectF(page.left(), page.top(), page.width(), page.height()); }

    /// \param isShared The outline does not depend on its position, so it can be in the cache. The result must not depend on the presence of a cache.
    /// \param isByCells The outline is not normalized at its creation, only its cells, when they are drawn
    static PDFRasterShape createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isShared, PDFRasterOutlineCache* cache = nullptr, bool isByCells = false);
    static PDFRasterShape createWidenedFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page);
    static PDFRasterOutlineCache::Data::Key getCacheKey(const PDFRasterGeometry& geometry, const QTransform& toDevice)
    {
        return PDFRasterOutlineCache::Data::Key(&geometry, toDevice.m11(), toDevice.m12(), toDevice.m21(), toDevice.m22());
    }
    static PDFRasterShape createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page);

    /// Returns the box of all points in the device; nullopt, if a number is not finite: then nothing is painted (PDFDeviceGeometry::Range). It
    /// has to be asked first, a QPainterPath leaves out such points.
    static std::optional<Box> getDeviceBox(const PDFRasterGeometry& geometry, const QTransform& toDevice);

    /// Is any of the subpaths possibly thinner than the minimal width?
    static bool hasThinSubpath(const PDFRasterGeometry& geometry, const QTransform& toDevice);

    static PDFRasterShape createRectangle(double left, double top, double right, double bottom, const QRect& page);

    /// Sets the box of a shape and its pixels in the page
    static void setBox(PDFRasterShape* shape, double left, double top, double right, double bottom, const QRect& page);

    /// Returns the rectangle of a geometry (left, top, right, bottom), if it is one with the sides parallel to the axes
    static std::optional<std::array<double, 4>> getRectangle(const PDFRasterGeometry& geometry, const QTransform& toDevice);

    /// Intersects two shapes. Returns nullopt, if they are not simple, or if there is no work left.
    /// \param remainingWork Work, which can be done (PDFRasterClips::MAXIMUM_WORK); it is decreased
    static std::optional<PDFRasterShape> intersect(const PDFRasterShape& shape, const PDFRasterShape& clip, qint64* remainingWork);

private:
    enum class Side
    {
        Inside,
        Outside,
        Crossed     ///< Or not known
    };

    static PDFRasterShape createShape(std::shared_ptr<const PDFRasterOutline> outline, double x, double y, const QRect& page);

    /// Creates the shape of polygons in the device
    static PDFRasterShape createShape(PDFRasterPolygons&& polygons, Qt::FillRule fillRule, const QRect& page, bool isByCells = false);
    /// Creates an outline. The outline of one shape at its place can be normalized by cells, a shared one is normalized at once, if possible.
    static std::shared_ptr<PDFRasterOutline> createOutline(PDFRasterPolygons&& polygons, Qt::FillRule fillRule, bool isShared, bool isByCells);

    /// Normalizes the edges, if possible. The outline is not finished.
    static std::shared_ptr<PDFRasterOutline> createOutline(std::vector<Edge>&& edges, Qt::FillRule fillRule);

    static void addEdge(std::vector<Edge>* edges, const QPointF& start, const QPointF& end);
    static void addEdges(std::vector<Edge>* edges, const PDFRasterPolygons& polygons);
    static void addEdges(std::vector<Edge>* edges, const PDFRasterShape& shape);

    /// The same for four points
    static std::optional<std::array<double, 4>> getRectangle(const std::array<QPointF, 4>& points);

    static PDFRasterGeometry createGeometry(const QPainterPath& path);
    static void addToPath(const PDFRasterGeometry& geometry, QPainterPath* path);

    /// Cuts polygons by a rectangle
    static PDFRasterPolygons cut(const PDFRasterPolygons& polygons, const QRectF& rectangle);

public:
    /// Cuts a shape by a rectangle, exactly
    static PDFRasterShape cut(const PDFRasterShape& shape, const PDFRasterShape& rectangle);

    /// Cuts one edge: its parts on the left and on the right side are moved to the sides of the rectangle, so the winding numbers inside do not change
    static void cutEdge(std::vector<Edge>* edges, const Edge& edge, const Box& box);

private:
    /// Where are the pixels relatively to the shape?
    static Side getSide(const PDFRasterShape& shape, const QRect& pixels);

    /// Adds the edges of a shape at its place, which have a meaning for the area inside of the box, and the number of its operand
    static void addNearEdges(std::vector<Edge>* edges, const PDFRasterShape& shape, const Box& box, int operand);
};

void PDFRasterShapeBuilder::setBox(PDFRasterShape* shape, double left, double top, double right, double bottom, const QRect& page)
{
    shape->m_left = left;
    shape->m_top = top;
    shape->m_right = right;
    shape->m_bottom = bottom;

    const QRectF pageRect = getPageRect(page);
    const double pixelLeft = std::max(std::floor(left), pageRect.left());
    const double pixelTop = std::max(std::floor(top), pageRect.top());
    const double pixelRight = std::min(std::ceil(right), pageRect.right());
    const double pixelBottom = std::min(std::ceil(bottom), pageRect.bottom());
    if (left < right && top < bottom && pixelLeft < pixelRight && pixelTop < pixelBottom)
    {
        shape->m_bounds = QRect(int(pixelLeft), int(pixelTop), int(pixelRight - pixelLeft), int(pixelBottom - pixelTop));
    }
}

PDFRasterShape PDFRasterShapeBuilder::createRectangle(double left, double top, double right, double bottom, const QRect& page)
{
    PDFRasterShape shape;
    setBox(&shape, left, top, right, bottom, page);
    shape.m_isRectangle = !shape.isEmpty();
    return shape;
}

PDFRasterShape PDFRasterShapeBuilder::createShape(std::shared_ptr<const PDFRasterOutline> outline, double x, double y, const QRect& page)
{
    PDFRasterShape shape;
    if (!outline->edges.empty())
    {
        setBox(&shape, outline->left + x, outline->top + y, outline->right + x, outline->bottom + y, page);
    }
    if (!shape.isEmpty())
    {
        shape.m_outline = std::move(outline);
        shape.m_x = x;
        shape.m_y = y;
    }
    return shape;
}

PDFRasterShape PDFRasterShapeBuilder::createShape(PDFRasterPolygons&& polygons, Qt::FillRule fillRule, const QRect& page, bool isByCells)
{
    if (polygons.points.empty())
    {
        return PDFRasterShape();
    }

    const auto [itLeft, itRight] = std::minmax_element(polygons.points.cbegin(), polygons.points.cend(), [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
    const auto [itTop, itBottom] = std::minmax_element(polygons.points.cbegin(), polygons.points.cend(), [](const QPointF& a, const QPointF& b) { return a.y() < b.y(); });
    const Box box{ itLeft->x(), itTop->y(), itRight->x(), itBottom->y() };
    const QRectF pageRect = getPageRect(page);
    if (box.isOutside(pageRect))
    {
        return PDFRasterShape();
    }

    if (polygons.points.size() == 4)
    {
        if (const std::optional<std::array<double, 4>> rectangle = getRectangle({ polygons.points[0], polygons.points[1], polygons.points[2], polygons.points[3] }))
        {
            return createRectangle((*rectangle)[0], (*rectangle)[1], (*rectangle)[2], (*rectangle)[3], page);
        }
    }

    if (!box.isNearPage(pageRect))
    {
        polygons = cut(polygons, pageRect);
    }
    return createShape(createOutline(std::move(polygons), fillRule, false, isByCells), 0.0, 0.0, page);
}

std::shared_ptr<PDFRasterOutline> PDFRasterShapeBuilder::createOutline(PDFRasterPolygons&& polygons, Qt::FillRule fillRule, bool isShared, bool isByCells)
{
    std::vector<Edge> edges;
    addEdges(&edges, polygons);

    std::shared_ptr<PDFRasterOutline> outline;
    if (isShared || (!isByCells && edges.size() <= PDFRasterOutline::MAXIMUM_NORMALIZED_EDGES))
    {
        outline = createOutline(std::move(edges), fillRule);
    }
    else
    {
        outline = std::make_shared<PDFRasterOutline>();
        outline->edges = std::move(edges);
        outline->fillRule = fillRule;
        outline->isNormalized = false;
        outline->work = PDFRasterResolver::EDGE_WORK * outline->edges.size();
    }
    if (!outline->isNormalized && !isShared)
    {
        outline->grid = PDFRasterCellGrid::create(polygons, outline->edges);
        outline->work += outline->grid ? PDFRasterOutline::GRID_EDGE_WORK * outline->grid->getEdgeCount() : 0;
    }
    outline->finish();
    return outline;
}

std::shared_ptr<PDFRasterOutline> PDFRasterShapeBuilder::createOutline(std::vector<Edge>&& edges, Qt::FillRule fillRule)
{
    std::shared_ptr<PDFRasterOutline> outline = std::make_shared<PDFRasterOutline>();
    outline->edges = std::move(edges);
    outline->fillRule = fillRule;
    PDFRasterResolver resolver;
    outline->isNormalized = resolver.resolve(&outline->edges, fillRule);
    outline->work = resolver.getWork();
    return outline;
}

void PDFRasterShapeBuilder::addEdge(std::vector<Edge>* edges, const QPointF& start, const QPointF& end)
{
    if (start.y() != end.y())
    {
        edges->emplace_back(start, end);
    }
}

void PDFRasterShapeBuilder::addEdges(std::vector<Edge>* edges, const PDFRasterPolygons& polygons)
{
    edges->reserve(edges->size() + polygons.points.size());
    size_t begin = 0;
    for (const size_t end : polygons.ends)
    {
        for (size_t i = begin; i < end; ++i)
        {
            addEdge(edges, polygons.points[i], polygons.points[i + 1 < end ? i + 1 : begin]);
        }
        begin = end;
    }
}

void PDFRasterShapeBuilder::addEdges(std::vector<Edge>* edges, const PDFRasterShape& shape)
{
    if (shape.isRectangle())
    {
        addEdge(edges, QPointF(shape.m_left, shape.m_top), QPointF(shape.m_left, shape.m_bottom));
        addEdge(edges, QPointF(shape.m_right, shape.m_bottom), QPointF(shape.m_right, shape.m_top));
        return;
    }
    for (Edge edge : shape.m_outline->edges)
    {
        edge.move(shape.m_x, shape.m_y);
        if (edge.y1 < edge.y2)
        {
            edges->push_back(edge);
        }
    }
}

std::optional<std::array<double, 4>> PDFRasterShapeBuilder::getRectangle(const std::array<QPointF, 4>& points)
{
    const bool isHorizontalFirst = points[0].y() == points[1].y() && points[1].x() == points[2].x() && points[2].y() == points[3].y() && points[3].x() == points[0].x();
    const bool isVerticalFirst = points[0].x() == points[1].x() && points[1].y() == points[2].y() && points[2].x() == points[3].x() && points[3].y() == points[0].y();
    if (!isHorizontalFirst && !isVerticalFirst)
    {
        return std::nullopt;
    }
    const auto [left, right] = std::minmax({ points[0].x(), points[2].x() });
    const auto [top, bottom] = std::minmax({ points[0].y(), points[2].y() });
    return std::array<double, 4>{ left, top, right, bottom };
}

std::optional<std::array<double, 4>> PDFRasterShapeBuilder::getRectangle(const PDFRasterGeometry& geometry, const QTransform& toDevice)
{
    using Element = PDFRasterGeometry::Element;

    const std::vector<Element>& elements = geometry.elements;
    const size_t pointCount = geometry.points.size();
    const size_t elementCount = elements.size() - (elements.back() == Element::Close ? 1 : 0);
    if (elementCount != pointCount || (pointCount != 4 && (pointCount != 5 || geometry.points[4] != geometry.points[0])) ||
        elements.front() != Element::Move || std::any_of(elements.cbegin() + 1, elements.cbegin() + elementCount, [](Element element) { return element != Element::Line; }))
    {
        return std::nullopt;
    }

    std::array<QPointF, 4> points;
    for (size_t i = 0; i < 4; ++i)
    {
        points[i] = PDFRasterFillFlattener::mapLinear(toDevice, geometry.points[i]) + QPointF(toDevice.dx(), toDevice.dy());
    }
    return getRectangle(points);
}

PDFRasterGeometry PDFRasterShapeBuilder::createGeometry(const QPainterPath& path)
{
    using Element = PDFRasterGeometry::Element;

    PDFRasterGeometry geometry;
    geometry.fillRule = path.fillRule();
    const int elementCount = path.elementCount();
    geometry.elements.reserve(size_t(elementCount));
    geometry.points.reserve(size_t(elementCount));
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        geometry.points.emplace_back(element.x, element.y);
        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                geometry.elements.push_back(Element::Move);
                break;
            case QPainterPath::LineToElement:
                geometry.elements.push_back(Element::Line);
                break;
            case QPainterPath::CurveToElement:
                geometry.elements.push_back(Element::Cubic);
                break;
            case QPainterPath::CurveToDataElement:
                break;
        }
    }
    return geometry;
}

void PDFRasterShapeBuilder::addToPath(const PDFRasterGeometry& geometry, QPainterPath* path)
{
    struct Handler
    {
        void move(const QPointF& point) { path->moveTo(point); }
        void line(const QPointF& point) { path->lineTo(point); }
        void cubic(const QPointF& control1, const QPointF& control2, const QPointF& point) { path->cubicTo(control1, control2, point); }
        void close() { path->closeSubpath(); }

        QPainterPath* path;
    };

    path->setFillRule(geometry.fillRule);
    Handler handler{ path };
    PDFRasterGeometryReader::read(geometry, handler);
}

bool PDFRasterShapeBuilder::hasThinSubpath(const PDFRasterGeometry& geometry, const QTransform& toDevice)
{
    // A subpath, whose control polygon has m points, has no winding number over m / 2, so its area is at least the signed area divided by m / 2.
    // The area is at most the length (the diagonal of the box) times the width.
    struct Handler
    {
        void move(const QPointF& point) { finish(); add(point); }
        void line(const QPointF& point) { add(point); }
        void cubic(const QPointF& control1, const QPointF& control2, const QPointF& point) { add(control1); add(control2); add(point); }
        void close() { }

        void add(const QPointF& point)
        {
            const QPointF mapped = PDFRasterFillFlattener::mapLinear(toDevice, point);
            if (count == 0)
            {
                start = mapped;
                box = std::array<double, 4>{ 0.0, 0.0, 0.0, 0.0 };
                area = 0.0;
                previous = QPointF();
            }
            const QPointF relative = mapped - start;
            area += previous.x() * relative.y() - previous.y() * relative.x();
            box = { std::min(box[0], relative.x()), std::min(box[1], relative.y()), std::max(box[2], relative.x()), std::max(box[3], relative.y()) };
            previous = relative;
            ++count;
        }

        void finish()
        {
            // The doubled area is divided by m, that is the area by m / 2
            const double minimumWidth = std::abs(area) / (double(count) * std::hypot(box[2] - box[0], box[3] - box[1]));
            isThin = isThin || (count > 1 && !(minimumWidth >= 1.001 * PDFDeviceGeometry::MINIMUM_WIDTH));
            count = 0;
        }

        const QTransform& toDevice;
        QPointF start;
        QPointF previous;
        std::array<double, 4> box = { };
        double area = 0.0;
        size_t count = 0;
        bool isThin = false;
    };

    Handler handler{ toDevice };
    PDFRasterGeometryReader::read(geometry, handler);
    handler.finish();
    return handler.isThin;
}

std::optional<PDFRasterShapeBuilder::Box> PDFRasterShapeBuilder::getDeviceBox(const PDFRasterGeometry& geometry, const QTransform& toDevice)
{
    if (geometry.points.empty())
    {
        return std::nullopt;
    }

    const QPointF first = PDFRasterFillFlattener::mapLinear(toDevice, geometry.points.front());
    double left = first.x();
    double top = first.y();
    double right = left;
    double bottom = top;
    double sum = 0.0;
    for (const QPointF& point : geometry.points)
    {
        const QPointF mapped = PDFRasterFillFlattener::mapLinear(toDevice, point);
        left = std::min(left, mapped.x());
        top = std::min(top, mapped.y());
        right = std::max(right, mapped.x());
        bottom = std::max(bottom, mapped.y());
        sum += 0.0 * mapped.x() + 0.0 * mapped.y();
    }

    const Box box{ left + toDevice.dx(), top + toDevice.dy(), right + toDevice.dx(), bottom + toDevice.dy() };
    const PDFDeviceGeometry::Range range = PDFDeviceGeometry::getRange(QRectF(QPointF(box.left, box.top), QPointF(box.right, box.bottom)));
    return sum == 0.0 && range != PDFDeviceGeometry::Range::Invalid ? std::make_optional(box) : std::nullopt;
}

PDFRasterShape PDFRasterShapeBuilder::createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isShared, PDFRasterOutlineCache* cache, bool isByCells)
{
    if (geometry.isEmpty() || page.isEmpty() || !toDevice.isAffine())
    {
        return PDFRasterShape();
    }

    const std::optional<Box> deviceBox = getDeviceBox(geometry, toDevice);
    if (!deviceBox)
    {
        return PDFRasterShape();
    }
    if (const std::optional<std::array<double, 4>> rectangle = getRectangle(geometry, toDevice))
    {
        const auto [left, top, right, bottom] = *rectangle;
        return createRectangle(left, top, right, bottom, page);
    }

    const double x = toDevice.dx();
    const double y = toDevice.dy();
    const QRectF pageRect = getPageRect(page);
    if (deviceBox->isOutside(pageRect))
    {
        return PDFRasterShape();
    }

    // The curves of a large shape are divided only in the page
    const bool isLarge = !deviceBox->isNearPage(pageRect);
    auto createPolygons = [&](double flattenedX, double flattenedY)
    {
        PDFRasterPolygons polygons;
        for (int attempt = 0; attempt < PDFRasterPointLimit::ATTEMPT_COUNT; ++attempt)
        {
            const PDFRasterPointLimit limit(geometry.elements.size(), attempt);
            polygons = PDFRasterPolygons();
            polygons.points.reserve(4 * geometry.points.size());
            PDFRasterFillFlattener flattener(toDevice, flattenedX, flattenedY, isLarge ? &pageRect : nullptr, limit, &polygons);
            PDFRasterGeometryReader::read(geometry, flattener);
            flattener.finish();
            if (!flattener.isOverflow())
            {
                break;
            }
        }
        return polygons;
    };
    if (isLarge || !isShared)
    {
        return createShape(createPolygons(x, y), geometry.fillRule, page, isByCells);
    }

    const PDFRasterOutlineCache::Data::Key key = getCacheKey(geometry, toDevice);
    if (cache)
    {
        const auto it = cache->m_data->outlines.find(key);
        if (it != cache->m_data->outlines.cend())
        {
            return createShape(it->second, x, y, page);
        }
    }

    std::shared_ptr<const PDFRasterOutline> outline = createOutline(createPolygons(0.0, 0.0), geometry.fillRule, true, false);
    if (cache)
    {
        cache->m_data->outlines.emplace(key, outline);
        cache->m_data->work += outline->work;
        cache->m_data->size += outline->getDataSize();
    }
    return createShape(std::move(outline), x, y, page);
}

PDFRasterShape PDFRasterShapeBuilder::createWidenedFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page)
{
    if (geometry.isEmpty() || !toDevice.isAffine() || !hasThinSubpath(geometry, toDevice))
    {
        return createFill(geometry, toDevice, page, false);
    }

    if (!getDeviceBox(geometry, toDevice))
    {
        return PDFRasterShape();
    }
    QPainterPath path;
    addToPath(geometry, &path);
    path = PDFDeviceGeometry::getDrawablePath(path, toDevice);
    const PDFDeviceGeometry::Fill fill = PDFDeviceGeometry(toDevice).getFill(path);
    if (fill.thinPath.isEmpty())
    {
        return createFill(geometry, toDevice, page, false);
    }
    if (fill.path.isEmpty())
    {
        return createFill(createGeometry(fill.thinPath), toDevice, page, false);
    }

    // The union by the nonzero rule: the other subpaths are normalized, their winding number is 0 or 1, and the rectangles of the thin ones get the
    // positive one too. If the others cannot be normalized (a hostile path), the thin subpaths are not widened.
    const PDFRasterShape thickShape = createFill(createGeometry(fill.path), toDevice, page, true);
    if (!thickShape.isNormalized())
    {
        return createFill(geometry, toDevice, page, false);
    }
    std::vector<Edge> edges;
    if (!thickShape.isEmpty())
    {
        addEdges(&edges, thickShape);
    }
    for (const QPolygonF& polygon : fill.thinPath.toSubpathPolygons(toDevice))
    {
        const size_t begin = edges.size();
        double area = 0.0;
        for (qsizetype i = 1; i < polygon.size(); ++i)
        {
            addEdge(&edges, polygon[i - 1], polygon[i]);
            // The area on the right side of the edge
            area += (polygon[i].y() - polygon[i - 1].y()) * (polygon[i].x() + polygon[i - 1].x() - 2.0 * polygon[0].x());
        }
        for (size_t i = begin; i < edges.size() && area > 0.0; ++i)
        {
            edges[i].winding = -edges[i].winding;
        }
    }
    std::shared_ptr<PDFRasterOutline> outline = createOutline(std::move(edges), Qt::WindingFill);
    outline->finish();
    return createShape(std::move(outline), 0.0, 0.0, page);
}

PDFRasterShape PDFRasterShapeBuilder::createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page)
{
    if (geometry.isEmpty() || page.isEmpty() || !toDevice.isAffine() || !std::isfinite(stroke.width) || !getDeviceBox(geometry, toDevice))
    {
        return PDFRasterShape();
    }

    // The same pen as PDFPainterHelper::createPenFromState has
    const PDFReal width = std::max(stroke.width, 0.0);
    const PDFReal unit = PDFPainterHelper::getPenUnit(width);
    QPen pen(Qt::black);
    pen.setWidthF(width / unit);
    pen.setCapStyle(stroke.cap);
    pen.setJoinStyle(stroke.join == Qt::MiterJoin ? Qt::SvgMiterJoin : stroke.join);
    pen.setMiterLimit(stroke.miterLimit);
    const std::vector<PDFReal>& dashArray = stroke.dash.getDashArray();
    const bool isDashed = std::any_of(dashArray.cbegin(), dashArray.cend(), [](PDFReal length) { return length > 0.0; });
    if (isDashed)
    {
        pen.setStyle(Qt::CustomDashLine);
        pen.setDashPattern(stroke.dash.createForQPen(width));
        pen.setDashOffset(stroke.dash.createOffsetForQPen(width));
    }

    const QTransform matrix = QTransform::fromScale(unit, unit) * toDevice;
    const double sum = std::hypot(matrix.m11() + matrix.m22(), matrix.m12() - matrix.m21());
    const double difference = std::hypot(matrix.m11() - matrix.m22(), matrix.m12() + matrix.m21());
    const double maximumScale = 0.5 * (sum + difference);
    const double radius = 0.5 * std::max(pen.widthF() * maximumScale, PDFDeviceGeometry::HAIRLINE_WIDTH);
    if (!std::isfinite(radius))
    {
        return PDFRasterShape();
    }

    // Nothing farther from the page can be seen: the miters and the corners of the square caps are the farthest parts of a line
    const double extent = 1.0 + radius * std::max({ 1.5, pen.joinStyle() == Qt::SvgMiterJoin ? stroke.miterLimit : 1.0 });
    const QRectF visibleArea = getPageRect(page).adjusted(-extent, -extent, extent, extent);
    const PDFDeviceGeometry deviceGeometry(matrix, 1.0, !stroke.isFilledToo);

    // The usual pen is a circle in the device too, the angles are the same there
    QTransform toPen = matrix;
    if (std::min(sum, difference) > 1e-9 * std::max(sum, difference))
    {
        const PDFDeviceGeometry::Stroke space = deviceGeometry.getPenSpace(pen);
        toPen = space.isUserSpace ? QTransform() : matrix * space.matrix.inverted();
    }

    PDFRasterPolygons polygons;
    for (int attempt = 0; attempt < PDFRasterPointLimit::ATTEMPT_COUNT; ++attempt)
    {
        const PDFRasterPointLimit limit(geometry.elements.size(), attempt);
        QPainterPath path;
        PDFRasterFlattenedCurves curves;
        PDFRasterLineFlattener flattener(matrix, toPen, 1.0 / unit, radius, isDashed ? nullptr : &visibleArea, limit, &path, &curves);
        PDFRasterGeometryReader::read(geometry, flattener);
        flattener.finish();
        if (flattener.isOverflow())
        {
            continue;
        }
        const PDFDeviceGeometry::Stroke line = deviceGeometry.getStroke(path, pen, !curves.parts.empty());
        if (line.pen.style() == Qt::NoPen)
        {
            return PDFRasterShape();
        }

        polygons = PDFRasterPolygons();
        PDFRasterStroker stroker(line.pen, line.matrix, line.isUserSpace ? maximumScale : 2.0 * radius / line.pen.widthF(), limit, &polygons);
        stroker.addPath(line.path, line.positions, curves, line.isUserSpace ? QTransform() : matrix * line.matrix.inverted());
        if (!stroker.isOverflow())
        {
            break;
        }
    }
    return createShape(std::move(polygons), Qt::WindingFill, page);
}

PDFRasterPolygons PDFRasterShapeBuilder::cut(const PDFRasterPolygons& polygons, const QRectF& rectangle)
{
    struct Side
    {
        bool isVertical;    // Is y limited?
        double sign;
        double limit;       // sign * coordinate is at most this one
    };
    const std::array<Side, 4> sides = { Side{ false, -1.0, -rectangle.left() }, Side{ false, 1.0, rectangle.right() },
                                        Side{ true, -1.0, -rectangle.top() }, Side{ true, 1.0, rectangle.bottom() } };

    PDFRasterPolygons result;
    std::vector<QPointF> points;
    std::vector<QPointF> cutPoints;
    size_t begin = 0;
    for (const size_t end : polygons.ends)
    {
        points.assign(polygons.points.cbegin() + begin, polygons.points.cbegin() + end);
        begin = end;
        for (const Side& side : sides)
        {
            cutPoints.clear();
            for (size_t i = 0; i < points.size(); ++i)
            {
                // The new point does not depend on the direction of the line, so a line in two polygons is cut at the same place. It is computed from
                // the end, which is nearer to the side: from a very far one, the rounding would be larger than the page.
                const QPointF& previous = points[i > 0 ? i - 1 : points.size() - 1];
                const QPointF& current = points[i];
                const double previousValue = side.sign * (side.isVertical ? previous.y() : previous.x());
                const double currentValue = side.sign * (side.isVertical ? current.y() : current.x());
                const bool isPreviousInside = previousValue <= side.limit;
                const bool isCurrentInside = currentValue <= side.limit;
                if (isPreviousInside != isCurrentInside)
                {
                    // The halves do not overflow, but those of the smallest numbers are zero: any point of such a line is on the side then
                    const double previousDistance = std::abs(side.limit * 0.5 - previousValue * 0.5);
                    const double currentDistance = std::abs(side.limit * 0.5 - currentValue * 0.5);
                    const bool isPreviousNear = previousDistance != currentDistance ? previousDistance < currentDistance : isPreviousInside;
                    const double distance = previousDistance + currentDistance;
                    const double ratio = distance > 0.0 ? std::min(previousDistance, currentDistance) / distance : 0.0;
                    QPointF point = (isPreviousNear ? previous : current) * (1.0 - ratio) + (isPreviousNear ? current : previous) * ratio;
                    (side.isVertical ? point.ry() : point.rx()) = side.sign * side.limit;
                    cutPoints.push_back(point);
                }
                if (isCurrentInside)
                {
                    cutPoints.push_back(current);
                }
            }
            std::swap(points, cutPoints);
        }
        if (points.size() >= 3)
        {
            result.points.insert(result.points.end(), points.cbegin(), points.cend());
            result.ends.push_back(result.points.size());
        }
    }
    return result;
}

void PDFRasterShapeBuilder::cutEdge(std::vector<Edge>* edges, const Edge& edge, const Box& box)
{
    const double top = std::max(edge.y1, box.top);
    const double bottom = std::min(edge.y2, box.bottom);
    if (!(top < bottom))
    {
        return;
    }

    // Which of the three parts from the top to the bottom are on the left side, inside and on the right side
    const double left = box.left;
    const double right = box.right;
    const double minimum = std::min(edge.x1, edge.x2);
    const double maximum = std::max(edge.x1, edge.x2);

    // The parts between the crossings with both sides
    std::array<double, 4> positions = { top, top, bottom, bottom };
    if (minimum < left && maximum > left)
    {
        positions[edge.slope > 0.0 ? 1 : 2] = std::clamp(edge.getY(left), top, bottom);
    }
    if (minimum < right && maximum > right)
    {
        positions[edge.slope > 0.0 ? 2 : 1] = std::clamp(edge.getY(right), top, bottom);
    }

    std::array<double, 3> sides = { left, std::numeric_limits<double>::quiet_NaN(), right };
    if (edge.slope < 0.0)
    {
        std::swap(sides.front(), sides.back());
    }
    if (maximum <= left || minimum >= right)
    {
        sides[1] = maximum <= left ? left : right;
    }

    for (size_t i = 0; i < sides.size(); ++i)
    {
        if (!(positions[i] < positions[i + 1]))
        {
            continue;
        }

        Edge part = edge;
        part.y1 = positions[i];
        part.y2 = positions[i + 1];
        if (std::isnan(sides[i]))
        {
            // The rounding must not move it out of the rectangle
            part.x1 = std::clamp(part.y1 > edge.y1 ? edge.getX(part.y1) : edge.x1, left, right);
            part.x2 = std::clamp(part.y2 < edge.y2 ? edge.getX(part.y2) : edge.x2, left, right);
        }
        else
        {
            part.x1 = part.x2 = part.lineX = sides[i];
            part.lineY = part.y1;
            part.slope = 0.0;
        }
        edges->push_back(part);
    }
}

PDFRasterShape PDFRasterShapeBuilder::cut(const PDFRasterShape& shape, const PDFRasterShape& rectangle)
{
    const QRect page = shape.m_bounds & rectangle.m_bounds;
    if (page.isEmpty())
    {
        return PDFRasterShape();
    }
    if (shape.isRectangle())
    {
        return createRectangle(std::max(shape.m_left, rectangle.m_left), std::max(shape.m_top, rectangle.m_top),
                               std::min(shape.m_right, rectangle.m_right), std::min(shape.m_bottom, rectangle.m_bottom), page);
    }

    if (!shape.m_outline->isNormalized)
    {
        // Each cell is cut, when it is drawn
        PDFRasterShape result = shape;
        result.m_bounds = QRect();
        result.m_isCut = true;
        setBox(&result, std::max(shape.m_left, rectangle.m_left), std::max(shape.m_top, rectangle.m_top),
               std::min(shape.m_right, rectangle.m_right), std::min(shape.m_bottom, rectangle.m_bottom), page);
        return result.isEmpty() ? PDFRasterShape() : result;
    }

    const Box box{ rectangle.m_left, rectangle.m_top, rectangle.m_right, rectangle.m_bottom };
    std::shared_ptr<PDFRasterOutline> outline = std::make_shared<PDFRasterOutline>();
    for (Edge edge : shape.m_outline->edges)
    {
        edge.move(shape.m_x, shape.m_y);
        cutEdge(&outline->edges, edge, box);
    }
    outline->finish();
    return createShape(std::move(outline), 0.0, 0.0, page);
}

void PDFRasterShapeBuilder::addNearEdges(std::vector<Edge>* edges, const PDFRasterShape& shape, const Box& box, int operand)
{
    // An edge on the left side of the box changes the winding number inside, one over it, under it or behind it does not. The edges behind the
    // right side of a cut shape are moved to this side by the cut: they close the area there, so they are left out only behind another side.
    const Box shapeBox{ shape.m_left, shape.m_top, shape.m_right, shape.m_bottom };
    const double right = shape.m_isCut && shape.m_right <= box.right ? std::numeric_limits<double>::infinity() : box.right;
    for (Edge edge : shape.m_outline->edges)
    {
        edge.move(shape.m_x, shape.m_y);
        edge.operand = operand;
        if (edge.y2 <= box.top || edge.y1 >= box.bottom || (edge.x1 > right && edge.x2 > right))
        {
            continue;
        }
        if (shape.m_isCut)
        {
            cutEdge(edges, edge, shapeBox);
        }
        else
        {
            edges->push_back(edge);
        }
    }
}

PDFRasterShapeBuilder::Side PDFRasterShapeBuilder::getSide(const PDFRasterShape& shape, const QRect& pixels)
{
    if (shape.m_isCut && !(shape.m_left <= pixels.left() && shape.m_top <= pixels.top() &&
                           shape.m_right >= double(pixels.left()) + pixels.width() && shape.m_bottom >= double(pixels.top()) + pixels.height()))
    {
        return Side::Crossed;
    }

    const double left = pixels.left() - shape.m_x;
    const double top = pixels.top() - shape.m_y;
    const double right = left + pixels.width();
    const double bottom = top + pixels.height();
    int winding = 0;                                // On the left side of the pixels at their top
    std::vector<std::pair<double, int>> changes;    // Changes of the winding number under it
    for (const Edge& edge : shape.m_outline->edges)
    {
        if (edge.y2 <= top || edge.y1 >= bottom || (edge.x1 >= right && edge.x2 >= right))
        {
            continue;
        }
        const double x1 = edge.getX(std::max(top, edge.y1));
        const double x2 = edge.getX(std::min(bottom, edge.y2));
        if (x1 >= right && x2 >= right)
        {
            continue;
        }
        if (x1 > left || x2 > left)
        {
            return Side::Crossed;
        }
        if (edge.y1 <= top)
        {
            winding += edge.winding;
        }
        else
        {
            changes.emplace_back(edge.y1, edge.winding);
        }
        if (edge.y2 < bottom)
        {
            changes.emplace_back(edge.y2, -edge.winding);
        }
    }

    // A horizontal line, which is not among the edges, goes through the pixels, where the number changes
    std::sort(changes.begin(), changes.end());
    for (size_t i = 0; i < changes.size();)
    {
        const double y = changes[i].first;
        int change = 0;
        for (; i < changes.size() && changes[i].first == y; ++i)
        {
            change += changes[i].second;
        }
        if (change != 0)
        {
            return Side::Crossed;
        }
    }
    const bool isInside = shape.m_outline->fillRule == Qt::OddEvenFill ? winding % 2 != 0 : winding != 0;
    return isInside ? Side::Inside : Side::Outside;
}

std::optional<PDFRasterShape> PDFRasterShapeBuilder::intersect(const PDFRasterShape& shape, const PDFRasterShape& clip, qint64* remainingWork)
{
    if (clip.isRectangle())
    {
        // The result has at most three times more edges than the shape, so the work needs no limit
        const QRect& bounds = shape.m_bounds;
        const bool isContained = clip.m_left <= bounds.left() && clip.m_top <= bounds.top() &&
                                 clip.m_right >= double(bounds.left()) + bounds.width() && clip.m_bottom >= double(bounds.top()) + bounds.height();
        return isContained ? shape : cut(shape, clip);
    }

    const QRect common = shape.m_bounds & clip.m_bounds;
    const Box box{ std::max(shape.m_left, clip.m_left), std::max(shape.m_top, clip.m_top), std::min(shape.m_right, clip.m_right), std::min(shape.m_bottom, clip.m_bottom) };
    if (common.isEmpty() || !(box.left < box.right) || !(box.top < box.bottom))
    {
        return PDFRasterShape();
    }

    const PDFRasterOutline& clipOutline = *clip.m_outline;
    if (!shape.isRectangle())
    {
        const PDFRasterOutline& shapeOutline = *shape.m_outline;
        if (shape.m_x == clip.m_x && shape.m_y == clip.m_y && !shape.m_isCut && !clip.m_isCut &&
            shapeOutline.isNormalized == clipOutline.isNormalized && (shapeOutline.isNormalized || shapeOutline.fillRule == clipOutline.fillRule) &&
            shapeOutline.edges == clipOutline.edges)
        {
            // A path painted and used as a clip at once, however complex it is
            return shape;
        }
    }

    const size_t edgeCount = shape.getEdgeCount() + clip.getEdgeCount();
    if (edgeCount > PDFRasterClips::MAXIMUM_INTERSECTED_EDGES || *remainingWork <= 0)
    {
        return std::nullopt;
    }
    *remainingWork -= qint64(edgeCount / 4);

    const Side side = getSide(clip, shape.m_bounds);
    if (side != Side::Crossed)
    {
        return side == Side::Inside ? shape : PDFRasterShape();
    }

    if (shape.isRectangle())
    {
        const PDFRasterShape result = cut(clip, shape);
        *remainingWork -= qint64(PDFRasterOutline::RESULT_EDGE_WORK * (result.isNormalized() ? result.getEdgeCount() : 0));
        return result;
    }

    std::vector<Edge> edges;
    addNearEdges(&edges, shape, box, 0);
    addNearEdges(&edges, clip, box, 1);
    const size_t nearEdgeCount = edges.size();
    const PDFRasterOutline& shapeOutline = *shape.m_outline;
    PDFRasterResolver resolver;
    const size_t maximumCrossings = PDFRasterResolver::getMaximumCrossings(nearEdgeCount) + PDFRasterCellGrid::EXACT_CROSSINGS;
    const bool isIntersected = resolver.intersect(&edges, shapeOutline.fillRule, clipOutline.fillRule, maximumCrossings);
    *remainingWork -= qint64(resolver.getWork() + (isIntersected ? PDFRasterOutline::RESULT_EDGE_WORK * edges.size() : 0));
    if (!isIntersected)
    {
        return std::nullopt;
    }

    std::shared_ptr<PDFRasterOutline> outline = std::make_shared<PDFRasterOutline>();
    outline->edges = std::move(edges);
    outline->finish();
    return createShape(std::move(outline), 0.0, 0.0, common);
}

/// Adds the exact areas of the edges in the pixels of one area.
///
/// The coverage of the pixel p by an edge is the area of the part of the pixel on the right side of the edge, in the rows, where the edge is. A pixel, which
/// is whole on its right side, has exactly the rounded height, also when the edge goes along the left side of the pixel.
/// It is a function of the edge and of the pixel only, rounded to an integer in units of 2^-24. The sum of these integers does not depend on
/// their order, so the result does not depend on the area, on the index of the edges, or on anything else. The heights are
/// rounded as differences of rounded positions, so the pixels behind a closed outline have exactly 0.
///
/// A row keeps the differences of neighboring pixels, therefore an edge changes only the pixels, which it crosses, and one more.
class PDFRasterAccumulator
{
public:
    static constexpr int ONE = 1 << 24;

    /// \param area Computed pixels
    /// \param differences Rows of zeros, each has one more value than the area has columns
    /// \param rowLength Distance of the rows
    /// \param rowBegins First pixel with a difference in each row; a change of the whole row is only in its first value and does not count here
    /// \param rowEnds Behind the last one
    PDFRasterAccumulator(const QRect& area, int* differences, int rowLength, int* rowBegins, int* rowEnds) :
        m_left(area.left()),
        m_top(area.top()),
        m_right(area.left() + area.width()),
        m_bottom(area.top() + area.height()),
        m_differences(differences),
        m_rowLength(rowLength),
        m_rowBegins(rowBegins),
        m_rowEnds(rowEnds)
    {

    }

    /// Adds an edge moved by \p x and \p y. Its winding number is 1 or -1.
    void addEdge(const PDFRasterEdge& edge, double x, double y);

    /// The numbers are in the range of integers. The functions of the standard library are calls without SSE 4.1.
    static int floor(double value)
    {
        const int result = int(value);
        return result - int(double(result) > value);
    }

    static int ceil(double value)
    {
        const int result = int(value);
        return result + int(double(result) < value);
    }

private:
    static int round(double value) { return int(value * double(ONE) + 0.5); }

    /// Adds the part of an edge in one row
    /// \param x1 Position at the top or at the bottom
    /// \param x2 The other one
    /// \param height Exact height of the part
    /// \param cover The rounded height with the sign of the edge
    void addPart(int row, double x1, double x2, double height, int cover, int winding);

    const int m_left;
    const int m_top;
    const int m_right;
    const int m_bottom;
    int* m_differences;
    const int m_rowLength;
    int* m_rowBegins;
    int* m_rowEnds;
};

void PDFRasterAccumulator::addPart(int row, double x1, double x2, double height, int cover, int winding)
{
    int* values = m_differences + qsizetype(row) * m_rowLength;
    const double left = x1 < x2 ? x1 : x2;
    const double right = x1 < x2 ? x2 : x1;
    if (right <= m_left)
    {
        values[0] += cover * winding;
        return;
    }
    if (left >= m_right)
    {
        return;
    }

    const int firstPixel = floor(left);
    const int lastPixel = std::max(ceil(right) - 1, firstPixel);
    const int begin = std::max(firstPixel, m_left);
    int previous = 0;
    if (firstPixel == lastPixel)
    {
        previous = right <= firstPixel ? cover : std::min(round(height * (firstPixel + 1 - 0.5 * (left + right))), cover);
        values[begin - m_left] += previous * winding;
    }
    else
    {
        // A width near to zero (from the smallest numbers) would make the density infinite; its squares are zero anyway
        const double density = height / std::max(right - left, 1.0e-200);
        const int end = std::min(lastPixel + 1, m_right);
        for (int pixel = begin; pixel < end; ++pixel)
        {
            double area = 0.0;
            if (pixel == firstPixel)
            {
                const double width = pixel + 1 - left;
                area = 0.5 * density * width * width;
            }
            else if (pixel == lastPixel)
            {
                const double width = right - pixel;
                area = height - 0.5 * density * width * width;
            }
            else
            {
                area = density * (pixel + 0.5 - left);
            }
            const int current = std::min(round(area), cover);
            values[pixel - m_left] += (current - previous) * winding;
            previous = current;
        }
    }

    // The pixel behind the edge is covered on the whole height. There is one more value behind the row for it.
    const int behind = std::min(lastPixel + 1, m_right);
    values[behind - m_left] += (cover - previous) * winding;
    m_rowBegins[row] = std::min(m_rowBegins[row], begin - m_left);
    m_rowEnds[row] = std::max(m_rowEnds[row], behind - m_left + 1);
}

void PDFRasterAccumulator::addEdge(const PDFRasterEdge& sourceEdge, double x, double y)
{
    PDFRasterEdge edge = sourceEdge;
    edge.y1 += y;
    edge.y2 += y;
    edge.lineY += y;
    if (edge.y2 <= m_top || edge.y1 >= m_bottom)
    {
        return;
    }
    edge.x1 += x;
    edge.x2 += x;
    edge.lineX += x;
    if (edge.x1 >= m_right && edge.x2 >= m_right)
    {
        return;
    }

    int row = m_top;
    double partTop = m_top;
    double partX = 0.0;
    if (edge.y1 > m_top)
    {
        row = floor(edge.y1);
        partTop = edge.y1;
        partX = edge.x1;
    }
    else
    {
        partX = edge.getX(m_top);
    }

    const double end = std::min(edge.y2, double(m_bottom));
    while (partTop < end)
    {
        const bool isWholeRow = partTop == row && end >= row + 1;
        const double partBottom = std::min(end, double(row + 1));
        const double partEndX = partBottom < edge.y2 ? edge.getX(partBottom) : edge.x2;
        const int cover = isWholeRow ? ONE : round(partBottom - row) - round(partTop - row);
        addPart(row - m_top, partX, partEndX, partBottom - partTop, cover, edge.winding);
        partTop = partBottom;
        partX = partEndX;
        ++row;
    }
}

/// Creates the rows of the coverage from the accumulated differences
class PDFRasterCoverageRow
{
public:
    PDFRasterCoverageRow() = delete;

    static constexpr int ONE = PDFRasterAccumulator::ONE;

    /// Buffers of writeSampled
    struct Samples
    {
        /// Edge crossed by a line
        struct Crossing
        {
            double x = 0.0;
            const PDFRasterEdge* edge = nullptr;

            /// The same order for every drawn part, also of the crossings at one place
            bool operator<(const Crossing& other) const { return x != other.x ? x < other.x : edge->winding < other.edge->winding; }
        };

        std::vector<Crossing> crossings;    ///< From the left to the right
        std::vector<double> sums;           ///< Of the pixels of one row
        std::vector<size_t> edgeCounts;     ///< Numbers of the edges in the rows
    };

    /// A coverage closer to 0 or 1 is exactly 0 or 1. It removes the rounding of the edges, which meet inside of the shape. The formula is that
    /// of PDFGraphicsKernelTable::runningCoverage, with the same bits.
    static constexpr int MARGIN = 32;
    static constexpr float SCALE = 1.0f / float(ONE - 2 * MARGIN);

    /// Number of the values of a row for the kernels
    static int getCount(int width) { return PDFGraphicsKernelMemory::getRowLength(width, int(sizeof(float))); }

    static float getValue(int sum)
    {
        const float value = (float(sum) - float(MARGIN)) * SCALE;
        return value > 0.0f ? (value < 1.0f ? value : 1.0f) : 0.0f;
    }

    /// Zeros behind the area of the plane
    static void clearEnd(float* target, int width) { std::fill(target + width, target + getCount(width), 0.0f); }

    /// Finds out, whether all the rows are 0 or 1
    static PDFRasterFill getFill(int height, const int* differences, int rowLength, const int* rowEnds);

    /// Writes the rows of the area, if \p fill is Partial. The differences are zero after it.
    /// \param plane The plane with the area; the area begins at an aligned column or not
    static void write(const PDFRasterPlane& plane, const QRect& area, PDFRasterFill fill, int* differences, int rowLength, const int* rowBegins, const int* rowEnds);

    /// Sorts the crossings, which are mostly sorted already
    static void sort(std::vector<Samples::Crossing>& crossings);

    /// Writes the coverage of a crowded cell by the means of horizontal lines (PDFRasterCellGrid::MAXIMUM_SAMPLED_LINES)
    /// \param edges Edges of the cell sorted by their upper ends, as a failed PDFRasterResolver::resolve leaves them
    /// \returns the work
    static size_t writeSampled(const PDFRasterPlane& plane, const std::vector<PDFRasterEdge>& edges, Qt::FillRule fillRule, Samples& samples);

    /// Fills a part of a plane by a constant
    static void fill(const PDFRasterPlane& plane, const QRect& area, float value)
    {
        const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
        const int count = getCount(area.width());
        for (int y = area.top(); y < area.top() + area.height(); ++y)
        {
            float* target = plane.getRow(y);
            kernel.fill(target, value, count);
            clearEnd(target, area.width());
        }
    }
};

struct PDFRasterShape::Workspace::Data
{
    /// Differences of the coverage of the neighboring pixels, always zero between the calls
    PDFGraphicsKernelMemory differenceMemory;
    int* differences = nullptr;

    /// Pixels with a difference in each row
    std::vector<int> rowBegins;
    std::vector<int> rowEnds;

    /// Edges of a cell of a large shape
    PDFRasterResolver resolver;
    std::vector<PDFRasterEdge> edges;
    std::vector<PDFRasterEdge> cutEdges;
    std::vector<PDFRasterCellGrid::Change> changes;
    PDFRasterCoverageRow::Samples samples;
    quint64 work = 0;
    bool isCanceled = false;

    /// Planes of the clips
    PDFGraphicsKernelMemory planeMemory;

    /// Product of a chain of masks of the clips with the number \p clipsId, for the clips nested in it and drawn next
    struct MaskProduct
    {
        quint64 clipsId = 0;
        int mask = -1;
        QRect area;
        int rowLength = 0;
        PDFRasterFill fill = PDFRasterFill::Full;
        PDFGraphicsKernelMemory memory;
        float* data = nullptr;
    };
    MaskProduct maskProduct;

    void prepareDifferences(size_t count)
    {
        if (differenceMemory.getSize() < count * sizeof(int))
        {
            differenceMemory.allocate(count * sizeof(int));
            differences = differenceMemory.takeIntegers(count);
            std::memset(differences, 0, count * sizeof(int));
        }
    }

    void prepareRows(size_t count)
    {
        rowBegins.assign(count, std::numeric_limits<int>::max());
        rowEnds.assign(count, 0);
    }
};

PDFRasterShape::Workspace::Workspace() :
    m_data(std::make_unique<Data>())
{

}

PDFRasterShape::Workspace::~Workspace() = default;

quint64 PDFRasterShape::Workspace::takeWork()
{
    return std::exchange(m_data->work, 0);
}

bool PDFRasterShape::Workspace::takeCanceled()
{
    return std::exchange(m_data->isCanceled, false);
}

PDFRasterFill PDFRasterCoverageRow::getFill(int height, const int* differences, int rowLength, const int* rowEnds)
{
    // A row without an edge has one value
    bool isEmpty = true;
    bool isFull = true;
    for (int row = 0; row < height && (isEmpty || isFull); ++row)
    {
        const float value = getValue(differences[qsizetype(row) * rowLength]);
        const bool isConstant = rowEnds[row] == 0;
        isEmpty = isEmpty && isConstant && value == 0.0f;
        isFull = isFull && isConstant && value == 1.0f;
    }
    return isEmpty ? PDFRasterFill::Empty : (isFull ? PDFRasterFill::Full : PDFRasterFill::Partial);
}

void PDFRasterCoverageRow::write(const PDFRasterPlane& plane, const QRect& area, PDFRasterFill fill, int* differences, int rowLength, const int* rowBegins, const int* rowEnds)
{
    const int width = area.width();
    const int height = area.height();

    // The kernels need whole aligned rows. Both ways give the same bits. What they write behind the area is a zero or it is written later, because the areas
    // go from the left to the right.
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int count = getCount(width);
    const int column = area.left() - plane.area.left();
    const bool isAligned = getCount(column) == column;
    for (int row = 0; row < height; ++row)
    {
        int* rowDifferences = differences + qsizetype(row) * rowLength;
        const int rowEnd = rowEnds[row];
        if (fill == PDFRasterFill::Partial)
        {
            float* target = plane.getRow(area.top() + row) + column;
            if (!isAligned)
            {
                unsigned int sum = 0;
                for (int i = 0; i < width; ++i)
                {
                    sum += unsigned(rowDifferences[i]);
                    target[i] = getValue(int(sum));
                }
            }
            else
            {
                if (rowEnd == 0)
                {
                    kernel.fill(target, getValue(rowDifferences[0]), count);
                }
                else
                {
                    kernel.runningCoverage(target, rowDifferences, 0, count);
                }
                clearEnd(target, width);
            }
        }
        rowDifferences[0] = 0;
        if (rowEnd > 0)
        {
            std::fill(rowDifferences + rowBegins[row], rowDifferences + rowEnd, 0);
        }
    }
}

void PDFRasterCoverageRow::sort(std::vector<Samples::Crossing>& crossings)
{
    // The order is nearly right, so each crossing is moved to its place from the right side. If it is too much work, it is not right at all.
    size_t remainingMoves = 4 * crossings.size();
    for (size_t i = 1; i < crossings.size(); ++i)
    {
        const Samples::Crossing crossing = crossings[i];
        size_t position = i;
        for (; position > 0 && crossing < crossings[position - 1]; --position)
        {
            crossings[position] = crossings[position - 1];
        }
        crossings[position] = crossing;
        if (i - position > remainingMoves)
        {
            std::sort(crossings.begin(), crossings.end());
            return;
        }
        remainingMoves -= i - position;
    }
}

size_t PDFRasterCoverageRow::writeSampled(const PDFRasterPlane& plane, const std::vector<PDFRasterEdge>& edges, Qt::FillRule fillRule, Samples& samples)
{
    const int left = plane.area.left();
    const int right = left + plane.area.width();
    std::vector<Samples::Crossing>& crossings = samples.crossings;

    double lineHeight = 1.0;
    auto addInterval = [&](double begin, double end)
    {
        begin = std::clamp(begin, double(left), double(right));
        end = std::min(end, double(right));
        for (int pixel = int(std::floor(begin)); pixel < end; ++pixel)
        {
            samples.sums[size_t(pixel - left)] += (std::min(end, pixel + 1.0) - std::max(begin, double(pixel))) * lineHeight;
        }
    };

    // Edges in each row: the changes of their number first
    const int top = plane.area.top();
    const int bottom = top + plane.area.height();
    std::vector<size_t>& edgeCounts = samples.edgeCounts;
    edgeCounts.assign(size_t(plane.area.height()) + 1, 0);
    for (const PDFRasterEdge& edge : edges)
    {
        if (edge.y1 < bottom && edge.y2 > top)
        {
            ++edgeCounts[size_t(std::max(PDFRasterAccumulator::floor(edge.y1), top) - top)];
            --edgeCounts[size_t(std::min(PDFRasterAccumulator::ceil(edge.y2), bottom) - top)];
        }
    }

    size_t work = 0;
    size_t next = 0;
    size_t edgeCount = 0;
    crossings.clear();
    for (int row = top; row < bottom; ++row)
    {
        edgeCount += edgeCounts[size_t(row - top)];
        int lineCount = PDFRasterCellGrid::MAXIMUM_SAMPLED_LINES;
        while (lineCount > 1 && size_t(lineCount) * edgeCount > PDFRasterCellGrid::MAXIMUM_SAMPLED_EDGES)
        {
            lineCount /= 2;
        }
        lineHeight = 1.0 / lineCount;
        work += PDFRasterCellGrid::SAMPLED_EDGE_WORK * edgeCount * size_t(lineCount);

        samples.sums.assign(size_t(plane.area.width()), 0.0);
        for (int line = 0; line < lineCount; ++line)
        {
            // The edges of the last line in their order and those, which begin here. The edges are sorted by their upper ends.
            const double y = row + (line + 0.5) * lineHeight;
            crossings.erase(std::remove_if(crossings.begin(), crossings.end(), [y](const Samples::Crossing& crossing) { return crossing.edge->y2 <= y; }), crossings.end());
            for (; next < edges.size() && edges[next].y1 <= y; ++next)
            {
                if (edges[next].y2 > y)
                {
                    crossings.push_back(Samples::Crossing{ 0.0, &edges[next] });
                }
            }
            for (Samples::Crossing& crossing : crossings)
            {
                crossing.x = crossing.edge->getX(y);
            }
            sort(crossings);

            int winding = 0;
            double begin = 0.0;
            bool isInside = false;
            for (const auto& [x, edge] : crossings)
            {
                winding += edge->winding;
                const bool isInsideNow = fillRule == Qt::OddEvenFill ? (winding & 1) != 0 : winding != 0;
                if (isInsideNow && !isInside)
                {
                    begin = x;
                }
                else if (!isInsideNow && isInside)
                {
                    addInterval(begin, x);
                }
                isInside = isInsideNow;
            }
            if (isInside)
            {
                // The edges behind the right side of the cell are not here
                addInterval(begin, right);
            }
        }

        // Rounded as the other coverages
        float* target = plane.getRow(row);
        for (int i = 0; i < plane.area.width(); ++i)
        {
            target[i] = getValue(int(samples.sums[size_t(i)] * ONE + 0.5));
        }
    }
    return work;
}

PDFRasterPlane PDFRasterPlane::getPart(const QRect& rectangle) const
{
    PDFRasterPlane part;
    part.rowLength = rowLength;

    const QRect common = area & rectangle;
    if (!common.isEmpty())
    {
        constexpr int ALIGNMENT = 16;
        const int begin = (common.left() - area.left()) / ALIGNMENT * ALIGNMENT;
        const int end = std::min((common.left() - area.left() + common.width() + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT, area.width());
        part.area = QRect(area.left() + begin, common.top(), end - begin, common.height());
        part.data = getRow(common.top()) + begin;
    }
    return part;
}

PDFRasterShape PDFRasterShape::createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isWidened, PDFRasterOutlineCache* cache)
{
    return isWidened ? PDFRasterShapeBuilder::createWidenedFill(geometry, toDevice, page) : PDFRasterShapeBuilder::createFill(geometry, toDevice, page, true, cache);
}

PDFRasterShape PDFRasterShape::createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page)
{
    return PDFRasterShapeBuilder::createStroke(geometry, stroke, toDevice, page);
}

size_t PDFRasterShape::getEdgeCount() const
{
    return m_outline ? m_outline->edges.size() : 0;
}

bool PDFRasterShape::isNormalized() const
{
    return !m_outline || m_outline->isNormalized;
}

size_t PDFRasterShape::getDrawnEdgeCount() const
{
    if (!m_outline || m_outline->isNormalized)
    {
        return getEdgeCount();
    }
    if (m_outline->grid)
    {
        return m_outline->grid->getEdgeCount();
    }
    const int columnCount = PDFRasterCellGrid::getColumn(m_bounds.right()) - PDFRasterCellGrid::getColumn(m_bounds.left()) + 1;
    const int rowCount = PDFRasterCellGrid::getRow(m_bounds.bottom()) - PDFRasterCellGrid::getRow(m_bounds.top()) + 1;
    return getEdgeCount() * size_t(columnCount) * size_t(rowCount);
}

size_t PDFRasterShape::getWork() const
{
    return m_outline ? m_outline->work : 0;
}

size_t PDFRasterShape::getDataSize() const
{
    return m_outline ? m_outline->getDataSize() : 0;
}

PDFRasterShape PDFRasterShape::createRectangle(const QRectF& box, const QRect& page)
{
    return PDFRasterShapeBuilder::createRectangle(box.left(), box.top(), box.right(), box.bottom(), page);
}

PDFRasterFill PDFRasterShape::getCoverage(const PDFRasterPlane& plane, Workspace& workspace) const
{
    const QRect area = plane.area & m_bounds;
    if (area.isEmpty())
    {
        return PDFRasterFill::Empty;
    }
    if (m_isRectangle)
    {
        return getRectangleCoverage(plane, workspace);
    }

    if (!m_outline->isNormalized)
    {
        return getCellCoverage(plane, workspace);
    }

    // The columns of the plane, the rows of the shape
    const QRect computed(plane.area.left(), area.top(), plane.area.width(), area.height());
    Workspace::Data& data = *workspace.m_data;
    const int rowLength = PDFRasterCoverageRow::getCount(computed.width() + 1);
    data.prepareDifferences(size_t(rowLength) * size_t(computed.height()));
    data.prepareRows(size_t(computed.height()));
    PDFRasterAccumulator accumulator(computed, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
    size_t edgeCount = 0;
    visitEdges(computed.top(), double(computed.top()) + computed.height(), [&](const PDFRasterEdge& edge)
    {
        accumulator.addEdge(edge, m_x, m_y);
        ++edgeCount;
    });
    data.work += PDFRasterOutline::DRAWN_EDGE_WORK * edgeCount;

    const PDFRasterFill fill = PDFRasterCoverageRow::getFill(computed.height(), data.differences, rowLength, data.rowEnds.data());
    PDFRasterCoverageRow::write(plane, computed, fill, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
    if (fill == PDFRasterFill::Empty || computed == plane.area)
    {
        return fill;
    }
    if (fill == PDFRasterFill::Full)
    {
        PDFRasterCoverageRow::fill(plane, computed, 1.0f);
    }
    PDFRasterCoverageRow::fill(plane, QRect(computed.left(), plane.area.top(), computed.width(), computed.top() - plane.area.top()), 0.0f);
    const int bottom = computed.top() + computed.height();
    PDFRasterCoverageRow::fill(plane, QRect(computed.left(), bottom, computed.width(), plane.area.top() + plane.area.height() - bottom), 0.0f);
    return PDFRasterFill::Partial;
}

PDFRasterFill PDFRasterShape::getCoverage(const PDFRasterPlane& plane, const QPointF& offset, Workspace& workspace) const
{
    if (offset.x() == 0.0 && offset.y() == 0.0)
    {
        return getCoverage(plane, workspace);
    }

    // The outline is not held by the moved shape, else the threads would wait for each other by its counter
    Q_ASSERT(isMovable());
    PDFRasterShape shape;
    PDFRasterShapeBuilder::setBox(&shape, m_left + offset.x(), m_top + offset.y(), m_right + offset.x(), m_bottom + offset.y(), plane.area);
    shape.m_outline = std::shared_ptr<const PDFRasterOutline>(std::shared_ptr<const PDFRasterOutline>(), m_outline.get());
    shape.m_x = m_x + offset.x();
    shape.m_y = m_y + offset.y();
    shape.m_isRectangle = m_isRectangle;
    return shape.getCoverage(plane, workspace);
}

template<typename Function>
void PDFRasterShape::visitEdges(double top, double bottom, Function function) const
{
    const std::vector<PDFRasterEdge>& edges = m_outline->edges;
    const std::vector<double>& blockBottoms = m_outline->blockBottoms;
    if (blockBottoms.empty())
    {
        for (const PDFRasterEdge& edge : edges)
        {
            function(edge);
        }
        return;
    }

    for (size_t block = 0; block < blockBottoms.size(); ++block)
    {
        const size_t begin = block * PDFRasterOutline::BLOCK_SIZE;
        if (edges[begin].y1 + m_y >= bottom)
        {
            break;
        }
        if (blockBottoms[block] + m_y <= top)
        {
            continue;
        }
        const size_t end = std::min(begin + PDFRasterOutline::BLOCK_SIZE, edges.size());
        for (size_t i = begin; i < end; ++i)
        {
            function(edges[i]);
        }
    }
}

void PDFRasterShape::createCellEdges(int column, int row, Workspace& workspace) const
{
    using Change = PDFRasterCellGrid::Change;
    using Part = PDFRasterCellGrid::Part;

    Workspace::Data& data = *workspace.m_data;
    std::vector<PDFRasterEdge>& edges = data.edges;
    std::vector<Change>& ownChanges = data.changes;
    edges.clear();
    ownChanges.clear();

    const double left = double(column) * PDFRasterCellGrid::CELL_WIDTH;
    const double right = left + PDFRasterCellGrid::CELL_WIDTH;
    const double top = double(row) * PDFRasterCellGrid::CELL_HEIGHT;
    const double bottom = top + PDFRasterCellGrid::CELL_HEIGHT;

    // Adds the part of the edge in the rows of the cell on the right side of its left side. An edge, which is whole behind the right side, does not matter.
    auto addEdge = [&](const PDFRasterEdge& edge)
    {
        const Part rightPart = PDFRasterCellGrid::getRightPart(edge, left);
        PDFRasterEdge part = edge;
        part.y1 = std::max(rightPart.top, top);
        part.y2 = std::min(rightPart.bottom, bottom);
        if (!(part.y1 < part.y2))
        {
            return;
        }
        // The rounding must not move it to the left side
        part.x1 = std::max(part.y1 > edge.y1 ? edge.getX(part.y1) : edge.x1, left);
        part.x2 = std::max(part.y2 < edge.y2 ? edge.getX(part.y2) : edge.x2, left);
        if (part.x1 < right || part.x2 < right)
        {
            edges.push_back(part);
        }
    };

    // Edges at the vertical line, where the winding number behind it is not zero
    auto addSide = [&](double x, PDFRasterCellGrid::Range<Change> changes, int sign)
    {
        PDFRasterEdge side;
        side.x1 = side.x2 = side.lineX = x;
        side.y2 = top;
        for (const Change& change : changes)
        {
            side.y1 = side.y2;
            side.y2 = std::clamp(change.y, top, bottom);
            if (side.y1 < side.y2 && side.winding != 0)
            {
                edges.push_back(side);
            }
            side.winding += sign * change.winding;
        }
    };

    auto addOwnChanges = [&](double y1, double y2, int winding)
    {
        ownChanges.push_back(Change{ y1, winding });
        ownChanges.push_back(Change{ y2, -winding });
    };
    auto sortOwnChanges = [&]()
    {
        std::sort(ownChanges.begin(), ownChanges.end());
        return PDFRasterCellGrid::Range<Change>{ ownChanges.data(), ownChanges.data() + ownChanges.size() };
    };

    if (m_outline->grid)
    {
        for (const unsigned int index : m_outline->grid->getEdges(column, row))
        {
            addEdge(m_outline->edges[index]);
        }
        addSide(left, m_outline->grid->getChanges(column), 1);
    }
    else
    {
        visitEdges(top, bottom, [&](const PDFRasterEdge& sourceEdge)
        {
            PDFRasterEdge edge = sourceEdge;
            edge.move(m_x, m_y);
            addEdge(edge);
            const Part leftPart = PDFRasterCellGrid::getLeftPart(edge, left);
            if (!leftPart.isEmpty())
            {
                addOwnChanges(leftPart.top, leftPart.bottom, edge.winding);
            }
        });
        addSide(left, sortOwnChanges(), 1);
    }

    if (m_isCut)
    {
        // What is behind the right side of the cell is not here, but the cut needs a closed outline: its right side is made from what is behind it
        ownChanges.clear();
        for (const PDFRasterEdge& edge : edges)
        {
            addOwnChanges(edge.y1, edge.y2, edge.winding);
        }
        addSide(right, sortOwnChanges(), -1);

        const PDFRasterShapeBuilder::Box box{ m_left, m_top, m_right, m_bottom };
        data.cutEdges.clear();
        for (const PDFRasterEdge& edge : edges)
        {
            PDFRasterShapeBuilder::cutEdge(&data.cutEdges, edge, box);
        }
        std::swap(edges, data.cutEdges);
    }
}

PDFRasterFill PDFRasterShape::getCellCoverage(const PDFRasterPlane& plane, Workspace& workspace) const
{
    constexpr int CELL_WIDTH = PDFRasterCellGrid::CELL_WIDTH;
    constexpr int CELL_HEIGHT = PDFRasterCellGrid::CELL_HEIGHT;

    const QRect area = plane.area & m_bounds;
    Workspace::Data& data = *workspace.m_data;
    bool isEmpty = true;
    bool isFull = area == plane.area;
    for (int row = PDFRasterCellGrid::getRow(area.top()); row <= PDFRasterCellGrid::getRow(area.bottom()); ++row)
    {
        for (int column = PDFRasterCellGrid::getColumn(area.left()); column <= PDFRasterCellGrid::getColumn(area.right()); ++column)
        {
            const QRect part = QRect(column * CELL_WIDTH, row * CELL_HEIGHT, CELL_WIDTH, CELL_HEIGHT) & area;
            createCellEdges(column, row, workspace);

            PDFRasterPlane partPlane = plane;
            partPlane.area = part;
            partPlane.data = plane.getRow(part.top()) + (part.left() - plane.area.left());
            const auto beforeWrite = [&]()
            {
                if (isEmpty)
                {
                    PDFRasterCoverageRow::fill(plane, plane.area, 0.0f);
                    isEmpty = false;
                }
            };

            // The whole cell is normalized, not only the drawn part
            PDFRasterFill fill = PDFRasterFill::Partial;
            const size_t edgeCount = data.edges.size();
            const size_t maximumCrossings = PDFRasterResolver::getMaximumCrossings(edgeCount) + (edgeCount <= PDFRasterCellGrid::MAXIMUM_EXACT_EDGES ? PDFRasterCellGrid::EXACT_CROSSINGS : 0);
            const bool isNormalized = data.resolver.resolve(&data.edges, m_outline->fillRule, maximumCrossings);
            data.work += data.resolver.getWork();
            if (isNormalized)
            {
                const int rowLength = PDFRasterCoverageRow::getCount(part.width() + 1);
                data.prepareRows(size_t(part.height()));
                data.prepareDifferences(size_t(rowLength) * size_t(part.height()));
                PDFRasterAccumulator accumulator(part, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
                for (const PDFRasterEdge& edge : data.edges)
                {
                    accumulator.addEdge(edge, 0.0, 0.0);
                }
                fill = PDFRasterCoverageRow::getFill(part.height(), data.differences, rowLength, data.rowEnds.data());
                if (fill != PDFRasterFill::Empty)
                {
                    beforeWrite();
                }
                PDFRasterCoverageRow::write(plane, part, fill, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
            }
            else
            {
                // So many crossings, that nothing can be recognized there
                beforeWrite();
                data.work += PDFRasterCoverageRow::writeSampled(partPlane, data.edges, m_outline->fillRule, data.samples);
            }

            isFull = isFull && fill == PDFRasterFill::Full;
            if (fill == PDFRasterFill::Full)
            {
                for (int y = part.top(); y < part.top() + part.height(); ++y)
                {
                    float* target = partPlane.getRow(y);
                    std::fill(target, target + part.width(), 1.0f);
                }
            }
        }
    }
    return isFull ? PDFRasterFill::Full : (isEmpty ? PDFRasterFill::Empty : PDFRasterFill::Partial);
}

PDFRasterFill PDFRasterShape::getRectangleCoverage(const PDFRasterPlane& plane, Workspace& workspace) const
{
    const QRect area = plane.area;
    const int top = area.top();
    const int bottom = top + area.height();
    if (m_left <= area.left() && m_right >= area.left() + area.width() && m_top <= top && m_bottom >= bottom)
    {
        return PDFRasterFill::Full;
    }

    // The rows, which are whole inside, are the same: the first one is computed as any other shape, by both edges, and copied
    const int width = area.width();
    const int count = PDFRasterCoverageRow::getCount(width);
    const int rowLength = PDFRasterCoverageRow::getCount(width + 1);
    Workspace::Data& data = *workspace.m_data;
    data.prepareDifferences(size_t(rowLength));

    PDFRasterEdge leftEdge;
    leftEdge.x1 = leftEdge.x2 = leftEdge.lineX = m_left;
    leftEdge.y1 = m_top;
    leftEdge.y2 = m_bottom;
    leftEdge.winding = 1;
    PDFRasterEdge rightEdge = leftEdge;
    rightEdge.x1 = rightEdge.x2 = rightEdge.lineX = m_right;
    rightEdge.winding = -1;

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const float* wholeRow = nullptr;
    for (int y = top; y < bottom; ++y)
    {
        float* target = plane.getRow(y);
        if (y + 1 <= m_top || y >= m_bottom)
        {
            kernel.fill(target, 0.0f, count);
            continue;
        }
        const bool isWhole = y >= m_top && y + 1 <= m_bottom;
        if (isWhole && wholeRow)
        {
            std::memcpy(target, wholeRow, size_t(count) * sizeof(float));
            continue;
        }

        int rowBegin = std::numeric_limits<int>::max();
        int rowEnd = 0;
        PDFRasterAccumulator accumulator(QRect(area.left(), y, width, 1), data.differences, rowLength, &rowBegin, &rowEnd);
        accumulator.addEdge(leftEdge, 0.0, 0.0);
        accumulator.addEdge(rightEdge, 0.0, 0.0);
        kernel.runningCoverage(target, data.differences, 0, count);
        PDFRasterCoverageRow::clearEnd(target, width);
        std::fill(data.differences, data.differences + rowLength, 0);
        if (isWhole)
        {
            wholeRow = target;
        }
    }
    return PDFRasterFill::Partial;
}

/// State of the preparation of the clips
struct PDFRasterClips::Preparation
{
    /// Shape of a path
    struct Path
    {
        PDFRasterGeometryPointer geometry;
        QTransform matrix;
        PDFRasterShape shape;
        int index = 0;
    };

    const std::vector<PDFRasterClipNode>* sources = nullptr;
    QTransform toDevice;
    const PDFOperationControl* operationControl = nullptr;
    PDFRasterClipLimits limits;
    PDFRasterOutlineCache outlineCache;
    std::unordered_multimap<size_t, Path> paths;        ///< By the hash of the points and of the matrix
    std::map<std::pair<int, int>, int> pathNodes;       ///< Prepared nodes by their parent (its index in m_nodes) and by Path::index
    PDFRasterClipBudgetPointer budget;
    PDFRasterGeometryPointer box;

    bool isOverLimit() const { return budget->work >= limits.work || budget->size >= limits.size; }

    /// Are the next outlines normalized only by cells?
    bool isByCells() const { return budget->normalizationWork >= limits.normalizationWork || budget->normalizedSize >= limits.normalizedSize || isOverLimit(); }

    /// Counts a new outline
    void addOutline(size_t outlineWork, size_t outlineSize, bool isNormalizedAtOnce)
    {
        budget->work += qint64(outlineWork);
        budget->size += qint64(outlineSize);
        if (isNormalizedAtOnce)
        {
            budget->normalizationWork += qint64(outlineWork);
            budget->normalizedSize += qint64(outlineSize);
        }
    }

    static bool isSame(const PDFRasterGeometry& first, const PDFRasterGeometry& second)
    {
        return &first == &second || (first.fillRule == second.fillRule && first.elements == second.elements && first.points == second.points);
    }

    static size_t getHash(const PDFRasterGeometry& geometry, const QTransform& matrix)
    {
        size_t hash = geometry.points.size();
        auto add = [&hash](double value) { hash = (hash ^ size_t(std::bit_cast<quint64>(value))) * size_t(0x9E3779B97F4A7C15ull); hash ^= hash >> 29; };
        for (const QPointF& point : geometry.points)
        {
            add(point.x());
            add(point.y());
        }
        for (const double value : { matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() })
        {
            add(value);
        }
        return hash;
    }
};

PDFRasterClips::PDFRasterClips(const std::vector<PDFRasterClipNode>& nodes, const QTransform& toDevice, const QRect& page, Mode mode, const PDFOperationControl* operationControl, const PDFRasterClipLimits& limits,
                               PDFRasterGeometryPointer box, PDFRasterClipBudgetPointer budget) :
    m_id(createId()),
    m_page(page),
    m_indices(nodes.size() + (box ? 1 : 0), -1),
    m_nodes(1),
    m_preparation(std::make_unique<Preparation>()),
    m_budget(budget ? std::move(budget) : std::make_shared<PDFRasterClipBudget>(PDFRasterClipBudget{ limits.intersectionWork })),
    m_boxClip(box ? int(nodes.size()) : 0)
{
    m_preparation->sources = &nodes;
    m_preparation->toDevice = toDevice;
    m_preparation->operationControl = operationControl;
    m_preparation->limits = limits;
    m_preparation->budget = m_budget;
    m_preparation->box = std::move(box);

    if (mode == Mode::Everything)
    {
        for (size_t i = 0; i < m_indices.size(); ++i)
        {
            prepare(int(i));
        }
        endPreparation();
    }
}

PDFRasterClips::~PDFRasterClips() = default;

quint64 PDFRasterClips::createId()
{
    static std::atomic<quint64> lastId = 0;
    return ++lastId;
}

void PDFRasterClips::endPreparation()
{
    // Nothing is clipped by the root, so it is never missing
    if (!m_preparation->sources->empty() && m_indices.front() < 0 && m_preparation->sources->front().type == PDFRasterClipNode::Type::Root)
    {
        prepare(0);
    }
    m_preparation.reset();
}

void PDFRasterClips::prepare(int clip) const
{
    // The parents first; a parent is always before its children, so it is not possible to go around
    const std::vector<PDFRasterClipNode>& sources = *m_preparation->sources;
    std::vector<int> clips;
    while (clip >= 0 && m_indices[size_t(clip)] < 0)
    {
        clips.push_back(clip);
        if (size_t(clip) == sources.size())
        {
            // The box
            break;
        }
        const PDFRasterClipNode& source = sources[size_t(clip)];
        const bool hasParent = source.type == PDFRasterClipNode::Type::Path || source.type == PDFRasterClipNode::Type::Text;
        clip = hasParent && source.parent < clip ? source.parent : -1;
    }
    for (auto it = clips.crbegin(); it != clips.crend(); ++it)
    {
        m_indices[size_t(*it)] = createNode(*it);
    }
}

int PDFRasterClips::createNode(int clip) const
{
    Preparation& preparation = *m_preparation;
    const bool isBox = size_t(clip) == preparation.sources->size();
    if (isBox || (*preparation.sources)[size_t(clip)].type == PDFRasterClipNode::Type::Root)
    {
        Node node;
        node.bounds = m_page;
        if (preparation.box)
        {
            PDFRasterShape shape = PDFRasterShapeBuilder::createFill(*preparation.box, preparation.toDevice, m_page, false, nullptr, false);
            node.bounds = shape.getBounds();
            node.hasShape = true;
            node.shape = std::move(shape);
        }
        return addNode(std::move(node));
    }

    const PDFRasterClipNode& source = (*preparation.sources)[size_t(clip)];

    const bool hasParent = source.type != PDFRasterClipNode::Type::Everything && source.parent >= 0 && source.parent < clip;
    const int parent = hasParent ? m_indices[size_t(source.parent)] : 0;
    if (m_nodes[size_t(parent)].bounds.isEmpty() || isStopped())
    {
        // Nothing is visible, or nobody will see it
        return 0;
    }

    if (preparation.budget->size >= preparation.limits.maximumSize)
    {
        // Not even a node can be added
        m_isSimplified = true;
        return parent;
    }

    if (source.type == PDFRasterClipNode::Type::Text)
    {
        Node node = m_nodes[size_t(parent)];
        addMask(&node, createTextMask(source));
        return addNode(std::move(node));
    }

    if (!source.path)
    {
        return 0;
    }

    const QTransform matrix = source.matrix * preparation.toDevice;
    PDFRasterShape shape;
    int pathIndex = -1;
    if (!createPathShape(source.path, matrix, &shape, &pathIndex))
    {
        Node node = m_nodes[size_t(parent)];
        addMask(&node, createRepeatedMask(source.path, matrix));
        return addNode(std::move(node));
    }
    if (shape.isEmpty())
    {
        return 0;
    }

    // The same path in the same clip
    if (pathIndex >= 0)
    {
        const auto it = preparation.pathNodes.find({ parent, pathIndex });
        if (it != preparation.pathNodes.cend())
        {
            return it->second;
        }
    }

    Node node = m_nodes[size_t(parent)];
    addShape(&node, std::move(shape));
    const int index = addNode(std::move(node));
    if (pathIndex >= 0)
    {
        preparation.pathNodes.emplace(std::make_pair(parent, pathIndex), index);
    }
    return index;
}

bool PDFRasterClips::isStopped() const
{
    m_isCanceled = m_isCanceled || PDFOperationControl::isOperationCanceled(m_preparation->operationControl);
    return m_isCanceled;
}

int PDFRasterClips::addNode(Node&& node) const
{
    if (node.bounds.isEmpty())
    {
        return 0;
    }
    static_assert(sizeof(Node) + 8 * sizeof(double) <= size_t(PDFRasterClipLimits::NODE_SIZE));
    m_budget->size += PDFRasterClipLimits::NODE_SIZE;
    m_nodes.push_back(std::move(node));
    return int(m_nodes.size()) - 1;
}

bool PDFRasterClips::createPathShape(const PDFRasterGeometryPointer& path, const QTransform& matrix, PDFRasterShape* shape, int* pathIndex) const
{
    Preparation& preparation = *m_preparation;
    const bool isRepeated = path->points.size() >= PDFRasterClipLimits::MINIMUM_SHARED_POINTS;
    size_t hash = 0;
    if (isRepeated)
    {
        hash = Preparation::getHash(*path, matrix);
        const auto range = preparation.paths.equal_range(hash);
        for (auto it = range.first; it != range.second; ++it)
        {
            if (it->second.matrix == matrix && Preparation::isSame(*it->second.geometry, *path))
            {
                *shape = it->second.shape;
                *pathIndex = it->second.index;
                return true;
            }
        }

    }
    if (preparation.isOverLimit() && !PDFRasterShapeBuilder::getRectangle(*path, matrix))
    {
        return false;
    }

    const bool isByCells = preparation.isByCells();
    *shape = PDFRasterShapeBuilder::createFill(*path, matrix, m_page, false, nullptr, isByCells);
    preparation.budget->work += PDFRasterClipLimits::POINT_WORK * qint64(path->points.size());
    preparation.addOutline(shape->getWork(), shape->getDataSize(), !isByCells);
    if (isRepeated)
    {
        *pathIndex = int(preparation.paths.size());
        static_assert(sizeof(Preparation::Path) + 4 * sizeof(double) <= size_t(PDFRasterClipLimits::PATH_SIZE));
        preparation.budget->size += PDFRasterClipLimits::PATH_SIZE;
        preparation.paths.emplace(hash, Preparation::Path{ path, matrix, *shape, *pathIndex });
    }
    return true;
}

void PDFRasterClips::addShape(Node* node, PDFRasterShape&& shape) const
{
    if (node->hasShape)
    {
        // A rectangle would need a copy of a normalized outline
        const bool isCopied = shape.isRectangle() && !node->shape.isRectangle() && node->shape.isNormalized() && m_preparation->isByCells();
        std::optional<PDFRasterShape> intersection = isCopied ? std::nullopt : PDFRasterShapeBuilder::intersect(shape, node->shape, &m_budget->remainingWork);
        if (!intersection)
        {
            Mask mask;
            mask.bounds = shape.getBounds();
            mask.isBox = shape.isRectangle();
            mask.shapes.push_back(std::move(shape));
            addMask(node, std::move(mask));
            return;
        }
        if (intersection->m_outline && intersection->m_outline != shape.m_outline && intersection->m_outline != node->shape.m_outline)
        {
            m_preparation->addOutline(0, intersection->getDataSize(), true);
        }
        shape = std::move(*intersection);
    }
    node->hasShape = true;
    node->shape = std::move(shape);
    node->bounds &= node->shape.getBounds();
}

PDFRasterClips::Mask PDFRasterClips::createTextMask(const PDFRasterClipNode& source) const
{
    Preparation& preparation = *m_preparation;
    const PDFRasterOutlineCache::Data& cache = *preparation.outlineCache.m_data;
    Mask mask;
    size_t glyphCount = 0;
    for (const PDFRasterGlyph& glyph : source.glyphs)
    {
        constexpr size_t CONTROL_PERIOD = 256;
        if (++glyphCount % CONTROL_PERIOD == 0 && isStopped())
        {
            break;
        }
        if (!glyph.outline)
        {
            continue;
        }

        const QTransform matrix = glyph.matrix * source.matrix * preparation.toDevice;
        if (preparation.isOverLimit())
        {
            Mask glyphMask = createRepeatedMask(glyph.outline, matrix);
            mask.bounds |= glyphMask.bounds;
            mask.shapes.insert(mask.shapes.end(), glyphMask.shapes.cbegin(), glyphMask.shapes.cend());
            mask.repeatedShapes.insert(mask.repeatedShapes.end(), glyphMask.repeatedShapes.cbegin(), glyphMask.repeatedShapes.cend());
            continue;
        }

        const bool isByCells = preparation.isByCells();
        const size_t work = cache.work;
        const size_t size = cache.size;
        PDFRasterShape shape = PDFRasterShapeBuilder::createFill(*glyph.outline, matrix, m_page, !isByCells, &preparation.outlineCache, isByCells);
        // The outlines in the cache are counted once
        const bool isInCache = !isByCells && cache.outlines.count(PDFRasterShapeBuilder::getCacheKey(*glyph.outline, matrix)) > 0;
        preparation.addOutline(isInCache ? cache.work - work : shape.getWork(), isInCache ? cache.size - size : shape.getDataSize(), !isByCells);
        preparation.budget->work += PDFRasterClipLimits::POINT_WORK;
        if (!shape.isEmpty())
        {
            preparation.budget->size += qint64(sizeof(PDFRasterShape));
            mask.bounds |= shape.getBounds();
            mask.shapes.push_back(std::move(shape));
        }
    }
    return mask;
}

PDFRasterClips::Mask PDFRasterClips::createRepeatedMask(const PDFRasterGeometryPointer& path, const QTransform& matrix) const
{
    Mask mask;
    const std::optional<PDFRasterShapeBuilder::Box> box = PDFRasterShapeBuilder::getDeviceBox(*path, matrix);
    if (!box)
    {
        return mask;
    }

    PDFRasterShape rectangle = PDFRasterShapeBuilder::createRectangle(box->left, box->top, box->right, box->bottom, m_page);
    mask.bounds = rectangle.getBounds();
    if (mask.bounds.isEmpty())
    {
        return mask;
    }
    if (path->points.size() <= PDFRasterClipLimits::MAXIMUM_REPEATED_POINTS)
    {
        static_assert(sizeof(RepeatedShape) <= size_t(PDFRasterClipLimits::PATH_SIZE));
        m_budget->size += PDFRasterClipLimits::PATH_SIZE;
        mask.repeatedShapes.push_back(RepeatedShape{ path, matrix, rectangle });
    }
    else
    {
        m_isSimplified = true;
        mask.isBox = true;
        mask.shapes.push_back(std::move(rectangle));
    }
    return mask;
}

void PDFRasterClips::addMask(Node* node, Mask&& mask) const
{
    node->bounds &= mask.bounds;
    if (node->bounds.isEmpty())
    {
        return;
    }

    const Mask* parent = node->mask >= 0 ? &m_masks[size_t(node->mask)] : nullptr;
    mask.parent = node->mask;
    const int parentDepth = parent ? parent->depth : 0;
    mask.depth = parentDepth + (mask.isBox ? 0 : 1);
    if (mask.depth > m_preparation->limits.maskCount)
    {
        // The box of everything in it
        double left = std::numeric_limits<double>::infinity();
        double top = left;
        double right = -left;
        double bottom = -left;
        const auto unite = [&](const PDFRasterShape& shape)
        {
            left = std::min(left, shape.m_left);
            top = std::min(top, shape.m_top);
            right = std::max(right, shape.m_right);
            bottom = std::max(bottom, shape.m_bottom);
        };
        std::for_each(mask.shapes.cbegin(), mask.shapes.cend(), unite);
        for (const RepeatedShape& shape : mask.repeatedShapes)
        {
            unite(shape.box);
        }
        mask.isBox = true;
        mask.depth = parentDepth;
        mask.shapes = { PDFRasterShapeBuilder::createRectangle(left, top, right, bottom, m_page) };
        mask.repeatedShapes.clear();
        m_isSimplified = true;
    }

    if (mask.isBox && parent && parent->isBox)
    {
        // Two rectangles are one
        const PDFRasterShape& first = parent->shapes.front();
        const PDFRasterShape& second = mask.shapes.front();
        PDFRasterShape rectangle = PDFRasterShapeBuilder::createRectangle(std::max(first.m_left, second.m_left), std::max(first.m_top, second.m_top), std::min(first.m_right, second.m_right), std::min(first.m_bottom, second.m_bottom), m_page);
        mask.shapes = { std::move(rectangle) };
        mask.bounds = mask.shapes.front().getBounds();
        mask.parent = parent->parent;
        node->bounds &= mask.bounds;
    }
    if (m_boxClip != 0)
    {
        // The part of a pixel inside of the box is known only from the shapes cut by it
        const PDFRasterShape box = getNode(m_boxClip).shape;
        for (PDFRasterShape& shape : mask.shapes)
        {
            std::optional<PDFRasterShape> intersection = PDFRasterShapeBuilder::intersect(shape, box, &m_budget->remainingWork);
            if (!intersection)
            {
                m_isSimplified = true;
                continue;
            }
            if (intersection->m_outline && intersection->m_outline != shape.m_outline)
            {
                m_preparation->addOutline(0, intersection->getDataSize(), true);
            }
            shape = std::move(*intersection);
        }
    }
    static_assert(sizeof(Mask) + sizeof(PDFRasterShape) <= size_t(PDFRasterClipLimits::MASK_SIZE));
    m_budget->size += PDFRasterClipLimits::MASK_SIZE;
    node->mask = int(m_masks.size());
    m_masks.push_back(std::move(mask));
}

const PDFRasterClips::Node& PDFRasterClips::getNode(int clip) const
{
    if (clip < 0 || size_t(clip) >= m_indices.size())
    {
        return m_nodes.front();
    }
    if (m_indices[size_t(clip)] < 0)
    {
        if (!m_preparation)
        {
            Q_ASSERT_X(false, "PDFRasterClips", "The clip was not prepared, it has to be asked for before endPreparation.");
            m_hasMissing = true;
            return m_nodes.front();
        }
        prepare(clip);
    }
    return m_nodes[size_t(m_indices[size_t(clip)])];
}

std::optional<QRectF> PDFRasterClips::getRectangle(int clip) const
{
    const Node& node = getNode(clip);
    return node.mask < 0 && node.hasShape && node.shape.isRectangle() ? std::optional<QRectF>(node.shape.getBox()) : std::nullopt;
}

QRect PDFRasterClips::getBounds(int clip) const
{
    return getNode(clip).bounds;
}

PDFRasterShape PDFRasterClips::createRepeatedShape(const RepeatedShape& shape) const
{
    PDFRasterShape result = PDFRasterShapeBuilder::createFill(*shape.path, shape.matrix, m_page, false, nullptr, true);
    if (m_boxClip != 0)
    {
        // Each drawn part has the same limit, so the result does not depend on it. An uncut shape is only a little larger at the sides of the box.
        qint64 remainingWork = PDFRasterClipLimits().intersectionWork;
        if (std::optional<PDFRasterShape> intersection = PDFRasterShapeBuilder::intersect(result, getNode(m_boxClip).shape, &remainingWork))
        {
            return std::move(*intersection);
        }
    }
    return result;
}

void PDFRasterClips::divideByBox(const PDFRasterPlane& plane, const PDFRasterPlane* box)
{
    if (!box)
    {
        return;
    }
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const PDFRasterPlane boxPart = box->getPart(plane.area);
    const int count = PDFRasterCoverageRow::getCount(plane.area.width());
    for (int y = plane.area.top(); y < plane.area.top() + plane.area.height(); ++y)
    {
        kernel.unpremultiplyBy(plane.getRow(y), boxPart.getRow(y), count);
    }
}

std::optional<PDFRasterFill> PDFRasterClips::getMaskCoverage(const Mask& mask, const PDFRasterPlane& plane, const PDFRasterPlane* boxPlane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl) const
{
    const size_t shapeCount = mask.shapes.size() + mask.repeatedShapes.size();
    if (shapeCount == 1)
    {
        const PDFRasterFill fill = (mask.shapes.empty() ? createRepeatedShape(mask.repeatedShapes.front()) : mask.shapes.front()).getCoverage(plane, workspace);
        if (fill == PDFRasterFill::Partial)
        {
            divideByBox(plane, boxPlane);
        }
        return fill;
    }

    PDFGraphicsKernelMemory& memory = workspace.m_data->planeMemory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    PDFRasterPlane shapePlane = plane;
    shapePlane.data = memory.takeFloats(PDFGraphicsKernelMemory::Mark(plane.rowLength) * plane.area.height());

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFRasterFill result = PDFRasterFill::Empty;
    for (size_t i = 0; i < shapeCount; ++i)
    {
        const bool isRepeated = i >= mask.shapes.size();
        const PDFRasterShape& box = isRepeated ? mask.repeatedShapes[i - mask.shapes.size()].box : mask.shapes[i];
        const PDFRasterPlane shapePart = shapePlane.getPart(box.getBounds());
        if (shapePart.area.isEmpty())
        {
            continue;
        }
        if (PDFOperationControl::isOperationCanceled(operationControl))
        {
            memory.release(mark);
            return std::nullopt;
        }
        const PDFRasterFill fill = isRepeated ? createRepeatedShape(mask.repeatedShapes[i - mask.shapes.size()]).getCoverage(shapePart, workspace) : box.getCoverage(shapePart, workspace);
        if (fill == PDFRasterFill::Empty)
        {
            continue;
        }
        if (fill == PDFRasterFill::Full && shapePart.area == plane.area)
        {
            result = PDFRasterFill::Full;
            break;
        }

        if (result == PDFRasterFill::Empty)
        {
            PDFRasterCoverageRow::fill(plane, plane.area, 0.0f);
            result = PDFRasterFill::Partial;
        }
        const PDFRasterPlane part = plane.getPart(box.getBounds());
        if (fill == PDFRasterFill::Full)
        {
            PDFRasterCoverageRow::fill(part, part.area, 1.0f);
            continue;
        }
        divideByBox(shapePart, boxPlane);
        const int count = PDFRasterCoverageRow::getCount(part.area.width());
        for (int y = part.area.top(); y < part.area.top() + part.area.height(); ++y)
        {
            kernel.uniteWith(part.getRow(y), shapePart.getRow(y), count);
        }
    }
    memory.release(mark);
    return result;
}

void PDFRasterClips::multiply(const PDFRasterPlane& target, PDFRasterFill* targetFill, const PDFRasterPlane& source, PDFRasterFill sourceFill)
{
    if (sourceFill == PDFRasterFill::Full || *targetFill == PDFRasterFill::Empty)
    {
        return;
    }
    if (sourceFill == PDFRasterFill::Empty)
    {
        *targetFill = PDFRasterFill::Empty;
        return;
    }

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int count = PDFRasterCoverageRow::getCount(target.area.width());
    for (int y = target.area.top(); y < target.area.top() + target.area.height(); ++y)
    {
        if (*targetFill == PDFRasterFill::Full)
        {
            std::memcpy(target.getRow(y), source.getRow(y), size_t(count) * sizeof(float));
        }
        else
        {
            kernel.multiplyBy(target.getRow(y), source.getRow(y), count);
        }
    }
    *targetFill = PDFRasterFill::Partial;
}

bool PDFRasterClips::updateMaskProduct(int mask, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl) const
{
    PDFRasterShape::Workspace::Data::MaskProduct& product = workspace.m_data->maskProduct;
    const bool isSamePlane = product.clipsId == m_id && product.area == plane.area && product.rowLength == plane.rowLength;

    // The masks, which are not in the product yet. It is always multiplied from the outermost one, so its bits do not depend on what was drawn before.
    std::vector<int> masks;
    int current = mask;
    for (; current >= 0 && !(isSamePlane && current == product.mask); current = m_masks[size_t(current)].parent)
    {
        masks.push_back(current);
    }
    const size_t planeSize = size_t(plane.rowLength) * size_t(plane.area.height());
    if (current < 0)
    {
        if (product.memory.getSize() < planeSize * sizeof(float))
        {
            product.memory.allocate(planeSize * sizeof(float));
            product.data = product.memory.takeFloats(planeSize);
        }
        product.clipsId = m_id;
        product.area = plane.area;
        product.rowLength = plane.rowLength;
        product.fill = PDFRasterFill::Full;
    }

    PDFRasterPlane productPlane = plane;
    productPlane.data = product.data;
    PDFRasterPlane maskPlane = plane;
    PDFRasterPlane boxPlane = plane;
    PDFRasterFill boxFill = PDFRasterFill::Full;
    if (!masks.empty())
    {
        // One plane for a mask, one for a glyph of it, one for the box
        PDFGraphicsKernelMemory& memory = workspace.m_data->planeMemory;
        memory.allocate(3 * planeSize * sizeof(float));
        maskPlane.data = memory.takeFloats(planeSize);
        if (m_boxClip != 0)
        {
            // The masks have the parts of the pixels inside of the box, the shape multiplied by them has the box itself. So here is always a part of it.
            boxPlane.data = memory.takeFloats(planeSize);
            boxFill = getNode(m_boxClip).shape.getCoverage(boxPlane, workspace);
        }
    }
    for (auto it = masks.crbegin(); it != masks.crend() && product.fill != PDFRasterFill::Empty; ++it)
    {
        const PDFRasterPlane* box = boxFill == PDFRasterFill::Partial ? &boxPlane : nullptr;
        const std::optional<PDFRasterFill> fill = PDFOperationControl::isOperationCanceled(operationControl) ? std::nullopt : getMaskCoverage(m_masks[size_t(*it)], maskPlane, box, workspace, operationControl);
        if (!fill)
        {
            product.clipsId = 0;
            workspace.m_data->isCanceled = true;
            return false;
        }
        multiply(productPlane, &product.fill, maskPlane, *fill);
    }
    product.mask = mask;
    return true;
}

PDFRasterFill PDFRasterClips::getCoverage(int clip, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace, const PDFOperationControl* operationControl) const
{
    const Node& node = getNode(clip);
    if (!node.bounds.intersects(plane.area))
    {
        return PDFRasterFill::Empty;
    }

    PDFRasterFill result = node.hasShape ? node.shape.getCoverage(plane, workspace) : PDFRasterFill::Full;
    if (result == PDFRasterFill::Empty || node.mask < 0)
    {
        return result;
    }
    if (!updateMaskProduct(node.mask, plane, workspace, operationControl))
    {
        return PDFRasterFill::Empty;
    }

    const PDFRasterShape::Workspace::Data::MaskProduct& product = workspace.m_data->maskProduct;
    PDFRasterPlane productPlane = plane;
    productPlane.data = product.data;
    multiply(plane, &result, productPlane, product.fill);
    return result;
}

bool PDFRasterClips::isMovable(int clip) const
{
    const Node& node = getNode(clip);
    return node.mask < 0 && (!node.hasShape || node.shape.isMovable());
}

PDFRasterFill PDFRasterClips::getCoverage(int clip, const PDFRasterPlane& plane, const QPointF& offset, PDFRasterShape::Workspace& workspace) const
{
    const Node& node = getNode(clip);
    Q_ASSERT(node.mask < 0);
    if (node.bounds.isEmpty())
    {
        return PDFRasterFill::Empty;
    }
    return node.hasShape ? node.shape.getCoverage(plane, offset, workspace) : PDFRasterFill::Full;
}

QRect PDFRasterClips::getFullPixels(int clip, const QPointF& offset) const
{
    const Node& node = getNode(clip);
    if (node.mask >= 0 || node.bounds.isEmpty() || !node.hasShape || !node.shape.isRectangle())
    {
        return QRect();
    }
    const QRectF box = node.shape.getBox().translated(offset);
    const QRect pixels(QPoint(qCeil(box.left()), qCeil(box.top())), QPoint(qFloor(box.right()) - 1, qFloor(box.bottom()) - 1));

    // A box inside of one column or row of pixels has none. QRect::contains would swap the sides of the inverted rectangle.
    return pixels.isEmpty() ? QRect() : pixels;
}

bool PDFRasterClips::intersect(PDFRasterShape* shape, int clip) const
{
    const Node& node = getNode(clip);
    if (shape->isEmpty() || !node.bounds.intersects(shape->getBounds()))
    {
        *shape = PDFRasterShape();
        return true;
    }
    if (node.mask >= 0)
    {
        return false;
    }
    if (!node.hasShape)
    {
        return true;
    }

    std::optional<PDFRasterShape> intersection = PDFRasterShapeBuilder::intersect(*shape, node.shape, &m_budget->remainingWork);
    if (!intersection && clip == m_boxClip)
    {
        // A turned box and a complicated shape. What lies beside the box is known from its sides, there are only four of them.
        const PDFRasterShape rectangle = PDFRasterShapeBuilder::createRectangle(shape->m_left, shape->m_top, shape->m_right, shape->m_bottom, m_page);
        if (PDFRasterShapeBuilder::cut(node.shape, rectangle).isEmpty())
        {
            intersection = PDFRasterShape();
        }
    }
    if (!intersection)
    {
        return false;
    }
    *shape = std::move(*intersection);
    return true;
}

}   // namespace pdf
