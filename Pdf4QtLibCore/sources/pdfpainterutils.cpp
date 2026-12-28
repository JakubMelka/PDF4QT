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

#include "pdfpainterutils.h"
#include "pdfpathboolean.h"
#include "pdfpagecontentprocessor.h"

#include <QPainterPath>
#include <QFontMetrics>
#include <QPaintEngine>
#include <QPainterPathStroker>
#include <QPaintDevice>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <vector>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper of PDFDeviceGeometry
class PDFDeviceGeometryHelper
{
public:
    PDFDeviceGeometryHelper() = delete;

    /// Largest number of the dashes of one stroke (of all its subpaths together), the line is solid above it (a hostile
    /// document)
    static constexpr PDFReal MAXIMUM_DASH_COUNT = 100000.0;

    /// Curves are divided into lines with an error under 1/CURVE_PRECISION of the usual one of Qt (a quarter of a pixel)
    static constexpr PDFReal CURVE_PRECISION = 4.0;

    /// Most elements of the thick subpaths times thin subpaths, which are tested for a hole
    static constexpr qint64 MAXIMUM_HOLE_TEST_COUNT = 4000000;

    /// A subpath narrower than this part of the minimal width has no area (the coordinates are not exact)
    static constexpr PDFReal ZERO_AREA_TOLERANCE = 1e-6;

    /// Length of a dash, which stands for a dash of zero length, in units of the line width
    static constexpr PDFReal POINT_DASH_LENGTH = 0.01;

    /// QPen::setWidthF refuses this width and larger ones
    static constexpr PDFReal MAXIMUM_PEN_WIDTH = 32768.0;

    struct Subpath
    {
        int begin = 0;  ///< Index of the first element
        int end = 0;    ///< Index after the last element
    };

    /// Adds the element of the source path at the index (a curve with its three elements, the index is moved to the last one)
    static void addElement(QPainterPath* path, const QPainterPath& source, int* index)
    {
        const QPainterPath::Element element = source.elementAt(*index);
        if (element.isMoveTo())
        {
            path->moveTo(element.x, element.y);
        }
        else if (element.isCurveTo() && *index + 2 < source.elementCount())
        {
            const QPainterPath::Element control = source.elementAt(*index + 1);
            const QPainterPath::Element end = source.elementAt(*index + 2);
            path->cubicTo(element.x, element.y, control.x, control.y, end.x, end.y);
            *index += 2;
        }
        else
        {
            path->lineTo(element.x, element.y);
        }
    }

    /// Extents of a subpath along its longest segment (u) and perpendicularly to it (n). They are infinite, when the
    /// subpath is too large to be computed.
    struct Extents
    {
        QPointF u = QPointF(1.0, 0.0);
        QPointF n = QPointF(0.0, 1.0);
        PDFReal minU = 0.0;
        PDFReal maxU = 0.0;
        PDFReal minN = 0.0;
        PDFReal maxN = 0.0;
    };

    static PDFReal dot(const QPointF& a, const QPointF& b) { return a.x() * b.x() + a.y() * b.y(); }

    static QPointF getPoint(const QPainterPath& path, int index)
    {
        const QPainterPath::Element element = path.elementAt(index);
        return QPointF(element.x, element.y);
    }

    /// Returns the end of the subpath, which begins at the element \p begin
    static Subpath getSubpath(const QPainterPath& path, int begin)
    {
        Subpath subpath;
        subpath.begin = begin;
        subpath.end = begin + 1;
        const int elementCount = path.elementCount();
        while (subpath.end < elementCount && !path.elementAt(subpath.end).isMoveTo())
        {
            ++subpath.end;
        }
        return subpath;
    }

    /// The points are at one place, up to the precision of the coordinates
    static bool isZeroLength(const QPainterPath& path, const Subpath& subpath)
    {
        const QPointF first = getPoint(path, subpath.begin);
        const PDFReal tolerance = getPointTolerance(first);
        for (int i = subpath.begin + 1; i < subpath.end; ++i)
        {
            const QPointF difference = getPoint(path, i) - first;
            if (!(std::abs(difference.x()) <= tolerance && std::abs(difference.y()) <= tolerance))
            {
                return false;
            }
        }
        return true;
    }

    /// Distance of the points, which are at one place (QPainterPath drops a segment between points, which are equal
    /// up to the relative error 1e-12, so the segment of addZeroLengthSegment is longer than that)
    static PDFReal getPointTolerance(const QPointF& point) { return 1e-9 * qMax(PDFReal(1.0), qMax(std::abs(point.x()), std::abs(point.y()))); }

    static Extents getExtents(const std::vector<QPointF>& points)
    {
        Extents extents;

        PDFReal longestLength = 0.0;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const QPointF segment = points[(i + 1) % points.size()] - points[i];
            const PDFReal length = dot(segment, segment);
            if (length > longestLength)
            {
                longestLength = length;
                extents.u = segment;
            }
        }
        if (!std::isfinite(longestLength))
        {
            extents.maxU = std::numeric_limits<PDFReal>::infinity();
            extents.maxN = std::numeric_limits<PDFReal>::infinity();
            return extents;
        }
        if (longestLength > 0.0)
        {
            extents.u /= std::sqrt(longestLength);
        }
        extents.n = QPointF(-extents.u.y(), extents.u.x());

        extents.minU = extents.maxU = dot(points.front(), extents.u);
        extents.minN = extents.maxN = dot(points.front(), extents.n);
        for (const QPointF& point : points)
        {
            const PDFReal u = dot(point, extents.u);
            const PDFReal n = dot(point, extents.n);
            extents.minU = qMin(extents.minU, u);
            extents.maxU = qMax(extents.maxU, u);
            extents.minN = qMin(extents.minN, n);
            extents.maxN = qMax(extents.maxN, n);
        }
        return extents;
    }

    /// Dash pattern of a pen in the user space
    struct Dashes
    {
        std::vector<PDFReal> lengths;   ///< An even number of lengths, empty = the line is solid
        PDFReal phase = 0.0;            ///< Phase, not negative and less than the length of the pattern
        PDFReal patternLength = 0.0;

        // The position in the pattern at the beginning of a line. Every subpath begins there, and the array of a hostile
        // document can have as many lengths as the path has subpaths.
        size_t startIndex = 0;
        PDFReal startRemaining = 0.0;   ///< The rest of the item startIndex
    };

    static Dashes getDashes(const QPen& pen);

    /// Returns an estimate of the number of the dashes of the whole path (a curve has the length of its control polygon)
    static PDFReal getDashCount(const QPainterPath& path, const Dashes& dashes);

    /// The path is one rectangle, or a parallelogram, of the usual order of its points. Returns its width along n of
    /// the rule of the fill, without the general computation (the most common path of a page).
    static std::optional<PDFReal> getRectangleWidth(const QPainterPath& path, const QTransform& matrix);

    /// A dash being created: its points in the user space
    using Points = std::vector<QPointF>;

    /// Divides a line into dashes
    /// \param points Points of the line in the user space
    /// \param isClosed Is the line closed?
    /// \param dashes Dash pattern (not empty)
    /// \param pointDashLength Length of the dash, which stands for a dash of zero length; 0 = it has no caps, so it is left out
    /// \param addDash Function, which gets the points of a dash and the information, that it is a closed line
    template<typename Function>
    static void divide(const Points& points, bool isClosed, const Dashes& dashes, PDFReal pointDashLength, Function addDash);

    /// Returns the area cut by the square from -limit to limit in the device (in the user space, with the same fill rule)
    static QPainterPath getLimitedArea(const QPainterPath& path, const QTransform& userToDevice, PDFReal limit);

    /// Returns the parts of a line inside of the square from -limit to limit in the device (in the user space)
    static QPainterPath getLimitedLine(const QPainterPath& path, const QTransform& userToDevice, PDFReal limit);

