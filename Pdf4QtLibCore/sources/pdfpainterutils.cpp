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
#include "pdfpagecontentprocessor.h"

#include <QPainterPath>
#include <QFontMetrics>
#include <QPainterPathStroker>
#include <QPaintDevice>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#include "pdfdbgheap.h"

namespace pdf
{

/// Helper of PDFDeviceGeometry
class PDFDeviceGeometryHelper
{
public:
    PDFDeviceGeometryHelper() = delete;

    /// Largest number of the dashes of one stroke, the line is solid above it (a hostile document)
    static constexpr PDFReal MAXIMUM_DASH_COUNT = 100000.0;

    /// Curves are divided into lines with an error under 1/CURVE_PRECISION of the usual one of Qt (a quarter of a pixel)
    static constexpr PDFReal CURVE_PRECISION = 4.0;

    /// Most elements of the thick subpaths times thin subpaths, which are tested for a hole
    static constexpr qint64 MAXIMUM_HOLE_TEST_COUNT = 4000000;

    /// Length of a dash, which stands for a dash of zero length, in units of the line width
    static constexpr PDFReal POINT_DASH_LENGTH = 0.01;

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

    /// Extents of a subpath along its longest segment (u) and perpendicularly to it (n)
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
    };

    static Dashes getDashes(const QPen& pen);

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
};

PDFDeviceGeometryHelper::Dashes PDFDeviceGeometryHelper::getDashes(const QPen& pen)
{
    Dashes dashes;
    if (pen.style() == Qt::SolidLine || pen.style() == Qt::NoPen)
    {
        return dashes;
    }

    const PDFReal unit = pen.widthF() > 0.0 ? pen.widthF() : 1.0;
    const QList<qreal> pattern = pen.dashPattern();
    dashes.lengths.reserve(pattern.size() + 1);
    for (const qreal length : pattern)
    {
        dashes.lengths.push_back(length > 0.0 ? length * unit : 0.0);
    }
    if (dashes.lengths.size() % 2 == 1)
    {
        dashes.lengths.insert(dashes.lengths.end(), dashes.lengths.begin(), dashes.lengths.end());
    }

    dashes.patternLength = std::accumulate(dashes.lengths.cbegin(), dashes.lengths.cend(), PDFReal(0.0));
    if (!(dashes.patternLength > 0.0) || !std::isfinite(dashes.patternLength))
    {
        // ISO 32000-2, 8.4.3.6: the lengths shall not be all zero
        return Dashes();
    }

    // The array has an even number of items, so its period is its length. A negative phase is moved by the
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
    return dashes;
}

