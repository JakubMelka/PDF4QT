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

#include <functional>
#include <vector>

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

    /// QPen refuses a width of 32768 and more and keeps its old one, but a line of a content can have any width (a matrix makes
    /// it smaller). A pen of such a width is in a larger unit, a power of two: the path is divided by it, the
    /// matrix is multiplied by it, and the result is the same. All the other widths have the unit 1.
    /// \param lineWidth Line width in the user space
    /// \returns Size of the unit of the pen in the user space
    static PDFReal getPenUnit(PDFReal lineWidth);

    /// Creates pen from painter graphicState (NoPen, if the stroking color is transparent - the color space /None). Its width
    /// is in the unit \p getPenUnit of the line width of the state.
    static QPen createPenFromState(const PDFPageContentProcessorState* graphicState, double alpha);

    /// Creates pen of the given color with the line parameters of the graphicState
    static QPen createPenFromState(QColor color, const PDFPageContentProcessorState* graphicState, double alpha);

    /// Creates brush from painter graphicState (NoBrush, if the filling color is transparent)
    static QBrush createBrushFromState(const PDFPageContentProcessorState* graphicState, double alpha);

    /// Returns true, if the paint device consists of pixels (an image, a widget, ...), so the lines and the
    /// areas are prepared by \p PDFDeviceGeometry for it. A device, which keeps the vector graphics (a PDF
    /// writer, a printer), gets them as they are in the document.
    static bool isPixelDevice(const QPaintDevice* device);

    /// Clips by the path (intersects the clip). A path without an area, or with an invalid number (\p PDFDeviceGeometry::Range), hides
    /// everything. The hint Antialiasing of the painter is set and stays so: QPainter creates all its clips again, when the hint is
    /// changed. See \p PDFPainterClip for the clips of a page.
    /// \param painter Painter, its world transform maps the path to the device
    /// \param path Path
    /// \param isAntialiased Is the edge of the clip smoothed?
    static void intersectClip(QPainter* painter, const QPainterPath& path, bool isAntialiased);

    /// Returns the image, whose opacity is multiplied by the constant alpha (the same image for the alpha 1.0)
    /// \param image Image, with or without an alpha channel
    /// \param alpha Constant alpha
    static QImage getImageWithAlpha(const QImage& image, PDFReal alpha);

    /// Returns the visible area of the painter in pixels: the device within the clip
    static QRectF getVisibleDeviceArea(QPainter* painter);

    /// Prepares an image to be drawn by the matrix of its unit square (8.9.5.1, the first row is at the top) to the
    /// device. Only the visible part of an image magnified over the coordinates of the paint engines is left.
    /// \param[in,out] image Image
    /// \param[in,out] unitToUser Matrix of the unit square to the user space of the painter; of the part, when the image was cut
    /// \param userToDevice Matrix of the user space to the device
    /// \param visibleArea Visible area of the device
    /// \returns false, when nothing of the image can be painted
    static bool prepareImage(QImage* image, QTransform* unitToUser, const QTransform& userToDevice, const QRectF& visibleArea);

    /// Prepares an image to be drawn by the painter, whose user space is the unit square. The visible area (it is slow under many clips) is
    /// computed only for an image, which is too large.
    static bool prepareImage(QImage* image, QTransform* unitToUser, QPainter* painter);

    /// Returns true, if the path is one rectangle with the sides parallel to the axes
    /// \param path Path
    /// \param[out] rectangle The rectangle
    /// \param tolerance Largest difference of two coordinates, which are the same
    static bool isRectangle(const QPainterPath& path, QRectF* rectangle, PDFReal tolerance = 0.0);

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
    /// \param penUnit Size of the unit of the pen in the user space (\p getPenUnit). The brush is a plain color, if it is not 1.
    static void drawPath(QPainter* painter, const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth, PDFReal penUnit = 1.0);
};

/// Clips of a page drawn by QPainter. QPainter rounds a clip, which is a rectangle, to whole pixels on an image. It is fast, and the parts of
/// a page, which have a common edge of their clips, have no pale line between them, so all clips are left to it, except of those thinner than
/// a pixel. They would be lost, or have a whole pixel. The exact intersection of the rectangular clips is known here, however many
/// times a clip is repeated, and under a thin one
///
///  - an area of a color is cut by the exact rectangle, so its pixel has the coverage of the common part of the area and of the clip;
///  - a picture has the whole pixels of the rounded clip as anywhere else, and if there are none, the pixels touched by the clip with its
///    coverage.
///
/// The object has to be saved and restored together with the painter, and all has to be drawn by it.
class PDF4QTLIBCORESHARED_EXPORT PDFPainterClip
{
public:
    /// \param painter Painter, it can have its own clip
    /// \param isAntialiased Are the edges of the clips smoothed? If not, a thin clip is not treated in a special way. The painter gets this
    ///        hint now: QPainter creates all its clips again (without the smoothed edges), when the hint is changed under them.
    explicit PDFPainterClip(QPainter* painter, bool isAntialiased);