private:
    /// Cuts a closed polygon by a half plane: the coordinate (x or y) times \p sign is at most \p limit
    static QPolygonF cutPolygon(const QPolygonF& polygon, bool isVertical, PDFReal sign, PDFReal limit);

    /// Leaves the part of a segment inside of the square from -limit to limit, returns false, if there is none
    static bool cutLine(QLineF* line, PDFReal limit);
};

QPolygonF PDFDeviceGeometryHelper::cutPolygon(const QPolygonF& polygon, bool isVertical, PDFReal sign, PDFReal limit)
{
    QPolygonF result;
    auto getValue = [isVertical, sign](const QPointF& point) { return sign * (isVertical ? point.y() : point.x()); };
    for (qsizetype i = 0; i < polygon.size(); ++i)
    {
        const QPointF& previous = polygon[i > 0 ? i - 1 : polygon.size() - 1];
        const QPointF& current = polygon[i];
        const PDFReal previousValue = getValue(previous);
        const PDFReal currentValue = getValue(current);
        if ((previousValue <= limit) != (currentValue <= limit))
        {
            const PDFReal ratio = (limit - previousValue) / (currentValue - previousValue);
            QPointF point = previous + (current - previous) * ratio;
            (isVertical ? point.ry() : point.rx()) = sign * limit;
            result << point;
        }
        if (currentValue <= limit)
        {
            result << current;
        }
    }
    return result;
}

bool PDFDeviceGeometryHelper::cutLine(QLineF* line, PDFReal limit)
{
    for (const bool isVertical : { false, true })
    {
        for (const PDFReal sign : { -1.0, 1.0 })
        {
            // Every cut has its coordinate exact, the sum of the large numbers would not have it
            const PDFReal first = sign * (isVertical ? line->y1() : line->x1());
            const PDFReal second = sign * (isVertical ? line->y2() : line->x2());
            if (first > limit && second > limit)
            {
                return false;
            }
            if (first > limit || second > limit)
            {
                QPointF point = line->pointAt((limit - first) / (second - first));
                (isVertical ? point.ry() : point.rx()) = sign * limit;
                *line = first > limit ? QLineF(point, line->p2()) : QLineF(line->p1(), point);
            }
        }
    }
    return true;
}

QPainterPath PDFDeviceGeometryHelper::getLimitedArea(const QPainterPath& path, const QTransform& userToDevice, PDFReal limit)
{
    QPainterPath result;
    result.setFillRule(path.fillRule());

    bool isInvertible = false;
    const QTransform deviceToUser = userToDevice.inverted(&isInvertible);
    if (!isInvertible)
    {
        return result;
    }

    for (QPolygonF polygon : path.toSubpathPolygons(userToDevice))
    {
        for (const bool isVertical : { false, true })
        {
            for (const PDFReal sign : { -1.0, 1.0 })
            {
                polygon = cutPolygon(polygon, isVertical, sign, limit);
            }
        }
        if (polygon.size() >= 3)
        {
            result.addPolygon(deviceToUser.map(polygon));
            result.closeSubpath();
        }
    }
    return result;
}

QPainterPath PDFDeviceGeometryHelper::getLimitedLine(const QPainterPath& path, const QTransform& userToDevice, PDFReal limit)
{
    QPainterPath result;
    result.setFillRule(path.fillRule());

    bool isInvertible = false;
    const QTransform deviceToUser = userToDevice.inverted(&isInvertible);
    if (!isInvertible)
    {
        return result;
    }

    auto isInside = [limit](const QPointF& point) { return qMax(std::abs(point.x()), std::abs(point.y())) <= limit; };
    for (QPolygonF polygon : path.toSubpathPolygons(userToDevice))
    {
        if (std::all_of(polygon.cbegin(), polygon.cend(), isInside))
        {
            const bool isClosed = polygon.size() > 2 && polygon.front() == polygon.back();
            result.addPolygon(deviceToUser.map(polygon));
            if (isClosed)
            {
                result.closeSubpath();
            }
            continue;
        }

        if (polygon.size() > 2 && polygon.front() == polygon.back())
        {
            // A closed line begins at a point outside, so it is not cut at its first point
            const auto itOutside = std::find_if_not(polygon.cbegin(), polygon.cend(), isInside);
            QPolygonF rotated;
            rotated.append(polygon.mid(std::distance(polygon.cbegin(), itOutside)));
            rotated.append(polygon.mid(1, std::distance(polygon.cbegin(), itOutside)));
            polygon = rotated;
        }

        bool isOpen = false;
        for (qsizetype i = 0; i + 1 < polygon.size(); ++i)
        {
            QLineF segment(polygon[i], polygon[i + 1]);
            if (!cutLine(&segment, limit))
            {
                isOpen = false;
                continue;
            }

            if (!isOpen || segment.p1() != polygon[i])
            {
                result.moveTo(deviceToUser.map(segment.p1()));
            }
            result.lineTo(deviceToUser.map(segment.p2()));
            isOpen = segment.p2() == polygon[i + 1];
        }
    }
    return result;
}

PDFDeviceGeometryHelper::Dashes PDFDeviceGeometryHelper::getDashes(const QPen& pen)
{
    Dashes dashes;
    if (pen.style() == Qt::SolidLine || pen.style() == Qt::NoPen)
    {
        return dashes;
    }

    // The pattern of a pen has always an even number of items
    const PDFReal unit = pen.widthF() > 0.0 ? pen.widthF() : 1.0;
    const QList<qreal> pattern = pen.dashPattern();
    dashes.lengths.reserve(pattern.size());
    for (const qreal length : pattern)
    {
        dashes.lengths.push_back(length > 0.0 ? length * unit : 0.0);
    }

    dashes.patternLength = std::accumulate(dashes.lengths.cbegin(), dashes.lengths.cend(), PDFReal(0.0));
    if (!(dashes.patternLength > 0.0))
    {
        // ISO 32000-2, 8.4.3.6: the lengths shall not be all zero
        return Dashes();
    }

    // The period of the pattern is its length. A negative phase is moved by the
    // multiples of the period (8.4.3.6).
    dashes.phase = std::fmod(pen.dashOffset() * unit, dashes.patternLength);
    if (dashes.phase < 0.0)
    {
        dashes.phase += dashes.patternLength;
    }
    if (!std::isfinite(dashes.phase))
    {
        dashes.phase = 0.0;
    }

    PDFReal remaining = dashes.phase;
    while (remaining >= dashes.lengths[dashes.startIndex])
    {
        // A dash of zero length at the very beginning belongs to the line
        if (remaining == 0.0 && dashes.startIndex % 2 == 0)
        {
            break;
        }
        remaining -= dashes.lengths[dashes.startIndex];
        dashes.startIndex = (dashes.startIndex + 1) % dashes.lengths.size();
    }
    dashes.startRemaining = dashes.lengths[dashes.startIndex] - remaining;
    return dashes;
}

PDFReal PDFDeviceGeometryHelper::getDashCount(const QPainterPath& path, const Dashes& dashes)
{
    PDFReal length = 0.0;
    const int elementCount = path.elementCount();
    for (int i = 1; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (!element.isMoveTo())
        {
            const QPainterPath::Element previous = path.elementAt(i - 1);
            length += std::hypot(element.x - previous.x, element.y - previous.y);
        }
    }
    return length / dashes.patternLength * PDFReal(dashes.lengths.size());
}