template<typename Function>
void PDFDeviceGeometryHelper::divide(const Points& points, bool isClosed, const Dashes& dashes, PDFReal pointDashLength, Function addDash)
{
    // Position in the pattern at the beginning of the line
    size_t index = 0;
    PDFReal remaining = dashes.phase;
    while (remaining >= dashes.lengths[index] && (remaining > 0.0 || dashes.lengths[index] == 0.0))
    {
        // A dash of zero length at the very beginning belongs to the line
        if (remaining == 0.0 && index % 2 == 0)
        {
            break;
        }
        remaining -= dashes.lengths[index];
        index = (index + 1) % dashes.lengths.size();
    }
    remaining = dashes.lengths[index] - remaining;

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
        if (!(length > 0.0))
        {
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

PDFDeviceGeometry::PDFDeviceGeometry(const QTransform& userToDevice, PDFReal minimumWidth) :
    m_matrix(userToDevice),
    m_minimumWidth(minimumWidth),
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
    const Helper::Dashes dashes = Helper::getDashes(pen);
    stroke.pen.setStyle(pen.style() == Qt::NoPen ? Qt::NoPen : Qt::SolidLine);
    if (pen.style() == Qt::NoPen || path.isEmpty())
    {
        return stroke;
    }

    if (!std::isfinite(m_maximumScale) || !(m_maximumScale > 0.0) || !m_matrix.isAffine())
    {
        stroke.pen.setStyle(Qt::NoPen);
        return stroke;
    }

    // 1) The space of the center line: the pen is a circle there
    constexpr PDFReal TOLERANCE = 1e-6;
    if (!(width * m_minimumScale >= m_minimumWidth * (1.0 - TOLERANCE)))
    {
        if (m_maximumScale - m_minimumScale <= 1e-3 * m_maximumScale && m_matrix.isInvertible())
        {
            // The pen stays a circle also in the device
            stroke.pen.setWidthF(m_minimumWidth / m_maximumScale);
        }
        else
        {
            stroke.isUserSpace = false;
            if (!(width * m_maximumScale >= m_minimumWidth))
            {
                // Both axes of the pen are lengthened, it is a circle in the device
                stroke.matrix = QTransform();
                stroke.pen.setWidthF(m_minimumWidth);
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
                const PDFReal increase = m_minimumWidth / width - scale;
                stroke.matrix = QTransform(a + increase * u2.x() * v2.x(), b + increase * u2.x() * v2.y(),
                                           c + increase * u2.y() * v2.x(), d + increase * u2.y() * v2.y(), 0.0, 0.0);
            }
        }
    }

    // 2) The center line
    const bool hasZeroLength = hasZeroLengthSubpath(path);
    if (dashes.lengths.empty() && !hasZeroLength)
    {
        stroke.path = stroke.isUserSpace ? path : (m_matrix * stroke.matrix.inverted()).map(path);
        return stroke;
    }

    const bool isRoundCap = pen.capStyle() == Qt::RoundCap;
    const QTransform userToStroke = stroke.isUserSpace ? QTransform() : m_matrix * stroke.matrix.inverted();
    const PDFReal strokeWidth = stroke.pen.widthF();
    const PDFReal pointLength = strokeWidth * Helper::POINT_DASH_LENGTH;

    // The curves are divided in the device, the lengths are measured in the user space
    const QTransform flattenMatrix = QTransform::fromScale(Helper::CURVE_PRECISION, Helper::CURVE_PRECISION);
    const QTransform userToFlatten = m_matrix * flattenMatrix;
    const bool canFlatten = userToFlatten.isInvertible();
    const QTransform flattenToUser = canFlatten ? userToFlatten.inverted() : QTransform();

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
            if (element.isCurveTo() && i + 2 < subpath.end)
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

        if (hasCurve && canFlatten)
        {
            points.clear();
            for (const QPolygonF& polygon : line.toSubpathPolygons(userToFlatten))
            {
                for (const QPointF& point : polygon)
                {
                    points.push_back(flattenToUser.map(point));
                }
            }
        }

        PDFReal length = 0.0;
        for (size_t i = 0; i + 1 < points.size(); ++i)
        {
            length += std::hypot(points[i + 1].x() - points[i].x(), points[i + 1].y() - points[i].y());
        }

        const PDFReal dashCount = length / dashes.patternLength * PDFReal(dashes.lengths.size());
        if (points.size() < 2 || !(dashCount <= Helper::MAXIMUM_DASH_COUNT))
        {
            // The dashes are too short to be seen
            stroke.path.addPath(stroke.isUserSpace ? line : userToStroke.map(line));
            continue;
        }

        // The length of the dash, which stands for a point, in the user space (the butt caps of a point have no area)
        PDFReal pointDashLength = 0.0;
        if (pen.capStyle() != Qt::FlatCap)
        {
            pointDashLength = width > 0.0 ? width * Helper::POINT_DASH_LENGTH : m_minimumWidth / m_maximumScale * Helper::POINT_DASH_LENGTH;
        }
        const bool isClosed = points.size() > 2 && Helper::getPoint(path, subpath.begin) == Helper::getPoint(path, subpath.end - 1);
        Helper::divide(points, isClosed, dashes, pointDashLength, addLine);
    }

    return stroke;
}

QPainterPath PDFDeviceGeometry::getStrokeOutline(const QPainterPath& path, const QPen& pen) const
{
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
        if (!(extents.maxN - extents.minN < m_minimumWidth) || !std::isfinite(extents.maxU - extents.minU))
        {
            continue;
        }

        const PDFReal centerU = 0.5 * (extents.minU + extents.maxU);
        const PDFReal centerN = 0.5 * (extents.minN + extents.maxN);
        const QPointF center = extents.u * centerU + extents.n * centerN;
        const QPointF halfU = extents.u * (0.5 * qMax(extents.maxU - extents.minU, m_minimumWidth));
        const QPointF halfN = extents.n * (0.5 * m_minimumWidth);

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

    const QPointF point = path->currentPosition();
    path->lineTo(point.x() + 0.5 * PDFDeviceGeometryHelper::getPointTolerance(point), point.y());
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

        pen.setWidthF(lineWidth);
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
            pen.setDashPattern(lineDashPattern.createForQPen(pen.widthF()));
            pen.setDashOffset(lineDashPattern.createOffsetForQPen(pen.widthF()));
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

void PDFPainterHelper::drawPath(QPainter* painter, const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth)
{
    const bool isFilled = brush.style() != Qt::NoBrush;
    const bool isStroked = pen.style() != Qt::NoPen;

    if (!isPixelDevice(painter->device()))
    {
        painter->setPen(pen);
        painter->setBrush(brush);
        painter->drawPath(path);
        return;
    }

    if (isFilled && isText && !isStroked)
    {
        // The most common case: a glyph
        painter->setPen(Qt::NoPen);
        painter->setBrush(brush);
        painter->drawPath(path);
        return;
    }

    const PDFDeviceGeometry geometry(painter->deviceTransform());
    PDFDeviceGeometry::Fill fill;
    if (isFilled)
    {
        fill = isText ? PDFDeviceGeometry::Fill{ path, QPainterPath() } : geometry.getFill(path, minimumFillWidth);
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
        // The fill and the stroke of the same color are one shape
        const bool isWidened = !isFilled || pen.color() != brush.color() || !(pen.widthF() > 0.0);
        stroke = isWidened ? geometry.getStroke(path, pen) : PDFDeviceGeometry(painter->deviceTransform(), 0.0).getStroke(path, pen);
        if (isFilled && stroke.isUserSpace && fill.thinPath.isEmpty() && stroke.path == path)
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