    void save() { m_stack.push_back(m_state); }
    void restore();

    /// Clips by the path, see \p PDFPainterHelper::intersectClip
    void intersect(const QPainterPath& path);

    /// Clips everything
    void hideEverything();

    /// Is the clip thinner than a pixel?
    bool isThin() const { return m_state.isThin; }

    /// Returns the exact thin clip in the device
    const QRectF& getThinRectangle() const { return m_state.rectangles.front(); }

    /// Paints the path, see \p PDFPainterHelper::drawPath
    void drawPath(const QPainterPath& path, const QPen& pen, const QBrush& brush, bool isText, PDFReal minimumFillWidth, PDFReal penUnit = 1.0) const;

    /// Draws an image to the unit square of the user space (8.9.5.1, the first row is at the top). If its sides are parallel to the axes,
    /// they are rounded to whole pixels: the strips of a scan have common edges, and a smoothed one would be a pale line. Only the
    /// pixels at the sides are changed, the others have the samples at their exact places.
    void drawImage(const QImage& image) const;

    /// Draws a picture by the function
    void drawPicture(const std::function<void()>& draw) const;

private:
    /// Most rectangles of one clip, which are known
    static constexpr int MAXIMUM_RECTANGLES = 16;

    struct State
    {
        QList<QRectF> rectangles;       ///< Intersection of the rectangular clips in the device, more disjoint rectangles; empty = no clip
        bool isThin = false;            ///< The intersection is one thin rectangle
        bool isRectangular = true;      ///< The painter has no other clip, so it can be replaced
    };

    /// Returns the rectangles of a path, which consists only of disjoint rectangles parallel to the axes of the device
    QList<QRectF> getRectangles(const QPainterPath& path, const QTransform& deviceTransform) const;

    /// Sets a clip of whole pixels
    void setPixels(const QRectF& pixels, Qt::ClipOperation operation) const;

    /// Operation, by which a clip inside of the thin one is set. A clip already rounded could have lost the pixels.
    Qt::ClipOperation getThinOperation() const { return m_state.isRectangular ? Qt::ReplaceClip : Qt::IntersectClip; }

    QPainter* m_painter;
    bool m_isAntialiased;
    State m_state;
    std::vector<State> m_stack;
};