std::optional<PDFReal> PDFDeviceGeometryHelper::getRectangleWidth(const QPainterPath& path, const QTransform& matrix)
{
    if (path.elementCount() != 5 || !matrix.isAffine())
    {
        return std::nullopt;
    }

    std::array<QPainterPath::Element, 5> points;
    for (int i = 0; i < 5; ++i)
    {
        points[size_t(i)] = path.elementAt(i);
        if ((i > 0) != points[size_t(i)].isLineTo())
        {
            return std::nullopt;
        }
    }

    const PDFReal ax = points[1].x - points[0].x;
    const PDFReal ay = points[1].y - points[0].y;
    const PDFReal bx = points[2].x - points[1].x;
    const PDFReal by = points[2].y - points[1].y;
    if (points[4].x != points[0].x || points[4].y != points[0].y || points[2].x - points[3].x != ax || points[2].y - points[3].y != ay)
    {
        return std::nullopt;
    }

    // The width along the normal of the longer side is the area divided by this side
    const PDFReal ux = ax * matrix.m11() + ay * matrix.m21();
    const PDFReal uy = ax * matrix.m12() + ay * matrix.m22();
    const PDFReal vx = bx * matrix.m11() + by * matrix.m21();
    const PDFReal vy = bx * matrix.m12() + by * matrix.m22();
    const PDFReal length = std::sqrt(qMax(ux * ux + uy * uy, vx * vx + vy * vy));
    const PDFReal width = length > 0.0 ? std::abs(ux * vy - uy * vx) / length : 0.0;
    return std::isfinite(width) ? width : 0.0;
}

template<typename Function>
void PDFDeviceGeometryHelper::divide(const Points& points, bool isClosed, const Dashes& dashes, PDFReal pointDashLength, Function addDash)
{
    size_t index = dashes.startIndex;
    PDFReal remaining = dashes.startRemaining;

    const bool isStartingByDash = index % 2 == 0;
    bool isDashInterrupted = false;     // Has a gap been reached?
    Points firstDash;                   // The first dash of a closed line, it can be joined with the last one
    Points dash;
    if (isStartingByDash)
    {
        dash.push_back(points.front());
    }

    auto finishDash = [&](const QPointF& direction)
    {
        if (dash.size() < 2 || std::all_of(dash.cbegin(), dash.cend(), [&dash](const QPointF& point) { return point == dash.front(); }))
        {
            if (!(pointDashLength > 0.0))
            {
                dash.clear();
                isDashInterrupted = true;
                return;
            }

            // A dash of zero length: a short segment in the direction of the line, centered at its point
            const QPointF center = dash.front();
            const QPointF half = direction * (0.5 * pointDashLength);
            dash = { center - half, center + half };
        }

        if (isClosed && isStartingByDash && !isDashInterrupted)
        {
            firstDash = std::move(dash);
        }
        else
        {
            addDash(dash, false);
        }
        dash.clear();
        isDashInterrupted = true;
    };

    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const QPointF start = points[i];
        const QPointF segment = points[i + 1] - start;
        const PDFReal length = std::hypot(segment.x(), segment.y());
        if (!(length > 0.0) || !std::isfinite(length))
        {
            // The points are at one place, or a curve of a hostile document overflows in the space of its division
            continue;
        }

        const QPointF direction = segment / length;
        PDFReal position = 0.0;
        while (position + remaining < length)
        {
            position += remaining;
            const QPointF point = start + direction * position;
            if (index % 2 == 0)
            {
                dash.push_back(point);
                finishDash(direction);
            }
            index = (index + 1) % dashes.lengths.size();
            remaining = dashes.lengths[index];
            if (index % 2 == 0)
            {
                dash.push_back(point);
            }
        }

        remaining -= length - position;
        if (index % 2 == 0)
        {
            dash.push_back(points[i + 1]);
        }
    }

    if (dash.size() >= 2)
    {
        // The line ends inside of a dash
        if (isClosed && isStartingByDash)
        {
            if (!isDashInterrupted)
            {
                // The whole line is one dash
                addDash(dash, true);
                return;
            }

            // ISO 32000-2, 8.4.3.4: the dashes at the end and at the beginning of a closed line are joined
            if (!firstDash.empty())
            {
                dash.insert(dash.end(), std::next(firstDash.cbegin()), firstDash.cend());
            }
            addDash(dash, false);
            return;
        }

        addDash(dash, false);
    }

    if (!firstDash.empty())
    {
        addDash(firstDash, false);
    }
}

PDFDeviceGeometry::PDFDeviceGeometry(const QTransform& userToDevice, PDFReal pixelSize, bool isWidened) :
    m_matrix(userToDevice),
    m_minimumWidth(isWidened ? MINIMUM_WIDTH * pixelSize : 0.0),
    m_zeroAreaWidth(isWidened ? ZERO_AREA_WIDTH * pixelSize : 0.0),
    m_hairlineWidth(HAIRLINE_WIDTH * pixelSize),
    m_minimumScale(0.0),
    m_maximumScale(0.0)
{
    // The singular values of a matrix of 2 x 2
    const PDFReal sum = std::hypot(m_matrix.m11() + m_matrix.m22(), m_matrix.m12() - m_matrix.m21());
    const PDFReal difference = std::hypot(m_matrix.m11() - m_matrix.m22(), m_matrix.m12() + m_matrix.m21());
    m_maximumScale = 0.5 * (sum + difference);
    m_minimumScale = 0.5 * std::abs(sum - difference);
}

