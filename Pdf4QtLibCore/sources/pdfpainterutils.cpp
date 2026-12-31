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

    /// The dashes of a line, which has too many of them, are created up to this distance from the origin of the device. A picture of QPainter has
    /// 32767 pixels at most, and a vector device can be larger.
    static constexpr PDFReal MAXIMUM_DASHED_COORDINATE = 65536.0;

    /// Curves are divided more coarsely farther from the origin of the device
    static constexpr PDFReal MAXIMUM_PIXEL_COUNT = 32768.0;

    /// Largest pen in pixels, whose outline is computed (the coordinates in pixels are not exact for larger ones)
    static constexpr PDFReal MAXIMUM_OUTLINED_PEN = 1.0e14;

    /// QPen::setWidthF refuses this width and larger ones
    static constexpr PDFReal MAXIMUM_PEN_WIDTH = 32768.0;

    using Points = std::vector<QPointF>;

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

    static bool hasCurve(const QPainterPath& path)
    {
        const int elementCount = path.elementCount();
        for (int i = 0; i < elementCount; ++i)
        {
            if (path.elementAt(i).isCurveTo())
            {
                return true;
            }
        }
        return false;
    }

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

        std::vector<PDFReal> ends;      ///< The ends of the items in the pattern

        /// Moves the beginning by a length of the line
        void move(PDFReal length);
    };

    static Dashes getDashes(const QPen& pen);

    /// Returns an estimate of the number of the dashes of the whole path (a curve has the length of its control polygon)
    static PDFReal getDashCount(const QPainterPath& path, const Dashes& dashes);

    /// The path is one rectangle, or a parallelogram, of the usual order of its points. Returns its width along n of
    /// the rule of the fill, without the general computation (the most common path of a page).
    static std::optional<PDFReal> getRectangleWidth(const QPainterPath& path, const QTransform& matrix);

    /// Divides a line into dashes
    /// \param points Points of the line in the user space
    /// \param isClosed Is the line closed?
    /// \param dashes Dash pattern (not empty)
    /// \param pointDashLength Length of the dash, which stands for a dash of zero length; 0 = it has no caps, so it is left out
    /// \param firstPosition Position of the first point (PDFDeviceGeometry::Stroke::positions), the others are in steps of 1; nullopt = not needed
    /// \param addDash Function, which gets the points of a dash and the information, that it is a closed line
    template<typename Function>
    static void divide(const Points& points, bool isClosed, const Dashes& dashes, PDFReal pointDashLength, std::optional<PDFReal> firstPosition, Function addDash);

    /// Returns the square from -limit to limit
    static QRectF getSquare(PDFReal limit) { return QRectF(QPointF(-limit, -limit), QPointF(limit, limit)); }

    /// Returns the area of the path cut by the rectangle, in the device, with the same fill rule
    static QPainterPath cutArea(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle);

    /// Part of a line inside of a rectangle
    struct LinePart
    {
        Points points;                  ///< Points in the user space
        PDFReal start = 0.0;            ///< Length of the line before the part in the user space
    };

    /// Returns the parts of a line of one subpath inside of the rectangle in the device
    /// \param[out] isWhole Is the line whole inside of the rectangle?
    static std::vector<LinePart> cutLine(const QPainterPath& path, const Subpath& subpath, const QTransform& userToDevice, const QRectF& rectangle, bool* isWhole);

    /// Returns the parts of all the subpaths inside of the rectangle in the device as a path in the user space. A closed line, which
    /// is whole there, stays closed.
    static QPainterPath cutLines(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle);

private:
    using Curve = std::array<QPointF, 4>;

    /// Most lines, to which a curve is divided
    static constexpr int MAXIMUM_CURVE_LINES = 65536;

    /// Divides a curve in the device into lines. It is divided near of the rectangle only: a part, whose control points are all beyond
    /// one side of the rectangle, is one line. (QBezier divides a curve to a limited number of lines, whatever is its size.)
    /// \param curve Curve
    /// \param rectangle Rectangle
    /// \param addLine Function, which gets the part of the curve replaced by a line, and the information, that it is outside of the rectangle
    template<typename Function>
    static void divideCurve(const Curve& curve, const QRectF& rectangle, Function addLine);

    /// Returns two halves of a curve
    static std::pair<Curve, Curve> halveCurve(const Curve& curve);

    static PDFReal getCurveLength(const Curve& curve, int depth = 0);

    /// Side of a rectangle: the coordinate times the sign is at most the limit
    struct Side
    {
        bool isVertical = false;    ///< The coordinate is y
        PDFReal sign = 1.0;
        PDFReal limit = 0.0;

        PDFReal getValue(const QPointF& point) const { return sign * (isVertical ? point.y() : point.x()); }
        bool isInside(const QPointF& point) const { return getValue(point) <= limit; }

        /// Returns the point of the segment at the side. Its coordinate is exact, a sum of large numbers would not have it.
        QPointF getPoint(const QPointF& start, const QPointF& end) const;
    };

    static std::array<Side, 4> getSides(const QRectF& rectangle)
    {
        return { Side{ false, -1.0, -rectangle.left() }, Side{ false, 1.0, rectangle.right() }, Side{ true, -1.0, -rectangle.top() }, Side{ true, 1.0, rectangle.bottom() } };
    }

    /// Leaves the part of a segment inside of the rectangle, returns false, if there is none
    static bool cutSegment(QLineF* segment, const QRectF& rectangle);
};