/// Geometry of the lines and of the areas on a device of pixels: the rule, that no shape disappears because
/// it is thinner than a pixel, and the dashes and the points of a stroked path. Everything, which draws the
/// content of a page into pixels, has to use this class, so the engines agree with each other.
///
/// ISO 32000-2, 10.7.4 paints each pixel touched by a shape, however small the common part is. With smoothed
/// edges a pixel is painted by the part of its area, which the shape covers, so a thin shape is pale. That is right:
/// a table on a small page would be a black area, if each of its lines had a whole pixel. Only a shape, which would
/// be too pale to be seen, is widened to the minimal width \p MINIMUM_WIDTH. The rule, exactly:
///
///  - **Stroke.** The line width 0 is the thinnest line of the device (8.4.3.2): \p HAIRLINE_WIDTH. For the
///    others, the pen is a circle in the user space, its diameter is the line width. The linear part of
///    the matrix maps it to an ellipse of the device. Each of the two axes of the ellipse, which is shorter
///    than the minimal width, is lengthened to the minimal width (its direction stays), the other one does not
///    change. The center line of the path and
///    the lengths of the dashes do not change. A stroked text is a stroke as any other. Exception: an object, which is
///    filled and stroked by one operator (B, text rendering modes 2 and 6), is seen by its fill already. Its stroke
///    keeps its width, unless it is 0. (A widened stroke would make letters bolder, and a stroke of another color would
///    cover a thin fill.)
///  - **Fill, except of the glyphs of a text** (10.7.4 leaves them to another algorithm). Each subpath is taken
///    alone. The direction u is the one of its longest straight segment (of a segment of the control polygon
///    for a curve), n is perpendicular to it, both in the device. A subpath, whose extent along n is shorter
///    than the minimal width, is thin. It is replaced by the rectangle with sides along u and n, whose center
///    is the center of the extents of the subpath; its side along n is the minimal width, its side along u is
///    the extent of the subpath, at least the minimal width. A subpath without any area (a rectangle of zero height, a
///    line) has the minimal width \p ZERO_AREA_WIDTH. The thin
///    subpaths are painted as the union of their rectangles. A thin subpath, whose center lies inside of the other
///    subpaths of the path by its fill rule, stays as it is (it is a hole, or it changes nothing).
///  - **Pattern.** An area filled or stroked by a pattern has the same rule as by a color.
///  - **Clip, image, stencil mask, the operator sh.** No rule: a clip is exactly its area.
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
    /// Minimal width of a shape in pixels. It is a compromise measured on 48 pages: the mean error of a page of 84 pixels
    /// against a large drawing is 0.98 without a minimal width, 1.23 with 0.1, 3.12 with 0.25, and with a whole pixel the
    /// tables become black.
    static constexpr PDFReal MINIMUM_WIDTH = 0.1;

    /// Minimal width of a filled subpath without any area in pixels. Nothing would be seen of it otherwise, and
    /// there are only a few of them on a page.
    static constexpr PDFReal ZERO_AREA_WIDTH = 0.25;

    /// Width of a line of the width 0 in pixels
    static constexpr PDFReal HAIRLINE_WIDTH = 1.0;

    /// Largest absolute value of a coordinate in the device, which is given to a paint engine, to a stroker or to an operation
    /// with paths. A document can have any numbers, and a matrix can overflow: such coordinates are cast to integers there, or
    /// their computation does not end.
    static constexpr PDFReal MAXIMUM_COORDINATE = 1.0e9;

    /// Largest absolute value of a coordinate of a stroked line in the device. The strokers of the paint engines do not finish some of the
    /// larger curves.
    static constexpr PDFReal MAXIMUM_STROKE_COORDINATE = 2097152.0;

    /// Shapes with larger coordinates are cut by the square from -LIMITED_COORDINATE to LIMITED_COORDINATE. No device is so large.
    static constexpr PDFReal LIMITED_COORDINATE = 1048576.0;

    /// What can be done with a shape. It is the only rule for the numbers of a document, all the ways of drawing have to use it.
    enum class Range
    {
        Drawable,   ///< All coordinates are at most \p MAXIMUM_COORDINATE: the shape is drawn as it is (every ordinary page)
        Large,      ///< Larger coordinates: the shape has to be cut (\p getDrawablePath, \p getStroke). A line is cut already, when it
                    ///< is not \p isStrokeDrawable.
        Invalid     ///< A coordinate is not a finite number: the shape is not painted, a clip by it hides everything
    };

    /// Range of the box in the device
    static Range getRange(const QRectF& deviceBox);

    /// Range of the path mapped to the device by the matrix. All its points are tested. The content processor does it once
    /// for each path and clip of a content (an invalid one is not painted), the ways of drawing use only the box then.
    static Range getRange(const QPainterPath& path, const QTransform& userToDevice);

    /// Range of the path by its box. It leaves out the points, which are not numbers already in the path (a path mapped by an
    /// overflowed matrix).
    static Range getBoxRange(const QPainterPath& path, const QTransform& userToDevice) { return getRange(userToDevice.mapRect(path.controlPointRect())); }

    /// Can a line with this box in the device be stroked by a paint engine?
    static bool isStrokeDrawable(const QRectF& deviceBox);

    /// Returns the area of the path cut by the rectangle, in the device (its curves are divided to lines)
    /// \param path Path in the user space, an area with its fill rule
    /// \param userToDevice Matrix of the user space to the device
    /// \param rectangle Rectangle in the device
    static QPainterPath cutArea(const QPainterPath& path, const QTransform& userToDevice, const QRectF& rectangle);

    /// Returns the area of the path, which can be drawn: the path itself, a path cut by the square of
    /// \p LIMITED_COORDINATE (its curves are divided to lines), or an empty path. A path with curves is cut also, when it is \p Drawable
    /// and larger than the square, because the paint engines divide a curve to a limited number of lines.
    /// \param path Path in the user space, an area with its fill rule
    /// \param userToDevice Matrix of the user space to the device
    static QPainterPath getDrawablePath(const QPainterPath& path, const QTransform& userToDevice);

    /// \param userToDevice Matrix of the user space of the paths to the device
    /// \param pixelSize Size of a pixel in units of the device, the widths above are multiplied by it
    /// \param isWidened Have the thin shapes the minimal width? If not, only a line of the width 0 has \p HAIRLINE_WIDTH.
    explicit PDFDeviceGeometry(const QTransform& userToDevice, PDFReal pixelSize = 1.0, bool isWidened = true);

    /// Line to be stroked
    struct Stroke
    {
        QPainterPath path;          ///< Center line in its own space
        QPen pen;                   ///< Solid pen in the space of the center line, NoPen = nothing is stroked
        QTransform matrix;          ///< Matrix of the space of the center line to the device
        bool isUserSpace = true;    ///< The space of the center line is the user space of the path (\p matrix is the matrix of the geometry)

        /// Where the elements of \p path are in the stroked path, if it was asked for and the path has only lines: 3.25 is in the quarter of the line from the
        /// element 3 to the element 4, NaN = not known (in curves and in cut lines). Empty = they are the same elements.
        std::vector<PDFReal> positions;
    };

    /// Area to be filled
    struct Fill
    {
        QPainterPath path;          ///< Subpaths, which are not thin (user space, the fill rule of the original path)
        QPainterPath thinPath;      ///< Widened subpaths (user space, nonzero rule)
    };

    /// Returns the line, which strokes the path by the pen. The pen is never dashed: the dashes are the subpaths
    /// of the center line. All its numbers are drawable: a line with an invalid number, or by a pen larger than
    /// \p MAXIMUM_COORDINATE, is not painted, a longer line is cut far outside of the device. The dashes, which are too many, are created
    /// only near of the device, a line is solid, when they are still too many.
    /// \param path Path in the user space
    /// \param pen Pen in the user space. Its dash pattern and its offset are in units of the line width as
    ///        usual, for the line width 0 in units of the user space.
    /// \param hasPositions Are Stroke::positions needed?
    Stroke getStroke(const QPainterPath& path, const QPen& pen, bool hasPositions = false) const;

    /// Returns the solid pen and the space of the center line, where it is a circle, without a line. Those of \p getStroke are the same, if it paints anything.
    /// \param pen Pen, see \p getStroke
    Stroke getPenSpace(const QPen& pen) const;

    /// Returns the area covered by the stroke of the path in the user space (nonzero rule). It is empty, if the
    /// matrix is not invertible. The pen can be larger than \p MAXIMUM_COORDINATE.
    /// \param path Path in the user space
    /// \param pen Pen, see \p getStroke
    /// \param penUnit Size of the unit of the pen in the user space (\p PDFPainterHelper::getPenUnit)
    QPainterPath getStrokeOutline(const QPainterPath& path, const QPen& pen, PDFReal penUnit = 1.0) const;

    /// Returns the area of the filled path as one path with its own fill rule. It is the path itself, unless it has
    /// a thin subpath.
    QPainterPath getFillArea(const QPainterPath& path) const;

    /// Returns the area of the filled path. It is not for the glyphs of a text. The path has to be drawable (\p getDrawablePath).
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

    /// Returns the largest length, to which a unit of the user space is mapped (in any direction)
    PDFReal getMaximumScale() const { return m_maximumScale; }

    /// Returns true, if a subpath with at least two points has all of them at one place
    static bool hasZeroLengthSubpath(const QPainterPath& path);

    /// Adds a segment of a negligible length to the point at the end of the path. QPainterPath drops a segment
    /// of zero length, so a subpath of zero length would be lost without it.
    static void addZeroLengthSegment(QPainterPath* path);

    /// Returns another point at a negligible distance from the point, which is not merged with it by QPainterPath
    static QPointF getNearPoint(const QPointF& point);

private:
    /// Creates the line, see \p getStroke, for a pen, which has the given size in pixels at most
    Stroke createStroke(const QPainterPath& path, const QPen& pen, PDFReal maximumPenSize, bool hasPositions) const;

    /// Cuts the center line of the stroke, when it is too large
    void limitStroke(Stroke* stroke) const;

    QTransform m_matrix;
    PDFReal m_minimumWidth;
    PDFReal m_zeroAreaWidth;
    PDFReal m_hairlineWidth;
    PDFReal m_minimumScale;     ///< Smaller singular value of the linear part of the matrix
    PDFReal m_maximumScale;     ///< Larger singular value
};

}   // namespace pdf

#endif // PDFPAINTERUTILS_H