PDFDeviceGeometry::Stroke PDFDeviceGeometry::getStroke(const QPainterPath& path, const QPen& pen) const
{
    using Helper = PDFDeviceGeometryHelper;

    Stroke stroke;
    stroke.matrix = m_matrix;
    stroke.pen = pen;

    const PDFReal width = pen.widthF();
    const PDFReal minimumWidth = width > 0.0 ? m_minimumWidth : m_hairlineWidth;
    Helper::Dashes dashes = Helper::getDashes(pen);
    stroke.pen.setStyle(pen.style() == Qt::NoPen ? Qt::NoPen : Qt::SolidLine);
    if (pen.style() == Qt::NoPen || path.isEmpty())
    {
        return stroke;
    }

    // A pen can have the largest number only, when it is widened
    const PDFReal penSize = qMax(width * m_maximumScale, minimumWidth);
    const Range range = getBoxRange(path, m_matrix);
    if (!(penSize <= MAXIMUM_COORDINATE) || range == Range::Invalid || !std::isfinite(m_maximumScale) || !(m_maximumScale > 0.0) || !m_matrix.isAffine())
    {
        stroke.pen.setStyle(Qt::NoPen);
        return stroke;
    }

    // 1) The space of the center line: the pen is a circle there
    constexpr PDFReal TOLERANCE = 1e-6;
    if (!(width * m_minimumScale >= minimumWidth * (1.0 - TOLERANCE)))
    {
        if (m_maximumScale - m_minimumScale <= 1e-3 * m_maximumScale && m_matrix.isInvertible() && minimumWidth < Helper::MAXIMUM_PEN_WIDTH * m_maximumScale)
        {
            // The pen stays a circle also in the device
            stroke.pen.setWidthF(minimumWidth / m_maximumScale);
        }
        else
        {
            stroke.isUserSpace = false;
            if (!(width * m_maximumScale >= minimumWidth))
            {
                // Both axes of the pen are lengthened, it is a circle in the device
                stroke.matrix = QTransform();
                stroke.pen.setWidthF(minimumWidth);
            }
            else
            {
                // Only the shorter axis is lengthened. Directions of the axes in the device: v1 (longer), v2; and
                // in the user space: u2, which is mapped to the direction v2.
                const PDFReal a = m_matrix.m11();
                const PDFReal b = m_matrix.m12();
                const PDFReal c = m_matrix.m21();
                const PDFReal d = m_matrix.m22();
                const PDFReal angle = 0.5 * std::atan2(2.0 * (a * b + c * d), a * a + c * c - b * b - d * d);
                const QPointF v1(std::cos(angle), std::sin(angle));
                QPointF v2(-v1.y(), v1.x());
                const QPointF u1 = QPointF(a * v1.x() + b * v1.y(), c * v1.x() + d * v1.y()) / m_maximumScale;
                const QPointF u2(-u1.y(), u1.x());

                PDFReal scale = (a * u2.x() + c * u2.y()) * v2.x() + (b * u2.x() + d * u2.y()) * v2.y();
                if (scale < 0.0)
                {
                    v2 = -v2;
                    scale = -scale;
                }
                const PDFReal increase = minimumWidth / width - scale;
                stroke.matrix = QTransform(a + increase * u2.x() * v2.x(), b + increase * u2.x() * v2.y(),
                                           c + increase * u2.y() * v2.x(), d + increase * u2.y() * v2.y(), 0.0, 0.0);
            }
        }
    }

    // 2) The center line. The dashes, which are too many, are too short to be seen: the line is solid.
    if (!dashes.lengths.empty() && !(Helper::getDashCount(path, dashes) <= Helper::MAXIMUM_DASH_COUNT))
    {
        dashes = Helper::Dashes();
    }
    const bool hasZeroLength = hasZeroLengthSubpath(path);
    if (dashes.lengths.empty() && !hasZeroLength)
    {
        stroke.path = stroke.isUserSpace ? path : (m_matrix * stroke.matrix.inverted()).map(path);
        if (range != Range::Drawable || !stroke.isUserSpace || !(penSize * pen.miterLimit() <= MAXIMUM_COORDINATE))
        {
            limitStroke(&stroke);
        }
        return stroke;
    }

    const bool isRoundCap = pen.capStyle() == Qt::RoundCap;
    const QTransform userToStroke = stroke.isUserSpace ? QTransform() : m_matrix * stroke.matrix.inverted();
    const PDFReal strokeWidth = stroke.pen.widthF();
    const PDFReal pointLength = strokeWidth * Helper::POINT_DASH_LENGTH;

    // The curves are divided in the scale of the device, the lengths are measured in the user space
    const PDFReal flattenScale = Helper::CURVE_PRECISION * m_maximumScale;
    const QTransform userToFlatten = QTransform::fromScale(flattenScale, flattenScale);

    auto addLine = [&stroke, &userToStroke](const std::vector<QPointF>& points, bool isClosed)
    {
        stroke.path.moveTo(userToStroke.map(points.front()));
        for (size_t i = 1; i < points.size(); ++i)
        {
            stroke.path.lineTo(userToStroke.map(points[i]));
        }
        if (isClosed)
        {
            stroke.path.closeSubpath();
        }
    };

    const int elementCount = path.elementCount();
    for (int begin = 0; begin < elementCount;)
    {
        const Helper::Subpath subpath = Helper::getSubpath(path, begin);
        begin = subpath.end;
        if (subpath.end - subpath.begin < 2)
        {
            // A single point, which is not closed, is not painted (8.5.3.2)
            continue;
        }

        if (Helper::isZeroLength(path, subpath))
        {
            if (isRoundCap)
            {
                const QPointF center = userToStroke.map(Helper::getPoint(path, subpath.begin));
                stroke.path.moveTo(center - QPointF(0.5 * pointLength, 0.0));
                stroke.path.lineTo(center + QPointF(0.5 * pointLength, 0.0));
            }
            continue;
        }

        // The subpath alone, its curves divided into lines
        QPainterPath line;
        bool hasCurve = false;
        std::vector<QPointF> points;
        points.reserve(size_t(subpath.end - subpath.begin));
        for (int i = subpath.begin; i < subpath.end; ++i)
        {
            const QPainterPath::Element element = path.elementAt(i);
            if (element.isCurveTo())
            {
                hasCurve = true;
                line.cubicTo(element.x, element.y, path.elementAt(i + 1).x, path.elementAt(i + 1).y, path.elementAt(i + 2).x, path.elementAt(i + 2).y);
                i += 2;
            }
            else if (element.isMoveTo())
            {
                line.moveTo(element.x, element.y);
                points.emplace_back(element.x, element.y);
            }
            else
            {
                line.lineTo(element.x, element.y);
                points.emplace_back(element.x, element.y);
            }
        }

        if (dashes.lengths.empty())
        {
            stroke.path.addPath(stroke.isUserSpace ? line : userToStroke.map(line));
            continue;
        }

        if (hasCurve)
        {
            points.clear();
            for (const QPolygonF& polygon : line.toSubpathPolygons(userToFlatten))
            {
                for (const QPointF& point : polygon)
                {
                    points.push_back(point / flattenScale);
                }
            }
        }

        if (points.size() < 2)
        {
            // The curve is smaller than the precision of its division
            stroke.path.addPath(stroke.isUserSpace ? line : userToStroke.map(line));
            continue;
        }

        // The length of the dash, which stands for a point, in the user space (the butt caps of a point have no area)
        PDFReal pointDashLength = 0.0;
        if (pen.capStyle() != Qt::FlatCap)
        {
            pointDashLength = width > 0.0 ? width * Helper::POINT_DASH_LENGTH : minimumWidth / m_maximumScale * Helper::POINT_DASH_LENGTH;
        }
        const bool isClosed = points.size() > 2 && Helper::getPoint(path, subpath.begin) == Helper::getPoint(path, subpath.end - 1);
        Helper::divide(points, isClosed, dashes, pointDashLength, addLine);
    }

    limitStroke(&stroke);
    return stroke;
}

void PDFDeviceGeometry::limitStroke(Stroke* stroke) const
{
    using Helper = PDFDeviceGeometryHelper;

    const PDFReal scale = stroke->isUserSpace ? m_maximumScale : PDFDeviceGeometry(stroke->matrix).m_maximumScale;
    const PDFReal penSize = stroke->pen.widthF() * scale;
    if (penSize * stroke->pen.miterLimit() > MAXIMUM_COORDINATE)
    {
        // The end of such a miter is not on the device
        stroke->pen.setMiterLimit(qMax(PDFReal(1.0), MAXIMUM_COORDINATE / penSize));
    }

    switch (getBoxRange(stroke->path, stroke->matrix))
    {
        case Range::Drawable:
            break;

        case Range::Large:
            stroke->path = Helper::getLimitedLine(stroke->path, stroke->matrix, LIMITED_COORDINATE + penSize);
            break;

        case Range::Invalid:
            stroke->pen.setStyle(Qt::NoPen);
            stroke->path = QPainterPath();
            break;
    }
}

PDFDeviceGeometry::Range PDFDeviceGeometry::getRange(const QRectF& deviceBox)
{
    // The comparisons are written so, that a value, which is not a number, is invalid
    const PDFReal largest = qMax(qMax(std::abs(deviceBox.left()), std::abs(deviceBox.right())), qMax(std::abs(deviceBox.top()), std::abs(deviceBox.bottom())));
    const PDFReal sum = deviceBox.left() + deviceBox.right() + deviceBox.top() + deviceBox.bottom();
    if (!std::isfinite(sum) || !std::isfinite(largest))
    {
        return Range::Invalid;
    }
    return largest <= MAXIMUM_COORDINATE ? Range::Drawable : Range::Large;
}

