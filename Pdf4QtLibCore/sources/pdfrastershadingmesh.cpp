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

#include "pdfrastershadingmesh.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>

namespace pdf
{

/// Positions of the 64 samples in a pixel: 64 different columns and 64 different rows (the Hammersley set)
struct PDFRasterShadingSamples
{
    static constexpr int COUNT = 64;
    static constexpr quint64 ALL = ~quint64(0);

    constexpr PDFRasterShadingSamples()
    {
        constexpr int BIT_COUNT = 6;
        for (int i = 0; i < COUNT; ++i)
        {
            int row = 0;
            for (int bit = 0; bit < BIT_COUNT; ++bit)
            {
                row |= ((i >> bit) & 1) << (BIT_COUNT - 1 - bit);
            }
            x[size_t(i)] = (i + 0.5) / COUNT;
            y[size_t(i)] = (row + 0.5) / COUNT;
        }
    }

    std::array<PDFReal, COUNT> x = { };
    std::array<PDFReal, COUNT> y = { };
};

/// One of the outer curves of a patch, a cubic Bezier curve. Two neighboring patches can have it in the opposite directions, so everything is computed in
/// one order of its points, and both get the same bits.
class PDFRasterShadingCurve
{
public:
    PDFRasterShadingCurve() = default;
    explicit PDFRasterShadingCurve(const std::array<QPointF, 4>& points) :
        m_points(points)
    {
        for (const auto& [first, last] : { std::pair(points[0], points[3]), std::pair(points[1], points[2]) })
        {
            // Not by the operators of QPointF, which compare with a tolerance
            if (first.x() != last.x() || first.y() != last.y())
            {
                m_isReversed = first.x() != last.x() ? last.x() < first.x() : last.y() < first.y();
                break;
            }
        }
        if (m_isReversed)
        {
            std::reverse(m_points.begin(), m_points.end());
        }
    }

    /// The curve of a side of a patch, in the direction of the growing parameter
    static PDFRasterShadingCurve create(const QPointF* patch, bool isAlongU, bool isEnd)
    {
        const size_t first = isEnd ? (isAlongU ? 3 : 12) : 0;
        const size_t step = isAlongU ? 4 : 1;
        return PDFRasterShadingCurve({ patch[first], patch[first + step], patch[first + 2 * step], patch[first + 3 * step] });
    }

    /// Returns the point number \p index of \p count + 1 points
    QPointF getPoint(qint64 index, qint64 count) const
    {
        // The numbers of the parts are powers of two, so nothing is rounded in the parameters
        const PDFReal t = PDFReal(m_isReversed ? count - index : index) / PDFReal(count);
        const PDFReal s = 1.0 - t;
        return m_points[0] * (s * s * s) + m_points[1] * (3.0 * t * s * s) + m_points[2] * (3.0 * t * t * s) + m_points[3] * (t * t * t);
    }

    /// Bound of the second derivative
    PDFReal getSecondDerivative() const
    {
        const QPointF d0 = m_points[2] - 2.0 * m_points[1] + m_points[0];
        const QPointF d1 = m_points[3] - 2.0 * m_points[2] + m_points[1];
        return 6.0 * std::max(std::hypot(d0.x(), d0.y()), std::hypot(d1.x(), d1.y()));
    }

private:
    std::array<QPointF, 4> m_points;
    bool m_isReversed = false;
};

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterShadingMeshPainter
// ---------------------------------------------------------------------------------------------------------------------

/// Draws the items of a mesh to a tile, from the last one to the first one: a pixel that is finished is not touched any more.
class PDFRasterShadingMeshPainter
{
public:
    explicit PDFRasterShadingMeshPainter(const PDFRasterShadingMesh& mesh, const PDFRasterShadingMesh::Pixels& pixels);

    /// The cells of a patch are drawn by blocks of 2^BLOCK_LEVEL x 2^BLOCK_LEVEL
    static constexpr int BLOCK_LEVEL = 3;

    /// Marks the pixels touched by the outer edges of a triangle. It has to be done for all triangles before the first one is drawn.
    void mark(int item);

    /// Draws an item under the previous ones
    void draw(int item);

    /// Are all the pixels finished?
    bool isFinished() const { return m_pendingRowCount == 0; }

    /// Counts the cells of a patch that can touch the rectangle, at least up to \p maximumCount
    static qint64 getCellCount(const PDFRasterShadingMesh& mesh, int item, const QRect& rect, qint64 maximumCount);

private:
    using Pixels = PDFRasterShadingMesh::Pixels;

    static constexpr PDFRasterShadingSamples SAMPLES = PDFRasterShadingSamples();

    struct Vertex
    {
        QPointF point;
        PDFReal u = 0.0;
        PDFReal v = 0.0;
    };

    /// An edge with its interior side. The ends are always in the same order, so the triangles on both sides compute the same number.
    struct Edge
    {
        explicit Edge(const QPointF& first, const QPointF& last, bool isInteriorLeft) :
            origin(first),
            direction(last - first),
            isPositive(isInteriorLeft)
        {
            if (last.y() < first.y() || (last.y() == first.y() && last.x() < first.x()))
            {
                origin = last;
                direction = first - last;
                isPositive = !isPositive;
            }
            reach = 0.5 * (std::abs(direction.x()) + std::abs(direction.y()));
        }

        /// Adds the rounding of the values in the pixels of the area
        void addRounding(const QRect& area)
        {
            const PDFReal distanceX = std::max(std::abs(area.left() - origin.x()), std::abs(area.right() + 1 - origin.x()));
            const PDFReal distanceY = std::max(std::abs(area.top() - origin.y()), std::abs(area.bottom() + 1 - origin.y()));
            reach += 8.0 * std::numeric_limits<PDFReal>::epsilon() * (std::abs(direction.x()) * distanceY + std::abs(direction.y()) * distanceX);
        }

        /// Positive on the left side (that of the positive area)
        PDFReal getValue(PDFReal x, PDFReal y) const { return direction.x() * (y - origin.y()) - direction.y() * (x - origin.x()); }

        /// Each point is inside of just one of the triangles on both sides, also a point on the edge
        bool isInside(PDFReal value) const { return (value > 0.0) == isPositive; }

        QPointF origin;
        QPointF direction;
        PDFReal reach = 0.0;        ///< Largest difference of the values in the center and in another point of a pixel, with the rounding
        bool isPositive;
    };

    /// A part of the grid of a patch: 2^sizeU x 2^sizeV cells with the control points of its surface
    struct Node
    {
        std::array<QPointF, PDFRasterShadingMesh::PATCH_POINT_COUNT> points;
        qint64 column = 0;
        qint64 row = 0;
        int sizeU = 0;
        int sizeV = 0;

        /// The cells of the node are drawn at once
        bool isBlock() const { return sizeU <= BLOCK_LEVEL && sizeV <= BLOCK_LEVEL; }
    };

    /// Linear function of the position with the values in the vertices
    struct Gradient
    {
        PDFReal value = 0.0;    ///< In the first vertex
        PDFReal x = 0.0;
        PDFReal y = 0.0;
        PDFReal minimum = 0.0;
        PDFReal maximum = 0.0;

