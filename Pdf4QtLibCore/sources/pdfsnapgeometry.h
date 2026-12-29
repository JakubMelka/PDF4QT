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

#ifndef PDFSNAPGEOMETRY_H
#define PDFSNAPGEOMETRY_H

#include "pdfsnapper.h"

#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <QTransform>

#include <optional>
#include <vector>

class QPainterPath;

namespace pdf
{

/// The lines of the vector graphics of a page as they are seen, in page coordinates: the corners, the crossings,
/// the middles, the centers of the circles and the lines themselves are places to snap to. It is immutable, when it
/// is built (PDFPrecompiledPage::getSnapGeometry). Text is not a part of it.
class PDF4QTLIBCORESHARED_EXPORT PDFSnapGeometry
{
public:
    explicit PDFSnapGeometry() = default;

    /// Most lines of a page, the lines above are ignored
    static constexpr size_t MAXIMUM_LINE_COUNT = 2000000;

    /// The radius for a place on a line is a part of the radius for the points (a line attracts less)
    static constexpr PDFReal LINE_RADIUS_RATIO = 0.6;

    /// Adds a painted path
    /// \param path Path
    /// \param matrix Matrix from the path to the page coordinates
    /// \param clipRect Visible area in page coordinates (null rectangle = everything is visible)
    /// \param isFilled Path is filled, so its open subpaths are closed
    void addPath(const QPainterPath& path, const QTransform& matrix, const std::optional<QRectF>& clipRect, bool isFilled);

    /// Finds the place to snap to near to the point. The corners, the crossings and the centers of the circles go
    /// first, then the middles of the lines and the foot of the perpendicular from the reference point, then the
    /// nearest place on a line. The nearest one of the same importance is returned.
    /// \param point Point in page coordinates
    /// \param radius Radius in page coordinates
    /// \param referencePoint Previous point, from which the perpendiculars are drawn
    std::optional<PDFSnapInfo::SnapPoint> findPoint(const QPointF& point, PDFReal radius, const std::optional<QPointF>& referencePoint) const;

    /// Returns importance of the snap point type, zero is the most important one
    static int getRank(SnapType type);

    size_t getLineCount() const { return m_lines.size(); }

private:
    struct Line
    {
        QPointF start;
        QPointF end;
        bool isCurve = false;   ///< A part of a curve: it has no middle and its joints are no crossings
    };

    void addLine(const QPointF& start, const QPointF& end, bool isCurve, const std::optional<QRectF>& clipRect);
    void addPoint(SnapType type, const QPointF& point, const std::optional<QRectF>& clipRect);

    /// Adds the center, if the closed curve is a circle
    void addCircleCenter(const std::vector<QPointF>& curvePoints, const std::optional<QRectF>& clipRect);

    std::vector<Line> m_lines;
    std::vector<PDFSnapInfo::SnapPoint> m_points;
};

}   // namespace pdf

#endif // PDFSNAPGEOMETRY_H