PDFDeviceGeometry::Range PDFDeviceGeometry::getRange(const QPainterPath& path, const QTransform& userToDevice)
{
    // The box of a path leaves out the points, which are not numbers (the difference of two infinities in a matrix)
    if (path.isEmpty())
    {
        return Range::Drawable;
    }

    PDFReal sum = 0.0;
    const int elementCount = path.elementCount();
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        sum += 0.0 * element.x + 0.0 * element.y;
    }
    if (!(sum == 0.0))
    {
        return Range::Invalid;
    }
    return getBoxRange(path, userToDevice);
}

QPainterPath PDFDeviceGeometry::getDrawablePath(const QPainterPath& path, const QTransform& userToDevice)
{
    switch (getRange(path, userToDevice))
    {
        case Range::Drawable:
            return path;

        case Range::Large:
            return PDFDeviceGeometryHelper::getLimitedArea(path, userToDevice, LIMITED_COORDINATE);

        case Range::Invalid:
            break;
    }

    QPainterPath emptyPath;
    emptyPath.setFillRule(path.fillRule());
    return emptyPath;
}

QPainterPath PDFDeviceGeometry::getStrokeOutline(const QPainterPath& path, const QPen& pen, PDFReal penUnit) const
{
    if (penUnit != 1.0)
    {
        // The user space with the unit of the pen
        PDFDeviceGeometry geometry = *this;
        geometry.m_matrix = QTransform::fromScale(penUnit, penUnit) * m_matrix;
        geometry.m_minimumScale *= penUnit;
        geometry.m_maximumScale *= penUnit;
        return QTransform::fromScale(penUnit, penUnit).map(geometry.getStrokeOutline(QTransform::fromScale(1.0 / penUnit, 1.0 / penUnit).map(path), pen));
    }

    const Stroke stroke = getStroke(path, pen);
    if (stroke.pen.style() == Qt::NoPen || stroke.path.isEmpty() || !m_matrix.isInvertible())
    {
        return QPainterPath();
    }

    QPainterPathStroker stroker(stroke.pen);
    // Precision of the curves is in the space of the line, not in pixels
    const PDFReal scale = stroke.isUserSpace ? m_maximumScale : 1.0;
    stroker.setCurveThreshold(stroker.curveThreshold() / qMax(scale, PDFReal(1.0)));

    QPainterPath outline = stroker.createStroke(stroke.path);
    if (!stroke.isUserSpace)
    {
        outline = (stroke.matrix * m_matrix.inverted()).map(outline);
    }
    outline.setFillRule(Qt::WindingFill);
    return outline;
}

QPainterPath PDFDeviceGeometry::getFillArea(const QPainterPath& path) const
{
    const Fill fill = getFill(path);
    if (fill.thinPath.isEmpty())
    {
        return path;
    }
    if (fill.path.isEmpty())
    {
        return fill.thinPath;
    }
    return PDFPathBoolean::unite(fill.path, fill.thinPath);
}

PDFDeviceGeometry::Fill PDFDeviceGeometry::getFill(const QPainterPath& path, PDFReal minimumFillWidth) const
{
    using Helper = PDFDeviceGeometryHelper;

    Fill fill;
    fill.path = path;
    fill.thinPath.setFillRule(Qt::WindingFill);

    if (minimumFillWidth >= m_minimumWidth || !m_matrix.isInvertible() || !m_matrix.isAffine())
    {
        return fill;
    }

    struct ThinSubpath
    {
        Helper::Subpath subpath;
        QPointF center;                 // Center in the user space
        std::array<QPointF, 4> corners; // Corners of the rectangle in the user space
    };

    const QTransform deviceToUser = m_matrix.inverted();
    std::vector<ThinSubpath> thinSubpaths;
    std::vector<QPointF> points;
    const int elementCount = path.elementCount();
    int subpathCount = 0;
    for (int begin = 0; begin < elementCount;)
    {
        const Helper::Subpath subpath = Helper::getSubpath(path, begin);
        begin = subpath.end;
        if (subpath.end - subpath.begin < 2)
        {
            continue;
        }
        ++subpathCount;

        points.clear();
        for (int i = subpath.begin; i < subpath.end; ++i)
        {
            points.push_back(m_matrix.map(Helper::getPoint(path, i)));
        }

        const Helper::Extents extents = Helper::getExtents(points);
        const PDFReal width = extents.maxN - extents.minN;
        if (!(width < m_minimumWidth) || !std::isfinite(extents.maxU - extents.minU))
        {
            continue;
        }
        const PDFReal minimumWidth = width > Helper::ZERO_AREA_TOLERANCE * m_minimumWidth ? m_minimumWidth : m_zeroAreaWidth;

        const PDFReal centerU = 0.5 * (extents.minU + extents.maxU);
        const PDFReal centerN = 0.5 * (extents.minN + extents.maxN);
        const QPointF center = extents.u * centerU + extents.n * centerN;
        const QPointF halfU = extents.u * (0.5 * qMax(extents.maxU - extents.minU, minimumWidth));
        const QPointF halfN = extents.n * (0.5 * minimumWidth);

        ThinSubpath thinSubpath;
        thinSubpath.subpath = subpath;
        thinSubpath.center = deviceToUser.map(center);
        thinSubpath.corners = { deviceToUser.map(center - halfU - halfN), deviceToUser.map(center + halfU - halfN),
                                deviceToUser.map(center + halfU + halfN), deviceToUser.map(center - halfU + halfN) };
        thinSubpaths.push_back(thinSubpath);
    }

    if (thinSubpaths.empty())
    {
        return fill;
    }

    // The path without the thin subpaths
    QPainterPath thickPath;
    thickPath.setFillRule(path.fillRule());
    if (int(thinSubpaths.size()) < subpathCount)
    {
        auto itThin = thinSubpaths.cbegin();
        for (int i = 0; i < elementCount; ++i)
        {
            if (itThin != thinSubpaths.cend() && itThin->subpath.begin == i)
            {
                i = itThin->subpath.end - 1;
                ++itThin;
                continue;
            }
            Helper::addElement(&thickPath, path, &i);
        }

        // The thin subpaths inside of the others are the holes, or they change nothing: they stay
        const bool isTested = qint64(thickPath.elementCount()) * qint64(thinSubpaths.size()) <= Helper::MAXIMUM_HOLE_TEST_COUNT;
        const QRectF thickRect = thickPath.controlPointRect();
        const QPainterPath outerPath = thickPath;
        std::vector<ThinSubpath> widenedSubpaths;
        for (const ThinSubpath& thinSubpath : thinSubpaths)
        {
            if (thickRect.contains(thinSubpath.center) && (!isTested || outerPath.contains(thinSubpath.center)))
            {
                for (int i = thinSubpath.subpath.begin; i < thinSubpath.subpath.end; ++i)
                {
                    Helper::addElement(&thickPath, path, &i);
                }
            }
            else
            {
                widenedSubpaths.push_back(thinSubpath);
            }
        }
        if (widenedSubpaths.empty())
        {
            return fill;
        }
        thinSubpaths = std::move(widenedSubpaths);
    }

    fill.path = thickPath;
    for (const ThinSubpath& thinSubpath : thinSubpaths)
    {
        fill.thinPath.moveTo(thinSubpath.corners[0]);
        fill.thinPath.lineTo(thinSubpath.corners[1]);
        fill.thinPath.lineTo(thinSubpath.corners[2]);
        fill.thinPath.lineTo(thinSubpath.corners[3]);
        fill.thinPath.closeSubpath();
    }
    return fill;
}