QPointF PDFDeviceGeometryHelper::Side::getPoint(const QPointF& start, const QPointF& end) const
{
    const PDFReal startValue = getValue(start);
    QPointF point = start + (end - start) * ((limit - startValue) / (getValue(end) - startValue));
    (isVertical ? point.ry() : point.rx()) = sign * limit;
    return point;
}

bool PDFDeviceGeometryHelper::cutSegment(QLineF* segment, const QRectF& rectangle)
{
    for (const Side& side : getSides(rectangle))
    {
        const bool isStartInside = side.isInside(segment->p1());
        const bool isEndInside = side.isInside(segment->p2());
        if (!isStartInside && !isEndInside)
        {
            return false;
        }
        if (isStartInside != isEndInside)
        {
            const QPointF point = side.getPoint(segment->p1(), segment->p2());
            *segment = isEndInside ? QLineF(point, segment->p2()) : QLineF(segment->p1(), point);
        }
    }
    return true;
}

std::pair<PDFDeviceGeometryHelper::Curve, PDFDeviceGeometryHelper::Curve> PDFDeviceGeometryHelper::halveCurve(const Curve& curve)
{
    const QPointF a = (curve[0] + curve[1]) * 0.5;
    const QPointF b = (curve[1] + curve[2]) * 0.5;
    const QPointF c = (curve[2] + curve[3]) * 0.5;
    const QPointF d = (a + b) * 0.5;
    const QPointF e = (b + c) * 0.5;
    const QPointF middle = (d + e) * 0.5;
    return std::pair(Curve{ curve[0], a, d, middle }, Curve{ middle, e, c, curve[3] });
}

PDFReal PDFDeviceGeometryHelper::getCurveLength(const Curve& curve, int depth)
{
    // The mean of the line and of the control polygon is much more exact than each of them
    constexpr PDFReal PRECISION = 1e-3;
    constexpr int MAXIMUM_DEPTH = 10;
    const PDFReal lineLength = QLineF(curve[0], curve[3]).length();
    const PDFReal polygonLength = QLineF(curve[0], curve[1]).length() + QLineF(curve[1], curve[2]).length() + QLineF(curve[2], curve[3]).length();
    if (!(polygonLength - lineLength > PRECISION * polygonLength) || depth >= MAXIMUM_DEPTH)
    {
        return 0.5 * (lineLength + polygonLength);
    }

    const auto [first, second] = halveCurve(curve);
    return getCurveLength(first, depth + 1) + getCurveLength(second, depth + 1);
}

template<typename Function>
void PDFDeviceGeometryHelper::divideCurve(const Curve& curve, const QRectF& rectangle, Function addLine)
{
    // Largest distance of the curve from its line in pixels, in a picture and far from it, and relatively to the coordinates, which are not exact
    constexpr PDFReal FLATNESS = 0.05;
    constexpr PDFReal FAR_FLATNESS = 1.0;
    constexpr PDFReal PRECISION = 1e-14;
    constexpr int MAXIMUM_DEPTH = 100;

    PDFReal largest = 0.0;
    for (const QPointF& point : curve)
    {
        largest = qMax(largest, qMax(std::abs(point.x()), std::abs(point.y())));
    }
    const PDFReal minimumFlatness = largest * PRECISION;
    const std::array<Side, 4> sides = getSides(rectangle);
    const std::array<Side, 4> pictureSides = getSides(getSquare(MAXIMUM_PIXEL_COUNT));
    auto isOutsideOf = [](const Curve& part, const std::array<Side, 4>& rectangleSides)
    {
        return std::any_of(rectangleSides.cbegin(), rectangleSides.cend(), [&part](const Side& side) { return std::none_of(part.cbegin(), part.cend(), [&side](const QPointF& point) { return side.isInside(point); }); });
    };

    std::vector<std::pair<Curve, int>> parts = { std::pair(curve, 0) };
    for (int lineCount = 0; !parts.empty();)
    {
        const auto [part, depth] = parts.back();
        parts.pop_back();

        // The control points of a line are its thirds, a curve is not farther from its line than they are from the thirds
        const QPointF third = (part[3] - part[0]) / 3.0;
        const QPointF first = part[1] - part[0] - third;
        const QPointF second = part[2] - part[3] + third;
        const PDFReal flatness = qMax(isOutsideOf(part, pictureSides) ? FAR_FLATNESS : FLATNESS, minimumFlatness);
        const bool isFlat = qMax(std::hypot(first.x(), first.y()), std::hypot(second.x(), second.y())) <= flatness;
        const bool isOutside = isOutsideOf(part, sides);
        if (isFlat || isOutside || depth >= MAXIMUM_DEPTH || lineCount >= MAXIMUM_CURVE_LINES)
        {
            addLine(part, isOutside);
            ++lineCount;
            continue;
        }

        const auto [firstHalf, secondHalf] = halveCurve(part);
        parts.emplace_back(secondHalf, depth + 1);
        parts.emplace_back(firstHalf, depth + 1);
    }
}

