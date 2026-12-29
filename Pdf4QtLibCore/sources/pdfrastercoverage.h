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

#ifndef PDFRASTERCOVERAGE_H
#define PDFRASTERCOVERAGE_H

#include "pdfglobal.h"
#include "pdfrasterscene.h"

#include <QRect>
#include <QTransform>

#include <memory>
#include <vector>

namespace pdf
{

/// Plane of floats of a part of the page. The first value of a row is aligned for the kernels, the pixel [x, y] of the page
/// is at data[(y - area.top()) * rowLength + x - area.left()].
struct PDFRasterPlane
{
    float* data = nullptr;
    int rowLength = 0;
    QRect area;

    float* getRow(int y) const { return data + qsizetype(y - area.top()) * rowLength; }
};

/// What is in an area. Empty and Full are found without writing into the plane, whose content is undefined then.
enum class PDFRasterFill
{
    Empty,
    Full,
    Partial
};

/// Shape in the device: polygons with their fill rule, immutable. The coverage of a pixel is the area of its part inside of the
/// shape. It depends only on the shape and on the pixel, never on the area, for which it is computed: the values are the same bits
/// for every division of the page into tiles. All coordinates are absolute, y goes down.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterShape
{
public:
    /// Buffers of one thread, reused from call to call
    class Workspace;

    struct Edge
    {
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;
    };

    /// Filled area. Thin subpaths are widened by PDFDeviceGeometry, except of the glyphs and clips.
    /// \param geometry Geometry
    /// \param toDevice From the geometry to the device
    /// \param page The whole picture (never the drawn part of it): larger shapes are cut by it
    /// \param isWidened Has a thin subpath the minimal width?
    static PDFRasterShape createFill(const PDFRasterGeometry& geometry, const QTransform& toDevice, const QRect& page, bool isWidened);

    /// Outline of a stroke with its dashes, by the rules of PDFDeviceGeometry
    static PDFRasterShape createStroke(const PDFRasterGeometry& geometry, const PDFRasterStroke& stroke, const QTransform& toDevice, const QRect& page);

    /// Pixels touched by the shape
    const QRect& getBounds() const { return m_bounds; }
    bool isEmpty() const { return m_bounds.isEmpty(); }

    /// Is the shape one rectangle with the sides parallel to the axes?
    bool isRectangle() const { return m_isRectangle; }

    /// Computes the coverage of the pixels of the plane
    PDFRasterFill getCoverage(const PDFRasterPlane& plane, Workspace& workspace) const;

private:
    std::vector<Edge> m_edges;
    QRect m_bounds;
    Qt::FillRule m_fillRule = Qt::WindingFill;
    bool m_isRectangle = false;
};

/// Clips of a scene prepared for a matrix. Nested clips are intersected once (5.7, Intersection of shapes). Immutable, for more threads.
class PDF4QTLIBCORESHARED_EXPORT PDFRasterClips
{
public:
    PDFRasterClips(const std::vector<PDFRasterClipNode>& nodes, const QTransform& toDevice, const QRect& page);

    /// Pixels touched by the clip
    QRect getBounds(int clip) const;

    /// Computes the coverage of the pixels of the plane by the clip with all its parents
    PDFRasterFill getCoverage(int clip, const PDFRasterPlane& plane, PDFRasterShape::Workspace& workspace) const;

    /// Intersects the shape with the clip, if both are simple, so a common edge is not counted twice. The clip must not be used
    /// for the result any more.
    /// \returns false, if they are not simple: the coverage of the shape has to be multiplied by that of the clip
    bool intersect(PDFRasterShape* shape, int clip) const;
};

}   // namespace pdf

#endif // PDFRASTERCOVERAGE_H