PDFReal PDFDeviceGeometry::getMinimumSubpathWidth(const QPainterPath& path, const QTransform& matrix)
{
    using Helper = PDFDeviceGeometryHelper;

    if (const std::optional<PDFReal> rectangleWidth = Helper::getRectangleWidth(path, matrix))
    {
        return *rectangleWidth;
    }

    PDFReal minimumWidth = std::numeric_limits<PDFReal>::infinity();
    std::vector<QPointF> points;
    const int elementCount = path.elementCount();
    for (int begin = 0; begin < elementCount;)
    {
        const Helper::Subpath subpath = Helper::getSubpath(path, begin);
        begin = subpath.end;
        if (subpath.end - subpath.begin < 2)
        {
            continue;
        }

        points.clear();
        for (int i = subpath.begin; i < subpath.end; ++i)
        {
            points.push_back(matrix.map(Helper::getPoint(path, i)));
        }
        const Helper::Extents extents = Helper::getExtents(points);
        const PDFReal width = extents.maxN - extents.minN;
        minimumWidth = std::isfinite(width) ? qMin(minimumWidth, width) : 0.0;
    }
    return minimumWidth;
}

bool PDFDeviceGeometry::hasZeroLengthSubpath(const QPainterPath& path)
{
    using Helper = PDFDeviceGeometryHelper;

    const int elementCount = path.elementCount();
    for (int begin = 0; begin < elementCount;)
    {
        const Helper::Subpath subpath = Helper::getSubpath(path, begin);
        begin = subpath.end;
        if (subpath.end - subpath.begin >= 2 && Helper::isZeroLength(path, subpath))
        {
            return true;
        }
    }
    return false;
}

void PDFDeviceGeometry::addZeroLengthSegment(QPainterPath* path)
{
    if (path->elementCount() == 0)
    {
        return;
    }

    path->lineTo(getNearPoint(path->currentPosition()));
}

QPointF PDFDeviceGeometry::getNearPoint(const QPointF& point)
{
    return QPointF(point.x() + 0.5 * PDFDeviceGeometryHelper::getPointTolerance(point), point.y());
}

QRect PDFPainterHelper::drawBubble(QPainter* painter, QPoint point, QColor color, QString text, Qt::Alignment alignment)
{
    QFontMetrics fontMetrics = painter->fontMetrics();

    const int lineSpacing = fontMetrics.lineSpacing();
    const int bubbleHeight = lineSpacing* 2;
    const int bubbleWidth = lineSpacing + fontMetrics.horizontalAdvance(text);

    QRect rectangle(point, QSize(bubbleWidth, bubbleHeight));

    if (alignment.testFlag(Qt::AlignVCenter))
    {
        rectangle.translate(0, -rectangle.height() / 2);
    }
    else if (alignment.testFlag(Qt::AlignTop))
    {
        rectangle.translate(0, -rectangle.height());
    }

    if (alignment.testFlag(Qt::AlignHCenter))
    {
        rectangle.translate(-rectangle.width() / 2, 0);
    }
    else if (alignment.testFlag(Qt::AlignLeft))
    {
        rectangle.translate(-rectangle.width(), 0);
    }

    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QBrush(color));
    painter->drawRoundedRect(rectangle, rectangle.height() / 2, rectangle.height() / 2, Qt::AbsoluteSize);
    painter->setPen(Qt::black);
    painter->drawText(rectangle, Qt::AlignCenter, text);

    return rectangle;
}

PDFReal PDFPainterHelper::getPenUnit(PDFReal lineWidth)
{
    if (!(lineWidth >= PDFDeviceGeometryHelper::MAXIMUM_PEN_WIDTH) || !std::isfinite(lineWidth))
    {
        return 1.0;
    }

    // The width in the unit is from 512 to 1024
    int exponent = 0;
    std::frexp(lineWidth, &exponent);
    return std::ldexp(1.0, exponent - 10);
}

QPen PDFPainterHelper::createPenFromState(const PDFPageContentProcessorState* graphicState, double alpha)
{
    return createPenFromState(graphicState->getStrokeColor(), graphicState, alpha);
}

QPen PDFPainterHelper::createPenFromState(QColor color, const PDFPageContentProcessorState* graphicState, double alpha)
{
    // ISO 32000-2, 8.6.6.4: painting in the color space /None has no effect (the color is transparent)
    if (color.isValid() && color.alpha() > 0)
    {
        color.setAlphaF(qBound(0.0, alpha, 1.0));
        const PDFReal lineWidth = graphicState->getLineWidth();
        const PDFLineDashPattern& lineDashPattern = graphicState->getLineDashPattern();

        QPen pen(color);

        const PDFReal unit = getPenUnit(lineWidth);
        pen.setWidthF(lineWidth / unit);
        pen.setCapStyle(graphicState->getLineCapStyle());

        // 8.4.3.5: a miter over the limit is a bevel (Qt::MiterJoin clips the miter instead)
        const Qt::PenJoinStyle joinStyle = graphicState->getLineJoinStyle();
        pen.setJoinStyle(joinStyle == Qt::MiterJoin ? Qt::SvgMiterJoin : joinStyle);
        pen.setMiterLimit(graphicState->getMitterLimit());

        const std::vector<PDFReal>& dashArray = lineDashPattern.getDashArray();
        if (std::none_of(dashArray.cbegin(), dashArray.cend(), [](PDFReal length) { return length > 0.0; }))
        {
            pen.setStyle(Qt::SolidLine);
        }
        else
        {
            pen.setStyle(Qt::CustomDashLine);
            pen.setDashPattern(lineDashPattern.createForQPen(pen.widthF() * unit));
            pen.setDashOffset(lineDashPattern.createOffsetForQPen(pen.widthF() * unit));
        }

        return pen;
    }
    else
    {
        return QPen(Qt::NoPen);
    }
}

QBrush PDFPainterHelper::createBrushFromState(const PDFPageContentProcessorState* graphicState, double alpha)
{
    QColor color = graphicState->getFillColor();
    if (color.isValid() && color.alpha() > 0)
    {
        color.setAlphaF(qBound(0.0, alpha, 1.0));
        return QBrush(color, Qt::SolidPattern);
    }
    else
    {
        return QBrush(Qt::NoBrush);
    }
}

bool PDFPainterHelper::isPixelDevice(const QPaintDevice* device)
{
    if (!device)
    {
        return false;
    }

    switch (device->devType())
    {
        case QInternal::Widget:
        case QInternal::Pixmap:
        case QInternal::Image:
        case QInternal::Pbuffer:
        case QInternal::FramebufferObject:
        case QInternal::CustomRaster:
        case QInternal::PaintBuffer:
        case QInternal::OpenGL:
            return true;

        default:
            break;
    }

    return false;
}

bool PDFPainterHelper::isRectangle(const QPainterPath& path, QRectF* rectangle, PDFReal tolerance)
{
    const int elementCount = path.elementCount();
    if (elementCount < 4 || elementCount > 5)
    {
        return false;
    }

    std::array<QPointF, 5> points;
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (element.type != (i == 0 ? QPainterPath::MoveToElement : QPainterPath::LineToElement))
        {
            return false;
        }
        points[size_t(i)] = QPointF(element.x, element.y);
    }

    auto isEqual = [tolerance](PDFReal left, PDFReal right) { return std::abs(left - right) <= tolerance; };
    if (elementCount == 5 && !(isEqual(points[0].x(), points[4].x()) && isEqual(points[0].y(), points[4].y())))
    {
        return false;
    }

    const bool isFirstHorizontal = isEqual(points[0].y(), points[1].y()) && isEqual(points[1].x(), points[2].x()) && isEqual(points[2].y(), points[3].y()) && isEqual(points[3].x(), points[0].x());
    const bool isFirstVertical = isEqual(points[0].x(), points[1].x()) && isEqual(points[1].y(), points[2].y()) && isEqual(points[2].x(), points[3].x()) && isEqual(points[3].y(), points[0].y());
    if (!isFirstHorizontal && !isFirstVertical)
    {
        return false;
    }

    *rectangle = QRectF(points[0], points[2]).normalized();
    return true;
}

