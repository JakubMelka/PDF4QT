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
#include "pdfpainterutils.h"
#include "pdfpathboolean.h"

#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <tuple>

#include "pdfdbgheap.h"

namespace pdf
{

/// Edge of an outline: y1 < y2, the winding number changes by \p winding, when it is crossed from the left to the right
struct PDFRasterEdge
{
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    double slope = 0.0;     ///< dx / dy of the original line, also in its parts
    int winding = 0;

    PDFRasterEdge() = default;

    /// The edge always goes down, so the same line has the same numbers in both directions
    PDFRasterEdge(const QPointF& start, const QPointF& end) :
        x1(start.y() < end.y() ? start.x() : end.x()),
        y1(start.y() < end.y() ? start.y() : end.y()),
        x2(start.y() < end.y() ? end.x() : start.x()),
        y2(start.y() < end.y() ? end.y() : start.y()),
        slope((x2 - x1) / (y2 - y1)),
        winding(start.y() < end.y() ? 1 : -1)
    {

    }

    /// Position at \p y, it depends only on the edge and on \p y. The comparisons are written so, that a value, which is not a number (zero
    /// times an infinite slope), gives an end of the edge.
    double getX(double y) const
    {
        const double x = x1 + (y - y1) * slope;
        const double minimum = x1 < x2 ? x1 : x2;
        const double maximum = x1 < x2 ? x2 : x1;
        return !(x > minimum) ? minimum : (x < maximum ? x : maximum);
    }

    /// Position, where the edge crosses the vertical line at \p x
    double getY(double x) const
    {
        const double y = y1 + (x - x1) / slope;
        return !(y > y1) ? y1 : (y < y2 ? y : y2);
    }

    bool operator==(const PDFRasterEdge& other) const = default;
};

/// Index of a large outline by cells of the page. The outline is normalized by each cell alone, when the cell is drawn, so it is never done for
/// the whole outline.
///
/// The cells are at the multiples of their size, their content does not depend on anything else than the shape: the
/// result is the same bits for every drawn part. What is on the left side of a cell is known from the changes of the winding number
/// along its left side: these are the lines, which cross it.
class PDFRasterCellGrid
{
public:
    static constexpr int CELL_WIDTH = 128;
    static constexpr int CELL_HEIGHT = 64;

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
    /// \returns nullptr, if the edges are in too many cells
    static std::unique_ptr<const PDFRasterCellGrid> create(const PDFFlatPolygons& polygons, const std::vector<PDFRasterEdge>& edges);

    /// Edges, which go through the cell (indices)
    Range<unsigned int> getEdges(int column, int row) const;

    /// Changes along the left side of the column, sorted
    Range<Change> getChanges(int column) const;

    static int getColumn(double x) { return int(std::floor(x / CELL_WIDTH)); }
    static int getRow(double y) { return int(std::floor(y / CELL_HEIGHT)); }

    size_t getDataSize() const
    {
        return (m_cellBegins.capacity() + m_edges.capacity() + m_columnBegins.capacity()) * sizeof(unsigned int) + m_changes.capacity() * sizeof(Change);
    }

private:
    /// Limits of the number of the cells of all edges together
    static constexpr size_t BASE_ITEMS = size_t(1) << 22;
    static constexpr size_t ITEMS_PER_EDGE = 16;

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
    const int lastRow = std::min(getRow(edge.y2), m_firstRow + m_rowCount - 1);
    for (int row = getRow(edge.y1); row <= lastRow; ++row)
    {
        const double x1 = edge.getX(std::max(edge.y1, double(row) * CELL_HEIGHT));
        const double x2 = edge.getX(std::min(edge.y2, double(row + 1) * CELL_HEIGHT));
        const int lastColumn = std::min(getColumn(std::max(x1, x2)), m_firstColumn + m_columnCount - 1);
        for (int column = getColumn(std::min(x1, x2)); column <= lastColumn; ++column)
        {
            function(size_t(row - m_firstRow) * size_t(m_columnCount) + size_t(column - m_firstColumn));
        }
    }
}

std::unique_ptr<const PDFRasterCellGrid> PDFRasterCellGrid::create(const PDFFlatPolygons& polygons, const std::vector<PDFRasterEdge>& edges)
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
                const double y = edge.y1 < edge.y2 ? edge.getY(double(column) * CELL_WIDTH) : edge.y1;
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
    PDFFlatPolygons polygons;               ///< The same area as polygons for Clipper2, empty for many edges
    Qt::FillRule fillRule = Qt::WindingFill;///< Rule of the polygons, and of the edges, when they are not normalized
    bool isNormalized = true;               ///< The edges are the boundary of the area, the winding number is 0 or 1. If not, it is done by cells.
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
        return sizeof(*this) + edges.capacity() * sizeof(Edge) + blockBottoms.capacity() * sizeof(double) + polygons.points.capacity() * sizeof(QPointF) +
               polygons.ends.capacity() * sizeof(size_t) + (grid ? grid->getDataSize() : 0);
    }
};