QPainterPath PDFDeviceGeometryHelper::cutArea(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle)
{
    QPainterPath result;
    result.setFillRule(path.fillRule());

    const std::array<Side, 4> sides = getSides(rectangle);
    const int elementCount = path.elementCount();
    for (int begin = 0; begin < elementCount;)
    {
        const Subpath subpath = getSubpath(path, begin);
        begin = subpath.end;

        Points polygon;
        for (int i = subpath.begin; i < subpath.end; ++i)
        {
            const QPointF point = userToDevice.map(getPoint(path, i));
            if (path.elementAt(i).isCurveTo() && i + 2 < subpath.end)
            {
                const Curve curve = { polygon.back(), point, userToDevice.map(getPoint(path, i + 1)), userToDevice.map(getPoint(path, i + 2)) };
                divideCurve(curve, rectangle, [&polygon](const Curve& part, bool) { polygon.push_back(part[3]); });
                i += 2;
            }
            else
            {
                polygon.push_back(point);
            }
        }

        // The closed polygon is cut by one side after another
        for (const Side& side : sides)
        {
            Points cutPolygon;
            for (size_t i = 0; i < polygon.size(); ++i)
            {
                const QPointF& previous = polygon[i > 0 ? i - 1 : polygon.size() - 1];
                const QPointF& current = polygon[i];
                if (side.isInside(previous) != side.isInside(current))
                {
                    cutPolygon.push_back(side.getPoint(previous, current));
                }
                if (side.isInside(current))
                {
                    cutPolygon.push_back(current);
                }
            }
            polygon = std::move(cutPolygon);
        }

        if (polygon.size() >= 3)
        {
            result.moveTo(polygon.front());
            std::for_each(std::next(polygon.cbegin()), polygon.cend(), [&result](const QPointF& point) { result.lineTo(point); });
            result.closeSubpath();
        }
    }
    return result;
}

std::vector<PDFDeviceGeometryHelper::LinePart> PDFDeviceGeometryHelper::cutLine(const QPainterPath& path, const Subpath& subpath, const QTransform& userToDevice, const QRectF& rectangle, bool* isWhole)
{
    *isWhole = true;
    std::vector<LinePart> parts;
    bool isInvertible = false;
    const QTransform deviceToUser = userToDevice.inverted(&isInvertible);
    if (!isInvertible)
    {
        return parts;
    }

    PDFReal length = 0.0;
    bool isOpen = false;    // Does the last part end by the end of the last segment?
    auto addSegment = [&](const QPointF& start, const QPointF& end, PDFReal segmentLength)
    {
        QLineF segment(start, end);
        if (cutSegment(&segment, rectangle))
        {
            const QPointF first = deviceToUser.map(segment.p1());
            if (!isOpen || segment.p1() != start)
            {
                parts.push_back(LinePart{ { first }, length + QLineF(deviceToUser.map(start), first).length() });
            }
            parts.back().points.push_back(deviceToUser.map(segment.p2()));
            isOpen = segment.p2() == end;
            *isWhole = *isWhole && isOpen && segment.p1() == start;
        }
        else
        {
            isOpen = false;
            *isWhole = false;
        }
        length += segmentLength;
    };

    QPointF current = userToDevice.map(getPoint(path, subpath.begin));
    for (int i = subpath.begin + 1; i < subpath.end; ++i)
    {
        const QPointF point = userToDevice.map(getPoint(path, i));
        if (path.elementAt(i).isCurveTo() && i + 2 < subpath.end)
        {
            const Curve curve = { current, point, userToDevice.map(getPoint(path, i + 1)), userToDevice.map(getPoint(path, i + 2)) };
            divideCurve(curve, rectangle, [&](const Curve& part, bool isOutside)
            {
                // A line outside of the rectangle has the length of its curve
                const Curve userPart = { deviceToUser.map(part[0]), deviceToUser.map(part[1]), deviceToUser.map(part[2]), deviceToUser.map(part[3]) };
                addSegment(part[0], part[3], isOutside ? getCurveLength(userPart) : QLineF(userPart[0], userPart[3]).length());
            });
            i += 2;
            current = curve[3];
        }
        else
        {
            addSegment(current, point, QLineF(getPoint(path, i - 1), getPoint(path, i)).length());
            current = point;
        }
    }
    return parts;
}

QPainterPath PDFDeviceGeometryHelper::cutLines(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle)
{
    QPainterPath result;
    const int elementCount = path.elementCount();
    for (int begin = 0; begin < elementCount;)
    {
        const Subpath subpath = getSubpath(path, begin);
        begin = subpath.end;

        bool isWhole = false;
        std::vector<LinePart> parts = cutLine(path, subpath, userToDevice, rectangle, &isWhole);
        const bool isClosed = subpath.end - subpath.begin > 2 && getPoint(path, subpath.begin) == getPoint(path, subpath.end - 1);
        if (isClosed && parts.size() > 1 && rectangle.contains(userToDevice.map(getPoint(path, subpath.begin))))
        {
            // The line is not cut at its first point
            LinePart& last = parts.back();
            last.points.insert(last.points.end(), std::next(parts.front().points.cbegin()), parts.front().points.cend());
            parts.front() = std::move(last);
            parts.pop_back();
        }
        for (const LinePart& part : parts)
        {
            result.moveTo(part.points.front());
            std::for_each(std::next(part.points.cbegin()), part.points.cend(), [&result](const QPointF& point) { result.lineTo(point); });
        }
        if (isClosed && isWhole && !parts.empty())
        {
            result.closeSubpath();
        }
    }
    return result;
}

