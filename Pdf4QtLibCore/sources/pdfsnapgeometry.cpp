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

#include "pdfsnapgeometry.h"

#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>

#include "pdfdbgheap.h"

namespace pdf
{

/// Geometry of the snapping to the lines
class PDFSnapGeometryHelper
{
public:
    PDFSnapGeometryHelper() = delete;

    /// Most lines near to the cursor, whose crossings are computed
    static constexpr size_t MAXIMUM_CROSSING_LINES = 64;

    /// A middle is offered only on a line longer than this many radii, otherwise it is hidden between its ends
    static constexpr PDFReal MIDDLE_LENGTH_RATIO = 4.0;

    static PDFReal getDistanceSquared(const QPointF& a, const QPointF& b)
    {
        const QPointF difference = a - b;
        return QPointF::dotProduct(difference, difference);
    }

    /// The foot of the perpendicular from the point as a parameter of the line (0 = start, 1 = end)
    static PDFReal getParameter(const QPointF& start, const QPointF& end, const QPointF& point)
    {
        const QPointF direction = end - start;
        const PDFReal lengthSquared = QPointF::dotProduct(direction, direction);
        return lengthSquared > 0.0 ? QPointF::dotProduct(point - start, direction) / lengthSquared : 0.0;
    }

    /// Clips the line by the rectangle (Liang - Barsky), returns false, if nothing is left
    static bool clipLine(QPointF& start, QPointF& end, const QRectF& rect)
    {
        const QPointF direction = end - start;
        PDFReal from = 0.0;
        PDFReal to = 1.0;
        const PDFReal steps[4] = { -direction.x(), direction.x(), -direction.y(), direction.y() };
        const PDFReal distances[4] = { start.x() - rect.left(), rect.right() - start.x(), start.y() - rect.top(), rect.bottom() - start.y() };
        for (int i = 0; i < 4; ++i)
        {
            if (steps[i] == 0.0)
            {
                if (distances[i] < 0.0)
                {
                    return false;
                }
                continue;
            }
            const PDFReal parameter = distances[i] / steps[i];
            if (steps[i] < 0.0)
            {
                from = qMax(from, parameter);
            }
            else
            {
                to = qMin(to, parameter);
            }
        }
        if (from > to)
        {
            return false;
        }

        const QPointF origin = start;
        if (from > 0.0)
        {
            start = origin + direction * from;
        }
        if (to < 1.0)
        {
            end = origin + direction * to;
        }
        return true;
    }