void PDFPainterHelper::intersectClip(QPainter* painter, const QPainterPath& path, bool isAntialiased)
{
    const QPaintEngine* paintEngine = painter->paintEngine();
    if (!painter->isActive() || !paintEngine)
    {
        return;
    }

    painter->setRenderHint(QPainter::Antialiasing, isAntialiased);

    const QTransform deviceTransform = painter->deviceTransform();
    const QPainterPath drawablePath = PDFDeviceGeometry::getDrawablePath(path, deviceTransform);
    if (drawablePath.isEmpty())
    {
        painter->setClipRect(QRectF(0.0, 0.0, 0.0, 0.0), Qt::IntersectClip);
        return;
    }

    // A clip, whose rows have the same first and last pixels, is a rectangle of whole pixels for QPainter, whatever is
    // their coverage, and a rectangle is rounded before. It matters only for a thin one, the others are left
    // as they are (they are fast).
    constexpr PDFReal MAXIMUM_THIN_WIDTH = 2.0;
    const int elementCount = drawablePath.elementCount();
    if (isAntialiased && elementCount >= 4 && elementCount <= 5 && paintEngine->type() == QPaintEngine::Raster && deviceTransform.isInvertible())
    {
        QRectF rectangle = deviceTransform.mapRect(drawablePath.controlPointRect());
        if (qMin(rectangle.width(), rectangle.height()) < MAXIMUM_THIN_WIDTH && isRectangle(deviceTransform.map(drawablePath), &rectangle, 1e-6))
        {
            intersectThinClip(painter, rectangle);
            return;
        }
    }

    painter->setClipPath(drawablePath, Qt::IntersectClip);
}

QRectF PDFPainterHelper::getVisibleDeviceArea(QPainter* painter)
{
    // The window of a widget can have an offset in its buffer
    const QTransform deviceTransform = painter->deviceTransform();
    const QTransform worldTransform = painter->worldTransform();
    painter->setWorldTransform(QTransform());
    const QTransform windowToDevice = painter->deviceTransform();
    painter->setWorldTransform(worldTransform);
    QRectF area = windowToDevice.mapRect(QRectF(painter->window()));
    if (painter->hasClipping())
    {
        const QRectF clipArea = deviceTransform.mapRect(painter->clipBoundingRect());
        area = clipArea.isValid() ? area.intersected(clipArea) : QRectF();
    }
    return area;
}

void PDFPainterHelper::intersectThinClip(QPainter* painter, const QRectF& deviceRectangle)
{
    // The matrices are not exact, a side at the edge of a pixel must not reach to the next one
    constexpr PDFReal TOLERANCE = 1e-6;
    auto getPixels = [](PDFReal minimum, PDFReal maximum) { return std::pair(std::floor(minimum + TOLERANCE), std::ceil(maximum - TOLERANCE)); };

    // The part of the visible pixels covered by the rectangle, in the direction of its shorter side (across) and the longer one (along)
    struct Side
    {
        PDFReal minimum = 0.0;
        PDFReal maximum = 0.0;
        PDFReal firstPixel = 0.0;
        PDFReal endPixel = 0.0;

        PDFReal getCoverage(PDFReal pixel) const { return qBound(0.0, qMin(maximum, pixel + 1.0) - qMax(minimum, pixel), 1.0); }

        /// The mean of the coverages of the visible pixels
        PDFReal getMeanCoverage() const { return qBound(0.0, (qMin(maximum, endPixel) - qMax(minimum, firstPixel)) / (endPixel - firstPixel), 1.0); }
    };

    const QRectF visibleArea = getVisibleDeviceArea(painter);
    auto createSide = [&getPixels](PDFReal minimum, PDFReal maximum, PDFReal visibleMinimum, PDFReal visibleMaximum)
    {
        const auto [firstPixel, endPixel] = getPixels(minimum, maximum);
        const auto [firstVisiblePixel, endVisiblePixel] = getPixels(visibleMinimum, visibleMaximum);
        return Side{ minimum, maximum, qMax(firstPixel, firstVisiblePixel), qMin(endPixel, endVisiblePixel) };
    };
    const Side horizontal = createSide(deviceRectangle.left(), deviceRectangle.right(), visibleArea.left(), visibleArea.right());
    const Side vertical = createSide(deviceRectangle.top(), deviceRectangle.bottom(), visibleArea.top(), visibleArea.bottom());
    if (!visibleArea.isValid() || !(horizontal.firstPixel < horizontal.endPixel) || !(vertical.firstPixel < vertical.endPixel))
    {
        // Nothing is visible
        painter->setClipRect(QRectF(0.0, 0.0, 0.0, 0.0), Qt::IntersectClip);
        return;
    }

    const bool isRow = deviceRectangle.height() <= deviceRectangle.width();
    const Side& across = isRow ? vertical : horizontal;
    Side along = isRow ? horizontal : vertical;

    // The coverages across are nearly always the same: the thin clip is in one pixel
    constexpr PDFReal COVERAGE_TOLERANCE = 1.0 / 32.0;
    PDFReal minimumCoverage = 1.0;
    PDFReal maximumCoverage = 0.0;
    for (PDFReal pixel = across.firstPixel; pixel < across.endPixel; pixel += 1.0)
    {
        minimumCoverage = qMin(minimumCoverage, across.getCoverage(pixel));
        maximumCoverage = qMax(maximumCoverage, across.getCoverage(pixel));
    }

    const QTransform deviceToUser = painter->deviceTransform().inverted();
    const bool isShort = along.maximum - along.minimum < 2.0;
    if (isShort || maximumCoverage - minimumCoverage <= COVERAGE_TOLERANCE)
    {
        // Whole pixels, whose coverage is in the opacity. It holds for any clip inside of this one.
        PDFReal coverage = across.getMeanCoverage();
        if (isShort)
        {
            coverage *= along.getMeanCoverage();
        }
        else
        {
            // The ends are rounded as those of any other rectangle
            along.firstPixel = qMax(along.firstPixel, std::round(along.minimum));
            along.endPixel = qMin(along.endPixel, std::round(along.maximum));
        }

        const Side& left = isRow ? along : across;
        const Side& top = isRow ? across : along;
        QPainterPath pixels;
        pixels.addRect(QRectF(QPointF(left.firstPixel, top.firstPixel), QPointF(left.endPixel, top.endPixel)));
        painter->setClipPath(deviceToUser.map(pixels), Qt::IntersectClip);
        painter->setOpacity(painter->opacity() * coverage);
        return;
    }

    if (!isRow)
    {
        // The pixels of each row have different coverages, so it is not a rectangle for QPainter. One more point: a path
        // of a rectangle is rounded to whole pixels before.
        QPolygonF polygon;
        polygon << deviceRectangle.topLeft() << deviceRectangle.topRight() << QPointF(deviceRectangle.right(), deviceRectangle.center().y()) << deviceRectangle.bottomRight() << deviceRectangle.bottomLeft();
        QPainterPath thinPath;
        thinPath.addPolygon(polygon);
        thinPath.closeSubpath();
        painter->setClipPath(deviceToUser.map(thinPath), Qt::IntersectClip);
        return;
    }

    // Two rows of different coverages. Every second pixel gets a notch, which takes two steps of 255 of its coverage, so no
    // part of the rows, also of a clip inside of this one, is a rectangle for QPainter.
    constexpr PDFReal NOTCH_WIDTH = 0.125;
    constexpr PDFReal NOTCH_HEIGHT = 0.0625;
    QPolygonF polygon;
    const PDFReal left = qMax(along.minimum, along.firstPixel);
    const PDFReal right = qMin(along.maximum, along.endPixel);
    auto addEdge = [&](PDFReal edge, PDFReal inside, bool isForward)
    {
        polygon << QPointF(isForward ? left : right, edge);
        const int count = int((right - left) / 2.0);
        for (int i = 0; i < count; ++i)
        {
            const PDFReal middle = std::floor(left) + 2.0 * (isForward ? i : count - 1 - i) + 1.5;
            const PDFReal half = (isForward ? 0.5 : -0.5) * NOTCH_WIDTH;
            polygon << QPointF(middle - half, edge) << QPointF(middle - half, inside) << QPointF(middle + half, inside) << QPointF(middle + half, edge);
        }
        polygon << QPointF(isForward ? right : left, edge);
    };
    addEdge(across.minimum, across.minimum + NOTCH_HEIGHT, true);
    addEdge(across.maximum, across.maximum - NOTCH_HEIGHT, false);

    QPainterPath notchedPath;
    notchedPath.setFillRule(Qt::WindingFill);
    notchedPath.addPolygon(polygon);
    notchedPath.closeSubpath();
    painter->setClipPath(deviceToUser.map(notchedPath), Qt::IntersectClip);
}

