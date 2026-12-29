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

#include "pdfrasterresolver.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "pdfdbgheap.h"

namespace pdf
{

bool PDFRasterResolver::resolve(std::vector<Edge>* edges, Qt::FillRule fillRule, size_t maximumCrossings)
{
    m_isEvenOdd = { fillRule == Qt::OddEvenFill, false };
    m_isIntersection = false;
    return run(edges, maximumCrossings);
}

bool PDFRasterResolver::intersect(std::vector<Edge>* edges, Qt::FillRule fillRule, Qt::FillRule otherFillRule, size_t maximumCrossings)
{
    m_isEvenOdd = { fillRule == Qt::OddEvenFill, otherFillRule == Qt::OddEvenFill };
    m_isIntersection = true;
    return run(edges, maximumCrossings);
}

bool PDFRasterResolver::run(std::vector<Edge>* edges, size_t maximumCrossings)
{
    // The order of numbers, which are not numbers, is not defined, the differences of the largest ones overflow, and an edge without a height
    // would never end
    auto isInvalid = [](const Edge& edge)
    {
        const double maximum = std::max({ std::abs(edge.x1), std::abs(edge.y1), std::abs(edge.x2), std::abs(edge.y2) });
        const double sum = 0.0 * edge.x1 + 0.0 * edge.y1 + 0.0 * edge.x2 + 0.0 * edge.y2 + 0.0 * edge.lineX + 0.0 * edge.lineY;
        return !(sum == 0.0) || maximum > MAXIMUM_COORDINATE || std::isnan(edge.slope) || !(edge.y1 < edge.y2);
    };
    edges->erase(std::remove_if(edges->begin(), edges->end(), isInvalid), edges->end());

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
    m_maximumCrossings = maximumCrossings;
    m_next = 0;
    m_crossingCount = 0;
    m_stepCount = 0;
    m_active.clear();
    m_result.clear();
    m_result.reserve(edges->size());
    const bool isProcessed = process();
    m_work = EDGE_WORK * edges->size() + STEP_WORK * m_stepCount + CROSSING_WORK * m_crossingCount + RESULT_WORK * m_result.size();
    if (!isProcessed)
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
    const size_t maximumEdges = 2 * m_maximumCrossings;

    double y = edgeCount > 0 ? edges.front().y1 : 0.0;
    bool isChanged = false;     // Are other edges crossed than in the last band?
    while (m_next < edgeCount || !m_active.empty())
    {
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

        if (!(bottom > y))
        {
            // Not possible with valid edges. Every band has to go on.
            return false;
        }

        bool isCrossed = false;
        double previousX = -std::numeric_limits<double>::infinity();
        for (Active& active : m_active)
        {
            // The exact end, where the next edge of the outline begins
            active.bandX = active.endY <= bottom ? active.edge->x2 : active.edge->getX(bottom);
            isCrossed = isCrossed || active.bandX < previousX;
            previousX = active.bandX;
        }
        m_stepCount += m_active.size() + 1;
        if ((isCrossed && !processCrossings(y, bottom)) || m_stepCount > maximumSteps || m_result.size() > maximumEdges)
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
                if (!next || next->y1 != bottom || next->x1 != active.x || next->winding != active.edge->winding || next->operand != active.edge->operand)
                {
                    isChanged = true;
                    continue;
                }
                setEdge(active, *next);
                active.state = state;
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
        setEdge(active, edge);
        active.x = edge.x1;
        --next;
    }
}

void PDFRasterResolver::setEdge(Active& active, const Edge& edge) const
{
    active.edge = &edge;
    active.endY = edge.y2;
    active.tolerance = COINCIDENCE * std::max({ std::abs(edge.x1), std::abs(edge.x2), std::abs(edge.lineX) });
}

void PDFRasterResolver::updateStates(double y)
{
    Windings windings = { };
    bool wasInside = false;
    for (Active& active : m_active)
    {
        windings[size_t(active.edge->operand)] += active.edge->winding;
        active.windings = windings;
        const bool isInsideNow = isInside(windings);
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
        edge.operand = 0;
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
    const double bottomDistance = first.bandX - second.bandX;
    if (bottomDistance > first.tolerance + second.tolerance)
    {
        // The edges are sorted at the top, except of those, which are not exchanged because of the rounding
        const double topDistance = std::max(second.x - first.x, 0.0);
        m_crossings.push_back(Crossing{ topDistance / (topDistance + bottomDistance), index, first.edge, second.edge });
        std::push_heap(m_crossings.begin(), m_crossings.end());
    }
}

bool PDFRasterResolver::processCrossings(double top, double bottom)
{
    // The first crossing is always between two neighbors. Each step exchanges two edges, whose order at the bottom is the opposite one, so the
    // number of the steps is the number of such pairs, whatever is the rounding.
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
        if (++m_crossingCount > m_maximumCrossings)
        {
            return false;
        }

        ratio = std::max(ratio, crossing.ratio);
        const double y = std::min(top + ratio * (bottom - top), bottom);
        std::swap(m_active[index], m_active[index + 1]);

        // Only the winding numbers between both edges are other ones
        Active& left = m_active[index];
        Active& right = m_active[index + 1];
        Windings windingsBefore = right.windings;
        windingsBefore[size_t(right.edge->operand)] -= right.edge->winding;
        right.windings = left.windings;
        left.windings = windingsBefore;
        left.windings[size_t(left.edge->operand)] += left.edge->winding;
        setState(left, int(isInside(left.windings)) - int(isInside(windingsBefore)), y);
        setState(right, int(isInside(right.windings)) - int(isInside(left.windings)), y);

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

}   // namespace pdf