    static bool isInside(const QPointF& point, const std::optional<QRectF>& rect)
    {
        return !rect || (point.x() >= rect->left() && point.x() <= rect->right() && point.y() >= rect->top() && point.y() <= rect->bottom());
    }
};

void PDFSnapGeometry::addLine(const QPointF& start, const QPointF& end, bool isCurve, const std::optional<QRectF>& clipRect)
{
    QPointF clippedStart = start;
    QPointF clippedEnd = end;
    if (start == end || m_lines.size() >= MAXIMUM_LINE_COUNT || (clipRect && !PDFSnapGeometryHelper::clipLine(clippedStart, clippedEnd, *clipRect)))
    {
        return;
    }
    m_lines.push_back({ clippedStart, clippedEnd, isCurve });
}

void PDFSnapGeometry::addPoint(SnapType type, const QPointF& point, const std::optional<QRectF>& clipRect)
{
    if (m_lines.size() < MAXIMUM_LINE_COUNT && PDFSnapGeometryHelper::isInside(point, clipRect))
    {
        m_points.emplace_back(type, point);
    }
}

void PDFSnapGeometry::addCircleCenter(const std::vector<QPointF>& curvePoints, const std::optional<QRectF>& clipRect)
{
    if (curvePoints.size() < 8)
    {
        return;
    }

    PDFReal left = curvePoints.front().x();
    PDFReal right = left;
    PDFReal bottom = curvePoints.front().y();
    PDFReal top = bottom;
    for (const QPointF& point : curvePoints)
    {
        left = qMin(left, point.x());
        right = qMax(right, point.x());
        bottom = qMin(bottom, point.y());
        top = qMax(top, point.y());
    }

    const QPointF center((left + right) / 2.0, (bottom + top) / 2.0);
    const PDFReal radius = (right - left + top - bottom) / 4.0;
    for (const QPointF& point : curvePoints)
    {
        if (qAbs(std::hypot(point.x() - center.x(), point.y() - center.y()) - radius) > 0.02 * radius)
        {
            return;
        }
    }
    addPoint(SnapType::PathCircleCenter, center, clipRect);
}

void PDFSnapGeometry::addPath(const QPainterPath& path, const QTransform& matrix, const std::optional<QRectF>& clipRect, bool isFilled)
{
    const int count = path.elementCount();
    QPointF subpathStart;
    QPointF current;
    bool hasLine = false;
    std::vector<QPointF> curvePoints;

    for (int i = 0; i <= count; ++i)
    {
        if (i == count || path.elementAt(i).isMoveTo())
        {
            // The end of the subpath
            if (hasLine && isFilled)
            {
                addLine(current, subpathStart, false, clipRect);
            }
            if (!hasLine && !curvePoints.empty() && PDFSnapGeometryHelper::getDistanceSquared(current, subpathStart) < 1e-6)
            {
                addCircleCenter(curvePoints, clipRect);
            }
            if (i == count)
            {
                break;
            }
            subpathStart = matrix.map(QPointF(path.elementAt(i)));
            current = subpathStart;
            hasLine = false;
            curvePoints.clear();
            continue;
        }

        const QPainterPath::Element& element = path.elementAt(i);
        if (element.isCurveTo() && i + 2 < count)
        {
            const QPointF c1 = matrix.map(QPointF(element));
            const QPointF c2 = matrix.map(QPointF(path.elementAt(i + 1)));
            const QPointF end = matrix.map(QPointF(path.elementAt(i + 2)));
            i += 2;

            // The chords differ from the curve by at most about 0.02 points
            const PDFReal length = QLineF(current, c1).length() + QLineF(c1, c2).length() + QLineF(c2, end).length();
            const int steps = qBound(4, int(std::ceil(std::sqrt(qMin(length, 1000.0) * 10.0))), 100);
            const QPointF start = current;
            QPointF previous = start;
            for (int step = 1; step <= steps; ++step)
            {
                const PDFReal t = PDFReal(step) / steps;
                const PDFReal s = 1.0 - t;
                const QPointF next = step == steps ? end : start * (s * s * s) + c1 * (3.0 * s * s * t) + c2 * (3.0 * s * t * t) + end * (t * t * t);
                addLine(previous, next, true, clipRect);
                curvePoints.push_back(next);
                previous = next;
            }
            addPoint(SnapType::PathCorner, start, clipRect);
            addPoint(SnapType::PathCorner, end, clipRect);
            current = end;
        }
        else
        {
            const QPointF end = matrix.map(QPointF(element));
            if (end != current)
            {
                addLine(current, end, false, clipRect);
                addPoint(SnapType::PathCorner, current, clipRect);
                addPoint(SnapType::PathCorner, end, clipRect);

                // A circle may be closed by a line of no visible length
                hasLine = hasLine || PDFSnapGeometryHelper::getDistanceSquared(current, end) >= 1e-6;
                current = end;
            }
        }
    }
}

int PDFSnapGeometry::getRank(SnapType type)
{
    switch (type)
    {
        case SnapType::PageCorner:
        case SnapType::ImageCorner:
        case SnapType::Annotation:
        case SnapType::PathCorner:
        case SnapType::PathIntersection:
        case SnapType::PathCircleCenter:
            return 0;

        case SnapType::PageCenter:
        case SnapType::ImageCenter:
        case SnapType::LineCenter:
        case SnapType::GeneratedLineProjection:
            return 1;

        case SnapType::PathLine:
            return 2;

        case SnapType::Invalid:
            break;
    }

    return 3;
}

std::optional<PDFSnapInfo::SnapPoint> PDFSnapGeometry::findPoint(const QPointF& point, PDFReal radius, const std::optional<QPointF>& referencePoint) const
{
    using H = PDFSnapGeometryHelper;

    std::optional<PDFSnapInfo::SnapPoint> result;
    int resultRank = std::numeric_limits<int>::max();
    PDFReal resultDistance = 0.0;
    const PDFReal radiusSquared = radius * radius;
    auto offer = [&](SnapType type, const QPointF& candidate)
    {
        const PDFReal distance = H::getDistanceSquared(candidate, point);
        const int rank = getRank(type);
        if (distance < radiusSquared && (rank < resultRank || (rank == resultRank && distance < resultDistance)))
        {
            result = PDFSnapInfo::SnapPoint(type, candidate);
            resultRank = rank;
            resultDistance = distance;
        }
    };

    for (const PDFSnapInfo::SnapPoint& snapPoint : m_points)
    {
        offer(snapPoint.type, snapPoint.point);
    }

    const PDFReal left = point.x() - radius;
    const PDFReal right = point.x() + radius;
    const PDFReal bottom = point.y() - radius;
    const PDFReal top = point.y() + radius;
    const PDFReal lineRadiusSquared = radiusSquared * LINE_RADIUS_RATIO * LINE_RADIUS_RATIO;
    const PDFReal middleLengthSquared = radiusSquared * H::MIDDLE_LENGTH_RATIO * H::MIDDLE_LENGTH_RATIO;
    std::vector<const Line*> nearLines;
    for (const Line& line : m_lines)
    {
        // Most lines are far away, the test of the box is the fast way to skip them
        if ((line.start.x() < left && line.end.x() < left) || (line.start.x() > right && line.end.x() > right) ||
            (line.start.y() < bottom && line.end.y() < bottom) || (line.start.y() > top && line.end.y() > top))
        {
            continue;
        }

        const QPointF direction = line.end - line.start;
        const QPointF nearest = line.start + direction * qBound(0.0, H::getParameter(line.start, line.end, point), 1.0);
        const PDFReal distanceSquared = H::getDistanceSquared(nearest, point);
        if (distanceSquared >= radiusSquared)
        {
            continue;
        }

        if (nearLines.size() < H::MAXIMUM_CROSSING_LINES)
        {
            nearLines.push_back(&line);
        }
        if (distanceSquared < lineRadiusSquared)
        {
            offer(SnapType::PathLine, nearest);
        }
        if (!line.isCurve && QPointF::dotProduct(direction, direction) > middleLengthSquared)
        {
            offer(SnapType::LineCenter, (line.start + line.end) / 2.0);
        }
        if (referencePoint)
        {
            // Not from a point of the same line: its foot is the point itself
            const PDFReal parameter = H::getParameter(line.start, line.end, *referencePoint);
            const QPointF foot = line.start + direction * parameter;
            if (parameter >= 0.0 && parameter <= 1.0 && H::getDistanceSquared(foot, *referencePoint) > 1e-6)
            {
                offer(SnapType::GeneratedLineProjection, foot);
            }
        }
    }

    for (size_t i = 0; i < nearLines.size(); ++i)
    {
        for (size_t j = i + 1; j < nearLines.size(); ++j)
        {
            const Line& first = *nearLines[i];
            const Line& second = *nearLines[j];
            if (first.isCurve && second.isCurve && (first.start == second.end || first.end == second.start))
            {
                // The joint of two chords of the same curve
                continue;
            }

            QPointF crossing;
            if (QLineF(first.start, first.end).intersects(QLineF(second.start, second.end), &crossing) == QLineF::BoundedIntersection)
            {
                offer(SnapType::PathIntersection, crossing);
            }
        }
    }

    return result;
}

}   // namespace pdf
