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

#ifndef PDFSHADINGGEOMETRY_H
#define PDFSHADINGGEOMETRY_H

#include "pdfglobal.h"

#include <QPointF>
#include <QRectF>

#include <vector>

namespace pdf
{

/// Geometry of the axial and radial shadings (ISO 32000-2, 8.7.4.5.3 and 8.7.4.5.4). It works in the
/// target coordinate space of the shading (the space of the pattern, or the user space for the operator
/// sh), so lines of equal color stay lines perpendicular to the axis, and circles stay circles, whatever
/// matrix maps this space to the device.
///
/// A shading is a family of lines perpendicular to the axis (axial shading), or of circles (radial
/// shading), given by the parameter s: it is 0 at the start and 1 at the end of the shading, and the
/// input of the color function is t0 + s * (t1 - t0). The class computes for a point the parameter,
/// by which it is painted.
///
/// The object doesn't change after it is created, so it can be used from more threads at once.
class PDF4QTLIBCORESHARED_EXPORT PDFShadingGeometry
{
public:
    /// Parameter of a point, which is not painted by the shading. The parameters
    /// of the painted points are from 0 to 1.
    static constexpr PDFReal NOT_PAINTED = -1.0;

    /// Creates geometry, which paints nothing
    explicit PDFShadingGeometry() = default;

    /// Creates geometry of an axial shading. If both points are the same (or
    /// they are not finite), then the geometry paints nothing.
    /// \param startPoint Start point of the axis
    /// \param endPoint End point of the axis
    /// \param extendStart Is the shading extended before the start point?
    /// \param extendEnd Is the shading extended behind the end point?
    static PDFShadingGeometry createAxial(const QPointF& startPoint, const QPointF& endPoint, bool extendStart, bool extendEnd);

    /// Creates geometry of a radial shading. If both radii are zero, one of them is negative, or both
    /// circles are the same, then the geometry paints nothing.
    /// \param startCenter Center of the start circle
    /// \param startRadius Radius of the start circle
    /// \param endCenter Center of the end circle
    /// \param endRadius Radius of the end circle
    /// \param extendStart Is the shading extended before the start circle?
    /// \param extendEnd Is the shading extended behind the end circle?
    static PDFShadingGeometry createRadial(const QPointF& startCenter, PDFReal startRadius, const QPointF& endCenter, PDFReal endRadius, bool extendStart, bool extendEnd);

    /// Returns true, if the geometry paints no point
    bool isEmpty() const { return m_type == Type::Empty; }

    /// Returns true, if it is a geometry of a radial shading, which paints something
    bool isRadial() const { return m_type == Type::Radial; }

    /// Returns true, if the circles of a radial shading touch each other in one point, up to a tolerance. The circles behind an extended end, which are
    /// larger than any page then, paint nothing.
    bool isTangent() const { return m_isTangent; }

    /// Returns true, if the parameter is a parameter of a painted point
    static constexpr bool isPainted(PDFReal parameter) { return parameter >= 0.0; }

    /// Returns the parameter (from 0 to 1), by which the point is painted, or NOT_PAINTED. Points, which
    /// are painted by the extension of the shading, have the parameter 0 or 1. If a point
    /// lies on more circles, then the circle with the greatest parameter is used.
    /// \param point Point
    PDFReal getParameter(const QPointF& point) const;

    /// Computes parameters of a row of points with a constant step. The result is the
    /// same as of \p getParameter for each point (the error isn't accumulated along the row).
    /// \param startPoint First point of the row
    /// \param step Vector from a point to the next one
    /// \param count Number of points
    /// \param[out] parameters Buffer for \p count parameters
    void getParameters(const QPointF& startPoint, const QPointF& step, size_t count, PDFReal* parameters) const;

    /// Range of the parameter. It can exceed the range from 0 to 1,
    /// if the shading is extended.
    struct Range
    {
        PDFReal start = 0.0;
        PDFReal end = 0.0;
    };

    /// Returns the range of parameters, whose lines (circles) paint the whole area, which is painted by
    /// the shading in the rectangle. Lines (circles) out of the range paint nothing more in it.
    /// If start of the range is greater than its end, then nothing is painted.
    /// \param area Area to be painted
    Range getParameterRange(const QRectF& area) const;

    /// Returns false, if no line (circle) with a parameter in the range touches
    /// the area. If it returns true, then some of them possibly touch it.
    /// \param area Area
    /// \param range Range of the parameter
    bool isTouched(const QRectF& area, const Range& range) const;

