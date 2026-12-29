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

#ifndef PDFRASTERRESOLVER_H
#define PDFRASTERRESOLVER_H

// Private header of pdfrastercoverage.cpp, nothing of it is exported from the library. UnitTestsRasterResolver compiles the source file into itself.

#include "pdfglobal.h"

#include <QPointF>

#include <vector>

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

/// Normalizes an outline: from the edges of closed polygons, which can overlap and cross each other in any way, it makes the edges of the
/// boundary of their area by the fill rule.
///
/// A line goes from the top to the bottom and stops at the ends of the edges. Between two stops all the edges, which it crosses, go through
/// the whole band, so they are sorted from the left to the right, and where their order at the bottom is another one than at the top, they
/// cross each other there. The winding numbers from the left to the right say, which edges are on the boundary. An edge, whose state changes,
/// is cut there. Nothing is rounded to a grid. A wrong order of two edges, which differ only by the rounding of the numbers, moves the
/// boundary only by this rounding: every band alone is closed, so no error can get anywhere else.
///
/// **It always ends**, whatever are the numbers and their rounding:
///  - Edges, which are not finite, are too large or have no height, are left out at the beginning, so every edge ends under its beginning.
///  - Each band ends at the next higher beginning or end of an edge. All the edges, which begin at its top, are inserted, and those, which end
///    there, are removed, so its bottom is under its top (it is checked too). There are at most 2 n bands for n edges.
///  - Each crossing in a band exchanges two neighbors, whose order at the bottom is the opposite one. It removes one inversion of this order and
///    makes no other, so there are at most k (k - 1) / 2 exchanges for k edges. The computed position of the crossing has no influence on it.
///
/// The work is the number of the bands times the number of the edges crossed by the line, and the number of the crossings. Both are limited, so
/// a hostile outline needs neither much time nor much memory.
class PDFRasterResolver
{
public:
    using Edge = PDFRasterEdge;

    /// Usual limit of the crossings. Each of them cuts at most two edges. The result has at most two edges for each allowed crossing (an edge
    /// can be cut without a crossing too).
    static constexpr size_t BASE_CROSSINGS = size_t(1) << 14;
    static constexpr size_t CROSSINGS_PER_EDGE = 4;
    static constexpr size_t getMaximumCrossings(size_t edgeCount) { return BASE_CROSSINGS + CROSSINGS_PER_EDGE * edgeCount; }

    /// Limits of the steps: an edge crossed by the line in a band
    static constexpr size_t BASE_STEPS = size_t(1) << 22;
    static constexpr size_t STEPS_PER_EDGE = 128;

    /// Larger coordinates are not allowed, so no difference or product overflows. The shapes are cut by the page before it.
    static constexpr double MAXIMUM_COORDINATE = 1.0e150;

    /// Changes the edges to those of the boundary. The edges, which are not finite, are too large or have no height, are removed in any case.
    /// The outline can be open on the right side: what is missing there changes only the area behind it.
    /// \returns false, if it would be too much work, the edges are not changed then (only their order)
    bool resolve(std::vector<Edge>* edges, Qt::FillRule fillRule) { return resolve(edges, fillRule, getMaximumCrossings(edges->size())); }

    /// The same with another limit of the crossings
    bool resolve(std::vector<Edge>* edges, Qt::FillRule fillRule, size_t maximumCrossings);

    /// Number of the crossings found by the last call
    size_t getCrossingCount() const { return m_crossingCount; }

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
    size_t m_maximumCrossings = 0;
    size_t m_next = 0;              ///< The next edge to be inserted
    size_t m_crossingCount = 0;
    std::vector<Active> m_active;   ///< From the left to the right
    std::vector<Crossing> m_crossings;
    std::vector<Edge> m_result;
};

}   // namespace pdf

#endif // PDFRASTERRESOLVER_H
