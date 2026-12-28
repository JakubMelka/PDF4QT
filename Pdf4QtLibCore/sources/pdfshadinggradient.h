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

#ifndef PDFSHADINGGRADIENT_H
#define PDFSHADINGGRADIENT_H

#include "pdfshadingcolors.h"
#include "pdfshadinggeometry.h"

#include <QImage>
#include <QPainterPath>
#include <QTransform>

#include <array>
#include <vector>

namespace pdf
{
class PDFMesh;
class PDFColorConvertor;

/// An axial or radial shading prepared for painting: geometry of the shading, its colors in the
/// RGB color space (three components) and the matrix. The color of each pixel is computed
/// directly from them, so the shading is exact at any zoom, and
/// it is small in memory. \sa PDFShadingGradientPainter
class PDF4QTLIBCORESHARED_EXPORT PDFShadingGradient
{
public:
    /// Creates a gradient, which paints nothing
    explicit PDFShadingGradient() = default;

    /// Creates a gradient. If the matrix isn't invertible, then the gradient paints nothing.
    /// \param geometry Geometry of the shading
    /// \param colors Colors of the shading, red, green and blue component
    /// \param matrix Matrix, which transforms the space of the geometry to the target space
    /// \param area Rectangle in the target space, only this part of the shading is needed
    explicit PDFShadingGradient(const PDFShadingGeometry& geometry, PDFShadingColors colors, const QTransform& matrix, const QRectF& area);

    /// Returns true, if the gradient paints nothing
    bool isEmpty() const { return m_geometry.isEmpty() || m_colors.isEmpty(); }

    const PDFShadingGeometry& getGeometry() const { return m_geometry; }
    const PDFShadingColors& getColors() const { return m_colors; }

    /// Returns the matrix, which transforms the space of the geometry to the target space
    const QTransform& getMatrix() const { return m_matrix; }

    /// Returns the rectangle in the target space, which is painted
    const QRectF& getArea() const { return m_area; }

    /// Transforms the target space by the matrix
    void transform(const QTransform& matrix);

    /// Converts the colors
    void convertColors(const PDFColorConvertor& colorConvertor);

    /// Part of the gradient, which has a single color
    struct Strip
    {
        PDFReal start = 0.0;        ///< Parameter of the geometry
        PDFReal end = 0.0;
        QRgb color = 0;
        bool isExtension = false;   ///< Strip is before the start, or behind the end of the shading
    };

    /// Divides the gradient into strips with a single color, in the order of painting.
    /// Strips, which don't touch the area, are left out.
    std::vector<Strip> createStrips() const;

    /// Filled shape
    struct Shape
    {
        QPainterPath path;
        QRgb color = 0;
    };

    /// Creates shapes for a vector file, they are to be painted in the order. The shapes of consecutive strips
    /// overlap, so there is no seam between them, but they can't be painted with an opacity.
    std::vector<Shape> createShapes() const;

    /// Adds triangles, which cover the area of the gradient (without overlaps, if
    /// the circles of the shading don't overlap), to the mesh.
    void addTriangles(PDFMesh& mesh) const;

    /// Returns estimate of number of bytes, which this object occupies in memory (without its own size)
    qint64 getMemoryConsumptionEstimate() const { return m_colors.getMemoryConsumptionEstimate(); }

private:
    /// Largest number of strips between the start and the end of the shading
    static constexpr int MAXIMUM_STRIP_COUNT = 4096;

    /// Adds an arc to the path. It is connected to the
    /// current point of the path by a line.
    static void addArc(QPainterPath& path, const QPointF& center, PDFReal radius, PDFReal startAngle, PDFReal endAngle);

    /// Creates path of the area, through which the lines (circles)
    /// go, if the parameter changes from \p start to \p end (in the space of the geometry).
    QPainterPath createStripPath(PDFReal start, PDFReal end) const;

    /// Returns two vectors from the center of a line of the axial shading to the
    /// points on this line, between which is the whole area.
    std::array<QPointF, 2> getLineVectors() const;

    /// Returns the area in the space of the geometry
    QRectF getGeometryArea() const { return m_matrix.inverted().mapRect(m_area); }

    PDFShadingGeometry m_geometry;
    PDFShadingColors m_colors;
    QTransform m_matrix;
    QRectF m_area;
};

/// Paints a gradient to a picture. The colors are read from a table, whose size depends on the number of the painted pixels. Where
/// the table isn't fine enough (jumps of the color, or a large zoom), the exact color is computed. The pixels, in
/// which the color changes much (edges of the shading, jumps of the color), are smoothed. They are found by the
/// colors in the middles of the pixels, so a part of the shading thinner than a pixel can be missed.
///
/// The object doesn't change, so parts of the picture can be painted from more threads at once.
class PDF4QTLIBCORESHARED_EXPORT PDFShadingGradientPainter
{
public:
    /// Creates painter of the gradient
    /// \param gradient Gradient. It must exist longer than the painter.
    /// \param matrix Invertible matrix, which transforms the target space of the gradient to the pixels
    /// \param pixelCount Approximate number of pixels, which will be painted
    explicit PDFShadingGradientPainter(const PDFShadingGradient& gradient, const QTransform& matrix, size_t pixelCount);

    /// Paints the gradient over the content of the picture
    /// \param image Picture in the format Format_ARGB32_Premultiplied
    /// \param topRow The ordinate of the top row of the picture (a large area is painted by parts)
    void paint(QImage* image, int topRow) const;

    /// Returns number of colors in the table
    size_t getTableSize() const { return m_table.size() - 1; }

private:
    static constexpr size_t MINIMAL_TABLE_SIZE = 64;
    static constexpr size_t MAXIMUM_TABLE_SIZE = 4097;

    /// Color, which means, that the exact color must be computed (no other color is translucent)
    static constexpr QRgb EXACT_COLOR = 0x01000000;

    /// Variation of the color of a point, which is not painted. It is far from all other variations.
    static constexpr int NOT_PAINTED_VARIATION = -(1 << 28);

    /// Largest variation of the color
    static constexpr int MAXIMUM_VARIATION = 1 << 27;

    /// Pixel is smoothed, if it differs from a neighbor more than by this variation (in levels of 8-bit color)
    static constexpr int SMOOTHED_VARIATION = 32;

    /// Color of a point
    struct Color
    {
        QRgb color = 0;     ///< Color, zero, if the point is not painted
        int variation = NOT_PAINTED_VARIATION;
    };

    /// Colors of the pixels of a row, with one more pixel at its both ends
    struct Row
    {
        std::vector<PDFReal> parameters;
        std::vector<QRgb> colors;
        std::vector<int> variations;
    };

    Color getExactColor(PDFReal parameter) const;

    /// Returns color for the parameter (it can also be PDFShadingGeometry::NOT_PAINTED)
    Color getColor(PDFReal parameter) const;

    void fillRow(Row& row, int y) const;

    /// Returns color of a smoothed pixel painted over the background
    QRgb getSmoothedColor(int x, int y, QRgb background) const;

    const PDFShadingGradient& m_gradient;
    QTransform m_matrix;            ///< Matrix, which transforms the pixels to the space of the geometry
    PDFReal m_tableScale = 0.0;
    std::vector<Color> m_table;     ///< The first item is for the points, which are not painted
};

}   // namespace pdf

#endif // PDFSHADINGGRADIENT_H