        /// The value in the distance from the first vertex, between the values of the vertices. A triangle without an area can give not a number.
        PDFReal getValue(PDFReal distanceX, PDFReal distanceY) const
        {
            const PDFReal result = value + distanceX * x + distanceY * y;
            return result > minimum ? std::min(result, maximum) : minimum;
        }
    };

    static Node createRoot(const PDFRasterShadingMesh& mesh, int item);

    /// Divides the node in its longer direction
    static std::array<Node, 2> divide(const Node& node);

    /// Can the part touch the rectangle?
    static bool isTouched(const Node& node, const QRect& rect, PDFReal margin);

    static Gradient createGradient(const std::array<Vertex, 3>& vertices, PDFReal Vertex::* value, PDFReal area);

    /// Passes through the parts of the patch that can touch the tile. The first pass marks the pixels touched by the outer edges, the second one draws.
    void drawPatch(const Node& node, bool isMarking);
    void drawCells(const Node& node, bool isMarking);

    /// Returns a vertex of the grid of the patch
    Vertex getVertex(qint64 column, qint64 row) const;

    /// Returns the edge of a cell on an outer curve: the whole line of its polyline
    Edge getSideEdge(PDFRasterShadingMesh::Side side, qint64 index, bool isInteriorLeft) const;

    void drawTriangle(const std::array<Vertex, 3>& vertices, const std::array<Edge, 3>& triangleEdges);

    /// Marks the pixels touched by the line of the edge between two points
    void markEdge(Edge edge, const QPointF& first, const QPointF& last);

    /// Draws a pixel touched by an outer edge
    void drawPixel(int x, int y, const std::array<Edge, 3>& edges);

    /// Draws a pixel that is whole inside of the present item
    void drawFullPixel(qsizetype offset, PDFReal distanceX, PDFReal distanceY, int& pendingCount)
    {
        pendingCount -= isPixelFinished(offset) ? 0 : 1;
        setCenter(offset, m_u.getValue(distanceX, distanceY), m_v.getValue(distanceX, distanceY));
        m_pixels.samples[offset] = PDFRasterShadingSamples::ALL;
    }

    /// The pixel of a coordinate, limited to a range of positive numbers
    static int getPixel(PDFReal value, int minimum, int maximum) { return int(std::clamp(value, PDFReal(minimum), PDFReal(maximum))); }

    /// Sets the parameters of a pixel, whose center is in the present item, if they are above those that it has
    void setCenter(qsizetype offset, PDFReal u, PDFReal v);

    /// Is the point of the present patch above the one that the pixel has from the same patch?
    bool isAbove(qsizetype offset, PDFReal u, PDFReal v) const;

    void setParameters(qsizetype offset, int item, PDFReal u, PDFReal v)
    {
        m_pixels.items[offset] = item;
        m_pixels.u[offset] = float(u);
        m_pixels.v[offset] = float(v);
    }

    bool isPixelFinished(qsizetype offset) const { return m_pixels.items[offset] >= 0 && m_pixels.samples[offset] == PDFRasterShadingSamples::ALL; }

    std::array<QPointF, 3> getTriangle(int item) const
    {
        std::array<QPointF, 3> triangle = m_mesh.getTriangle(size_t(item));
        for (QPointF& point : triangle)
        {
            point += m_pixels.offset;
        }
        return triangle;
    }

    const PDFRasterShadingMesh& m_mesh;
    const Pixels& m_pixels;
    int m_pendingRowCount = 0;
    int m_mark = 1;                         ///< Present value of the marks: a patch has its own one, the triangles a common one

    // The present item
    int m_item = 0;
    std::array<QPointF, PDFRasterShadingMesh::PATCH_POINT_COUNT> m_patch;
    std::array<PDFRasterShadingCurve, PDFRasterShadingMesh::SideCount> m_curves;
    qint64 m_columnCount = 0;
    qint64 m_rowCount = 0;
    PDFReal m_orientation = 1.0;            ///< Of most triangles of the patch, 1 or -1
    PDFReal m_sameV = 0.0;                  ///< Parameters v closer to each other are the same