void PDFDeviceGeometryHelper::Dashes::move(PDFReal length)
{
    const PDFReal position = std::fmod(phase + length, patternLength);
    const auto it = std::upper_bound(ends.cbegin(), ends.cend(), position);
    startIndex = it != ends.cend() ? size_t(std::distance(ends.cbegin(), it)) : 0;
    startRemaining = it != ends.cend() ? *it - position : lengths.front();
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
    dashes.ends.resize(dashes.lengths.size());
    std::partial_sum(dashes.lengths.cbegin(), dashes.lengths.cend(), dashes.ends.begin());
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
void PDFDeviceGeometryHelper::divide(const Points& points, bool isClosed, const Dashes& dashes, PDFReal pointDashLength, std::optional<PDFReal> firstPosition, Function addDash)
{
    size_t index = dashes.startIndex;
    PDFReal remaining = dashes.startRemaining;

    const bool isStartingByDash = index % 2 == 0;
    bool isDashInterrupted = false;     // Has a gap been reached?
    Points firstDash;                   // The first dash of a closed line, it can be joined with the last one
    std::vector<PDFReal> firstPositions;
    Points dash;
    std::vector<PDFReal> positions;     // Of the points of the dash
    auto addDashPoint = [&dash, &positions, &firstPosition](const QPointF& point, size_t line, PDFReal part)
    {
        dash.push_back(point);
        if (firstPosition)
        {
            positions.push_back(*firstPosition + PDFReal(line) + part);
        }
    };
    if (isStartingByDash)
    {
        addDashPoint(points.front(), 0, 0.0);
    }

    auto finishDash = [&](const QPointF& direction)
    {
        if (dash.size() < 2 || std::all_of(dash.cbegin(), dash.cend(), [&dash](const QPointF& point) { return point == dash.front(); }))
        {
            if (!(pointDashLength > 0.0))
            {
                dash.clear();
                positions.clear();
                isDashInterrupted = true;
                return;
            }

            // A dash of zero length: a short segment in the direction of the line, centered at its point
            const QPointF center = dash.front();
            const QPointF half = direction * (0.5 * pointDashLength);
            dash = { center - half, center + half };
            if (firstPosition)
            {
                positions = { positions.front(), positions.front() };
            }
        }

        if (isClosed && isStartingByDash && !isDashInterrupted)
        {
            firstDash = std::move(dash);
            firstPositions = std::move(positions);
        }
        else
        {
            addDash(dash, positions, false);
        }
        dash.clear();
        positions.clear();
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
                addDashPoint(point, i, position / length);
                finishDash(direction);
            }
            index = (index + 1) % dashes.lengths.size();
            remaining = dashes.lengths[index];
            if (index % 2 == 0)
            {
                addDashPoint(point, i, position / length);
            }
        }

        remaining -= length - position;
        if (index % 2 == 0)
        {
            addDashPoint(points[i + 1], i + 1, 0.0);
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
                addDash(dash, positions, true);
                return;
            }

            // ISO 32000-2, 8.4.3.4: the dashes at the end and at the beginning of a closed line are joined
            if (!firstDash.empty())
            {
                dash.insert(dash.end(), std::next(firstDash.cbegin()), firstDash.cend());
                if (firstPosition)
                {
                    positions.insert(positions.end(), std::next(firstPositions.cbegin()), firstPositions.cend());
                }
            }
            addDash(dash, positions, false);
            return;
        }

        addDash(dash, positions, false);
    }

    if (!firstDash.empty())
    {
        addDash(firstDash, firstPositions, false);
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

PDFDeviceGeometry::Stroke PDFDeviceGeometry::getStroke(const QPainterPath& path, const QPen& pen, bool hasPositions) const
{
    return createStroke(path, pen, MAXIMUM_COORDINATE, hasPositions);
}

PDFDeviceGeometry::Stroke PDFDeviceGeometry::getPenSpace(const QPen& pen) const
{
    using Helper = PDFDeviceGeometryHelper;

    Stroke stroke;
    stroke.matrix = m_matrix;
    stroke.pen = pen;
    stroke.pen.setStyle(pen.style() == Qt::NoPen ? Qt::NoPen : Qt::SolidLine);

    const PDFReal width = pen.widthF();
    const PDFReal minimumWidth = width > 0.0 ? m_minimumWidth : m_hairlineWidth;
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
    return stroke;
}

PDFDeviceGeometry::Stroke PDFDeviceGeometry::createStroke(const QPainterPath& path, const QPen& pen, PDFReal maximumPenSize, bool hasPositions) const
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
    if (!(penSize <= maximumPenSize) || range == Range::Invalid || !std::isfinite(m_maximumScale) || !(m_maximumScale > 0.0) || !m_matrix.isAffine())
    {
        stroke.pen.setStyle(Qt::NoPen);
        return stroke;
    }

    // 1) The space of the center line
    stroke = getPenSpace(pen);

    // 2) The center line. The dashes, which are too many, are too short to be seen: the line is solid. Only the dashes near of the device
    // are created, a long line has them too.
    QRectF dashedArea;
    if (!dashes.lengths.empty() && !(Helper::getDashCount(path, dashes) <= Helper::MAXIMUM_DASH_COUNT))
    {
        dashedArea = Helper::getSquare(Helper::MAXIMUM_DASHED_COORDINATE + penSize);
        if (dashedArea.contains(m_matrix.mapRect(path.controlPointRect())) || !(Helper::getDashCount(Helper::cutLines(path, m_matrix, dashedArea), dashes) <= Helper::MAXIMUM_DASH_COUNT))
        {
            dashes = Helper::Dashes();
        }
    }
    const bool hasZeroLength = hasZeroLengthSubpath(path);
    if (dashes.lengths.empty() && !hasZeroLength)
    {
        stroke.path = stroke.isUserSpace ? path : (m_matrix * stroke.matrix.inverted()).map(path);
        limitStroke(&stroke);
        return stroke;
    }

    const bool isRoundCap = pen.capStyle() == Qt::RoundCap;
    const QTransform userToStroke = stroke.isUserSpace ? QTransform() : m_matrix * stroke.matrix.inverted();
    const PDFReal strokeWidth = stroke.pen.widthF();
    const PDFReal pointLength = strokeWidth * Helper::POINT_DASH_LENGTH;

    // The curves are divided in the scale of the device, the lengths are measured in the user space
    const PDFReal flattenScale = Helper::CURVE_PRECISION * m_maximumScale;
    const QTransform userToFlatten = QTransform::fromScale(flattenScale, flattenScale);

    constexpr PDFReal UNKNOWN_POSITION = std::numeric_limits<PDFReal>::quiet_NaN();
    auto getFirstPosition = [hasPositions](PDFReal position) { return hasPositions ? std::make_optional(position) : std::nullopt; };
    auto addLine = [&stroke, &userToStroke](const std::vector<QPointF>& points, const std::vector<PDFReal>& positions, bool isClosed)
    {
        // There are no positions, if they are not needed. A line to the current point is not added to the path.
        auto addPosition = [&stroke, &positions](size_t index)
        {
            if (index < positions.size() && stroke.positions.size() < size_t(stroke.path.elementCount()))
            {
                stroke.positions.push_back(positions[index]);
            }
        };
        stroke.path.moveTo(userToStroke.map(points.front()));
        addPosition(0);
        for (size_t i = 1; i < points.size(); ++i)
        {
            stroke.path.lineTo(userToStroke.map(points[i]));
            addPosition(i);
        }
        if (isClosed)
        {
            stroke.path.closeSubpath();
            addPosition(0);
        }
    };

    // A whole subpath, whose elements are the same ones
    auto addSubpath = [&stroke, &userToStroke, hasPositions](const QPainterPath& line, int firstElement)
    {
        stroke.path.addPath(stroke.isUserSpace ? line : userToStroke.map(line));
        for (int i = 0; hasPositions && stroke.positions.size() < size_t(stroke.path.elementCount()); ++i)
        {
            stroke.positions.push_back(PDFReal(firstElement + i));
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
                stroke.positions.resize(hasPositions ? size_t(stroke.path.elementCount()) : 0, UNKNOWN_POSITION);
            }
            continue;
        }

        // The length of the dash, which stands for a point, in the user space (the butt caps of a point have no area)
        PDFReal pointDashLength = 0.0;
        if (pen.capStyle() != Qt::FlatCap)
        {
            pointDashLength = width > 0.0 ? width * Helper::POINT_DASH_LENGTH : minimumWidth / m_maximumScale * Helper::POINT_DASH_LENGTH;
        }

        if (!dashes.lengths.empty() && dashedArea.isValid())
        {
            // A long line: the dashes of a part begin by its position in the line
            bool isWhole = false;
            for (const Helper::LinePart& part : Helper::cutLine(path, subpath, m_matrix, dashedArea, &isWhole))
            {
                Helper::Dashes partDashes = dashes;
                partDashes.move(part.start);
                const bool isClosed = isWhole && part.points.size() > 2 && Helper::getPoint(path, subpath.begin) == Helper::getPoint(path, subpath.end - 1);
                Helper::divide(part.points, isClosed, partDashes, pointDashLength, getFirstPosition(UNKNOWN_POSITION), addLine);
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
            addSubpath(line, subpath.begin);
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
            addSubpath(line, subpath.begin);
            continue;
        }

        const bool isClosed = points.size() > 2 && Helper::getPoint(path, subpath.begin) == Helper::getPoint(path, subpath.end - 1);
        Helper::divide(points, isClosed, dashes, pointDashLength, getFirstPosition(hasCurve ? UNKNOWN_POSITION : PDFReal(subpath.begin)), addLine);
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

    const QRectF box = stroke->matrix.mapRect(stroke->path.controlPointRect());
    if (getRange(box) == Range::Invalid)
    {
        stroke->pen.setStyle(Qt::NoPen);
        stroke->path = QPainterPath();
    }
    else if (!isStrokeDrawable(box))
    {
        stroke->path = Helper::cutLines(stroke->path, stroke->matrix, Helper::getSquare(LIMITED_COORDINATE + penSize));
        stroke->positions.assign(size_t(stroke->path.elementCount()), std::numeric_limits<PDFReal>::quiet_NaN());
    }
}

bool PDFDeviceGeometry::isStrokeDrawable(const QRectF& deviceBox)
{
    // A value, which is not a number, is not drawable
    return qMin(deviceBox.left(), deviceBox.top()) >= -MAXIMUM_STROKE_COORDINATE && qMax(deviceBox.right(), deviceBox.bottom()) <= MAXIMUM_STROKE_COORDINATE &&
           deviceBox.width() >= 0.0 && deviceBox.height() >= 0.0;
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

QPainterPath PDFDeviceGeometry::cutArea(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle)
{
    return PDFDeviceGeometryHelper::cutArea(path, userToDevice, rectangle);
}

QPainterPath PDFDeviceGeometry::getDrawablePath(const QPainterPath& path, const QTransform& userToDevice)
{
    switch (getRange(path, userToDevice))
    {
        case Range::Drawable:
        {
            // A large curve would be divided too coarsely
            const bool hasCurve = PDFDeviceGeometryHelper::hasCurve(path);
            if (!hasCurve || PDFDeviceGeometryHelper::getSquare(LIMITED_COORDINATE).contains(userToDevice.mapRect(path.controlPointRect())))
            {
                return path;
            }
            break;
        }

        case Range::Large:
            break;

        case Range::Invalid:
        {
            QPainterPath emptyPath;
            emptyPath.setFillRule(path.fillRule());
            return emptyPath;
        }
    }

    bool isInvertible = false;
    const QTransform deviceToUser = userToDevice.inverted(&isInvertible);
    QPainterPath drawablePath;
    if (isInvertible)
    {
        drawablePath = deviceToUser.map(PDFDeviceGeometryHelper::cutArea(path, userToDevice, PDFDeviceGeometryHelper::getSquare(LIMITED_COORDINATE)));
    }
    drawablePath.setFillRule(path.fillRule());
    return drawablePath;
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

    // The outline is an area, which can be cut, so the pen can be larger here
    const bool isPenLarge = pen.widthF() * m_maximumScale > MAXIMUM_COORDINATE;
    const Stroke stroke = createStroke(path, pen, isPenLarge ? PDFDeviceGeometryHelper::MAXIMUM_OUTLINED_PEN : MAXIMUM_COORDINATE, false);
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
    return isPenLarge ? getDrawablePath(outline, m_matrix) : outline;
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
    if (!painter->isActive())
    {
        return;
    }

    const QPainterPath drawablePath = PDFDeviceGeometry::getDrawablePath(path, painter->deviceTransform());
    if (drawablePath.isEmpty())
    {
        painter->setClipRect(QRectF(0.0, 0.0, 0.0, 0.0), Qt::IntersectClip);
        return;
    }

    painter->setRenderHint(QPainter::Antialiasing, isAntialiased);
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

bool PDFPainterHelper::prepareImage(QImage* image, QTransform* unitToUser, QPainter* painter)
{
    const QTransform deviceTransform = painter->deviceTransform();
    const bool isLarge = PDFDeviceGeometry::getRange((*unitToUser * deviceTransform).mapRect(QRectF(0.0, 0.0, 1.0, 1.0))) == PDFDeviceGeometry::Range::Large;
    return prepareImage(image, unitToUser, deviceTransform, isLarge ? getVisibleDeviceArea(painter) : QRectF());
}

PDFPainterClip::PDFPainterClip(QPainter* painter, bool isAntialiased) :
    m_painter(painter),
    m_isAntialiased(isAntialiased)
{
    if (painter->isActive())
    {
        painter->setRenderHint(QPainter::Antialiasing, isAntialiased);
        m_state.isRectangular = !painter->hasClipping();
    }
}

void PDFPainterClip::restore()
{
    if (!m_stack.empty())
    {
        m_state = std::move(m_stack.back());
        m_stack.pop_back();
    }
}

QList<QRectF> PDFPainterClip::getRectangles(const QPainterPath& path, const QTransform& deviceTransform) const
{
    // The coordinates are not exact
    constexpr PDFReal TOLERANCE = 1e-6;
    constexpr int RECTANGLE_ELEMENTS = 5;

    QList<QRectF> rectangles;
    const int elementCount = path.elementCount();
    if (elementCount > RECTANGLE_ELEMENTS * MAXIMUM_RECTANGLES || !deviceTransform.isAffine())
    {
        return rectangles;
    }

    for (int begin = 0; begin < elementCount;)
    {
        const PDFDeviceGeometryHelper::Subpath subpath = PDFDeviceGeometryHelper::getSubpath(path, begin);
        begin = subpath.end;

        QPainterPath part;
        for (int i = subpath.begin; i < subpath.end; ++i)
        {
            PDFDeviceGeometryHelper::addElement(&part, path, &i);
        }
        QRectF rectangle;
        if (!PDFPainterHelper::isRectangle(deviceTransform.map(part), &rectangle, TOLERANCE) ||
            std::any_of(rectangles.cbegin(), rectangles.cend(), [&rectangle](const QRectF& other) { return other.intersects(rectangle); }))
        {
            return QList<QRectF>();
        }
        rectangles.push_back(rectangle);
    }
    return rectangles;
}

void PDFPainterClip::intersect(const QPainterPath& path)
{
    const QPaintEngine* paintEngine = m_painter->paintEngine();
    if (!m_painter->isActive() || !paintEngine)
    {
        return;
    }

    if (m_isAntialiased && paintEngine->type() == QPaintEngine::Raster)
    {
        const QList<QRectF> rectangles = getRectangles(path, m_painter->deviceTransform());
        const bool isKnown = !rectangles.isEmpty() && rectangles.size() * m_state.rectangles.size() <= MAXIMUM_RECTANGLES;
        if (isKnown)
        {
            QList<QRectF> intersection;
            for (const QRectF& rectangle : rectangles)
            {
                if (m_state.rectangles.isEmpty())
                {
                    intersection.push_back(rectangle);
                }
                for (const QRectF& previousRectangle : std::as_const(m_state.rectangles))
                {
                    const QRectF common = rectangle.intersected(previousRectangle);
                    if (!common.isEmpty())
                    {
                        intersection.push_back(common);
                    }
                }
            }
            if (intersection.isEmpty())
            {
                hideEverything();
                return;
            }

            constexpr PDFReal TOLERANCE = 1e-6;
            m_state.rectangles = intersection;
            const QRectF& rectangle = m_state.rectangles.front();
            m_state.isThin = intersection.size() == 1 && qMin(rectangle.width(), rectangle.height()) < 1.0 - TOLERANCE;
            if (m_state.isThin)
            {
                setPixels(QRectF(QPointF(std::floor(rectangle.left() + TOLERANCE), std::floor(rectangle.top() + TOLERANCE)),
                                 QPointF(std::ceil(rectangle.right() - TOLERANCE), std::ceil(rectangle.bottom() - TOLERANCE))), getThinOperation());
                return;
            }
        }
        else
        {
            m_state.isRectangular = false;
        }
    }

    PDFPainterHelper::intersectClip(m_painter, path, m_isAntialiased);
}

void PDFPainterClip::hideEverything()
{
    m_painter->setClipRect(QRectF(0.0, 0.0, 0.0, 0.0), Qt::IntersectClip);
    m_state.isThin = false;
    m_state.isRectangular = false;
}

void PDFPainterClip::setPixels(const QRectF& pixels, Qt::ClipOperation operation) const
{
    // The painter without a world transform has only the transform of its device
    const QTransform worldTransform = m_painter->worldTransform();
    m_painter->setWorldTransform(QTransform());
    const QRectF visiblePixels = pixels.intersected(PDFDeviceGeometryHelper::getSquare(PDFDeviceGeometry::LIMITED_COORDINATE));
    m_painter->setClipRect(m_painter->deviceTransform().inverted().mapRect(visiblePixels), operation);
    m_painter->setWorldTransform(worldTransform);
}

void PDFPainterClip::drawPath(const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth, PDFReal penUnit) const
{
    if (!isThin())
    {
        PDFPainterHelper::drawPath(m_painter, path, pen, brush, isText, minimumFillWidth, penUnit);
        return;
    }

    const QTransform deviceTransform = m_painter->deviceTransform();
    if (PDFDeviceGeometry::getBoxRange(path, deviceTransform) == PDFDeviceGeometry::Range::Invalid)
    {
        return;
    }

    PDFPainterStateGuard guard(m_painter);
    m_painter->setWorldTransform(QTransform());
    m_painter->setWorldTransform(m_painter->deviceTransform().inverted());
    m_painter->setPen(Qt::NoPen);
    auto fillArea = [&, this](const QPainterPath& area, const QBrush& areaBrush)
    {
        const QPainterPath visibleArea = PDFDeviceGeometry::cutArea(area, deviceTransform, getThinRectangle());
        if (!visibleArea.isEmpty())
        {
            m_painter->setBrush(areaBrush);
            m_painter->drawPath(visibleArea);
        }
    };

    const bool isFilled = brush.style() != Qt::NoBrush;
    if (isFilled && isText)
    {
        fillArea(path, brush);
    }
    else if (isFilled)
    {
        const PDFDeviceGeometry::Fill fill = PDFDeviceGeometry(deviceTransform).getFill(PDFDeviceGeometry::getDrawablePath(path, deviceTransform), minimumFillWidth);
        fillArea(fill.thinPath, brush);
        fillArea(fill.path, brush);
    }
    if (pen.style() != Qt::NoPen)
    {
        // The stroke of a filled object keeps its width
        fillArea(PDFDeviceGeometry(deviceTransform, 1.0, !isFilled).getStrokeOutline(path, pen, penUnit), pen.brush());
    }
}

void PDFPainterClip::drawImage(const QImage& image) const
{
    if (image.isNull())
    {
        return;
    }

    // The axis y of QPainter has the opposite direction
    const QPaintEngine* paintEngine = m_painter->paintEngine();
    const QTransform imageToUnit(1.0 / image.width(), 0.0, 0.0, -1.0 / image.height(), 0.0, 1.0);
    const QTransform unitToDevice = m_painter->deviceTransform();
    const bool isParallel = unitToDevice.isAffine() && ((unitToDevice.m12() == 0.0 && unitToDevice.m21() == 0.0) || (unitToDevice.m11() == 0.0 && unitToDevice.m22() == 0.0));
    const QRectF box = unitToDevice.mapRect(QRectF(0.0, 0.0, 1.0, 1.0));
    const QRectF pixels(QPointF(std::round(box.left()), std::round(box.top())), QPointF(std::round(box.right()), std::round(box.bottom())));

    // QPainter does not see a smaller difference
    constexpr PDFReal TOLERANCE = 1.0 / 128.0;
    const bool isRounded = qMax(qMax(std::abs(box.left() - pixels.left()), std::abs(box.right() - pixels.right())), qMax(std::abs(box.top() - pixels.top()), std::abs(box.bottom() - pixels.bottom()))) > TOLERANCE;
    if (!isParallel || !paintEngine || paintEngine->type() != QPaintEngine::Raster || !pixels.isValid() || !isRounded)
    {
        PDFPainterStateGuard guard(m_painter);
        m_painter->setWorldTransform(imageToUnit, true);
        drawPicture([&, this]() { m_painter->drawImage(0, 0, image); });
        return;
    }

    // The whole pixels inside of the image, and the rows and the columns at its sides
    const QPointF innerTopLeft(qMin(std::ceil(box.left() - TOLERANCE), pixels.right()), qMin(std::ceil(box.top() - TOLERANCE), pixels.bottom()));
    const QPointF innerBottomRight(qMax(std::floor(box.right() + TOLERANCE), innerTopLeft.x()), qMax(std::floor(box.bottom() + TOLERANCE), innerTopLeft.y()));
    const QRectF inner(innerTopLeft, innerBottomRight);
    const std::array<QRectF, 4> sides = { QRectF(pixels.topLeft(), QPointF(pixels.right(), inner.top())), QRectF(QPointF(pixels.left(), inner.bottom()), pixels.bottomRight()),
                                          QRectF(QPointF(pixels.left(), inner.top()), inner.bottomLeft()), QRectF(inner.topRight(), QPointF(pixels.right(), inner.bottom())) };
    const QTransform boxToPixels = QTransform::fromTranslate(-box.left(), -box.top()) * QTransform::fromScale(pixels.width() / box.width(), pixels.height() / box.height()) *
                                   QTransform::fromTranslate(pixels.left(), pixels.top());
    drawPicture([&, this]()
    {
        auto drawPart = [&, this](const QRectF& part, const QTransform& matrix)
        {
            if (part.isValid())
            {
                PDFPainterStateGuard guard(m_painter);
                setPixels(part, Qt::IntersectClip);
                m_painter->setWorldTransform(QTransform());
                m_painter->setWorldTransform(imageToUnit * matrix * m_painter->deviceTransform().inverted());
                m_painter->drawImage(0, 0, image);
            }
        };
        drawPart(inner, unitToDevice);
        for (const QRectF& side : sides)
        {
            drawPart(side, unitToDevice * boxToPixels);
        }
    });
}

void PDFPainterClip::drawPicture(const std::function<void()>& draw) const
{
    if (!isThin())
    {
        draw();
        return;
    }

    struct Pixels
    {
        PDFReal begin = 0.0;
        PDFReal end = 0.0;
        PDFReal coverage = 1.0;
    };
    auto getPixels = [](PDFReal minimum, PDFReal maximum)
    {
        std::vector<Pixels> pixels;
        if (std::round(minimum) < std::round(maximum))
        {
            pixels.push_back(Pixels{ std::round(minimum), std::round(maximum), 1.0 });
            return pixels;
        }

        // It is in one pixel, or in two of them
        const PDFReal last = std::ceil(maximum);
        for (PDFReal pixel = std::floor(minimum); pixel < last; pixel += 1.0)
        {
            pixels.push_back(Pixels{ pixel, pixel + 1.0, qMin(maximum, pixel + 1.0) - qMax(minimum, pixel) });
        }
        return pixels;
    };

    const QRectF& rectangle = getThinRectangle();
    const std::vector<Pixels> columns = getPixels(rectangle.left(), rectangle.right());
    for (const Pixels& row : getPixels(rectangle.top(), rectangle.bottom()))
    {
        for (const Pixels& column : columns)
        {
            PDFPainterStateGuard guard(m_painter);
            setPixels(QRectF(QPointF(column.begin, row.begin), QPointF(column.end, row.end)), getThinOperation());
            m_painter->setOpacity(m_painter->opacity() * row.coverage * column.coverage);
            draw();
        }
    }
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
    const QRectF deviceBox = deviceTransform.mapRect(path.controlPointRect());
    const PDFDeviceGeometry::Range range = PDFDeviceGeometry::getRange(deviceBox);
    if (range == PDFDeviceGeometry::Range::Invalid)
    {
        return;
    }

    // A vector device gets the path as it is, unless its coordinates are too large also for it (QPainter creates the dashes there)
    const bool isPixels = isPixelDevice(painter->device());
    if (!isPixels && range == PDFDeviceGeometry::Range::Drawable && (!isStroked || PDFDeviceGeometry::isStrokeDrawable(deviceBox)))
    {
        painter->setPen(pen);
        painter->setBrush(brush);
        painter->drawPath(path);
        return;
    }

    QPainterPath limitedPath;
    const bool isLimited = isFilled && !(range == PDFDeviceGeometry::Range::Drawable && PDFDeviceGeometryHelper::getSquare(PDFDeviceGeometry::LIMITED_COORDINATE).contains(deviceBox));
    if (isLimited)
    {
        limitedPath = PDFDeviceGeometry::getDrawablePath(path, deviceTransform);
    }
    const QPainterPath& filledPath = isLimited ? limitedPath : path;
    if (isFilled && isText && !isStroked)
    {
        // The most common case: a glyph
        painter->setPen(Qt::NoPen);
        painter->setBrush(brush);
        painter->drawPath(filledPath);
        return;
    }

    const PDFDeviceGeometry geometry(deviceTransform, 1.0, isPixels);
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
    QPainterPath strokeArea;
    if (isStroked && !(pen.widthF() * geometry.getMaximumScale() <= PDFDeviceGeometry::MAXIMUM_COORDINATE))
    {
        // The pen is too large for the paint engine, but the edge of its line can be in the page
        stroke.pen.setStyle(Qt::NoPen);
        strokeArea = geometry.getStrokeOutline(path, pen);
    }
    else if (isStroked)
    {
        // The stroke of a filled object keeps its width
        stroke = isFilled ? PDFDeviceGeometry(deviceTransform, 1.0, false).getStroke(path, pen) : geometry.getStroke(path, pen);
        if (isFilled && stroke.pen.style() != Qt::NoPen && stroke.isUserSpace && fill.thinPath.isEmpty() && !isLimited && stroke.path == path)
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

    if (!strokeArea.isEmpty())
    {
        painter->setPen(Qt::NoPen);
        painter->setBrush(pen.brush());
        painter->drawPath(strokeArea);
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
