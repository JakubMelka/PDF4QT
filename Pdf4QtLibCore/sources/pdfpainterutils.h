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

#ifndef PDFPAINTERUTILS_H
#define PDFPAINTERUTILS_H

#include "pdfglobal.h"

#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QTransform>

namespace pdf
{
class PDFPageContentProcessorState;

/// RAII wrapper for painter save/restore
class PDFPainterStateGuard
{
public:
    explicit inline PDFPainterStateGuard(QPainter* painter) :
        m_painter(painter)
    {
        m_painter->save();
    }

    inline ~PDFPainterStateGuard()
    {
        m_painter->restore();
    }

private:
    QPainter* m_painter;
};

class PDF4QTLIBCORESHARED_EXPORT PDFPainterHelper
{
public:
    /// Draws bubble using painter. Bubble is aligned to the point, colored with color
    /// and inside bubble, text is being paint. Bubble bounding box is being returned.
    /// \param painter Painter
    /// \param point Position of the bubble
    /// \param color Color of the bubble
    /// \param text Text inside the bubble
    /// \param alignment Bubble alignment relative to the bubble position point
    static QRect drawBubble(QPainter* painter, QPoint point, QColor color, QString text, Qt::Alignment alignment);

    /// Creates pen from painter graphicState (NoPen, if the stroking color is transparent - the color space /None)
    static QPen createPenFromState(const PDFPageContentProcessorState* graphicState, double alpha);

    /// Creates pen of the given color with the line parameters of the graphicState
    static QPen createPenFromState(QColor color, const PDFPageContentProcessorState* graphicState, double alpha);

    /// Creates brush from painter graphicState (NoBrush, if the filling color is transparent)
    static QBrush createBrushFromState(const PDFPageContentProcessorState* graphicState, double alpha);

    /// Returns true, if the paint device consists of pixels (an image, a widget, ...), so the lines and the
    /// areas are prepared by \p PDFDeviceGeometry for it. A device, which keeps the vector graphics (a PDF
    /// writer, a printer), gets them as they are in the document.
    static bool isPixelDevice(const QPaintDevice* device);

    /// Paints the path with the pen and the brush (a style NoPen, NoBrush paints nothing) as an object of
    /// the page. On a device of pixels the thin lines and areas are widened (\p PDFDeviceGeometry), on the
    /// others the path is painted as it is. The path is filled first, then stroked. The pen is one of
    /// \p createPenFromState (its dashes are in units of its width, of the user space for the width 0).
    /// \param painter Painter, its world transform maps the path to the device
    /// \param path Path
    /// \param pen Pen
    /// \param brush Brush
    /// \param isText The path is a glyph (the glyphs are not widened)
    /// \param minimumFillWidth Known lower bound of the width of the subpaths in pixels
    ///        (\p PDFDeviceGeometry::getMinimumSubpathWidth), 0 = not known
    static void drawPath(QPainter* painter, const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth);
};

/// Geometry of the lines and of the areas on a device of pixels: the rule, that no shape disappears because
/// it is thinner than a pixel, and the dashes and the points of a stroked path. Everything, which draws the
/// content of a page into pixels, has to use this class, so the engines agree with each other.
///
/// ISO 32000-2, 10.7.4 paints each pixel touched by a shape, however small the common part is. With smoothed
/// edges (the coverage of a pixel by its area) this is replaced by a minimal width of a shape, one pixel by
/// default. The rule, exactly:
///
///  - **Stroke.** The pen is a circle in the user space, its diameter is the line width. The linear part of
///    the matrix maps it to an ellipse of the device. Each of the two axes of the ellipse, which is shorter
///    than the minimal width, is lengthened to the minimal width (its direction stays), the other one does not
///    change. The line width 0 has both axes of the minimal width (8.4.3.2). The center line of the path and
///    the lengths of the dashes do not change. A stroked text is a stroke as any other. Exception: an object, which is
///    filled and stroked by one operator (B, text rendering modes 2 and 6) with the same color and alpha, is one shape
///    and its fill has the minimal width already. Its stroke keeps its width, unless it is 0. (A thin stroke of this
///    kind makes letters a little bolder.)
///  - **Fill, except of the glyphs of a text** (10.7.4 leaves them to another algorithm). Each subpath is taken
///    alone. The direction u is the one of its longest straight segment (of a segment of the control polygon
///    for a curve), n is perpendicular to it, both in the device. A subpath, whose extent along n is shorter
///    than the minimal width, is thin. It is replaced by the rectangle with sides along u and n, whose center
///    is the center of the extents of the subpath; its side along n is the minimal width, its side along u is
///    the extent of the subpath, at least the minimal width. The thin subpaths are painted as the union of
///    their rectangles. A thin subpath, whose center lies inside of the other subpaths of the path by its fill
///    rule, stays as it is (it is a hole, or it changes nothing).
///  - **Clip, image, shading.** No rule: a clip is exactly its area.
///
/// Dashes and points (8.4.3.6, 8.5.3.2), the engines do not draw them correctly by themselves:
///
///  - A dash of zero length has its caps: a circle for the round ones, a square turned by the direction of
///    the path for the projecting ones, nothing for the butt ones.
///  - A subpath of zero length (more points at one place, a closed point) is a circle for the round caps, else
///    nothing.
///  - The dashes of a closed subpath, which begin and end by a dash, are joined there.
class PDF4QTLIBCORESHARED_EXPORT PDFDeviceGeometry
{
public:
    /// \param userToDevice Matrix of the user space of the paths to the pixels of the device
    /// \param minimumWidth Minimal width of a shape in pixels, 0 = a stroke keeps its width
    explicit PDFDeviceGeometry(const QTransform& userToDevice, PDFReal minimumWidth = 1.0);