QImage PDFPainterHelper::getImageWithAlpha(const QImage& image, PDFReal alpha)
{
    const int alphaValue = qRound(qBound(0.0, alpha, 1.0) * 255.0);
    if (image.isNull() || alphaValue == 255)
    {
        return image;
    }

    // An existing alpha channel (the mask of the image) is multiplied by the new one
    QImage alphaChannel(image.size(), QImage::Format_Alpha8);
    alphaChannel.fill(uint(alphaValue));

    QImage imageWithAlpha = image;
    imageWithAlpha.setAlphaChannel(alphaChannel);
    return imageWithAlpha;
}

bool PDFPainterHelper::prepareImage(QImage* image, QTransform* unitToUser, const QTransform& userToDevice, const QRectF& visibleArea)
{
    if (image->isNull())
    {
        return false;
    }

    const QTransform unitToDevice = *unitToUser * userToDevice;
    switch (PDFDeviceGeometry::getRange(unitToDevice.mapRect(QRectF(0.0, 0.0, 1.0, 1.0))))
    {
        case PDFDeviceGeometry::Range::Drawable:
            return true;

        case PDFDeviceGeometry::Range::Large:
            break;

        case PDFDeviceGeometry::Range::Invalid:
            return false;
    }

    bool isInvertible = false;
    const QTransform deviceToUnit = unitToDevice.inverted(&isInvertible);
    if (!isInvertible || !visibleArea.isValid())
    {
        return false;
    }

    // The samples in the visible area and those beside them
    const PDFReal width = image->width();
    const PDFReal height = image->height();
    const QRectF samples = (deviceToUnit * QTransform(width, 0.0, 0.0, -height, 0.0, height)).mapRect(visibleArea).adjusted(-1.0, -1.0, 1.0, 1.0).intersected(QRectF(image->rect()));
    const QRect part = samples.toAlignedRect();
    if (!samples.isValid() || part.isEmpty())
    {
        return false;
    }

    if (part != image->rect())
    {
        *image = image->copy(part);
        *unitToUser = QTransform(part.width() / width, 0.0, 0.0, part.height() / height, part.left() / width, 1.0 - (part.top() + part.height()) / height) * *unitToUser;
    }

    // The samples of a hostile document can be larger than the numbers of the paint engines
    return PDFDeviceGeometry::getRange((*unitToUser * userToDevice).mapRect(QRectF(0.0, 0.0, 1.0, 1.0))) == PDFDeviceGeometry::Range::Drawable;
}

void PDFPainterHelper::drawPath(QPainter* painter, const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth, PDFReal penUnit)
{
    if (penUnit != 1.0)
    {
        PDFPainterStateGuard guard(painter);
        painter->setWorldTransform(QTransform::fromScale(penUnit, penUnit), true);
        drawPath(painter, QTransform::fromScale(1.0 / penUnit, 1.0 / penUnit).map(path), pen, brush, isText, minimumFillWidth);
        return;
    }

    const bool isFilled = brush.style() != Qt::NoBrush;
    const bool isStroked = pen.style() != Qt::NoPen;

    const QTransform deviceTransform = painter->deviceTransform();
    const PDFDeviceGeometry::Range range = PDFDeviceGeometry::getBoxRange(path, deviceTransform);
    if (range == PDFDeviceGeometry::Range::Invalid)
    {
        return;
    }

    if (!isPixelDevice(painter->device()))
    {
        painter->setPen(pen);
        painter->setBrush(brush);
        painter->drawPath(path);
        return;
    }

    QPainterPath limitedPath;
    if (isFilled && range == PDFDeviceGeometry::Range::Large)
    {
        limitedPath = PDFDeviceGeometry::getDrawablePath(path, deviceTransform);
    }
    const QPainterPath& filledPath = range == PDFDeviceGeometry::Range::Large ? limitedPath : path;
    if (isFilled && isText && !isStroked)
    {
        // The most common case: a glyph
        painter->setPen(Qt::NoPen);
        painter->setBrush(brush);
        painter->drawPath(filledPath);
        return;
    }

    const PDFDeviceGeometry geometry(deviceTransform);
    PDFDeviceGeometry::Fill fill;
    if (isFilled)
    {
        fill = isText ? PDFDeviceGeometry::Fill{ filledPath, QPainterPath() } : geometry.getFill(filledPath, minimumFillWidth);
        if (!fill.thinPath.isEmpty())
        {
            painter->setPen(Qt::NoPen);
            painter->setBrush(brush);
            painter->drawPath(fill.thinPath);
        }
    }

    PDFDeviceGeometry::Stroke stroke;
    if (isStroked)
    {
        // The stroke of a filled object keeps its width
        stroke = isFilled ? PDFDeviceGeometry(deviceTransform, 1.0, false).getStroke(path, pen) : geometry.getStroke(path, pen);
        if (isFilled && stroke.pen.style() != Qt::NoPen && stroke.isUserSpace && fill.thinPath.isEmpty() && range == PDFDeviceGeometry::Range::Drawable && stroke.path == path)
        {
            // The path and the line are the same
            painter->setPen(stroke.pen);
            painter->setBrush(brush);
            painter->drawPath(path);
            return;
        }
    }

    if (isFilled && !fill.path.isEmpty())
    {
        painter->setPen(Qt::NoPen);
        painter->setBrush(brush);
        painter->drawPath(fill.path);
    }

    if (isStroked && !stroke.path.isEmpty() && stroke.pen.style() != Qt::NoPen)
    {
        painter->setPen(stroke.pen);
        painter->setBrush(Qt::NoBrush);

        if (stroke.isUserSpace)
        {
            painter->drawPath(stroke.path);
        }
        else
        {
            // The device can have a transform of its own (a device pixel ratio), which is applied after the
            // world transform
            PDFPainterStateGuard guard(painter);
            painter->setWorldTransform(QTransform());
            painter->setWorldTransform(stroke.matrix * painter->deviceTransform().inverted());
            painter->drawPath(stroke.path);
        }
    }
}

}   // namespace pdf