    /// Returns center of the circle (point on the axis for the axial shading) for given parameter
    QPointF getCenter(PDFReal parameter) const { return QPointF(m_x + parameter * m_dx, m_y + parameter * m_dy); }

    /// Returns radius of the circle for given parameter (zero for the axial shading)
    PDFReal getRadius(PDFReal parameter) const { return qMax(0.0, m_r + parameter * m_dr); }

    /// Returns the vector between the centers (points on the axis) with parameters 0 and 1
    QPointF getAxis() const { return QPointF(m_dx, m_dy); }

    /// Returns the angles (in radians, increasing, in the range of one turn), at which the circles are to
    /// be divided, if the area between two circles is composed from quads. Each quad is
    /// given by two consecutive angles on both circles. The quads then cover exactly the area, through
    /// which the circles move, only the arcs are replaced by lines. Common tangents of the circles
    /// start at one of these angles.
    /// \param count Approximate number of angles
    /// \param isExtension Division is used for an extension of the shading by growing
    ///        circles. They can be much larger than the area, so the angles are more dense, where it is needed.
    std::vector<PDFReal> getAngles(size_t count, bool isExtension) const;

private:
    enum class Type
    {
        Empty,
        Axial,
        Radial
    };

    /// Circles (r + s * dr) with the centers (c + s * d) touch each other in one point, when the length
    /// of d is equal to dr. The coordinates in a document are rounded, so the difference of squares, which is
    /// relatively lesser than this value, is considered as zero.
    static constexpr PDFReal TANGENT_TOLERANCE = 1e-6;

    /// If the difference of the squares is relatively greater than this value, then the parameter is
    /// computed by a simple formula. It isn't precise enough, if the circles almost touch each other.
    static constexpr PDFReal SIMPLE_TOLERANCE = 1e-3;

    /// The radius of a circle, which is an apex (its radius is zero), is computed with a rounding error,
    /// so it can be negative. The tolerance is relative to the numbers, from which it is computed.
    static constexpr PDFReal RADIUS_TOLERANCE = 1e-12;

    /// Returns true, if the shading is painted for given parameter
    bool isValid(PDFReal parameter) const;

    /// Returns final parameter of a point for its (not bounded) parameter
    PDFReal getBoundedParameter(PDFReal parameter) const;

    /// Returns parameter for the radial shading, coordinates are relative to the start center
    PDFReal getRadialParameter(PDFReal x, PDFReal y) const;

    /// Computes parameters of a row of points for the radial shading, whose circles don't almost touch each other
    /// (m_isSimple). Coordinates are relative to the start center, see \p getParameters.
    void getSimpleRadialParameters(PDFReal x, PDFReal y, const QPointF& step, size_t count, PDFReal* parameters) const;

    /// Replaces not bounded parameters by the final ones. Their circles must have a valid radius.
    void boundParameters(PDFReal* parameters, size_t count) const;

    /// Computes the parameters of the circles, on which the point lies. The point is
    /// relative to the center of the circle with parameter 0. Returns number of parameters.
    int getCircles(PDFReal x, PDFReal y, PDFReal& parameter1, PDFReal& parameter2) const;

    /// Returns how far (as a parameter, 0 at the end circle) the shading must be extended behind
    /// the end circle to paint the area.
    PDFReal getExtension(const QRectF& area) const;

    /// Returns the geometry in the opposite direction (parameter s becomes 1 - s)
    PDFShadingGeometry reversed() const;

    Type m_type = Type::Empty;
    bool m_extendStart = false;
    bool m_extendEnd = false;
    bool m_isTangent = false;   ///< Circles touch each other in one point
    bool m_isSimple = false;    ///< Parameter of the radial shading can be computed by a simple formula
    PDFReal m_x = 0.0;          ///< Start point
    PDFReal m_y = 0.0;
    PDFReal m_dx = 0.0;         ///< Vector from the start point to the end point
    PDFReal m_dy = 0.0;
    PDFReal m_r = 0.0;          ///< Start radius
    PDFReal m_dr = 0.0;         ///< Difference of the radii
    PDFReal m_a = 0.0;          ///< Coefficient of s^2 (radial), or square of the length of the axis (axial)
};

}   // namespace pdf

#endif // PDFSHADINGGEOMETRY_H