void PDFRasterOutline::finish()
{
    if (edges.empty())
    {
        return;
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

/// Normalizes an outline: from the edges of closed polygons, which can overlap and cross each other in any way, it makes the edges of the
/// boundary of their area by the fill rule.
///
/// A line goes from the top to the bottom and stops at the ends of the edges. Between two stops all the edges, which it crosses, go through
/// the whole band, so they are sorted from the left to the right, and where their order at the bottom is another one than at the top, they
/// cross each other there. The winding numbers from the left to the right say, which edges are on the boundary. An edge, whose state changes,
/// is cut there. Nothing is rounded to a grid. A wrong order of two edges, which differ only by the rounding of the numbers, moves the
/// boundary only by this rounding: every band alone is closed, so no error can get anywhere else.
///
/// The work is the number of the bands times the number of the edges crossed by the line, and the number of the crossings. Both are limited, so
/// a hostile outline needs neither much time nor much memory.
class PDFRasterResolver
{
public:
    using Edge = PDFRasterEdge;

    /// Limits of the crossings. Each of them cuts at most two edges.
    static constexpr size_t BASE_CROSSINGS = size_t(1) << 14;
    static constexpr size_t CROSSINGS_PER_EDGE = 4;

    /// Limits of the edges of the result (an edge can be cut without a crossing too)
    static constexpr size_t BASE_EDGES = 2 * BASE_CROSSINGS;
    static constexpr size_t EDGES_PER_EDGE = 2 * CROSSINGS_PER_EDGE;

    /// Limits of the steps: an edge crossed by the line in a band
    static constexpr size_t BASE_STEPS = size_t(1) << 22;
    static constexpr size_t STEPS_PER_EDGE = 128;

    /// Changes the edges to those of the boundary.
    /// \returns false, if it would be too much work, the edges are not changed then (only their order)
    bool resolve(std::vector<Edge>* edges, Qt::FillRule fillRule);

private:
    /// Edge crossed by the line
    struct Active
    {
        const Edge* edge = nullptr;
        double x = 0.0;             ///< At the top of the band
        double bandX = 0.0;         ///< At the bottom of the band
        double endY = 0.0;          ///< End of the edge
        double startY = 0.0;        ///< Beginning of the part with the present state
        int winding = 0;            ///< On the right side of the edge
        int state = 0;              ///< Change of the area: 1 = begins here, -1 = ends here, 0 = not on the boundary
    };

    /// Crossing of two neighbors
    struct Crossing
    {
        double ratio = 0.0;         ///< Position in the band, 0 to 1
        size_t index = 0;           ///< Position of the left one
        const Edge* first = nullptr;
        const Edge* second = nullptr;

        /// For a heap with the smallest ratio at its beginning
        bool operator<(const Crossing& other) const { return ratio > other.ratio; }
    };

    bool process();
    void insertEdges(double y);
    void updateStates(double y);
    void addCrossing(size_t index);
    bool processCrossings(double top, double bottom);
    void setState(Active& active, int state, double y);
    bool isInside(int winding) const { return m_isEvenOdd ? (winding & 1) != 0 : winding != 0; }

    const std::vector<Edge>* m_edges = nullptr;
    bool m_isEvenOdd = false;
    size_t m_next = 0;              ///< The next edge to be inserted
    size_t m_crossingCount = 0;
    std::vector<Active> m_active;   ///< From the left to the right
    std::vector<Crossing> m_crossings;
    std::vector<Edge> m_result;
};

bool PDFRasterResolver::resolve(std::vector<Edge>* edges, Qt::FillRule fillRule)
{
    auto isBefore = [](const Edge& first, const Edge& second)
    {
        if (first.y1 != second.y1)
        {
            return first.y1 < second.y1;
        }
        return first.x1 != second.x1 ? first.x1 < second.x1 : first.slope < second.slope;
    };
    std::sort(edges->begin(), edges->end(), isBefore);

    m_edges = edges;
    m_isEvenOdd = fillRule == Qt::OddEvenFill;
    m_next = 0;
    m_crossingCount = 0;
    m_active.clear();
    m_result.clear();
    m_result.reserve(edges->size());
    if (!process())
    {
        return false;
    }
    std::swap(*edges, m_result);
    return true;
}

bool PDFRasterResolver::process()
{
    const std::vector<Edge>& edges = *m_edges;
    const size_t edgeCount = edges.size();
    const size_t maximumSteps = BASE_STEPS + STEPS_PER_EDGE * edgeCount;
    const size_t maximumEdges = BASE_EDGES + EDGES_PER_EDGE * edgeCount;
    size_t stepCount = 0;

    double y = 0.0;
    bool isChanged = false;     // Are other edges crossed than in the last band?
    while (m_next < edgeCount || !m_active.empty())
    {
        if (m_active.empty())
        {
            y = edges[m_next].y1;
        }
        if (m_next < edgeCount && edges[m_next].y1 <= y)
        {
            insertEdges(y);
            isChanged = true;
        }
        if (isChanged)
        {
            updateStates(y);
            isChanged = false;
        }

        // The band ends, where an edge ends or begins
        double bottom = m_next < edgeCount ? edges[m_next].y1 : std::numeric_limits<double>::infinity();
        for (const Active& active : m_active)
        {
            bottom = active.endY < bottom ? active.endY : bottom;
        }

        bool isCrossed = false;
        double previousX = -std::numeric_limits<double>::infinity();
        for (Active& active : m_active)
        {
            active.bandX = active.edge->getX(bottom);
            isCrossed = isCrossed || active.bandX < previousX;
            previousX = active.bandX;
        }
        stepCount += m_active.size();
        if ((isCrossed && !processCrossings(y, bottom)) || stepCount > maximumSteps || m_result.size() > maximumEdges)
        {
            return false;
        }

        // Leave out the edges, which end here. The usual case is, that the outline goes on by another edge: it takes the place of the first one.
        size_t count = 0;
        for (Active& active : m_active)
        {
            active.x = active.bandX;
            if (active.endY <= bottom)
            {
                const int state = active.state;
                setState(active, 0, bottom);
                const Edge* next = m_next < edgeCount ? &edges[m_next] : nullptr;
                if (!next || next->y1 != bottom || next->x1 != active.x || next->winding != active.edge->winding)
                {
                    isChanged = true;
                    continue;
                }
                active.edge = next;
                active.endY = next->y2;
                active.state = state;
                active.startY = bottom;
                ++m_next;
            }
            if (&m_active[count] != &active)
            {
                m_active[count] = active;
            }
            ++count;
        }
        m_active.resize(count);
        y = bottom;
    }
    return true;
}

void PDFRasterResolver::insertEdges(double y)
{
    const std::vector<Edge>& edges = *m_edges;
    const size_t begin = m_next;
    while (m_next < edges.size() && edges[m_next].y1 <= y)
    {
        ++m_next;
    }

    // Both parts are sorted, they are merged from the right side
    size_t target = m_active.size() + m_next - begin;
    size_t source = m_active.size();
    m_active.resize(target);
    for (size_t next = m_next; next > begin;)
    {
        const Edge& edge = edges[next - 1];
        if (source > 0)
        {
            const Active& active = m_active[source - 1];
            if (active.x > edge.x1 || (active.x == edge.x1 && active.edge->slope > edge.slope))
            {
                m_active[--target] = active;
                --source;
                continue;
            }
        }
        Active& active = m_active[--target];
        active = Active();
        active.edge = &edge;
        active.x = edge.x1;
        active.endY = edge.y2;
        active.startY = y;
        --next;
    }
}

void PDFRasterResolver::updateStates(double y)
{
    int winding = 0;
    bool wasInside = false;
    for (Active& active : m_active)
    {
        winding += active.edge->winding;
        active.winding = winding;
        const bool isInsideNow = isInside(winding);
        const int state = int(isInsideNow) - int(wasInside);
        wasInside = isInsideNow;
        if (state != active.state)
        {
            setState(active, state, y);
        }
    }
}

void PDFRasterResolver::setState(Active& active, int state, double y)
{
    if (active.state != 0 && active.startY < y)
    {
        // The whole edge keeps its exact ends
        Edge edge = *active.edge;
        edge.winding = active.state;
        if (active.startY > edge.y1)
        {
            edge.x1 = active.edge->getX(active.startY);
            edge.y1 = active.startY;
        }
        if (y < edge.y2)
        {
            edge.x2 = active.edge->getX(y);
            edge.y2 = y;
        }
        m_result.push_back(edge);
    }
    active.state = state;
    active.startY = y;
}

void PDFRasterResolver::addCrossing(size_t index)
{
    const Active& first = m_active[index];
    const Active& second = m_active[index + 1];
    if (first.bandX > second.bandX)
    {
        const double topDistance = second.x - first.x;
        const double bottomDistance = first.bandX - second.bandX;
        const double ratio = topDistance > 0.0 ? topDistance / (topDistance + bottomDistance) : 0.0;
        m_crossings.push_back(Crossing{ ratio, index, first.edge, second.edge });
        std::push_heap(m_crossings.begin(), m_crossings.end());
    }
}

bool PDFRasterResolver::processCrossings(double top, double bottom)
{
    // The first crossing is always between two neighbors. Each step exchanges two edges, whose order at the bottom is the opposite one, so the
    // number of the steps is the number of such pairs, whatever is the rounding.
    const size_t maximumCrossings = BASE_CROSSINGS + CROSSINGS_PER_EDGE * m_edges->size();
    m_crossings.clear();
    for (size_t i = 0; i + 1 < m_active.size(); ++i)
    {
        addCrossing(i);
    }

    double ratio = 0.0;
    while (!m_crossings.empty())
    {
        std::pop_heap(m_crossings.begin(), m_crossings.end());
        const Crossing crossing = m_crossings.back();
        m_crossings.pop_back();
        const size_t index = crossing.index;
        if (m_active[index].edge != crossing.first || m_active[index + 1].edge != crossing.second)
        {
            // Another edge is there already
            continue;
        }
        if (++m_crossingCount > maximumCrossings)
        {
            return false;
        }

        ratio = std::max(ratio, crossing.ratio);
        const double y = std::min(top + ratio * (bottom - top), bottom);
        std::swap(m_active[index], m_active[index + 1]);

        // Only the winding number between both edges is another one
        Active& left = m_active[index];
        Active& right = m_active[index + 1];
        const int windingBefore = right.winding - right.edge->winding;
        right.winding = left.winding;
        left.winding = windingBefore + left.edge->winding;
        const int leftState = int(isInside(left.winding)) - int(isInside(windingBefore));
        const int rightState = int(isInside(right.winding)) - int(isInside(left.winding));
        if (leftState != left.state)
        {
            setState(left, leftState, y);
        }
        if (rightState != right.state)
        {
            setState(right, rightState, y);
        }

        if (index > 0)
        {
            addCrossing(index - 1);
        }
        if (index + 2 < m_active.size())
        {
            addCrossing(index + 1);
        }
    }
    return true;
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
    PDFRasterFillFlattener(const QTransform& matrix, double x, double y, const QRectF* page, const PDFRasterPointLimit& limit, PDFFlatPolygons* polygons) :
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

    /// Halves of a curve
    static std::pair<std::array<QPointF, 4>, std::array<QPointF, 4>> divide(const std::array<QPointF, 4>& points)
    {
        // The halves before the sums, the largest numbers would overflow
        const QPointF p01 = points[0] * 0.5 + points[1] * 0.5;
        const QPointF p12 = points[1] * 0.5 + points[2] * 0.5;
        const QPointF p23 = points[2] * 0.5 + points[3] * 0.5;
        const QPointF p012 = p01 * 0.5 + p12 * 0.5;
        const QPointF p123 = p12 * 0.5 + p23 * 0.5;
        const QPointF center = p012 * 0.5 + p123 * 0.5;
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
    PDFFlatPolygons* m_polygons;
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

    if (partCount <= MAXIMUM_EVEN_PARTS || (!m_page && partCount <= double(m_limit.maximumCount)))
    {
        const int count = std::max(int(partCount), 1);
        for (int i = 1; i < count; ++i)
        {
            addPoint(getCurvePoint(points, double(i) / count));
        }
        addPoint(points[3]);
        return;
    }

    bool isOutside = !m_page || depth >= MAXIMUM_DEPTH || isOverflow();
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

/// Creates the outline of a line by polygons, whose union (nonzero rule) is the stroke: the area of each segment, the joins and the caps. No
/// winding number of them has the opposite sign than the others.
///
/// The line is flattened to segments so short, that both the center line and its sides are in the tolerance. The join of two segments
/// of one curve then does not depend on the style of the joins, so the segments of a curve need no marks.
class PDFRasterStroker
{
public:
    /// \param pen Solid pen in the space of the center line
    /// \param matrix From this space to the device
    PDFRasterStroker(const QPen& pen, const QTransform& matrix, double maximumScale, const PDFRasterPointLimit& limit, PDFFlatPolygons* polygons);

    /// Adds the lines of a path without curves. A subpath is closed, if it ends at its first point.
    void addPath(const QPainterPath& path);

    bool isOverflow() const { return !m_limit.isLast && m_polygons->points.size() > m_limit.maximumCount; }

private:
    /// Segment of the center line
    struct Segment
    {
        QPointF start;
        QPointF end;
        QPointF direction;
        double length = 0.0;
    };

    /// Vector on the left side of the direction, of the length of the radius of the pen
    QPointF getSide(const QPointF& direction) const { return QPointF(-direction.y() * m_radius, direction.x() * m_radius); }

    void addPoint(const QPointF& point) { m_polygons->points.push_back(m_matrix.map(point)); }
    void addSubpath(const std::vector<QPointF>& points, bool isClosed);
    void addSide(bool isClosed);
    void addJoin(const Segment& previous, const Segment& next);
    void addCap(const Segment& last);
    void addArc(const QPointF& center, const QPointF& start, double angle);
    void finishPolygon() { m_polygons->ends.push_back(m_polygons->points.size()); }

    /// Turns the center line to the opposite direction
    void reverse();

    const QTransform m_matrix;
    const PDFRasterPointLimit& m_limit;
    PDFFlatPolygons* m_polygons;
    const double m_radius;
    const Qt::PenCapStyle m_cap;
    const Qt::PenJoinStyle m_join;
    const double m_miterLimit;
    double m_arcStep = 0.0;         ///< Largest angle of a part of an arc
    double m_smoothCosine = 0.0;    ///< Joins with a smaller angle (a larger cosine of its half) are the same for all styles
    std::vector<Segment> m_segments;
};

PDFRasterStroker::PDFRasterStroker(const QPen& pen, const QTransform& matrix, double maximumScale, const PDFRasterPointLimit& limit, PDFFlatPolygons* polygons) :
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
}

void PDFRasterStroker::addPath(const QPainterPath& path)
{
    std::vector<QPointF> points;
    const int elementCount = path.elementCount();
    for (int i = 0; i <= elementCount; ++i)
    {
        if (i == elementCount || path.elementAt(i).isMoveTo())
        {
            const bool isClosed = points.size() > 2 && points.front() == points.back();
            addSubpath(points, isClosed);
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

void PDFRasterStroker::addSubpath(const std::vector<QPointF>& points, bool isClosed)
{
    m_segments.clear();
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
            m_segments.push_back(segment);
        }
    }
    if (m_segments.empty())
    {
        return;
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
}

void PDFRasterStroker::reverse()
{
    std::reverse(m_segments.begin(), m_segments.end());
    for (Segment& segment : m_segments)
    {
        std::swap(segment.start, segment.end);
        segment.direction = -segment.direction;
    }
}

void PDFRasterStroker::addSide(bool isClosed)
{
    if (isClosed)
    {
        addJoin(m_segments.back(), m_segments.front());
    }
    else
    {
        addPoint(m_segments.front().start + getSide(m_segments.front().direction));
    }
    for (size_t i = 1; i < m_segments.size(); ++i)
    {
        addJoin(m_segments[i - 1], m_segments[i]);
    }
    if (!isClosed)
    {
        addPoint(m_segments.back().end + getSide(m_segments.back().direction));
    }
}

void PDFRasterStroker::addJoin(const Segment& previous, const Segment& next)
{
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
    if (isSmooth || (m_join != Qt::RoundJoin && m_join != Qt::BevelJoin && halfCosine > 0.0 && 1.0 / halfCosine <= m_miterLimit))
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
    const QPointF side = getSide(last.direction);
    if (m_cap == Qt::SquareCap)
    {
        const QPointF forward = last.direction * m_radius;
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
    /// \param scale Factor from the user space to the space of the created path
    /// \param radius Radius of the pen in the device
    /// \param visibleArea Curves outside of it are not divided; nullptr = the lengths of the curves matter (dashes)
    PDFRasterLineFlattener(const QTransform& matrix, double scale, double radius, const QRectF* visibleArea, const PDFRasterPointLimit& limit, QPainterPath* path) :
        m_matrix(matrix),
        m_scale(scale),
        m_visibleArea(visibleArea),
        m_limit(limit),
        m_path(path)
    {
        // The angle, which moves the sides of the line by the tolerance: radius * (1 - cos(angle / 2)) with cos(x) = 1 - x * x / 2
        const double angle = std::min(std::sqrt(8.0 * limit.tolerance / radius), 0.5);
        m_maximumTangent = std::tan(angle);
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

    void cubic(const QPointF& control1, const QPointF& control2, const QPointF& point)
    {
        addCurve({ m_current, control1 * m_scale, control2 * m_scale, point * m_scale }, 0);
        m_current = point * m_scale;
        m_hasSegment = true;
    }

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

    void addCurve(const std::array<QPointF, 4>& points, int depth);

    /// Number of parts, to which the curve can be divided evenly in its parameter; infinity, if it has to be halved first
    double getPartCount(const std::array<QPointF, 4>& points) const;

    bool isOutside(const std::array<QPointF, 4>& points) const;

    const QTransform& m_matrix;
    const double m_scale;
    const QRectF* m_visibleArea;
    const PDFRasterPointLimit& m_limit;
    QPainterPath* m_path;
    double m_maximumTangent = 0.0;
    QPointF m_start;
    QPointF m_current;
    bool m_hasSegment = false;
    bool m_isClosed = false;
};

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

    // Change of the direction. The legs of the control polygon under a small part of the tolerance have no direction (a cusp).
    const double minimumLength = 0.01 * m_limit.tolerance;
    QPointF previous;
    double tangent = 0.0;
    bool hasPrevious = false;
    for (size_t i = 1; i < points.size(); ++i)
    {
        const QPointF leg = PDFRasterFillFlattener::mapLinear(m_matrix, points[i] - points[i - 1]);
        if (PDFRasterFillFlattener::getLength(leg) <= minimumLength)
        {
            continue;
        }
        if (hasPrevious)
        {
            const double cosine = QPointF::dotProduct(previous, leg);
            if (!(cosine > 0.0))
            {
                return std::numeric_limits<double>::infinity();
            }
            tangent += std::abs(previous.x() * leg.y() - previous.y() * leg.x()) / cosine;
        }
        previous = leg;
        hasPrevious = true;
    }
    if (tangent <= m_maximumTangent)
    {
        return partCount;
    }

    // The direction does not change evenly, but in a short piece of a curve nearly so
    constexpr double MAXIMUM_EVEN_TANGENT = 0.6;
    const double turnCount = std::ceil(1.5 * tangent / m_maximumTangent);
    return tangent <= MAXIMUM_EVEN_TANGENT && turnCount <= MAXIMUM_EVEN_PARTS ? std::max(partCount, turnCount) : std::numeric_limits<double>::infinity();
}

void PDFRasterLineFlattener::addCurve(const std::array<QPointF, 4>& points, int depth)
{
    const int maximumDepth = m_visibleArea ? MAXIMUM_DEPTH : MAXIMUM_DASHED_DEPTH;
    const double partCount = m_limit.isLast ? 1.0 : getPartCount(points);
    if (partCount <= 1.0 || depth >= maximumDepth || isOverflow() || isOutside(points))
    {
        m_path->lineTo(points[3]);
        return;
    }
    if (partCount <= MAXIMUM_EVEN_PARTS)
    {
        const int count = int(partCount);
        for (int i = 1; i < count; ++i)
        {
            m_path->lineTo(PDFRasterFillFlattener::getCurvePoint(points, double(i) / count));
        }
        m_path->lineTo(points[3]);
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

    /// Shapes, which are out of the page by more pixels, are cut by the page. The others are as they are: then the
    /// outline of a glyph can be shared.
    static constexpr double CUT_MARGIN = 1024.0;

    /// Outlines with more points do not keep their polygons, they are never intersected by Clipper2
    static constexpr size_t MAXIMUM_POLYGON_POINTS = PDFRasterClips::MAXIMUM_INTERSECTED_EDGES;

    /// Grid of Clipper2 in pixels. The largest coordinates (LIMITED_COORDINATE) have 37 bits then.
    static constexpr double CLIPPER_GRID = 1.0 / 65536.0;

    static QRectF getPageRect(const QRect& page) { return QRectF(page.left(), page.top(), page.width(), page.height()); }

    /// \param isShared The outline does not depend on its position, so it can be in the cache. The result must not depend on the presence of a cache.
    static PDFRasterShape createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isShared, PDFRasterOutlineCache* cache = nullptr);
    static PDFRasterShape createWidenedFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page);
    static PDFRasterShape createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page);

    /// Returns the box of all points in the device; nullopt, if a number is not finite: then nothing is painted (PDFDeviceGeometry::Range). It
    /// has to be asked first, a QPainterPath leaves out such points.
    static std::optional<QRectF> getDeviceBox(const PDFRasterGeometry& geometry, const QTransform& toDevice);

    /// Is any of the subpaths possibly thinner than the minimal width?
    static bool hasThinSubpath(const PDFRasterGeometry& geometry, const QTransform& toDevice);

    /// Intersects two shapes. Returns nullopt, if they are not simple.
    static std::optional<PDFRasterShape> intersect(const PDFRasterShape& shape, const PDFRasterShape& clip);

private:
    enum class Side
    {
        Inside,
        Outside,
        Crossed     ///< Or not known
    };

    static PDFRasterShape createRectangle(double left, double top, double right, double bottom, const QRect& page);
    static PDFRasterShape createShape(std::shared_ptr<const PDFRasterOutline> outline, double x, double y, const QRect& page);

    /// Creates the shape of polygons in the device
    static PDFRasterShape createShape(PDFFlatPolygons&& polygons, Qt::FillRule fillRule, const QRect& page);
    /// Creates an outline. The outline of one shape at its place can be normalized by cells, a shared one is normalized at once, if possible.
    static std::shared_ptr<PDFRasterOutline> createOutline(PDFFlatPolygons&& polygons, Qt::FillRule fillRule, bool isShared);

    /// Normalizes the edges, if possible. The outline is not finished.
    static std::shared_ptr<PDFRasterOutline> createOutline(std::vector<Edge>&& edges, Qt::FillRule fillRule);

    static void setBox(PDFRasterShape* shape, double left, double top, double right, double bottom, const QRect& page);
    static void addEdge(std::vector<Edge>* edges, const QPointF& start, const QPointF& end);
    static void addEdges(std::vector<Edge>* edges, const PDFFlatPolygons& polygons);
    static void addEdges(std::vector<Edge>* edges, const PDFRasterShape& shape);

    /// Returns the rectangle of a geometry (left, top, right, bottom), if it is one with the sides parallel to the axes
    static std::optional<std::array<double, 4>> getRectangle(const PDFRasterGeometry& geometry, const QTransform& toDevice);
    static std::optional<std::array<double, 4>> getRectangle(const std::array<QPointF, 4>& points);

    static PDFRasterGeometry createGeometry(const QPainterPath& path);
    static void addToPath(const PDFRasterGeometry& geometry, QPainterPath* path);

    /// Cuts polygons by a rectangle
    static PDFFlatPolygons cut(const PDFFlatPolygons& polygons, const QRectF& rectangle);

    /// Cuts a shape by a rectangle, exactly
    static PDFRasterShape cut(const PDFRasterShape& shape, const PDFRasterShape& rectangle);

public:
    /// Cuts one edge: its parts on the left and on the right side are moved to the sides of the rectangle, so the winding numbers inside do not change
    static void cutEdge(std::vector<Edge>* edges, const Edge& edge, const QRectF& rectangle);

private:
    /// Where are the pixels relatively to the shape?
    static Side getSide(const PDFRasterShape& shape, const QRect& pixels);

    static PDFFlatPolygons getPolygons(const PDFRasterShape& shape);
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

PDFRasterShape PDFRasterShapeBuilder::createShape(PDFFlatPolygons&& polygons, Qt::FillRule fillRule, const QRect& page)
{
    if (polygons.points.empty())
    {
        return PDFRasterShape();
    }

    const auto [itLeft, itRight] = std::minmax_element(polygons.points.cbegin(), polygons.points.cend(), [](const QPointF& a, const QPointF& b) { return a.x() < b.x(); });
    const auto [itTop, itBottom] = std::minmax_element(polygons.points.cbegin(), polygons.points.cend(), [](const QPointF& a, const QPointF& b) { return a.y() < b.y(); });
    const QRectF box(QPointF(itLeft->x(), itTop->y()), QPointF(itRight->x(), itBottom->y()));
    const QRectF pageRect = getPageRect(page);
    if (box.right() <= pageRect.left() || box.left() >= pageRect.right() || box.bottom() <= pageRect.top() || box.top() >= pageRect.bottom())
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

    if (!pageRect.adjusted(-CUT_MARGIN, -CUT_MARGIN, CUT_MARGIN, CUT_MARGIN).contains(box))
    {
        polygons = cut(polygons, pageRect);
    }
    return createShape(createOutline(std::move(polygons), fillRule, false), 0.0, 0.0, page);
}

std::shared_ptr<PDFRasterOutline> PDFRasterShapeBuilder::createOutline(PDFFlatPolygons&& polygons, Qt::FillRule fillRule, bool isShared)
{
    std::vector<Edge> edges;
    addEdges(&edges, polygons);

    std::shared_ptr<PDFRasterOutline> outline;
    if (isShared || edges.size() <= PDFRasterOutline::MAXIMUM_NORMALIZED_EDGES)
    {
        outline = createOutline(std::move(edges), fillRule);
    }
    else
    {
        outline = std::make_shared<PDFRasterOutline>();
        outline->edges = std::move(edges);
        outline->fillRule = fillRule;
        outline->isNormalized = false;
    }
    if (!outline->isNormalized && !isShared)
    {
        outline->grid = PDFRasterCellGrid::create(polygons, outline->edges);
    }
    outline->finish();
    if (outline->isNormalized && polygons.points.size() <= MAXIMUM_POLYGON_POINTS)
    {
        outline->polygons = std::move(polygons);
    }
    return outline;
}

std::shared_ptr<PDFRasterOutline> PDFRasterShapeBuilder::createOutline(std::vector<Edge>&& edges, Qt::FillRule fillRule)
{
    std::shared_ptr<PDFRasterOutline> outline = std::make_shared<PDFRasterOutline>();
    outline->edges = std::move(edges);
    outline->fillRule = fillRule;
    PDFRasterResolver resolver;
    outline->isNormalized = resolver.resolve(&outline->edges, fillRule);
    return outline;
}

void PDFRasterShapeBuilder::addEdge(std::vector<Edge>* edges, const QPointF& start, const QPointF& end)
{
    if (start.y() != end.y())
    {
        edges->emplace_back(start, end);
    }
}

void PDFRasterShapeBuilder::addEdges(std::vector<Edge>* edges, const PDFFlatPolygons& polygons)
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
    if (shape.m_outline)
    {
        for (Edge edge : shape.m_outline->edges)
        {
            edge.x1 += shape.m_x;
            edge.x2 += shape.m_x;
            edge.y1 += shape.m_y;
            edge.y2 += shape.m_y;
            if (edge.y1 < edge.y2)
            {
                edges->push_back(edge);
            }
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

std::optional<QRectF> PDFRasterShapeBuilder::getDeviceBox(const PDFRasterGeometry& geometry, const QTransform& toDevice)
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

    const QRectF box(QPointF(left + toDevice.dx(), top + toDevice.dy()), QPointF(right + toDevice.dx(), bottom + toDevice.dy()));
    return sum == 0.0 && PDFDeviceGeometry::getRange(box) != PDFDeviceGeometry::Range::Invalid ? std::make_optional(box) : std::nullopt;
}

PDFRasterShape PDFRasterShapeBuilder::createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isShared, PDFRasterOutlineCache* cache)
{
    if (geometry.isEmpty() || page.isEmpty() || !toDevice.isAffine())
    {
        return PDFRasterShape();
    }

    const std::optional<QRectF> deviceBox = getDeviceBox(geometry, toDevice);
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
    const QRectF& box = *deviceBox;
    const QRectF pageRect = getPageRect(page);
    if (box.right() <= pageRect.left() || box.left() >= pageRect.right() || box.bottom() <= pageRect.top() || box.top() >= pageRect.bottom())
    {
        return PDFRasterShape();
    }

    // The curves of a large shape are divided only in the page
    const bool isLarge = !pageRect.adjusted(-CUT_MARGIN, -CUT_MARGIN, CUT_MARGIN, CUT_MARGIN).contains(box);
    auto createPolygons = [&](double flattenedX, double flattenedY)
    {
        PDFFlatPolygons polygons;
        for (int attempt = 0; attempt < PDFRasterPointLimit::ATTEMPT_COUNT; ++attempt)
        {
            const PDFRasterPointLimit limit(geometry.elements.size(), attempt);
            polygons = PDFFlatPolygons();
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
        return createShape(createPolygons(x, y), geometry.fillRule, page);
    }

    const PDFRasterOutlineCache::Data::Key key(&geometry, toDevice.m11(), toDevice.m12(), toDevice.m21(), toDevice.m22());
    if (cache)
    {
        const auto it = cache->m_data->outlines.find(key);
        if (it != cache->m_data->outlines.cend())
        {
            return createShape(it->second, x, y, page);
        }
    }

    std::shared_ptr<const PDFRasterOutline> outline = createOutline(createPolygons(0.0, 0.0), geometry.fillRule, true);
    if (cache)
    {
        cache->m_data->outlines.emplace(key, outline);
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

    // Both have to be normalized for the union. If it is not possible (a hostile path), the thin subpaths are not widened.
    const PDFRasterShape thinShape = createFill(createGeometry(fill.thinPath), toDevice, page, true);
    const PDFRasterShape thickShape = createFill(createGeometry(fill.path), toDevice, page, true);
    if (!thinShape.isNormalized() || !thickShape.isNormalized())
    {
        return createFill(geometry, toDevice, page, false);
    }
    if (thickShape.isEmpty())
    {
        return thinShape;
    }
    if (thinShape.isEmpty())
    {
        return thickShape;
    }

    // Both have only the winding numbers 0 and 1, so the nonzero rule is the union
    std::vector<Edge> edges;
    addEdges(&edges, thickShape);
    addEdges(&edges, thinShape);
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

    PDFFlatPolygons polygons;
    for (int attempt = 0; attempt < PDFRasterPointLimit::ATTEMPT_COUNT; ++attempt)
    {
        const PDFRasterPointLimit limit(geometry.elements.size(), attempt);
        QPainterPath path;
        PDFRasterLineFlattener flattener(matrix, 1.0 / unit, radius, isDashed ? nullptr : &visibleArea, limit, &path);
        PDFRasterGeometryReader::read(geometry, flattener);
        flattener.finish();
        if (flattener.isOverflow())
        {
            continue;
        }
        const PDFDeviceGeometry::Stroke line = deviceGeometry.getStroke(path, pen);
        if (line.pen.style() == Qt::NoPen)
        {
            return PDFRasterShape();
        }

        polygons = PDFFlatPolygons();
        PDFRasterStroker stroker(line.pen, line.matrix, line.isUserSpace ? maximumScale : 2.0 * radius / line.pen.widthF(), limit, &polygons);
        stroker.addPath(line.path);
        if (!stroker.isOverflow())
        {
            break;
        }
    }
    return createShape(std::move(polygons), Qt::WindingFill, page);
}

PDFFlatPolygons PDFRasterShapeBuilder::cut(const PDFFlatPolygons& polygons, const QRectF& rectangle)
{
    struct Side
    {
        bool isVertical;    // Is y limited?
        double sign;
        double limit;       // sign * coordinate is at most this one
    };
    const std::array<Side, 4> sides = { Side{ false, -1.0, -rectangle.left() }, Side{ false, 1.0, rectangle.right() },
                                        Side{ true, -1.0, -rectangle.top() }, Side{ true, 1.0, rectangle.bottom() } };

    PDFFlatPolygons result;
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
                // The new point is computed always from the same end of the line, so a line in two polygons is cut at the same place
                const QPointF& previous = points[i > 0 ? i - 1 : points.size() - 1];
                const QPointF& current = points[i];
                const double previousValue = side.sign * (side.isVertical ? previous.y() : previous.x());
                const double currentValue = side.sign * (side.isVertical ? current.y() : current.x());
                const bool isPreviousInside = previousValue <= side.limit;
                const bool isCurrentInside = currentValue <= side.limit;
                if (isPreviousInside != isCurrentInside)
                {
                    const QPointF& inside = isPreviousInside ? previous : current;
                    const QPointF& outside = isPreviousInside ? current : previous;
                    const double insideValue = isPreviousInside ? previousValue : currentValue;
                    const double outsideValue = isPreviousInside ? currentValue : previousValue;
                    // The halves do not overflow
                    const double ratio = (side.limit * 0.5 - insideValue * 0.5) / (outsideValue * 0.5 - insideValue * 0.5);
                    QPointF point = inside * (1.0 - ratio) + outside * ratio;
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

void PDFRasterShapeBuilder::cutEdge(std::vector<Edge>* edges, const Edge& edge, const QRectF& rectangle)
{
    const double top = std::max(edge.y1, rectangle.top());
    const double bottom = std::min(edge.y2, rectangle.bottom());
    if (!(top < bottom))
    {
        return;
    }

    const double left = rectangle.left();
    const double right = rectangle.right();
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

    for (size_t i = 0; i + 1 < positions.size(); ++i)
    {
        if (!(positions[i] < positions[i + 1]))
        {
            continue;
        }

        Edge part = edge;
        part.y1 = positions[i];
        part.y2 = positions[i + 1];
        part.x1 = std::clamp(part.y1 > edge.y1 ? edge.getX(part.y1) : edge.x1, left, right);
        part.x2 = std::clamp(part.y2 < edge.y2 ? edge.getX(part.y2) : edge.x2, left, right);
        const double center = edge.getX(0.5 * (part.y1 + part.y2));
        if (center <= left || center >= right)
        {
            part.x1 = part.x2 = center <= left ? left : right;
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

    const QRectF rect(QPointF(rectangle.m_left, rectangle.m_top), QPointF(rectangle.m_right, rectangle.m_bottom));
    std::vector<Edge> edges;
    addEdges(&edges, shape);
    std::shared_ptr<PDFRasterOutline> outline = std::make_shared<PDFRasterOutline>();
    outline->edges.reserve(edges.size());
    for (const Edge& edge : edges)
    {
        cutEdge(&outline->edges, edge, rect);
    }
    outline->fillRule = shape.m_outline->fillRule;
    outline->polygons = cut(getPolygons(shape), rect);
    outline->finish();
    return createShape(std::move(outline), 0.0, 0.0, page);
}

PDFFlatPolygons PDFRasterShapeBuilder::getPolygons(const PDFRasterShape& shape)
{
    PDFFlatPolygons polygons = shape.m_outline->polygons;
    const QPointF offset(shape.m_x, shape.m_y);
    for (QPointF& point : polygons.points)
    {
        point += offset;
    }
    return polygons;
}

PDFRasterShapeBuilder::Side PDFRasterShapeBuilder::getSide(const PDFRasterShape& shape, const QRect& pixels)
{
    if (!shape.m_outline->isNormalized)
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
    return winding != 0 ? Side::Inside : Side::Outside;
}

std::optional<PDFRasterShape> PDFRasterShapeBuilder::intersect(const PDFRasterShape& shape, const PDFRasterShape& clip)
{
    if (clip.isRectangle())
    {
        const QRect& bounds = shape.m_bounds;
        const bool isContained = clip.m_left <= bounds.left() && clip.m_top <= bounds.top() &&
                                 clip.m_right >= double(bounds.left()) + bounds.width() && clip.m_bottom >= double(bounds.top()) + bounds.height();
        return isContained ? shape : cut(shape, clip);
    }
    if (shape.isRectangle())
    {
        return cut(clip, shape);
    }

    const PDFRasterOutline& shapeOutline = *shape.m_outline;
    const PDFRasterOutline& clipOutline = *clip.m_outline;
    if (shape.m_x == clip.m_x && shape.m_y == clip.m_y && !shape.m_isCut && !clip.m_isCut &&
        (shape.m_outline == clip.m_outline || (shapeOutline.isNormalized == clipOutline.isNormalized &&
                                               (shapeOutline.isNormalized || shapeOutline.fillRule == clipOutline.fillRule) && shapeOutline.edges == clipOutline.edges)))
    {
        // A path painted and used as a clip at once, however complex it is
        return shape;
    }

    const QRect common = shape.m_bounds & clip.m_bounds;
    if (common.isEmpty())
    {
        return PDFRasterShape();
    }
    switch (getSide(clip, shape.m_bounds))
    {
        case Side::Inside:
            return shape;
        case Side::Outside:
            return PDFRasterShape();
        case Side::Crossed:
            break;
    }

    if (shapeOutline.polygons.points.empty() || clipOutline.polygons.points.empty() ||
        shapeOutline.polygons.points.size() + clipOutline.polygons.points.size() > PDFRasterClips::MAXIMUM_INTERSECTED_EDGES)
    {
        return std::nullopt;
    }

    PDFFlatPolygons polygons;
    if (!PDFPathBoolean::intersect(getPolygons(shape), shapeOutline.fillRule, getPolygons(clip), clipOutline.fillRule, CLIPPER_GRID, &polygons))
    {
        return std::nullopt;
    }
    return createShape(std::move(polygons), Qt::WindingFill, common);
}

struct PDFRasterShape::Workspace::Data
{
    /// Differences of the coverage of the neighboring pixels, always zero between the calls
    PDFGraphicsKernelMemory differenceMemory;
    int* differences = nullptr;
    std::vector<qint64> longDifferences;

    /// Pixels with a difference in each row
    std::vector<int> rowBegins;
    std::vector<int> rowEnds;

    /// Edges of a cell of a large shape
    PDFRasterResolver resolver;
    std::vector<PDFRasterEdge> edges;
    std::vector<PDFRasterEdge> cutEdges;
    std::vector<PDFRasterCellGrid::Change> changes;

    /// Planes of the clips
    PDFGraphicsKernelMemory planeMemory;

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

/// Adds the exact areas of the edges in the pixels of one area.
///
/// The coverage of the pixel p by an edge is the area of the part of the pixel on the right side of the edge, in the rows, where the edge is.
/// It is a function of the edge and of the pixel only, rounded to an integer in units of 2^-24. The sum of these integers does not depend on
/// their order, so the result does not depend on the area, on the index of the edges, or on anything else. The heights are
/// rounded as differences of rounded positions, so the pixels behind a closed outline have exactly 0.
///
/// A row keeps the differences of neighboring pixels, therefore an edge changes only the pixels, which it crosses, and one more.
template<typename Value>
class PDFRasterAccumulator
{
public:
    static constexpr int ONE = 1 << 24;

    /// \param area Computed pixels
    /// \param differences Rows of zeros, each has one more value than the area has columns
    /// \param rowLength Distance of the rows
    /// \param rowBegins First pixel with a difference in each row; a change of the whole row is only in its first value and does not count here
    /// \param rowEnds Behind the last one
    PDFRasterAccumulator(const QRect& area, Value* differences, int rowLength, int* rowBegins, int* rowEnds) :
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

    /// Adds an edge moved by \p x and \p y. Its winding number is 1 or -1, if the values are 32-bit.
    void addEdge(const PDFRasterEdge& edge, double x, double y);

private:
    static int round(double value) { return int(value * double(ONE) + 0.5); }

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
    Value* m_differences;
    const int m_rowLength;
    int* m_rowBegins;
    int* m_rowEnds;
};

template<typename Value>
void PDFRasterAccumulator<Value>::addPart(int row, double x1, double x2, double height, int cover, int winding)
{
    Value* values = m_differences + qsizetype(row) * m_rowLength;
    const double left = x1 < x2 ? x1 : x2;
    const double right = x1 < x2 ? x2 : x1;
    if (right <= m_left)
    {
        values[0] += Value(cover) * winding;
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
        previous = std::min(round(height * (firstPixel + 1 - 0.5 * (left + right))), cover);
        values[begin - m_left] += Value(previous) * winding;
    }
    else
    {
        const double density = height / (right - left);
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
            values[pixel - m_left] += Value(current - previous) * winding;
            previous = current;
        }
    }

    // The pixel behind the edge is covered on the whole height. There is one more value behind the row for it.
    const int behind = std::min(lastPixel + 1, m_right);
    values[behind - m_left] += Value(cover - previous) * winding;
    m_rowBegins[row] = std::min(m_rowBegins[row], begin - m_left);
    m_rowEnds[row] = std::max(m_rowEnds[row], behind - m_left + 1);
}

template<typename Value>
void PDFRasterAccumulator<Value>::addEdge(const PDFRasterEdge& sourceEdge, double x, double y)
{
    PDFRasterEdge edge = sourceEdge;
    edge.y1 += y;
    edge.y2 += y;
    if (edge.y2 <= m_top || edge.y1 >= m_bottom)
    {
        return;
    }
    edge.x1 += x;
    edge.x2 += x;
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

    static constexpr int ONE = PDFRasterAccumulator<int>::ONE;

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

    /// Sum of edges, which are not normalized, as if they were
    static int fold(qint64 sum, Qt::FillRule fillRule)
    {
        sum = std::abs(sum);
        if (fillRule == Qt::OddEvenFill)
        {
            sum %= 2 * qint64(ONE);
            return int(sum > ONE ? 2 * qint64(ONE) - sum : sum);
        }
        return int(std::min(sum, qint64(ONE)));
    }

    /// Zeros behind the area of the plane
    static void clearEnd(float* target, int width) { std::fill(target + width, target + getCount(width), 0.0f); }

    /// Finds out, whether all the rows are 0 or 1
    static PDFRasterFill getFill(int height, const int* differences, int rowLength, const int* rowEnds);

    /// Writes the rows of the area, if \p fill is Partial. The differences are zero after it.
    /// \param plane The plane with the area; the area begins at an aligned column or not
    static void write(const PDFRasterPlane& plane, const QRect& area, PDFRasterFill fill, int* differences, int rowLength, const int* rowBegins, const int* rowEnds);

    /// The same for edges, which are not normalized, for the whole plane
    static void writeFolded(const PDFRasterPlane& plane, qint64* differences, int rowLength, Qt::FillRule fillRule);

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

    // The kernels need whole aligned rows. Both ways give the same bits.
    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int count = getCount(width);
    const int column = area.left() - plane.area.left();
    const bool isAligned = getCount(column) == column && (count == width || column + width == plane.area.width());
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

void PDFRasterCoverageRow::writeFolded(const PDFRasterPlane& plane, qint64* differences, int rowLength, Qt::FillRule fillRule)
{
    for (int row = 0; row < plane.area.height(); ++row)
    {
        qint64* rowDifferences = differences + qsizetype(row) * rowLength;
        float* target = plane.getRow(plane.area.top() + row);
        qint64 sum = 0;
        for (int i = 0; i < plane.area.width(); ++i)
        {
            sum += rowDifferences[i];
            target[i] = getValue(fold(sum, fillRule));
        }
        std::fill(rowDifferences, rowDifferences + rowLength, 0);
    }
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

size_t PDFRasterShape::getDataSize() const
{
    return m_outline ? m_outline->getDataSize() : 0;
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
    PDFRasterAccumulator<int> accumulator(computed, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
    visitEdges(computed.top(), double(computed.top()) + computed.height(), [&](const PDFRasterEdge& edge) { accumulator.addEdge(edge, m_x, m_y); });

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

    Workspace::Data& data = *workspace.m_data;
    std::vector<PDFRasterEdge>& edges = data.edges;
    edges.clear();
    data.changes.clear();

    const double left = double(column) * PDFRasterCellGrid::CELL_WIDTH;
    const double right = left + PDFRasterCellGrid::CELL_WIDTH;
    const double top = double(row) * PDFRasterCellGrid::CELL_HEIGHT;
    const double bottom = top + PDFRasterCellGrid::CELL_HEIGHT;

    // Adds the part of the edge in the rows of the cell on the right side of its left side. What is behind the right side does not matter.
    auto addEdge = [&](const PDFRasterEdge& edge, bool isLeftPartNeeded)
    {
        PDFRasterEdge part = edge;
        part.y1 = std::max(edge.y1, top);
        part.y2 = std::min(edge.y2, bottom);
        if (!(part.y1 < part.y2))
        {
            return;
        }
        part.x1 = part.y1 > edge.y1 ? edge.getX(part.y1) : edge.x1;
        part.x2 = part.y2 < edge.y2 ? edge.getX(part.y2) : edge.x2;
        if (part.x1 >= right && part.x2 >= right)
        {
            return;
        }

        PDFRasterEdge leftPart = part;
        if (part.x1 < left && part.x2 < left)
        {
            part.y1 = part.y2;
        }
        else if (part.x1 < left)
        {
            part.x1 = left;
            part.y1 = std::clamp(edge.getY(left), part.y1, part.y2);
            leftPart.y2 = part.y1;
        }
        else if (part.x2 < left)
        {
            part.x2 = left;
            part.y2 = std::clamp(edge.getY(left), part.y1, part.y2);
            leftPart.y1 = part.y2;
        }
        else
        {
            leftPart.y1 = leftPart.y2;
        }

        if (part.y1 < part.y2)
        {
            edges.push_back(part);
        }
        if (isLeftPartNeeded && leftPart.y1 < leftPart.y2)
        {
            data.changes.push_back(Change{ leftPart.y1, edge.winding });
            data.changes.push_back(Change{ leftPart.y2, -edge.winding });
        }
    };

    PDFRasterCellGrid::Range<Change> changes;
    if (m_outline->grid)
    {
        for (const unsigned int index : m_outline->grid->getEdges(column, row))
        {
            addEdge(m_outline->edges[index], false);
        }
        changes = m_outline->grid->getChanges(column);
    }
    else
    {
        visitEdges(top, bottom, [&](const PDFRasterEdge& edge)
        {
            PDFRasterEdge movedEdge = edge;
            movedEdge.x1 += m_x;
            movedEdge.y1 += m_y;
            movedEdge.x2 += m_x;
            movedEdge.y2 += m_y;
            addEdge(movedEdge, true);
        });
        std::sort(data.changes.begin(), data.changes.end());
        changes.first = data.changes.data();
        changes.last = changes.first + data.changes.size();
    }

    // The left side of the cell is an edge there, where the winding number behind it is not zero
    PDFRasterEdge side;
    side.x1 = side.x2 = left;
    side.y2 = top;
    for (const Change& change : changes)
    {
        side.y1 = side.y2;
        side.y2 = std::clamp(change.y, top, bottom);
        if (side.y1 < side.y2 && side.winding != 0)
        {
            edges.push_back(side);
        }
        side.winding += change.winding;
        if (change.y >= bottom)
        {
            break;
        }
    }

    if (m_isCut)
    {
        data.cutEdges.clear();
        for (const PDFRasterEdge& edge : edges)
        {
            PDFRasterShapeBuilder::cutEdge(&data.cutEdges, edge, QRectF(QPointF(m_left, m_top), QPointF(m_right, m_bottom)));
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

            // The whole cell is normalized, not only the drawn part
            const int rowLength = PDFRasterCoverageRow::getCount(part.width() + 1);
            const size_t valueCount = size_t(rowLength) * size_t(part.height());
            data.prepareRows(size_t(part.height()));
            PDFRasterPlane partPlane = plane;
            partPlane.area = part;
            partPlane.data = plane.getRow(part.top()) + (part.left() - plane.area.left());

            PDFRasterFill fill = PDFRasterFill::Empty;
            const bool isNormalized = data.resolver.resolve(&data.edges, m_outline->fillRule);
            const auto beforeWrite = [&]()
            {
                if (isEmpty)
                {
                    PDFRasterCoverageRow::fill(plane, plane.area, 0.0f);
                    isEmpty = false;
                }
            };
            if (isNormalized)
            {
                data.prepareDifferences(valueCount);
                PDFRasterAccumulator<int> accumulator(part, data.differences, rowLength, data.rowBegins.data(), data.rowEnds.data());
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
                // Too many crossings in one cell, there is nothing to be recognized in it
                if (data.longDifferences.size() < valueCount)
                {
                    data.longDifferences.resize(valueCount, 0);
                }
                PDFRasterAccumulator<qint64> accumulator(part, data.longDifferences.data(), rowLength, data.rowBegins.data(), data.rowEnds.data());
                for (const PDFRasterEdge& edge : data.edges)
                {
                    accumulator.addEdge(edge, 0.0, 0.0);
                }
                beforeWrite();
                PDFRasterCoverageRow::writeFolded(partPlane, data.longDifferences.data(), rowLength, m_outline->fillRule);
                fill = PDFRasterFill::Partial;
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
    leftEdge.x1 = leftEdge.x2 = m_left;
    leftEdge.y1 = m_top;
    leftEdge.y2 = m_bottom;
    leftEdge.winding = 1;
    PDFRasterEdge rightEdge = leftEdge;
    rightEdge.x1 = rightEdge.x2 = m_right;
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
        PDFRasterAccumulator<int> accumulator(QRect(area.left(), y, width, 1), data.differences, rowLength, &rowBegin, &rowEnd);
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

PDFRasterClips::PDFRasterClips(const std::vector<PDFRasterClipNode>& nodes, const QTransform& toDevice, const QRect& page)
{
    PDFRasterOutlineCache cache;
    m_nodes.reserve(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        const PDFRasterClipNode& source = nodes[i];
        Node node;
        if (source.type == PDFRasterClipNode::Type::Root)
        {
            node.bounds = page;
        }
        else if (source.type != PDFRasterClipNode::Type::Everything && source.parent >= 0 && size_t(source.parent) < i)
        {
            node = m_nodes[size_t(source.parent)];
        }

        Mask mask;
        if (!node.bounds.isEmpty() && source.type == PDFRasterClipNode::Type::Path)
        {
            PDFRasterShape shape;
            if (source.path)
            {
                shape = PDFRasterShapeBuilder::createFill(*source.path, source.matrix * toDevice, page, false);
            }

            const std::optional<PDFRasterShape> intersection = node.hasShape && !shape.isEmpty() ? PDFRasterShapeBuilder::intersect(shape, node.shape) : shape;
            if (intersection)
            {
                node.hasShape = true;
                node.shape = *intersection;
                node.bounds &= node.shape.getBounds();
            }
            else
            {
                mask.bounds = shape.getBounds();
                mask.shapes.push_back(std::move(shape));
            }
        }
        else if (!node.bounds.isEmpty() && source.type == PDFRasterClipNode::Type::Text)
        {
            for (const PDFRasterGlyph& glyph : source.glyphs)
            {
                if (!glyph.outline)
                {
                    continue;
                }
                PDFRasterShape shape = PDFRasterShape::createFill(*glyph.outline, glyph.matrix * source.matrix * toDevice, page, false, &cache);
                if (shape.getBounds().intersects(node.bounds))
                {
                    mask.bounds |= shape.getBounds();
                    mask.shapes.push_back(std::move(shape));
                }
            }
            node.bounds &= mask.bounds;
        }

        if (!mask.shapes.empty())
        {
            node.bounds &= mask.bounds;
            mask.parent = node.mask;
            node.mask = int(m_masks.size());
            m_masks.push_back(std::move(mask));
        }
        if (node.bounds.isEmpty())
        {
            node = Node();
        }
        m_nodes.push_back(std::move(node));
    }
}

QRect PDFRasterClips::getBounds(int clip) const
{
    return clip >= 0 && size_t(clip) < m_nodes.size() ? m_nodes[size_t(clip)].bounds : QRect();
}

PDFRasterFill PDFRasterClips::getMaskCoverage(const Mask& mask, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace)
{
    if (!mask.bounds.intersects(plane.area))
    {
        return PDFRasterFill::Empty;
    }
    if (mask.shapes.size() == 1)
    {
        return mask.shapes.front().getCoverage(plane, workspace);
    }

    PDFGraphicsKernelMemory& memory = workspace.m_data->planeMemory;
    const PDFGraphicsKernelMemory::Mark mark = memory.getMark();
    PDFRasterPlane shapePlane = plane;
    shapePlane.data = memory.takeFloats(PDFGraphicsKernelMemory::Mark(plane.rowLength) * plane.area.height());

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    PDFRasterFill result = PDFRasterFill::Empty;
    for (const PDFRasterShape& shape : mask.shapes)
    {
        const PDFRasterPlane shapePart = shapePlane.getPart(shape.getBounds());
        const PDFRasterFill fill = shapePart.area.isEmpty() ? PDFRasterFill::Empty : shape.getCoverage(shapePart, workspace);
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
        const PDFRasterPlane part = plane.getPart(shape.getBounds());
        if (fill == PDFRasterFill::Full)
        {
            PDFRasterCoverageRow::fill(part, part.area, 1.0f);
            continue;
        }
        const int count = PDFRasterCoverageRow::getCount(part.area.width());
        for (int y = part.area.top(); y < part.area.top() + part.area.height(); ++y)
        {
            kernel.uniteWith(part.getRow(y), shapePart.getRow(y), count);
        }
    }
    memory.release(mark);
    return result;
}

PDFRasterFill PDFRasterClips::getCoverage(int clip, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) const
{
    if (!getBounds(clip).intersects(plane.area))
    {
        return PDFRasterFill::Empty;
    }

    const Node& node = m_nodes[size_t(clip)];
    PDFRasterFill result = node.hasShape ? node.shape.getCoverage(plane, workspace) : PDFRasterFill::Full;
    if (result == PDFRasterFill::Empty || node.mask < 0)
    {
        return result;
    }

    // One plane for a mask, one for a glyph of it
    const PDFGraphicsKernelMemory::Mark planeSize = PDFGraphicsKernelMemory::Mark(plane.rowLength) * plane.area.height();
    PDFGraphicsKernelMemory& memory = workspace.m_data->planeMemory;
    memory.allocate(2 * planeSize * sizeof(float));
    PDFRasterPlane maskPlane = plane;
    maskPlane.data = memory.takeFloats(planeSize);

    const PDFGraphicsKernelTable& kernel = PDFGraphicsKernelAccess::get();
    const int count = PDFRasterCoverageRow::getCount(plane.area.width());
    for (int mask = node.mask; mask >= 0; mask = m_masks[size_t(mask)].parent)
    {
        const PDFRasterFill fill = getMaskCoverage(m_masks[size_t(mask)], result == PDFRasterFill::Full ? plane : maskPlane, workspace);
        if (fill == PDFRasterFill::Empty)
        {
            return PDFRasterFill::Empty;
        }
        if (fill == PDFRasterFill::Partial)
        {
            if (result == PDFRasterFill::Partial)
            {
                for (int y = plane.area.top(); y < plane.area.top() + plane.area.height(); ++y)
                {
                    kernel.multiplyBy(plane.getRow(y), maskPlane.getRow(y), count);
                }
            }
            result = PDFRasterFill::Partial;
        }
    }
    return result;
}

bool PDFRasterClips::intersect(PDFRasterShape* shape, int clip) const
{
    const QRect bounds = getBounds(clip);
    if (shape->isEmpty() || !bounds.intersects(shape->getBounds()))
    {
        *shape = PDFRasterShape();
        return true;
    }

    const Node& node = m_nodes[size_t(clip)];
    if (node.mask >= 0)
    {
        return false;
    }
    if (!node.hasShape)
    {
        return true;
    }

    std::optional<PDFRasterShape> intersection = PDFRasterShapeBuilder::intersect(*shape, node.shape);
    if (!intersection)
    {
        return false;
    }
    *shape = std::move(*intersection);
    return true;
}

}   // namespace pdf