    /// Line to be stroked
    struct Stroke
    {
        QPainterPath path;          ///< Center line in its own space
        QPen pen;                   ///< Solid pen in the space of the center line, NoPen = nothing is stroked
        QTransform matrix;          ///< Matrix of the space of the center line to the device
        bool isUserSpace = true;    ///< The space of the center line is the user space of the path (\p matrix is the matrix of the geometry)
    };

    /// Area to be filled
    struct Fill
    {
        QPainterPath path;          ///< Subpaths, which are not thin (user space, the fill rule of the original path)
        QPainterPath thinPath;      ///< Widened subpaths (user space, nonzero rule)
    };

    /// Returns the line, which strokes the path by the pen. The pen is never dashed: the dashes are the subpaths
    /// of the center line.
    /// \param path Path in the user space
    /// \param pen Pen in the user space. Its dash pattern and its offset are in units of the line width as
    ///        usual, for the line width 0 in units of the user space.
    Stroke getStroke(const QPainterPath& path, const QPen& pen) const;

    /// Returns the area covered by the stroke of the path in the user space (nonzero rule). It is empty, if the
    /// matrix is not invertible.
    QPainterPath getStrokeOutline(const QPainterPath& path, const QPen& pen) const;

    /// Returns the area of the filled path. It is not for the glyphs of a text.
    /// \param path Path in the user space
    /// \param minimumFillWidth Known lower bound of the width of the subpaths in pixels, 0 = not known
    Fill getFill(const QPainterPath& path, PDFReal minimumFillWidth = 0.0) const;

    /// Returns the smallest width of the subpaths of the path (the extent along n of the rule of the fill) in
    /// the target space of the matrix; infinity for a path without a subpath. It is computed once for a path,
    /// which is drawn in more sizes: the width in pixels is at least this one times the smaller scale of the rest
    /// of the matrix (\p getMinimumScale).
    /// \param path Path
    /// \param matrix Matrix applied to the path
    static PDFReal getMinimumSubpathWidth(const QPainterPath& path, const QTransform& matrix);

    /// Returns the smallest length, to which a unit of the user space is mapped (in any direction)
    PDFReal getMinimumScale() const { return m_minimumScale; }

    /// Returns true, if a subpath with at least two points has all of them at one place
    static bool hasZeroLengthSubpath(const QPainterPath& path);

    /// Adds a segment of a negligible length to the point at the end of the path. QPainterPath drops a segment
    /// of zero length, so a subpath of zero length would be lost without it.
    static void addZeroLengthSegment(QPainterPath* path);

private:
    QTransform m_matrix;
    PDFReal m_minimumWidth;
    PDFReal m_minimumScale;     ///< Smaller singular value of the linear part of the matrix
    PDFReal m_maximumScale;     ///< Larger singular value
};

}   // namespace pdf

#endif // PDFPAINTERUTILS_H