    // The present triangle
    QPointF m_origin;
    Gradient m_u;
    Gradient m_v;
};

PDFRasterShadingMeshPainter::PDFRasterShadingMeshPainter(const PDFRasterShadingMesh& mesh, const PDFRasterShadingMesh::Pixels& pixels) :
    m_mesh(mesh),
    m_pixels(pixels),
    m_pendingRowCount(pixels.area.height())
{
    const int width = pixels.area.width();
    for (int y = 0; y < pixels.area.height(); ++y)
    {
        const qsizetype offset = qsizetype(y) * pixels.rowLength;
        std::fill_n(pixels.items + offset, width, Pixels::NOTHING);
        std::fill_n(pixels.u + offset, width, 0.0f);
        std::fill_n(pixels.v + offset, width, 0.0f);
        std::fill_n(pixels.samples + offset, width, quint64(0));
        std::fill_n(pixels.marks + offset, width, 0);
        pixels.rows[2 * y] = width;
        pixels.rows[2 * y + 1] = 0;
    }
}

void PDFRasterShadingMeshPainter::mark(int item)
{
    const int outerEdges = m_mesh.m_items[size_t(item)].outerEdges;
    const std::array<QPointF, 3> triangle = getTriangle(item);
    for (size_t i = 0; i < triangle.size(); ++i)
    {
        if ((outerEdges >> i) & 1)
        {
            const QPointF& first = triangle[i];
            const QPointF& last = triangle[(i + 1) % triangle.size()];
            markEdge(Edge(first, last, true), first, last);
        }
    }
}

void PDFRasterShadingMeshPainter::draw(int item)
{
    const QRect& itemBounds = m_mesh.m_items[size_t(item)].bounds;
    const QPointF& offset = m_pixels.offset;
    const QRect bounds = QRect(QPoint(itemBounds.left() + int(std::floor(offset.x())), itemBounds.top() + int(std::floor(offset.y()))),
                               QPoint(itemBounds.right() + int(std::ceil(offset.x())), itemBounds.bottom() + int(std::ceil(offset.y())))).intersected(m_pixels.area);
    if (itemBounds.isEmpty() || bounds.isEmpty())
    {
        return;
    }

    // The rows finished by the items above are skipped. A patch can still change a pixel that it has finished itself.
    for (int y = bounds.top(); y <= bounds.bottom(); ++y)
    {
        int& row = m_pixels.rows[2 * (y - m_pixels.area.top())];
        if (row == 0)
        {
            row = -1;
            --m_pendingRowCount;
        }
    }

    m_item = item;
    if (m_mesh.m_data.isPatchMesh)
    {
        const PDFRasterShadingMesh::Item& patch = m_mesh.m_items[size_t(item)];
        std::transform(m_mesh.getPatch(size_t(item)), m_mesh.getPatch(size_t(item)) + m_patch.size(), m_patch.begin(), [&offset](const QPointF& point) { return point + offset; });
        const QPointF* points = m_patch.data();
        m_curves = { PDFRasterShadingCurve::create(points, true, false), PDFRasterShadingCurve::create(points, true, true), PDFRasterShadingCurve::create(points, false, false), PDFRasterShadingCurve::create(points, false, true) };
        m_columnCount = qint64(1) << patch.levelU;
        m_rowCount = qint64(1) << patch.levelV;

        // Two points of a folded patch have the same v, when its difference moves the point less than the error of the surface is
        PDFReal derivative = 0.0;
        for (size_t i = 0; i < PDFRasterShadingMesh::PATCH_POINT_COUNT; ++i)
        {
            if (i % 4 != 3)
            {
                const QPointF difference = m_patch[i + 1] - m_patch[i];
                derivative = std::max(derivative, 3.0 * std::hypot(difference.x(), difference.y()));
            }
        }
        m_sameV = 1.0e-6 + PDFRasterShadingMesh::SURFACE_TOLERANCE / std::max(derivative, 1.0);

        // The sign of the area of the corners. Another one would give the same result, only slower.
        const QPointF diagonal = m_patch[15] - m_patch[0];
        const QPointF otherDiagonal = m_patch[3] - m_patch[12];
        m_orientation = diagonal.x() * otherDiagonal.y() - diagonal.y() * otherDiagonal.x() < 0.0 ? -1.0 : 1.0;
        m_mark = item + 1;
        Node root = createRoot(m_mesh, item);
        root.points = m_patch;
        drawPatch(root, true);
        drawPatch(root, false);
        return;
    }

    const auto [a, b, c] = getTriangle(item);
    const bool isLeft = PDFRasterShadingMesh::getArea(a, b, c) > 0.0;
    drawTriangle({ Vertex{ a, 0.0, 0.0 }, Vertex{ b, 1.0, 0.0 }, Vertex{ c, 0.0, 1.0 } }, { Edge(a, b, isLeft), Edge(b, c, isLeft), Edge(c, a, isLeft) });
}

// Patches

PDFRasterShadingMeshPainter::Node PDFRasterShadingMeshPainter::createRoot(const PDFRasterShadingMesh& mesh, int item)
{
    Node node;
    std::copy_n(mesh.getPatch(size_t(item)), node.points.size(), node.points.begin());
    node.sizeU = mesh.m_items[size_t(item)].levelU;
    node.sizeV = mesh.m_items[size_t(item)].levelV;
    return node;
}

std::array<PDFRasterShadingMeshPainter::Node, 2> PDFRasterShadingMeshPainter::divide(const Node& node)
{
    // The algorithm of de Casteljau in the middle, for the rows or for the columns of the points
    std::array<Node, 2> result = { node, node };
    const bool isU = node.sizeU >= node.sizeV;
    const size_t step = isU ? 4 : 1;
    const size_t otherStep = isU ? 1 : 4;
    for (size_t i = 0; i < 4; ++i)
    {
        const size_t first = i * otherStep;
        const QPointF& p0 = node.points[first];
        const QPointF& p3 = node.points[first + 3 * step];
        const QPointF p01 = 0.5 * (p0 + node.points[first + step]);
        const QPointF p12 = 0.5 * (node.points[first + step] + node.points[first + 2 * step]);
        const QPointF p23 = 0.5 * (node.points[first + 2 * step] + p3);
        const QPointF p012 = 0.5 * (p01 + p12);
        const QPointF p123 = 0.5 * (p12 + p23);
        const QPointF middle = 0.5 * (p012 + p123);
        const std::array<QPointF, 4> begin = { p0, p01, p012, middle };
        const std::array<QPointF, 4> end = { middle, p123, p23, p3 };
        for (size_t j = 0; j < 4; ++j)
        {
            result[0].points[first + j * step] = begin[j];
            result[1].points[first + j * step] = end[j];
        }
    }

    for (Node& part : result)
    {
        --(isU ? part.sizeU : part.sizeV);
    }
    (isU ? result[1].column : result[1].row) += qint64(1) << (isU ? result[1].sizeU : result[1].sizeV);
    return result;
}

bool PDFRasterShadingMeshPainter::isTouched(const Node& node, const QRect& rect, PDFReal margin)
{
    const auto [left, right] = std::minmax_element(node.points.cbegin(), node.points.cend(), [](const QPointF& first, const QPointF& second) { return first.x() < second.x(); });
    const auto [top, bottom] = std::minmax_element(node.points.cbegin(), node.points.cend(), [](const QPointF& first, const QPointF& second) { return first.y() < second.y(); });
    return left->x() - margin <= rect.right() + 1 && right->x() + margin >= rect.left() && top->y() - margin <= rect.bottom() + 1 && bottom->y() + margin >= rect.top();
}

qint64 PDFRasterShadingMeshPainter::getCellCount(const PDFRasterShadingMesh& mesh, int item, const QRect& rect, qint64 maximumCount)
{
    // The way to the cells is work too, so each node has a price
    constexpr qint64 NODE_WORK = 4;
    std::vector<Node> stack = { createRoot(mesh, item) };
    qint64 count = 0;
    while (!stack.empty() && count < maximumCount)
    {
        const Node node = stack.back();
        stack.pop_back();
        count += NODE_WORK;
        if (!isTouched(node, rect, mesh.m_margin))
        {
            continue;
        }
        if (node.isBlock())
        {
            count += qint64(1) << (node.sizeU + node.sizeV);
            continue;
        }
        const std::array<Node, 2> parts = divide(node);
        stack.insert(stack.end(), parts.cbegin(), parts.cend());
    }
    return count;
}

void PDFRasterShadingMeshPainter::drawPatch(const Node& node, bool isMarking)
{
    // The depth of the recursion is the sum of both levels
    if (!isTouched(node, m_pixels.area, m_mesh.m_margin))
    {
        return;
    }
    if (node.isBlock())
    {
        drawCells(node, isMarking);
        return;
    }
    for (const Node& part : divide(node))
    {
        drawPatch(part, isMarking);
    }
}

PDFRasterShadingMeshPainter::Vertex PDFRasterShadingMeshPainter::getVertex(qint64 column, qint64 row) const
{
    using Mesh = PDFRasterShadingMesh;

    Vertex vertex;
    vertex.u = PDFReal(column) / PDFReal(m_columnCount);
    vertex.v = PDFReal(row) / PDFReal(m_rowCount);

    const bool isSideU = row == 0 || row == m_rowCount;
    if (isSideU || column == 0 || column == m_columnCount)
    {
        // On the polyline of an outer curve
        const Mesh::Side side = isSideU ? (row == 0 ? Mesh::SideBottom : Mesh::SideTop) : (column == 0 ? Mesh::SideLeft : Mesh::SideRight);
        const Mesh::Item& item = m_mesh.m_items[size_t(m_item)];
        const int difference = (isSideU ? item.levelU : item.levelV) - item.sideLevels[side];
        const qint64 position = isSideU ? column : row;
        const qint64 partCount = qint64(1) << item.sideLevels[side];
        const qint64 part = position >> difference;
        const qint64 rest = position - (part << difference);
        vertex.point = m_curves[side].getPoint(part, partCount);
        if (rest > 0)
        {
            const PDFReal ratio = PDFReal(rest) / PDFReal(qint64(1) << difference);
            vertex.point = vertex.point * (1.0 - ratio) + m_curves[side].getPoint(part + 1, partCount) * ratio;
        }
        return vertex;
    }

    const auto getWeights = [](PDFReal t) -> std::array<PDFReal, 4>
    {
        const PDFReal s = 1.0 - t;
        return { s * s * s, 3.0 * t * s * s, 3.0 * t * t * s, t * t * t };
    };
    const std::array<PDFReal, 4> weightsU = getWeights(vertex.u);
    const std::array<PDFReal, 4> weightsV = getWeights(vertex.v);
    PDFReal x = 0.0;
    PDFReal y = 0.0;
    for (size_t i = 0; i < 4; ++i)
    {
        for (size_t j = 0; j < 4; ++j)
        {
            const PDFReal weight = weightsU[i] * weightsV[j];
            x += weight * m_patch[4 * i + j].x();
            y += weight * m_patch[4 * i + j].y();
        }
    }
    vertex.point = QPointF(x, y);
    return vertex;
}

PDFRasterShadingMeshPainter::Edge PDFRasterShadingMeshPainter::getSideEdge(PDFRasterShadingMesh::Side side, qint64 index, bool isInteriorLeft) const
{
    const PDFRasterShadingMesh::Item& item = m_mesh.m_items[size_t(m_item)];
    const bool isSideU = side == PDFRasterShadingMesh::SideBottom || side == PDFRasterShadingMesh::SideTop;
    const qint64 part = index >> ((isSideU ? item.levelU : item.levelV) - item.sideLevels[side]);
    const qint64 partCount = qint64(1) << item.sideLevels[side];
    return Edge(m_curves[side].getPoint(part, partCount), m_curves[side].getPoint(part + 1, partCount), isInteriorLeft);
}

void PDFRasterShadingMeshPainter::drawCells(const Node& node, bool isMarking)
{
    using Mesh = PDFRasterShadingMesh;

    constexpr size_t MAXIMUM_VERTICES = (size_t(1) << BLOCK_LEVEL) + 1;
    const size_t columnCount = size_t(1) << node.sizeU;
    const size_t rowCount = size_t(1) << node.sizeV;
    std::array<std::array<Vertex, MAXIMUM_VERTICES>, MAXIMUM_VERTICES> vertices;
    for (size_t i = 0; i <= rowCount; ++i)
    {
        for (size_t j = 0; j <= columnCount; ++j)
        {
            vertices[i][j] = getVertex(node.column + qint64(j), node.row + qint64(i));
        }
    }

    for (size_t i = 0; i < rowCount; ++i)
    {
        for (size_t j = 0; j < columnCount; ++j)
        {
            const qint64 column = node.column + qint64(j);
            const qint64 row = node.row + qint64(i);
            const Vertex& a = vertices[i][j];
            const Vertex& b = vertices[i][j + 1];
            const Vertex& c = vertices[i + 1][j];
            const Vertex& d = vertices[i + 1][j + 1];

            // The triangles a, b, c and d, c, b. The lines of the outer curves have the direction of the growing parameter.
            const PDFReal lowerArea = Mesh::getArea(a.point, b.point, c.point);
            const PDFReal upperArea = Mesh::getArea(d.point, c.point, b.point);
            const bool isLowerLeft = lowerArea > 0.0;
            const bool isUpperLeft = upperArea > 0.0;
            if (isMarking)
            {
                const auto markSide = [&](Mesh::Side side, qint64 index, const Vertex& first, const Vertex& last) { markEdge(getSideEdge(side, index, true), first.point, last.point); };
                if (row == 0)
                {
                    markSide(Mesh::SideBottom, column, a, b);
                }
                if (row == m_rowCount - 1)
                {
                    markSide(Mesh::SideTop, column, c, d);
                }
                if (column == 0)
                {
                    markSide(Mesh::SideLeft, row, a, c);
                }
                if (column == m_columnCount - 1)
                {
                    markSide(Mesh::SideRight, row, b, d);
                }

                // An edge inside of the patch has the same number of triangles on both sides, if they have the same orientation. All edges of the triangles of
                // one of the orientations are marked, so also those between both of them, where the patch is folded.
                if (lowerArea * m_orientation < 0.0)
                {
                    markEdge(Edge(a.point, b.point, true), a.point, b.point);
                    markEdge(Edge(b.point, c.point, true), b.point, c.point);
                    markEdge(Edge(c.point, a.point, true), c.point, a.point);
                }
                if (upperArea * m_orientation < 0.0)
                {
                    markEdge(Edge(d.point, c.point, true), d.point, c.point);
                    markEdge(Edge(c.point, b.point, true), c.point, b.point);
                    markEdge(Edge(b.point, d.point, true), b.point, d.point);
                }
                continue;
            }

            drawTriangle({ a, b, c }, { row == 0 ? getSideEdge(Mesh::SideBottom, column, isLowerLeft) : Edge(a.point, b.point, isLowerLeft), Edge(b.point, c.point, isLowerLeft),
                                        column == 0 ? getSideEdge(Mesh::SideLeft, row, !isLowerLeft) : Edge(c.point, a.point, isLowerLeft) });
            drawTriangle({ d, c, b }, { row == m_rowCount - 1 ? getSideEdge(Mesh::SideTop, column, !isUpperLeft) : Edge(d.point, c.point, isUpperLeft), Edge(c.point, b.point, isUpperLeft),
                                        column == m_columnCount - 1 ? getSideEdge(Mesh::SideRight, row, isUpperLeft) : Edge(b.point, d.point, isUpperLeft) });
        }
    }
}

// Triangles

void PDFRasterShadingMeshPainter::markEdge(Edge edge, const QPointF& first, const QPointF& last)
{
    constexpr PDFReal SLACK = 1.0e-3;
    const QRect& tile = m_pixels.area;
    const auto [left, right] = std::minmax({ first.x(), last.x() });
    const auto [top, bottom] = std::minmax({ first.y(), last.y() });
    if (left - SLACK > tile.right() + 1 || right + SLACK < tile.left() || top - SLACK > tile.bottom() + 1 || bottom + SLACK < tile.top())
    {
        return;
    }

    edge.addRounding(tile);
    const int firstColumn = getPixel(left - SLACK, tile.left(), tile.right());
    const int lastColumn = getPixel(right + SLACK, tile.left(), tile.right());
    const int lastRow = getPixel(bottom + SLACK, tile.top(), tile.bottom());
    for (int y = getPixel(top - SLACK, tile.top(), tile.bottom()); y <= lastRow; ++y)
    {
        // Pixels whose center is at most in the distance edge.reach from the line
        const PDFReal constant = edge.direction.x() * (y + 0.5 - edge.origin.y());
        const PDFReal slope = edge.direction.y();
        PDFReal begin = firstColumn;
        PDFReal end = lastColumn;
        if (slope > 0.0)
        {
            begin = std::max(begin, std::ceil(edge.origin.x() - 0.5 + (constant - edge.reach) / slope - SLACK));
            end = std::min(end, std::floor(edge.origin.x() - 0.5 + (constant + edge.reach) / slope + SLACK));
        }
        else if (std::abs(constant) > edge.reach)
        {
            continue;
        }

        // Out of the tile the numbers can be larger than an integer
        if (begin > end)
        {
            continue;
        }
        const int row = y - tile.top();
        for (int x = int(begin); x <= int(end); ++x)
        {
            m_pixels.marks[qsizetype(row) * m_pixels.rowLength + x - tile.left()] = m_mark;
            m_pixels.rows[2 * row + 1] = m_mark;
        }
    }
}

PDFRasterShadingMeshPainter::Gradient PDFRasterShadingMeshPainter::createGradient(const std::array<Vertex, 3>& vertices, PDFReal Vertex::* value, PDFReal area)
{
    const PDFReal value0 = vertices[0].*value;
    const PDFReal value1 = vertices[1].*value;
    const PDFReal value2 = vertices[2].*value;
    const QPointF p = vertices[1].point - vertices[0].point;
    const QPointF q = vertices[2].point - vertices[0].point;

    Gradient gradient;
    gradient.value = value0;
    gradient.x = ((value1 - value0) * q.y() - (value2 - value0) * p.y()) / area;
    gradient.y = ((value2 - value0) * p.x() - (value1 - value0) * q.x()) / area;
    gradient.minimum = std::min({ value0, value1, value2 });
    gradient.maximum = std::max({ value0, value1, value2 });
    return gradient;
}

bool PDFRasterShadingMeshPainter::isAbove(qsizetype offset, PDFReal u, PDFReal v) const
{
    const PDFReal difference = v - PDFReal(m_pixels.v[offset]);
    return difference > m_sameV || (difference >= -m_sameV && u > PDFReal(m_pixels.u[offset]));
}

void PDFRasterShadingMeshPainter::setCenter(qsizetype offset, PDFReal u, PDFReal v)
{
    const int item = m_pixels.items[offset];
    if (item < 0 || (item == m_item && isAbove(offset, u, v)))
    {
        setParameters(offset, m_item, u, v);
    }
}

void PDFRasterShadingMeshPainter::drawPixel(int x, int y, const std::array<Edge, 3>& edges)
{
    const qsizetype offset = qsizetype(y - m_pixels.area.top()) * m_pixels.rowLength + x - m_pixels.area.left();
    const bool isFinished = isPixelFinished(offset);
    if (isFinished && m_pixels.items[offset] != m_item)
    {
        return;
    }

    const PDFReal centerX = x + 0.5;
    const PDFReal centerY = y + 0.5;
    quint64 samples = PDFRasterShadingSamples::ALL;
    bool isCenter = true;
    for (const Edge& edge : edges)
    {
        const PDFReal center = edge.getValue(centerX, centerY);
        const bool isCenterInside = edge.isInside(center);
        if (std::abs(center) > edge.reach)
        {
            // The edge does not cross the pixel
            if (!isCenterInside)
            {
                return;
            }
            continue;
        }

        isCenter = isCenter && isCenterInside;
        quint64 positiveSamples = 0;
        for (int i = 0; i < PDFRasterShadingSamples::COUNT; ++i)
        {
            const PDFReal value = edge.getValue(x + SAMPLES.x[size_t(i)], y + SAMPLES.y[size_t(i)]);
            positiveSamples |= quint64(value > 0.0 ? 1 : 0) << i;
        }
        samples &= edge.isPositive ? positiveSamples : ~positiveSamples;
    }

    if (isCenter)
    {
        setCenter(offset, m_u.getValue(centerX - m_origin.x(), centerY - m_origin.y()), m_v.getValue(centerX - m_origin.x(), centerY - m_origin.y()));
    }
    else if (samples == 0)
    {
        return;
    }
    else if (m_pixels.items[offset] < 0)
    {
        // The middle of the touched samples, it is inside of the triangle
        PDFReal sampleX = 0.0;
        PDFReal sampleY = 0.0;
        int count = 0;
        for (int i = 0; i < PDFRasterShadingSamples::COUNT; ++i)
        {
            if ((samples >> i) & 1)
            {
                sampleX += SAMPLES.x[size_t(i)];
                sampleY += SAMPLES.y[size_t(i)];
                ++count;
            }
        }
        const PDFReal distanceX = x + sampleX / count - m_origin.x();
        const PDFReal distanceY = y + sampleY / count - m_origin.y();
        const PDFReal u = m_u.getValue(distanceX, distanceY);
        const PDFReal v = m_v.getValue(distanceX, distanceY);

        // An item that only touches the pixel has another number, every center is above it
        const int touchingItem = PDFRasterShadingMesh::getTouchingItem(m_item);
        const int item = m_pixels.items[offset];
        if (item == Pixels::NOTHING || (item == touchingItem && isAbove(offset, u, v)))
        {
            setParameters(offset, touchingItem, u, v);
        }
    }

    m_pixels.samples[offset] |= samples;
    m_pixels.rows[2 * (y - m_pixels.area.top())] -= !isFinished && isPixelFinished(offset) ? 1 : 0;
}

void PDFRasterShadingMeshPainter::drawTriangle(const std::array<Vertex, 3>& vertices, const std::array<Edge, 3>& triangleEdges)
{
    // A vertex on an outer curve does not have to be exactly on its line, and large coordinates are rounded
    constexpr PDFReal SLACK = 1.0e-3;

    const auto [left, right] = std::minmax({ vertices[0].point.x(), vertices[1].point.x(), vertices[2].point.x() });
    const auto [top, bottom] = std::minmax({ vertices[0].point.y(), vertices[1].point.y(), vertices[2].point.y() });
    const QRect& tile = m_pixels.area;
    if (left - SLACK > tile.right() + 1 || right + SLACK < tile.left() || top - SLACK > tile.bottom() + 1 || bottom + SLACK < tile.top())
    {
        return;
    }

    const PDFReal area = PDFRasterShadingMesh::getArea(vertices[0].point, vertices[1].point, vertices[2].point);
    if (area == 0.0)
    {
        return;
    }

    m_origin = vertices[0].point;
    m_u = createGradient(vertices, &Vertex::u, area);
    m_v = createGradient(vertices, &Vertex::v, area);

    std::array<Edge, 3> edges = triangleEdges;
    for (Edge& edge : edges)
    {
        edge.addRounding(tile);
    }

    const int firstRow = getPixel(top - SLACK, tile.top(), tile.bottom());
    const int lastRow = getPixel(bottom + SLACK, tile.top(), tile.bottom());
    const int firstColumn = getPixel(left - SLACK, tile.left(), tile.right());
    const int lastColumn = getPixel(right + SLACK, tile.left(), tile.right());
    constexpr int MAXIMUM_SMALL_WIDTH = 8;
    if (lastColumn - firstColumn < MAXIMUM_SMALL_WIDTH)
    {
        // Most triangles of a patch have a few pixels, their pixels are tested one by one
        for (int y = firstRow; y <= lastRow; ++y)
        {
            const int row = y - tile.top();
            int& pendingCount = m_pixels.rows[2 * row];
            if (pendingCount < 0)
            {
                continue;
            }

            const qsizetype rowOffset = qsizetype(row) * m_pixels.rowLength - tile.left();
            const bool isMarked = m_pixels.rows[2 * row + 1] == m_mark;
            const PDFReal centerY = y + 0.5;
            for (int x = firstColumn; x <= lastColumn; ++x)
            {
                if (isMarked && m_pixels.marks[rowOffset + x] == m_mark)
                {
                    drawPixel(x, y, edges);
                    continue;
                }
                const PDFReal centerX = x + 0.5;
                if (edges[0].isInside(edges[0].getValue(centerX, centerY)) && edges[1].isInside(edges[1].getValue(centerX, centerY)) && edges[2].isInside(edges[2].getValue(centerX, centerY)))
                {
                    drawFullPixel(rowOffset + x, centerX - m_origin.x(), centerY - m_origin.y(), pendingCount);
                }
            }
        }
        return;
    }

    for (int y = firstRow; y <= lastRow; ++y)
    {
        const int row = y - tile.top();
        int& pendingCount = m_pixels.rows[2 * row];
        if (pendingCount < 0)
        {
            continue;
        }

        // Pixels of the row, whose center is inside (center), and those, which can be touched (outer)
        constexpr PDFReal INFINITE = std::numeric_limits<PDFReal>::infinity();
        PDFReal centerBegin = tile.left();
        PDFReal centerEnd = tile.right();
        PDFReal outerBegin = tile.left();
        PDFReal outerEnd = tile.right();
        for (const Edge& edge : edges)
        {
            // The value of the edge is constant - slope * x, where x is the distance of the center of the pixel from the origin of the edge
            const PDFReal constant = edge.direction.x() * (y + 0.5 - edge.origin.y());
            const PDFReal slope = edge.direction.y();
            if (slope == 0.0)
            {
                centerEnd = edge.isInside(edge.getValue(0.5, y + 0.5)) ? centerEnd : -INFINITE;
                outerEnd = (edge.isPositive ? constant : -constant) < -edge.reach ? -INFINITE : outerEnd;
                continue;
            }

            // The slope is positive by the order of the ends, so the positive side is on the left. The pixel, where the rounding decides, is tested by the
            // same number as in the triangle on the other side.
            const PDFReal crossing = edge.origin.x() - 0.5 + constant / slope;
            const PDFReal nearest = std::round(crossing);
            const bool isNearestInside = std::abs(crossing - nearest) < SLACK && edge.isInside(edge.getValue(nearest + 0.5, y + 0.5));
            const PDFReal reach = edge.reach / slope;
            if (edge.isPositive)
            {
                centerEnd = std::min(centerEnd, isNearestInside ? nearest : std::ceil(crossing - SLACK) - 1.0);
                outerEnd = std::min(outerEnd, std::floor(crossing + reach + SLACK));
            }
            else
            {
                centerBegin = std::max(centerBegin, isNearestInside ? nearest : std::floor(crossing + SLACK) + 1.0);
                outerBegin = std::max(outerBegin, std::ceil(crossing - reach - SLACK));
            }
        }

        const qsizetype rowOffset = qsizetype(row) * m_pixels.rowLength - tile.left();
        const bool isMarked = m_pixels.rows[2 * row + 1] == m_mark;
        if (centerBegin <= centerEnd)
        {
            const PDFReal distanceY = y + 0.5 - m_origin.y();
            const int end = int(centerEnd);
            for (int x = int(centerBegin); x <= end; ++x)
            {
                const qsizetype offset = rowOffset + x;
                if (isMarked && m_pixels.marks[offset] == m_mark)
                {
                    continue;
                }
                drawFullPixel(offset, x + 0.5 - m_origin.x(), distanceY, pendingCount);
            }
        }
        if (isMarked && outerBegin <= outerEnd)
        {
            const int end = int(outerEnd);
            for (int x = int(outerBegin); x <= end; ++x)
            {
                if (m_pixels.marks[rowOffset + x] == m_mark)
                {
                    drawPixel(x, y, edges);
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
//  PDFRasterShadingMesh
// ---------------------------------------------------------------------------------------------------------------------

PDFRasterShadingMesh::PDFRasterShadingMesh(PDFShadingMeshData&& data, const QTransform& toDevice, const QRect& page, int tileSize, const PDFRasterShadingLimits& limits) :
    m_data(std::move(data)),
    m_page(page),
    m_tileSize(tileSize),
    m_isSimplified(m_data.isLimited)
{
    for (QPointF& point : m_data.points)
    {
        point = toDevice.map(point);
    }

    const size_t cornerCount = m_data.isPatchMesh ? 4 : 3;
    m_items.resize(m_data.isPatchMesh ? m_data.getPatchCount() : m_data.triangles.size() / 3);
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        Item& item = m_items[i];
        std::array<size_t, 4> corners = { };
        std::array<QPointF, 3> triangle;
        for (size_t j = 0; j < cornerCount; ++j)
        {
            corners[j] = m_data.isPatchMesh ? 4 * i + j : m_data.triangles[3 * i + j];
        }
        if (!m_data.isPatchMesh)
        {
            triangle = getTriangle(i);
        }
        item.bounds = m_data.isPatchMesh ? getTouchedPixels(getPatch(i), PATCH_POINT_COUNT, limits.coordinate) : getTouchedPixels(triangle.data(), triangle.size(), limits.coordinate);

        const auto getColorBegin = [this](size_t index) { return m_data.colors.cbegin() + qsizetype(index * m_data.componentCount); };
        item.isConstant = std::all_of(corners.cbegin(), corners.cbegin() + qsizetype(cornerCount), [&](size_t corner)
        {
            return std::equal(getColorBegin(corner), getColorBegin(corner) + qsizetype(m_data.componentCount), getColorBegin(corners[0]));
        });

        if (m_data.isPatchMesh && !item.bounds.isEmpty())
        {
            computeLevels(i);
        }
    }

    limitPixels(limits.pixelCount);
    if (m_data.isPatchMesh)
    {
        limitCells(limits.cellCount);
    }
    else
    {
        findOuterEdges();
    }

    for (const Item& item : m_items)
    {
        m_bounds = m_bounds.united(item.bounds);
    }
    createBins();
}

QRect PDFRasterShadingMesh::getTouchedPixels(const QPointF* points, size_t count, PDFReal maximumCoordinate)
{
    PDFReal left = std::numeric_limits<PDFReal>::infinity();
    PDFReal top = left;
    PDFReal right = -left;
    PDFReal bottom = -left;
    for (size_t i = 0; i < count; ++i)
    {
        const QPointF& point = points[i];
        if (!(std::abs(point.x()) <= maximumCoordinate && std::abs(point.y()) <= maximumCoordinate))
        {
            // Also not a number
            m_isSimplified = true;
            return QRect();
        }
        left = std::min(left, point.x());
        top = std::min(top, point.y());
        right = std::max(right, point.x());
        bottom = std::max(bottom, point.y());
    }

    // One pixel around: the points of the outer curves are computed with a rounding
    const QRect around = m_page.adjusted(-2, -2, 2, 2);
    const auto toPixel = [](PDFReal value, int minimum, int maximum) { return int(std::floor(std::clamp(value, PDFReal(minimum), PDFReal(maximum)))); };
    return QRect(QPoint(toPixel(left, around.left(), around.right()) - 1, toPixel(top, around.top(), around.bottom()) - 1),
                 QPoint(toPixel(right, around.left(), around.right()) + 1, toPixel(bottom, around.top(), around.bottom()) + 1)).intersected(m_page);
}

void PDFRasterShadingMesh::computeLevels(size_t index)
{
    // A linear interpolation in a triangle, which has the sizes h1 and h2 in u and v, differs from the surface at most by
    // (h1^2 |S_uu| + 2 h1 h2 |S_uv| + h2^2 |S_vv|) / 8. The derivatives of a Bezier patch are at most the largest differences of its points.
    const QPointF* patch = getPatch(index);
    const auto getPoint = [patch](size_t column, size_t row) { return patch[4 * column + row]; };
    const auto getLength = [](const QPointF& vector) { return std::hypot(vector.x(), vector.y()); };
    PDFReal derivativeU = 0.0;
    PDFReal derivativeV = 0.0;
    PDFReal derivativeUV = 0.0;
    for (size_t i = 0; i < 4; ++i)
    {
        for (size_t j = 0; j < 2; ++j)
        {
            derivativeU = std::max(derivativeU, 6.0 * getLength(getPoint(j + 2, i) - 2.0 * getPoint(j + 1, i) + getPoint(j, i)));
            derivativeV = std::max(derivativeV, 6.0 * getLength(getPoint(i, j + 2) - 2.0 * getPoint(i, j + 1) + getPoint(i, j)));
        }
    }
    for (size_t i = 0; i < 3; ++i)
    {
        for (size_t j = 0; j < 3; ++j)
        {
            derivativeUV = std::max(derivativeUV, 9.0 * getLength(getPoint(i + 1, j + 1) - getPoint(i + 1, j) - getPoint(i, j + 1) + getPoint(i, j)));
        }
    }

    // The outer curves
    Item& item = m_items[index];
    for (const Side side : { SideBottom, SideTop, SideLeft, SideRight })
    {
        const bool isAlongU = side == SideBottom || side == SideTop;
        PDFReal error = PDFRasterShadingCurve::create(patch, isAlongU, side == SideTop || side == SideRight).getSecondDerivative() / 8.0;
        quint8& level = item.sideLevels[side];
        for (; error > CURVE_TOLERANCE && level < MAXIMUM_LEVEL; error *= 0.25)
        {
            ++level;
        }
    }

    // The grid is not coarser than the outer curves, and the direction with a larger error is divided first
    item.levelU = std::max(item.sideLevels[SideBottom], item.sideLevels[SideTop]);
    item.levelV = std::max(item.sideLevels[SideLeft], item.sideLevels[SideRight]);
    while (item.levelU < MAXIMUM_LEVEL && item.levelV < MAXIMUM_LEVEL)
    {
        const PDFReal sizeU = std::ldexp(1.0, -item.levelU);
        const PDFReal sizeV = std::ldexp(1.0, -item.levelV);
        const PDFReal errorU = sizeU * sizeU * derivativeU;
        const PDFReal errorV = sizeV * sizeV * derivativeV;
        if (errorU + errorV + 2.0 * sizeU * sizeV * derivativeUV <= 8.0 * SURFACE_TOLERANCE)
        {
            break;
        }
        const bool isU = errorU != errorV ? errorU > errorV : sizeU >= sizeV;
        ++(isU ? item.levelU : item.levelV);
    }
}

void PDFRasterShadingMesh::findOuterEdges()
{
    // A hash table of the edges by the exact positions of their ends, because a mesh can repeat a vertex for each of its triangles. The value is the number
    // of the triangles on the left side without those on the right side.
    struct Entry
    {
        qint64 edge = -1;
        int balance = 0;
    };
    constexpr size_t EDGE_COUNT = 3;
    std::vector<Entry> table(std::bit_ceil(2 * EDGE_COUNT * m_items.size() + 1));

    // The ends in a fixed order
    const auto getEdge = [this](size_t index)
    {
        const std::array<QPointF, 3> triangle = getTriangle(index / EDGE_COUNT);
        const QPointF& first = triangle[index % EDGE_COUNT];
        const QPointF& last = triangle[(index + 1) % EDGE_COUNT];
        const bool isSwapped = last.y() < first.y() || (last.y() == first.y() && last.x() < first.x());
        return std::pair(isSwapped ? std::array{ last.x(), last.y(), first.x(), first.y() } : std::array{ first.x(), first.y(), last.x(), last.y() }, isSwapped);
    };
    const auto findEntry = [&](size_t index, const std::array<PDFReal, 4>& ends) -> Entry&
    {
        quint64 hash = 0;
        for (const PDFReal value : ends)
        {
            // Zero has two representations
            hash = (hash ^ std::bit_cast<quint64>(value + 0.0)) * Q_UINT64_C(0x9E3779B97F4A7C15);
            hash ^= hash >> 32;
        }
        size_t slot = size_t(hash) & (table.size() - 1);
        while (table[slot].edge >= 0 && getEdge(size_t(table[slot].edge)).first != ends)
        {
            slot = (slot + 1) & (table.size() - 1);
        }
        if (table[slot].edge < 0)
        {
            table[slot].edge = qint64(index);
        }
        return table[slot];
    };

    for (const bool isCounting : { true, false })
    {
        for (size_t i = 0; i < EDGE_COUNT * m_items.size(); ++i)
        {
            Item& item = m_items[i / EDGE_COUNT];
            const std::array<QPointF, 3> triangle = getTriangle(i / EDGE_COUNT);
            const PDFReal area = getArea(triangle[0], triangle[1], triangle[2]);
            if (item.bounds.isEmpty() || area == 0.0)
            {
                continue;
            }

            const auto [ends, isSwapped] = getEdge(i);
            Entry& entry = findEntry(i, ends);
            if (isCounting)
            {
                entry.balance += (area > 0.0) != isSwapped ? 1 : -1;
            }
            else if (entry.balance != 0)
            {
                item.outerEdges |= quint8(1 << (i % EDGE_COUNT));
            }
        }
    }
}

void PDFRasterShadingMesh::limitCells(qint64 maximumCount)
{
    // Only the cells on the page count. All the patches are divided less in the same way, so the common edges stay common.
    while (true)
    {
        qint64 count = 0;
        for (size_t i = 0; i < m_items.size() && count <= maximumCount; ++i)
        {
            Item& item = m_items[i];
            if (!item.bounds.isEmpty())
            {
                const int level = item.levelU + item.levelV;
                const bool isSmall = level <= PDFRasterShadingMeshPainter::BLOCK_LEVEL;
                item.cellCount = int(isSmall ? qint64(1) << level : PDFRasterShadingMeshPainter::getCellCount(*this, int(i), m_page, maximumCount + 1 - count));
                count += item.cellCount;
            }
        }
        if (count <= maximumCount)
        {
            break;
        }

        m_isSimplified = true;
        m_margin *= 4.0;
        bool isDivided = false;
        const auto reduce = [&isDivided](quint8& level)
        {
            isDivided = isDivided || level > 0;
            level = quint8(std::max(int(level) - 1, 0));
        };
        for (Item& item : m_items)
        {
            reduce(item.levelU);
            reduce(item.levelV);
            std::for_each(item.sideLevels.begin(), item.sideLevels.end(), reduce);
        }
        if (!isDivided)
        {
            break;
        }
    }
}

void PDFRasterShadingMesh::limitPixels(qint64 maximumCount)
{
    qint64 count = 0;
    for (size_t i = m_items.size(); i > 0; --i)
    {
        QRect& bounds = m_items[i - 1].bounds;
        count += qint64(bounds.width()) * bounds.height();
        if (count > maximumCount)
        {
            m_isSimplified = true;
            bounds = QRect();
        }
    }
}

void PDFRasterShadingMesh::createBins()
{
    if (m_bounds.isEmpty())
    {
        return;
    }

    // Sorted by counting: the first pass counts, the second one fills. An item in many tiles is in the last bin.
    constexpr qint64 MAXIMUM_BINS = 16;
    constexpr qint64 CELLS_OF_WORK = 16;
    const auto getTiles = [this](const QRect& rect) { return QRect(QPoint(rect.left() / m_tileSize, rect.top() / m_tileSize), QPoint(rect.right() / m_tileSize, rect.bottom() / m_tileSize)); };
    m_binArea = getTiles(m_bounds);
    const size_t binCount = size_t(m_binArea.width()) * size_t(m_binArea.height()) + 1;
    m_binOffsets.assign(binCount + 1, 0);
    m_binWork.assign(binCount, 0);
    std::vector<size_t> ends;
    for (const bool isFilling : { false, true })
    {
        for (size_t i = 0; i < m_items.size(); ++i)
        {
            if (m_items[i].bounds.isEmpty())
            {
                continue;
            }

            const QRect tiles = getTiles(m_items[i].bounds);
            const qint64 tileCount = qint64(tiles.width()) * tiles.height();

            // The cells are divided evenly between the tiles
            const qint64 work = 1 + m_items[i].cellCount / (CELLS_OF_WORK * tileCount);
            const auto add = [&](size_t bin)
            {
                if (isFilling)
                {
                    m_binItems[ends[bin]++] = int(i);
                    m_binWork[bin] += work;
                }
                else
                {
                    ++m_binOffsets[bin + 1];
                }
            };
            if (tileCount > MAXIMUM_BINS)
            {
                add(binCount - 1);
                continue;
            }
            for (int row = tiles.top(); row <= tiles.bottom(); ++row)
            {
                for (int column = tiles.left(); column <= tiles.right(); ++column)
                {
                    add(size_t(row - m_binArea.top()) * size_t(m_binArea.width()) + size_t(column - m_binArea.left()));
                }
            }
        }

        if (!isFilling)
        {
            for (size_t i = 0; i < binCount; ++i)
            {
                m_binOffsets[i + 1] += m_binOffsets[i];
            }
            m_binItems.resize(m_binOffsets.back());
            ends.assign(m_binOffsets.cbegin(), std::prev(m_binOffsets.cend()));
        }
    }
}

template<typename Function>
void PDFRasterShadingMesh::visitItems(const QRect& area, Function function) const
{
    const QRect rect = area.intersected(m_bounds);
    if (rect.isEmpty())
    {
        return;
    }

    const QPoint firstTile(rect.left() / m_tileSize, rect.top() / m_tileSize);
    const QPoint lastTile(rect.right() / m_tileSize, rect.bottom() / m_tileSize);
    if (firstTile != lastTile)
    {
        for (size_t i = m_items.size(); i > 0 && function(int(i) - 1); --i)
        {
        }
        return;
    }

    // Two sorted lists: the items of the tile and those in many tiles
    const size_t bin = size_t(firstTile.y() - m_binArea.top()) * size_t(m_binArea.width()) + size_t(firstTile.x() - m_binArea.left());
    const size_t largeBin = m_binOffsets.size() - 2;
    size_t index = m_binOffsets[bin + 1];
    size_t largeIndex = m_binOffsets[largeBin + 1];
    while (true)
    {
        const int item = index > m_binOffsets[bin] ? m_binItems[index - 1] : -1;
        const int largeItem = largeIndex > m_binOffsets[largeBin] ? m_binItems[largeIndex - 1] : -1;
        if ((item < 0 && largeItem < 0) || !function(std::max(item, largeItem)))
        {
            break;
        }
        --(item > largeItem ? index : largeIndex);
    }
}

void PDFRasterShadingMesh::draw(const Pixels& pixels) const
{
    // The area before the move
    const QRect area(QPoint(pixels.area.left() - int(std::ceil(pixels.offset.x())), pixels.area.top() - int(std::ceil(pixels.offset.y()))),
                     QPoint(pixels.area.right() - int(std::floor(pixels.offset.x())), pixels.area.bottom() - int(std::floor(pixels.offset.y()))));
    PDFRasterShadingMeshPainter painter(*this, pixels);
    if (!m_data.isPatchMesh)
    {
        visitItems(area, [&painter](int item)
        {
            painter.mark(item);
            return true;
        });
    }
    visitItems(area, [&painter](int item)
    {
        painter.draw(item);
        return !painter.isFinished();
    });

    // The items that only touch the pixel have their color too
    for (int y = 0; y < pixels.area.height(); ++y)
    {
        int* row = pixels.items + qsizetype(y) * pixels.rowLength;
        for (int x = 0; x < pixels.area.width(); ++x)
        {
            row[x] = row[x] < Pixels::NOTHING ? getTouchingItem(row[x]) : row[x];
        }
    }
}

qint64 PDFRasterShadingMesh::getWork(const QRect& bounds) const
{
    const QRect rect = bounds.intersected(m_bounds);
    if (rect.isEmpty())
    {
        return 0;
    }

    // An item in many tiles is drawn in most of them
    qint64 work = 0;
    for (int row = rect.top() / m_tileSize; row <= rect.bottom() / m_tileSize; ++row)
    {
        for (int column = rect.left() / m_tileSize; column <= rect.right() / m_tileSize; ++column)
        {
            work += m_binWork[size_t(row - m_binArea.top()) * size_t(m_binArea.width()) + size_t(column - m_binArea.left())] + m_binWork.back();
        }
    }
    return work;
}

void PDFRasterShadingMesh::getColor(int item, float u, float v, float* color) const
{
    const size_t count = m_data.componentCount;
    if (m_data.isPatchMesh)
    {
        // Bilinear: the corners are C_00, C_03 (v = 1), C_33 and C_30 (u = 1)
        const float* corners = m_data.colors.data() + 4 * size_t(item) * count;
        const std::array<float, 4> weights = { (1.0f - u) * (1.0f - v), (1.0f - u) * v, u * v, u * (1.0f - v) };
        for (size_t i = 0; i < count; ++i)
        {
            color[i] = weights[0] * corners[i] + weights[1] * corners[count + i] + weights[2] * corners[2 * count + i] + weights[3] * corners[3 * count + i];
        }
        return;
    }

    const uint32_t* triangle = m_data.triangles.data() + 3 * size_t(item);
    const float* color0 = m_data.colors.data() + triangle[0] * count;
    const float* color1 = m_data.colors.data() + triangle[1] * count;
    const float* color2 = m_data.colors.data() + triangle[2] * count;
    const float weight = 1.0f - u - v;
    for (size_t i = 0; i < count; ++i)
    {
        color[i] = weight * color0[i] + u * color1[i] + v * color2[i];
    }
}

}   // namespace pdf
