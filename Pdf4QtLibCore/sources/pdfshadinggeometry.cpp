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

#include "pdfshadinggeometry.h"
#include "pdfdbgheap.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace pdf
{

PDFShadingGeometry PDFShadingGeometry::createAxial(const QPointF& startPoint, const QPointF& endPoint, bool extendStart, bool extendEnd)
{
    PDFShadingGeometry geometry;
    geometry.m_x = startPoint.x();
    geometry.m_y = startPoint.y();
    geometry.m_dx = endPoint.x() - startPoint.x();
    geometry.m_dy = endPoint.y() - startPoint.y();
    geometry.m_a = geometry.m_dx * geometry.m_dx + geometry.m_dy * geometry.m_dy;
    geometry.m_extendStart = extendStart;
    geometry.m_extendEnd = extendEnd;

    // ISO 32000-2, Table 79: nothing is painted, if both points are the same
    const bool isPaintable = std::isfinite(geometry.m_x) && std::isfinite(geometry.m_y) && std::isfinite(geometry.m_a) && geometry.m_a > 0.0;
    if (!isPaintable)
    {
        return PDFShadingGeometry();
    }

    geometry.m_type = Type::Axial;
    return geometry;
}

PDFShadingGeometry PDFShadingGeometry::createRadial(const QPointF& startCenter, PDFReal startRadius, const QPointF& endCenter, PDFReal endRadius, bool extendStart, bool extendEnd)
{
    PDFShadingGeometry geometry;
    geometry.m_x = startCenter.x();
    geometry.m_y = startCenter.y();
    geometry.m_dx = endCenter.x() - startCenter.x();
    geometry.m_dy = endCenter.y() - startCenter.y();
    geometry.m_r = startRadius;
    geometry.m_dr = endRadius - startRadius;
    geometry.m_extendStart = extendStart;
    geometry.m_extendEnd = extendEnd;

    const PDFReal axisSquared = geometry.m_dx * geometry.m_dx + geometry.m_dy * geometry.m_dy;
    const PDFReal radiusSquared = geometry.m_dr * geometry.m_dr;
    const PDFReal scale = axisSquared + radiusSquared;
    geometry.m_a = axisSquared - radiusSquared;
    geometry.m_isTangent = std::fabs(geometry.m_a) <= TANGENT_TOLERANCE * scale;
    geometry.m_isSimple = std::fabs(geometry.m_a) >= SIMPLE_TOLERANCE * scale;

    // ISO 32000-2, Table 80: nothing is painted, if both radii are zero. If both circles are the same, then
    // all circles between them are the same too, and they have no area.
    const bool isPaintable = std::isfinite(geometry.m_x) && std::isfinite(geometry.m_y) && std::isfinite(scale) && scale > 0.0 &&
                             startRadius >= 0.0 && endRadius >= 0.0 && startRadius + endRadius > 0.0;
    if (!isPaintable)
    {
        return PDFShadingGeometry();
    }

    geometry.m_type = Type::Radial;
    return geometry;
}

PDFReal PDFShadingGeometry::getParameter(const QPointF& point) const
{
    PDFReal parameter = NOT_PAINTED;
    getParameters(point, QPointF(), 1, &parameter);
    return parameter;
}

void PDFShadingGeometry::getParameters(const QPointF& startPoint, const QPointF& step, size_t count, PDFReal* parameters) const
{
    const PDFReal x = startPoint.x() - m_x;
    const PDFReal y = startPoint.y() - m_y;

    if (isEmpty() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(step.x()) || !std::isfinite(step.y()))
    {
        std::fill(parameters, parameters + count, NOT_PAINTED);
        return;
    }

    switch (m_type)
    {
        case Type::Empty:
            break;

        case Type::Axial:
        {
            const PDFReal parameter = (x * m_dx + y * m_dy) / m_a;
            const PDFReal parameterStep = (step.x() * m_dx + step.y() * m_dy) / m_a;
            for (size_t i = 0; i < count; ++i)
            {
                parameters[i] = parameter + PDFReal(int(i)) * parameterStep;
            }
            boundParameters(parameters, count);
            break;
        }

        case Type::Radial:
        {
            if (m_isSimple)
            {
                getSimpleRadialParameters(x, y, step, count, parameters);
                break;
            }

            for (size_t i = 0; i < count; ++i)
            {
                parameters[i] = getRadialParameter(x + PDFReal(i) * step.x(), y + PDFReal(i) * step.y());
            }
            break;
        }
    }
}

void PDFShadingGeometry::getSimpleRadialParameters(PDFReal x, PDFReal y, const QPointF& step, size_t count, PDFReal* parameters) const
{
    // The same equation as in getCircles. The coefficient a isn't close to zero here, so the roots are
    // computed directly, and the compiler can compute more points at once.
    const PDFReal b = x * m_dx + y * m_dy + m_r * m_dr;
    const PDFReal bStep = step.x() * m_dx + step.y() * m_dy;
    const PDFReal reciprocal = 1.0 / m_a;
    const PDFReal stepX = step.x();
    const PDFReal stepY = step.y();
    const PDFReal radiusSquared = m_r * m_r;
    const PDFReal a = m_a;

    if (a < 0.0)
    {
        // Each circle is inside of another one (also those with a negative radius), so each point lies on just
        // one circle with a positive radius. The number under the square root is
        // negative only by the rounding, when the point is the apex (a circle with zero radius).
        const PDFReal rootReciprocal = m_dr > 0.0 ? -reciprocal : reciprocal;
        for (size_t i = 0; i < count; ++i)
        {
            const PDFReal index = PDFReal(int(i));
            const PDFReal bi = b + index * bStep;
            const PDFReal xi = x + index * stepX;
            const PDFReal yi = y + index * stepY;
            const PDFReal discriminant = bi * bi - a * (xi * xi + yi * yi - radiusSquared);
            parameters[i] = bi * reciprocal + rootReciprocal * std::sqrt(discriminant > 0.0 ? discriminant : 0.0);
        }
        boundParameters(parameters, count);
        return;
    }

    for (size_t i = 0; i < count; ++i)
    {
        const PDFReal index = PDFReal(int(i));
        const PDFReal bi = b + index * bStep;
        const PDFReal xi = x + index * stepX;
        const PDFReal yi = y + index * stepY;
        parameters[i] = bi * bi - a * (xi * xi + yi * yi - radiusSquared);
    }
    for (size_t i = 0; i < count; ++i)
    {
        const PDFReal discriminant = parameters[i];
        if (!(discriminant >= 0.0))
        {
            // The point is out of all circles
            parameters[i] = NOT_PAINTED;
            continue;
        }

        // Circles are painted in the order of the increasing parameter, so the greatest one is visible
        const PDFReal middle = (b + PDFReal(int(i)) * bStep) * reciprocal;
        const PDFReal difference = std::sqrt(discriminant) * reciprocal;
        const PDFReal parameter = getBoundedParameter(middle + difference);
        parameters[i] = isPainted(parameter) ? parameter : getBoundedParameter(middle - difference);
    }
}

void PDFShadingGeometry::boundParameters(PDFReal* parameters, size_t count) const
{
    if (m_extendStart && m_extendEnd)
    {
        // Each point is painted
        for (size_t i = 0; i < count; ++i)
        {
            const PDFReal parameter = parameters[i] > 0.0 ? parameters[i] : 0.0;
            parameters[i] = parameter < 1.0 ? parameter : 1.0;
        }
        return;
    }

    const PDFReal startParameter = m_extendStart ? 0.0 : NOT_PAINTED;
    const PDFReal endParameter = m_extendEnd ? 1.0 : NOT_PAINTED;
    for (size_t i = 0; i < count; ++i)
    {
        const PDFReal parameter = parameters[i];
        parameters[i] = parameter < 0.0 ? startParameter : (parameter <= 1.0 ? parameter : endParameter);
    }
}

bool PDFShadingGeometry::isValid(PDFReal parameter) const
{
    // Comparisons are false for a parameter, which is not a number
    const bool isInRange = (parameter >= 0.0 || m_extendStart) && (parameter <= 1.0 || m_extendEnd);
    const PDFReal radiusChange = parameter * m_dr;
    return isInRange && m_r + radiusChange >= -RADIUS_TOLERANCE * (m_r + std::fabs(radiusChange));
}

PDFReal PDFShadingGeometry::getBoundedParameter(PDFReal parameter) const
{
    return isValid(parameter) ? qBound(0.0, parameter, 1.0) : NOT_PAINTED;
}

int PDFShadingGeometry::getCircles(PDFReal x, PDFReal y, PDFReal& parameter1, PDFReal& parameter2) const
{
    // The point (x, y) lies on the circle with the center s * (dx, dy) and with
    // the radius r + s * dr:
    //
    //      (x - s * dx)^2 + (y - s * dy)^2 = (r + s * dr)^2
    //
    // which is the quadratic equation a * s^2 - 2 * b * s + c = 0, where
    //
    //      a = dx^2 + dy^2 - dr^2
    //      b = x * dx + y * dy + r * dr
    //      c = x^2 + y^2 - r^2
    //
    // The roots are computed as q / a and c / q, where q = b +- sqrt(b^2 - a * c), so two close
    // numbers are never subtracted, and it works also when a is zero.

    const PDFReal b = x * m_dx + y * m_dy + m_r * m_dr;
    const PDFReal c = x * x + y * y - m_r * m_r;
    PDFReal discriminant = b * b - m_a * c;

    if (m_a < 0.0 && discriminant < 0.0)
    {
        // Each circle is inside of another one (also those with a negative radius), so each point lies
        // on some circle, and the number is negative only by the rounding. It happens in
        // the apex, which is a circle with zero radius.
        discriminant = 0.0;
    }

    if (!(discriminant >= 0.0))
    {
        return 0;
    }

    const PDFReal q = b + std::copysign(std::sqrt(discriminant), b);

    if (m_isTangent)
    {
        // The other root is infinite
        parameter1 = q != 0.0 ? c / q : 0.0;
        return q != 0.0 ? 1 : 0;
    }

    parameter1 = q / m_a;
    parameter2 = q != 0.0 ? c / q : parameter1;
    return 2;
}

PDFReal PDFShadingGeometry::getRadialParameter(PDFReal x, PDFReal y) const
{
    PDFReal parameter1 = 0.0;
    PDFReal parameter2 = 0.0;
    const int count = getCircles(x, y, parameter1, parameter2);

    switch (count)
    {
        case 0:
            return NOT_PAINTED;

        case 1:
            return getBoundedParameter(parameter1);

        default:
        {
            // Circles are painted in the order of the increasing parameter,
            // so the greatest one is visible
            const PDFReal parameter = getBoundedParameter(qMax(parameter1, parameter2));
            return isPainted(parameter) ? parameter : getBoundedParameter(qMin(parameter1, parameter2));
        }
    }
}

PDFShadingGeometry PDFShadingGeometry::reversed() const
{
    PDFShadingGeometry geometry = *this;
    geometry.m_x = m_x + m_dx;
    geometry.m_y = m_y + m_dy;
    geometry.m_dx = -m_dx;
    geometry.m_dy = -m_dy;
    geometry.m_r = m_r + m_dr;
    geometry.m_dr = -m_dr;
    geometry.m_extendStart = m_extendEnd;
    geometry.m_extendEnd = m_extendStart;
    return geometry;
}

PDFReal PDFShadingGeometry::getExtension(const QRectF& area) const
{
    const PDFReal radius = m_r + m_dr;
    const PDFReal axisLength = std::hypot(m_dx, m_dy);
    const std::array<QPointF, 4> corners = { area.topLeft(), area.topRight(), area.bottomRight(), area.bottomLeft() };

    // The largest distance of a point of the area from the center of the end circle
    PDFReal distance = 0.0;
    for (const QPointF& corner : corners)
    {
        distance = qMax(distance, std::hypot(corner.x() - m_x - m_dx, corner.y() - m_y - m_dy));
    }

    PDFReal extension = std::numeric_limits<PDFReal>::infinity();
    if (m_dr < 0.0)
    {
        // Circles end in a point
        extension = radius / -m_dr;
    }

    if (m_isTangent)
    {
        if (m_dr > 0.0)
        {
            // Points close to the common tangent are reached by very large circles only. The arc
            // of the last circle can't be distinguished from the tangent.
            extension = 1e5 * (distance + radius) / m_dr;
        }
    }
    else if (m_a > 0.0)
    {
        // No circle is inside of another one. The distance from the end center, where the last point of the
        // circles is, grows by the difference of the speed of the center and of the radius.
        extension = qMin(extension, 2.0 * (distance + radius) / (axisLength - std::fabs(m_dr)));
    }
    else if (m_dr > 0.0)
    {
        // Each circle is inside of the next one, so the area is painted, when
        // all its corners are inside of a circle.
        PDFReal lastParameter = 1.0;
        for (const QPointF& corner : corners)
        {
            PDFReal parameter1 = 0.0;
            PDFReal parameter2 = 0.0;
            if (getCircles(corner.x() - m_x, corner.y() - m_y, parameter1, parameter2) == 2)
            {
                // One of the circles has a negative radius
                lastParameter = qMax(lastParameter, m_r + parameter1 * m_dr >= 0.0 ? parameter1 : parameter2);
            }
        }

        // Arcs are replaced by lines, so we must go a bit farther
        extension = 2.0 * (lastParameter - 1.0);
    }

    // Keep the numbers reasonable
    return std::isfinite(extension) ? qBound(0.0, extension, 1e9) : 0.0;
}

PDFShadingGeometry::Range PDFShadingGeometry::getParameterRange(const QRectF& area) const
{
    Range range;

    switch (m_type)
    {
        case Type::Empty:
            range.start = 1.0;
            range.end = 0.0;
            break;

        case Type::Axial:
        {
            range.start = std::numeric_limits<PDFReal>::infinity();
            range.end = -std::numeric_limits<PDFReal>::infinity();
            for (const QPointF& corner : { area.topLeft(), area.topRight(), area.bottomRight(), area.bottomLeft() })
            {
                const PDFReal parameter = ((corner.x() - m_x) * m_dx + (corner.y() - m_y) * m_dy) / m_a;
                range.start = qMin(range.start, parameter);
                range.end = qMax(range.end, parameter);
            }

            if (!m_extendStart)
            {
                range.start = qMax(range.start, 0.0);
            }
            if (!m_extendEnd)
            {
                range.end = qMin(range.end, 1.0);
            }
            break;
        }

        case Type::Radial:
            range.start = m_extendStart ? -reversed().getExtension(area) : 0.0;
            range.end = m_extendEnd ? 1.0 + getExtension(area) : 1.0;
            break;
    }

    return range;
}

bool PDFShadingGeometry::isTouched(const QRectF& area, const Range& range) const
{
    switch (m_type)
    {
        case Type::Empty:
            return false;

        case Type::Axial:
        {
            const Range areaRange = getParameterRange(area);
            return areaRange.start <= range.end && range.start <= areaRange.end;
        }

        case Type::Radial:
            break;
    }

    const QPointF center1 = getCenter(range.start);
    const QPointF center2 = getCenter(range.end);
    const PDFReal minimumRadius = qMin(getRadius(range.start), getRadius(range.end));
    const PDFReal maximumRadius = qMax(getRadius(range.start), getRadius(range.end));

    // Distances of the points of the area from the rectangle of the centers
    const PDFReal minimumX = qMax(0.0, qMax(area.left() - qMax(center1.x(), center2.x()), qMin(center1.x(), center2.x()) - area.right()));
    const PDFReal minimumY = qMax(0.0, qMax(area.top() - qMax(center1.y(), center2.y()), qMin(center1.y(), center2.y()) - area.bottom()));
    const PDFReal maximumX = qMax(area.right() - qMin(center1.x(), center2.x()), qMax(center1.x(), center2.x()) - area.left());
    const PDFReal maximumY = qMax(area.bottom() - qMin(center1.y(), center2.y()), qMax(center1.y(), center2.y()) - area.top());

    return std::hypot(minimumX, minimumY) <= maximumRadius && std::hypot(maximumX, maximumY) >= minimumRadius;
}

std::vector<PDFReal> PDFShadingGeometry::getAngles(size_t count, bool isExtension) const
{
    constexpr PDFReal PI = 3.14159265358979323846;
    constexpr PDFReal FULL_ANGLE = 2.0 * PI;

    const PDFReal axisLength = std::hypot(m_dx, m_dy);
    const PDFReal axisAngle = axisLength > 0.0 ? std::atan2(m_dy, m_dx) : 0.0;

    // Point of the circle at the angle u moves by the vector d + dr * (cos u, sin u). The common tangent
    // touches the circles, where this vector is perpendicular to the radius.
    const PDFReal tangentAngle = axisLength > 0.0 ? std::acos(qBound(-1.0, -m_dr / axisLength, 1.0)) : 0.0;

    std::vector<PDFReal> angles;
    auto addArc = [&angles, count](PDFReal startAngle, PDFReal endAngle)
    {
        const PDFReal arc = endAngle - startAngle;
        const int steps = qMax(1, int(std::ceil(arc / FULL_ANGLE * PDFReal(count))));
        for (int i = 0; i < steps && arc > 0.0; ++i)
        {
            angles.push_back(startAngle + arc * i / steps);
        }
    };
    addArc(axisAngle - tangentAngle, axisAngle + tangentAngle);
    addArc(axisAngle + tangentAngle, axisAngle - tangentAngle + FULL_ANGLE);

    if (isExtension && axisLength > 0.5 * std::fabs(m_dr))
    {
        // The area is seen under a small angle from the center of a large circle, and it is in the direction
        // of a tangent, or opposite to the axis. If the center moves slowly (or it doesn't move at all),
        // then the area is quickly inside of the circle, and it isn't needed.
        const PDFReal step = FULL_ANGLE / PDFReal(qMax<size_t>(count, 1));
        for (PDFReal angle : { axisAngle - tangentAngle, axisAngle + tangentAngle, axisAngle + PI, axisAngle })
        {
            PDFReal difference = step;
            for (int i = 0; i < 12; ++i, difference *= 0.5)
            {
                angles.push_back(angle - difference);
                angles.push_back(angle + difference);
            }
            angles.push_back(angle);
        }

        const PDFReal firstAngle = axisAngle - tangentAngle;
        for (PDFReal& angle : angles)
        {
            angle = firstAngle + std::fmod(angle - firstAngle + 2.0 * FULL_ANGLE, FULL_ANGLE);
        }
        std::sort(angles.begin(), angles.end());
        auto isSameAngle = [](PDFReal angle1, PDFReal angle2) { return angle2 - angle1 < 1e-9; };
        angles.erase(std::unique(angles.begin(), angles.end(), isSameAngle), angles.end());
    }

    return angles;
}

}   // namespace pdf
