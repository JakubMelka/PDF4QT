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

#include "pdfblpainter.h"
#include "pdffont.h"
#include "pdfpathboolean.h"

#include <QThread>
#include <QRawFont>
#include <QPainterPath>
#include <QPaintEngine>
#include <QPainterPathStroker>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

#if __has_include(<blend2d/blend2d.h>)
  #include <blend2d/blend2d.h>
#else
  #include <blend2d.h>
#endif

// Compatibility layer between blend2d's snake_case API (>= 0.20) and the
// older camelCase API (< 0.20). Each wrapper below detects, at compile time,
// which spelling the installed blend2d headers actually provide and forwards
// to it, so the call sites in this file can always use the snake_case name
// regardless of which blend2d version is installed.
namespace blcompat
{

template <typename T, typename... Args>
decltype(auto) assign_stops(T& obj, Args&&... args)
{
    if constexpr (requires { obj.assign_stops(args...); })
    {
        return obj.assign_stops(std::forward<Args>(args)...);
    }
    else
    {
        return obj.assignStops(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) blit_image(T& obj, Args&&... args)
{
    if constexpr (requires { obj.blit_image(args...); })
    {
        return obj.blit_image(std::forward<Args>(args)...);
    }
    else
    {
        return obj.blitImage(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) clear_all(T& obj, Args&&... args)
{
    if constexpr (requires { obj.clear_all(args...); })
    {
        return obj.clear_all(std::forward<Args>(args)...);
    }
    else
    {
        return obj.clearAll(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) clip_to_rect(T& obj, Args&&... args)
{
    if constexpr (requires { obj.clip_to_rect(args...); })
    {
        return obj.clip_to_rect(std::forward<Args>(args)...);
    }
    else
    {
        return obj.clipToRect(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) create_from_data(T& obj, Args&&... args)
{
    if constexpr (requires { obj.create_from_data(args...); })
    {
        return obj.create_from_data(std::forward<Args>(args)...);
    }
    else
    {
        return obj.createFromData(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) cubic_to(T& obj, Args&&... args)
{
    if constexpr (requires { obj.cubic_to(args...); })
    {
        return obj.cubic_to(std::forward<Args>(args)...);
    }
    else
    {
        return obj.cubicTo(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) fill_ellipse(T& obj, Args&&... args)
{
    if constexpr (requires { obj.fill_ellipse(args...); })
    {
        return obj.fill_ellipse(std::forward<Args>(args)...);
    }
    else
    {
        return obj.fillEllipse(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) fill_rect(T& obj, Args&&... args)
{
    if constexpr (requires { obj.fill_rect(args...); })
    {
        return obj.fill_rect(std::forward<Args>(args)...);
    }
    else
    {
        return obj.fillRect(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) fill_rect_array(T& obj, Args&&... args)
{
    if constexpr (requires { obj.fill_rect_array(args...); })
    {
        return obj.fill_rect_array(std::forward<Args>(args)...);
    }
    else
    {
        return obj.fillRectArray(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) fill_path(T& obj, Args&&... args)
{
    if constexpr (requires { obj.fill_path(args...); })
    {
        return obj.fill_path(std::forward<Args>(args)...);
    }
    else
    {
        return obj.fillPath(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) line_to(T& obj, Args&&... args)
{
    if constexpr (requires { obj.line_to(args...); })
    {
        return obj.line_to(std::forward<Args>(args)...);
    }
    else
    {
        return obj.lineTo(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) move_to(T& obj, Args&&... args)
{
    if constexpr (requires { obj.move_to(args...); })
    {
        return obj.move_to(std::forward<Args>(args)...);
    }
    else
    {
        return obj.moveTo(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) reset_transform(T& obj, Args&&... args)
{
    if constexpr (requires { obj.reset_transform(args...); })
    {
        return obj.reset_transform(std::forward<Args>(args)...);
    }
    else
    {
        return obj.resetTransform(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) restore_clipping(T& obj, Args&&... args)
{
    if constexpr (requires { obj.restore_clipping(args...); })
    {
        return obj.restore_clipping(std::forward<Args>(args)...);
    }
    else
    {
        return obj.restoreClipping(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_comp_op(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_comp_op(args...); })
    {
        return obj.set_comp_op(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setCompOp(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_fill_alpha(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_fill_alpha(args...); })
    {
        return obj.set_fill_alpha(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setFillAlpha(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_fill_rule(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_fill_rule(args...); })
    {
        return obj.set_fill_rule(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setFillRule(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_fill_style(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_fill_style(args...); })
    {
        return obj.set_fill_style(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setFillStyle(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_global_alpha(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_global_alpha(args...); })
    {
        return obj.set_global_alpha(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setGlobalAlpha(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_hint(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_hint(args...); })
    {
        return obj.set_hint(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setHint(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_alpha(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_alpha(args...); })
    {
        return obj.set_stroke_alpha(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeAlpha(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_caps(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_caps(args...); })
    {
        return obj.set_stroke_caps(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeCaps(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_join(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_join(args...); })
    {
        return obj.set_stroke_join(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeJoin(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_miter_limit(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_miter_limit(args...); })
    {
        return obj.set_stroke_miter_limit(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeMiterLimit(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_style(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_style(args...); })
    {
        return obj.set_stroke_style(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeStyle(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_stroke_width(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_stroke_width(args...); })
    {
        return obj.set_stroke_width(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setStrokeWidth(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) set_transform(T& obj, Args&&... args)
{
    if constexpr (requires { obj.set_transform(args...); })
    {
        return obj.set_transform(std::forward<Args>(args)...);
    }
    else
    {
        return obj.setTransform(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) stroke_line(T& obj, Args&&... args)
{
    if constexpr (requires { obj.stroke_line(args...); })
    {
        return obj.stroke_line(std::forward<Args>(args)...);
    }
    else
    {
        return obj.strokeLine(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) stroke_path(T& obj, Args&&... args)
{
    if constexpr (requires { obj.stroke_path(args...); })
    {
        return obj.stroke_path(std::forward<Args>(args)...);
    }
    else
    {
        return obj.strokePath(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) stroke_rect_array(T& obj, Args&&... args)
{
    if constexpr (requires { obj.stroke_rect_array(args...); })
    {
        return obj.stroke_rect_array(std::forward<Args>(args)...);
    }
    else
    {
        return obj.strokeRectArray(std::forward<Args>(args)...);
    }
}

template <typename T, typename... Args>
decltype(auto) user_transform(T& obj, Args&&... args)
{
    if constexpr (requires { obj.user_transform(args...); })
    {
        return obj.user_transform(std::forward<Args>(args)...);
    }
    else
    {
        return obj.userTransform(std::forward<Args>(args)...);
    }
}

template <typename T>
decltype(auto) thread_count(T& obj)
{
    if constexpr (requires { obj.thread_count; })
    {
        return (obj.thread_count);
    }
    else
    {
        return (obj.threadCount);
    }
}

// The focal radius of a radial gradient (two-point conical gradient) exists since
// blend2d 0.20, older versions have the focal point only (focal radius 0).
template <typename T>
void set_focal_radius(T& values, double focalRadius)
{
    if constexpr (requires { values.r1; })
    {
        values.r1 = focalRadius;
    }
    else
    {
        Q_UNUSED(values);
        Q_UNUSED(focalRadius);
    }
}

}   // namespace blcompat

namespace pdf
{

/// Clipping of the paint engine of Blend2D. Its context can clip only by a rectangle. A clip of another
/// shape is a mask, by which the finished result is mixed with the previous content of the buffer:
///
///  - Before the first object under a clip is drawn, the pixels it can touch are saved. The objects are then
///    drawn directly to the buffer, as if there was no clip (all composition modes work).
///  - When something with another clip is going to be drawn (or at the end), each saved pixel becomes
///    saved * (1 - mask) + drawn * mask.
///
/// So the edge of the clip is smoothed only once for all the objects under it, a path is never cut, and a page
/// without such a clip pays nothing. The buffer is divided into tiles; only the tiles touched by the objects are
/// saved, and those, which are completely inside of the clip, are neither saved nor mixed.
///
/// The context of Blend2D can draw asynchronously in its threads. Waiting for the threads is expensive (0.1 ms and
/// more), and a page can have a thousand of small clips. The objects under a mask are therefore drawn by a second,
/// synchronous context to the same buffer: the asynchronous one is flushed before the first pixel is saved, and it gets no
/// command until the pixels are mixed, so only one of the two works at a time. The masks one after another need
/// no other flush. When there are many objects under one mask, they are given back to the asynchronous context, which is
/// flushed at the end of the mask. The mask and the saved pixels are never given to any of the contexts.
class PDFBLClip
{
public:
    static constexpr int TILE_SIZE = 64;

    /// Shape of a clip with its coverage. The coverage is computed when it is needed, only for the needed part.
    class Mask
    {
    public:
        /// \param path Path in pixels
        /// \param parent Mask, which is cut by the path (nullptr = none)
        /// \param deviceRect Rectangle of the buffer
        explicit Mask(const QPainterPath& path, const Mask* parent, const QRect& deviceRect);

        /// Pixels, outside of which is the mask zero
        const QRect& getBounds() const { return m_bounds; }

        /// Computes the coverage of the rectangle (a part of the bounds)
        void prepare(const QRect& rect);

        /// Returns the coverage of the row from the pixel x. The pixel must be prepared.
        const uint8_t* getRow(int x, int y) const { return m_coverage.data() + size_t(y - m_preparedRect.top()) * size_t(m_preparedRect.width()) + size_t(x - m_preparedRect.left()); }

    private:
        /// Paths with more elements are not intersected, their coverages are multiplied
        static constexpr int MAXIMUM_INTERSECTED_ELEMENTS = 512;

        /// Most paths, whose coverages are multiplied
        static constexpr size_t MAXIMUM_PATH_COUNT = 16;

        /// The intersection of two paths. The curves are divided in a finer grid than PDFPathBoolean would divide them.
        static QPainterPath intersect(const QPainterPath& left, const QPainterPath& right);

        static QPainterPath flatten(const QPainterPath& path);

        std::vector<QPainterPath> m_paths;  ///< The mask is the product of the coverages of these paths
        QRect m_bounds;
        QRect m_preparedRect;
        std::vector<uint8_t> m_coverage;    ///< Coverage of m_preparedRect
    };

    /// The clip in effect: the intersection of a rectangle and of a mask
    struct Node
    {
        // How was the clip created, for its search in the cache. The parent is not held: a content can have any
        // number of clips one after another.
        quint64 id = 0;
        quint64 parentId = 0;           ///< Identifier of the clip, which was cut by this one, 0 = none
        QPainterPath sourcePath;
        QTransform sourceMatrix;

        QRectF rectangle;               ///< Rectangle in pixels, a part of the buffer. Empty = everything is clipped.
        std::shared_ptr<Mask> mask;     ///< nullptr = the clip is only the rectangle
    };

    using NodePointer = std::shared_ptr<const Node>;

    /// Returns true, if the path is a rectangle with the sides parallel to the axes
    static bool isRectangle(const QPainterPath& path, QRectF* rectangle);
};

PDFBLClip::Mask::Mask(const QPainterPath& path, const Mask* parent, const QRect& deviceRect)
{
    m_bounds = path.controlPointRect().intersected(QRectF(deviceRect)).toAlignedRect().intersected(deviceRect);

    if (parent)
    {
        m_bounds = m_bounds.intersected(parent->m_bounds);
        m_paths = parent->m_paths;
    }

    if (m_bounds.isEmpty())
    {
        m_paths.clear();
        return;
    }

    // The intersection of the shapes is exact also at a common edge, the product of the coverages is not
    const bool isSimple = !m_paths.empty() && path.elementCount() <= MAXIMUM_INTERSECTED_ELEMENTS && m_paths.back().elementCount() <= MAXIMUM_INTERSECTED_ELEMENTS;
    if (isSimple || m_paths.size() >= MAXIMUM_PATH_COUNT)
    {
        m_paths.back() = intersect(path, m_paths.back());
        if (m_paths.back().isEmpty())
        {
            m_paths.clear();
            m_bounds = QRect();
        }
    }
    else
    {
        m_paths.push_back(path);
    }
}

QPainterPath PDFBLClip::Mask::flatten(const QPainterPath& path)
{
    constexpr qreal PRECISION = 8.0;
    const QTransform backward = QTransform::fromScale(1.0 / PRECISION, 1.0 / PRECISION);

    QPainterPath result;
    result.setFillRule(path.fillRule());
    for (const QPolygonF& polygon : path.toSubpathPolygons(QTransform::fromScale(PRECISION, PRECISION)))
    {
        result.addPolygon(backward.map(polygon));
        result.closeSubpath();
    }
    return result;
}

QPainterPath PDFBLClip::Mask::intersect(const QPainterPath& left, const QPainterPath& right)
{
    return PDFPathBoolean::intersect(flatten(left), flatten(right));
}

bool PDFBLClip::isRectangle(const QPainterPath& path, QRectF* rectangle)
{
    int elementCount = path.elementCount();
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

    // A thousandth of a pixel: the matrices are not exact
    auto isEqual = [](qreal left, qreal right) { return std::abs(left - right) < 0.001; };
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

class PDFBLPaintEngine : public QPaintEngine
{
public:
    explicit PDFBLPaintEngine(QImage& qtOffscreenBuffer, bool isMultithreaded);

    virtual bool begin(QPaintDevice*) override;
    virtual bool end() override;
    virtual void updateState(const QPaintEngineState& updatedState) override;
    virtual void drawRects(const QRect* rects, int rectCount) override;
    virtual void drawRects(const QRectF* rects, int rectCount) override;
    virtual void drawLines(const QLine* lines, int lineCount) override;
    virtual void drawLines(const QLineF* lines, int lineCount) override;
    virtual void drawEllipse(const QRectF& r) override;
    virtual void drawEllipse(const QRect& r) override;
    virtual void drawPath(const QPainterPath& path) override;
    virtual void drawPoints(const QPointF* points, int pointCount) override;
    virtual void drawPoints(const QPoint* points, int pointCount) override;
    virtual void drawPolygon(const QPointF* points, int pointCount, PolygonDrawMode mode) override;
    virtual void drawPolygon(const QPoint* points, int pointCount, PolygonDrawMode mode) override;
    virtual void drawPixmap(const QRectF& r, const QPixmap& pm, const QRectF& sr) override;
    virtual void drawTextItem(const QPointF& p, const QTextItem& textItem) override;
    virtual void drawTiledPixmap(const QRectF& r, const QPixmap& pixmap, const QPointF& s) override;
    virtual void drawImage(const QRectF& r, const QImage& pm, const QRectF& sr, Qt::ImageConversionFlags flags) override;
    virtual Type type() const override;

    static PaintEngineFeatures getStaticFeatures();

    /// Get BL path from path
    static BLPath getBLPath(const QPainterPath& path);

private:

    /// Get BL matrix from transformation
    static BLMatrix2D getBLMatrix(QTransform transform);

    static BLPoint getBLPoint(const QPointF& point);

    /// Get BL rect from regular rect
    static BLRectI getBLRect(QRect rect);

    /// Get BL rect from regular rect
    static BLRect getBLRect(QRectF rect);

    /// Set pen to the context. The context never gets a dash array: the stroker
    /// of Blend2D does not draw dashes, and its asynchronous rendering copies the
    /// stroke options into a shared state of the render jobs, which is never
    /// destroyed, so the dash array of every dashed stroke leaked. The dashes are
    /// stroked by strokeDashedPath.
    static void setBLPen(BLContext& context, const QPen& pen);

    /// Strokes the path by the current dashed or cosmetic pen: the outline of the
    /// dashes (QPainterPathStroker) is filled by the color of the pen. A cosmetic pen
    /// (width 0, or QPen::setCosmetic) has its width and its dashes in device pixels at
    /// every zoom, as QPainter draws it: the outline is made of the path mapped to the
    /// device and it is filled without the transform. A solid cosmetic pen is stroked
    /// natively in the device space (no outline).
    void strokeDashedPath(const QPainterPath& path);

    /// Largest number of dashes of one dashed stroke (a stroke of more dashes is solid)
    static constexpr qreal MAXIMUM_DASH_COUNT = 100000.0;

    /// The current pen is dashed
    bool isStrokeDashed() const { return m_currentPen.style() > Qt::SolidLine && m_currentPen.style() <= Qt::CustomDashLine; }

    /// The current pen is stroked by its outline (strokeDashedPath): a dashed pen, or a
    /// cosmetic pen - the stroker of Blend2D draws nothing for the width 0 and it would
    /// scale a cosmetic width by the zoom
    bool isStrokeOutlined() const { return isStrokeDashed() || m_currentPen.isCosmetic(); }

    /// Set brush to the context
    static void setBLBrush(BLContext& context, const QBrush& brush);

    /// Returns composition operator
    static BLCompOp getBLCompOp(QPainter::CompositionMode mode);

    /// Creates a Blend2D image, which shares the pixels of the image (in the format
    /// QImage::Format_ARGB32_Premultiplied) instead of copying them. The image is held
    /// by Blend2D until it does not need the pixels anymore - a multithreaded context
    /// draws them later, in its worker threads, after the image has been passed to it.
    /// \param blImage Created Blend2D image
    /// \param image Image to be shared
    static bool createSharedBLImage(BLImage& blImage, const QImage& image);

    /// Releases the image held by the Blend2D image \sa createSharedBLImage
    static void BL_CDECL destroySharedBLImage(void* impl, void* externalData, void* userData) noexcept;

    void drawPathImpl(const QPainterPath& path, bool enableStroke, bool enableFill);

    void setFillRule(Qt::FillRule fillRule);
    void updateFont(QFont newFont);
    void setPathFillMode(PolygonDrawMode mode, QPainterPath& path);
    void updateClipping(std::optional<QRegion> clipRegion,
                        std::optional<QPainterPath> clipPath,
                        Qt::ClipOperation clipOperation);

    bool isStrokeActive() const { return m_currentPen.style() != Qt::NoPen; }
    bool isFillActive() const { return m_currentBrush.style() != Qt::NoBrush; }

    /// Fills or strokes nothing, only prepares the clip for an object, which is going to be drawn: finishes the
    /// objects of another mask, saves the pixels, and sets the rectangular clip of the context.
    /// \param deviceRect Bounding rectangle of the object in pixels
    /// \returns false, if the object is not visible
    bool prepareClipping(const QRectF& deviceRect);

    /// Returns the bounding rectangle in pixels, with the pen, when it is active
    QRectF getDeviceRect(const QRectF& rect, bool isStroked) const;

    /// Mixes the objects drawn under the current mask with the saved pixels
    void finishMask();

    /// Waits, until all commands of the asynchronous context are finished
    void flush();

    /// Sets the context, which gets the next commands. The commands of the previous one are finished, and the
    /// new one gets the current state of the engine.
    void activateContext(BLContext* context);

    /// Number of the objects under one mask, which are drawn synchronously; the others use the threads
    static constexpr int MAXIMUM_SYNCHRONOUS_OBJECTS = 256;

    static constexpr size_t CLIP_CACHE_SIZE = 8;

    /// Pixels saved before the drawing under the mask
    struct SavedTile
    {
        QRect rect;
        size_t offset = 0;  ///< Offset of its pixels in m_savedPixels
    };

    QImage& m_qtOffscreenBuffer;
    std::optional<BLContext> m_blContext;
    std::optional<BLImage> m_blOffscreenBuffer;
    bool m_isMultithreaded;

    QPen m_currentPen;
    QBrush m_currentBrush;
    QFont m_currentFont;
    QTransform m_currentTransform;

    std::optional<BLContext> m_blMaskContext;   ///< Synchronous context for the objects under a mask, it is created, when it is needed
    std::optional<BLImage> m_blMaskBuffer;      ///< The buffer for this context
    BLContext* m_context = nullptr;             ///< The context, which gets the commands
    QPainter::CompositionMode m_currentCompositionMode = QPainter::CompositionMode_SourceOver;
    qreal m_currentOpacity = 1.0;

    uchar* m_bufferPixels = nullptr;            ///< Pixels of the buffer, the contexts write to them
    qsizetype m_bufferBytesPerLine = 0;
    bool m_isFlushed = true;                    ///< Nothing has been drawn since the last flush of the asynchronous context

    bool m_currentIsClipEnabled = false;
    PDFBLClip::NodePointer m_clip;              ///< Current clip, nullptr = no clip
    quint64 m_lastClipId = 0;
    std::vector<PDFBLClip::NodePointer> m_clipCache;    ///< Last created clips, the last one is the newest
    QRectF m_contextClipRect;                   ///< Rectangular clip set to the context, null = none

    std::shared_ptr<PDFBLClip::Mask> m_activeMask;      ///< Mask, under which the objects are being drawn
    int m_maskObjectCount = 0;                  ///< Number of the objects drawn under it
    std::vector<uint8_t> m_tileFlags;           ///< Tiles of the buffer, which have been prepared for m_activeMask
    std::vector<int> m_flaggedTiles;            ///< Indices of the nonzero items of m_tileFlags
    std::vector<SavedTile> m_savedTiles;
    std::vector<uint32_t> m_savedPixels;
};

PDFBLPaintDevice::PDFBLPaintDevice(QImage& offscreenBuffer, bool isMultithreaded) :
    m_offscreenBuffer(offscreenBuffer),
    m_paintEngine(new PDFBLPaintEngine(offscreenBuffer, isMultithreaded))
{

}

PDFBLPaintDevice::~PDFBLPaintDevice()
{
    delete m_paintEngine;
    m_paintEngine = nullptr;
}

int PDFBLPaintDevice::devType() const
{
    return QInternal::CustomRaster;
}

QPaintEngine* PDFBLPaintDevice::paintEngine() const
{
    return m_paintEngine;
}

int PDFBLPaintDevice::metric(PaintDeviceMetric metric) const
{
    switch (metric)
    {
    case QPaintDevice::PdmWidth:
        return m_offscreenBuffer.width();
    case QPaintDevice::PdmHeight:
        return m_offscreenBuffer.height();
    case QPaintDevice::PdmWidthMM:
        return m_offscreenBuffer.widthMM();
    case QPaintDevice::PdmHeightMM:
        return m_offscreenBuffer.heightMM();
    case QPaintDevice::PdmNumColors:
        return m_offscreenBuffer.colorCount();
    case QPaintDevice::PdmDepth:
        return m_offscreenBuffer.depth();
    case QPaintDevice::PdmDpiX:
        return m_offscreenBuffer.logicalDpiX();
    case QPaintDevice::PdmDpiY:
        return m_offscreenBuffer.logicalDpiY();
    case QPaintDevice::PdmPhysicalDpiX:
        return m_offscreenBuffer.physicalDpiX();
    case QPaintDevice::PdmPhysicalDpiY:
        return m_offscreenBuffer.physicalDpiY();
    case QPaintDevice::PdmDevicePixelRatio:
        return m_offscreenBuffer.devicePixelRatio();
    case QPaintDevice::PdmDevicePixelRatioScaled:
        // Jakub Melka: the metric is the device pixel ratio multiplied by the scale, not
        // the scale itself. QPainter divides it back by the scale, so reporting the scale
        // alone would tell the painter, that the ratio is one, and the painting would then
        // happen in the logical pixels instead of in the real ones.
        return qRound(m_offscreenBuffer.devicePixelRatioF() * QPaintDevice::devicePixelRatioFScale());
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    case QPaintDevice::PdmDevicePixelRatioF_EncodedA:
    case QPaintDevice::PdmDevicePixelRatioF_EncodedB:
        return QPaintDevice::encodeMetricF(metric, m_offscreenBuffer.devicePixelRatio());
#endif
    default:
        Q_ASSERT(false);
        break;
    }

    return 0;
}

PDFBLPaintEngine::PDFBLPaintEngine(QImage& qtOffscreenBuffer, bool isMultithreaded) :
    QPaintEngine(getStaticFeatures()),
    m_qtOffscreenBuffer(qtOffscreenBuffer),
    m_isMultithreaded(isMultithreaded)
{

}

bool PDFBLPaintEngine::begin(QPaintDevice*)
{
    if (isActive())
    {
        return false;
    }

    m_blContext.emplace();
    m_blOffscreenBuffer.emplace();

    BLContextCreateInfo info{};

    if (m_isMultithreaded)
    {
        info.flags = BL_CONTEXT_CREATE_FLAG_FALLBACK_TO_SYNC;
        blcompat::thread_count(info) = QThread::idealThreadCount();
    }

    blcompat::set_hint(*m_blContext, BL_CONTEXT_HINT_RENDERING_QUALITY, BL_RENDERING_QUALITY_MAX_VALUE);

    m_bufferPixels = m_qtOffscreenBuffer.bits();
    m_bufferBytesPerLine = m_qtOffscreenBuffer.bytesPerLine();
    blcompat::create_from_data(*m_blOffscreenBuffer, m_qtOffscreenBuffer.width(), m_qtOffscreenBuffer.height(), BL_FORMAT_PRGB32, m_bufferPixels, m_bufferBytesPerLine);
    if (m_blContext->begin(m_blOffscreenBuffer.value(), info) == BL_SUCCESS)
    {
        blcompat::clear_all(*m_blContext);
        m_context = &m_blContext.value();
        m_isFlushed = false;
        m_clip.reset();
        m_clipCache.clear();
        m_contextClipRect = QRectF();
        m_tileFlags.assign(size_t((m_qtOffscreenBuffer.width() + PDFBLClip::TILE_SIZE - 1) / PDFBLClip::TILE_SIZE) * size_t((m_qtOffscreenBuffer.height() + PDFBLClip::TILE_SIZE - 1) / PDFBLClip::TILE_SIZE), 0);

        // Jakub Melka: the device pixel ratio is deliberately not applied here. The paint
        // device reports it to the painter (see PDFBLPaintDevice::metric), so the painter
        // already delivers the transformations in the real pixels of the offscreen buffer.
        // Applying it here as well would scale everything twice.

        setBLPen(m_blContext.value(), m_currentPen);
        setBLBrush(m_blContext.value(), m_currentBrush);
        updateFont(QFont());
        return true;
    }
    else
    {
        m_blContext.reset();
        m_blOffscreenBuffer.reset();
    }

    return false;
}

bool PDFBLPaintEngine::end()
{
    if (!isActive())
    {
        return false;
    }

    finishMask();
    m_context = nullptr;
    if (m_blMaskContext)
    {
        m_blMaskContext->end();
        m_blMaskContext.reset();
        m_blMaskBuffer.reset();
    }
    m_blContext->end();
    m_blContext.reset();
    m_blOffscreenBuffer.reset();
    m_clip.reset();
    m_clipCache.clear();
    m_bufferPixels = nullptr;
    return true;
}

void PDFBLPaintEngine::updateFont(QFont newFont)
{
    m_currentFont = newFont;
    m_currentFont.setHintingPreference(QFont::PreferNoHinting);

    PDFReal pixelSize = m_currentFont.pixelSize();
    if (pixelSize == -1)
    {
        PDFReal pointSizeF = m_currentFont.pointSizeF();
        PDFReal dpi = m_qtOffscreenBuffer.logicalDpiY();
        pixelSize = pointSizeF / 72 * dpi;
        m_currentFont.setPixelSize(pixelSize);
    }
}

void PDFBLPaintEngine::updateState(const QPaintEngineState& updatedState)
{
    if (updatedState.state().testFlag(QPaintEngine::DirtyPen))
    {
        m_currentPen = updatedState.pen();
        setBLPen(*m_context, updatedState.pen());
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyBrush))
    {
        m_currentBrush = updatedState.brush();
        setBLBrush(*m_context, updatedState.brush());
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyCompositionMode))
    {
        m_currentCompositionMode = updatedState.compositionMode();
        blcompat::set_comp_op(*m_context, getBLCompOp(m_currentCompositionMode));
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyOpacity))
    {
        m_currentOpacity = updatedState.opacity();
        blcompat::set_global_alpha(*m_context, m_currentOpacity);
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyTransform))
    {
        m_currentTransform = updatedState.transform();
        blcompat::set_transform(*m_context, getBLMatrix(updatedState.transform()));
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyFont))
    {
        updateFont(updatedState.font());
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyClipEnabled))
    {
        m_currentIsClipEnabled = updatedState.isClipEnabled();
    }

    if (updatedState.state().testFlag(QPaintEngine::DirtyHints))
    {
        // Do nothing
    }

    if (updatedState.state().testAnyFlags(QPaintEngine::DirtyClipPath | QPaintEngine::DirtyClipRegion))
    {
        std::optional<QRegion> clipRegion;
        std::optional<QPainterPath> clipPath;

        if (updatedState.state().testFlag(QPaintEngine::DirtyClipRegion))
        {
            clipRegion = updatedState.clipRegion();
        }

        if (updatedState.state().testFlag(QPaintEngine::DirtyClipPath))
        {
            clipPath = updatedState.clipPath();
        }

        updateClipping(std::move(clipRegion), std::move(clipPath), updatedState.clipOperation());
    }
}

void PDFBLPaintEngine::drawRects(const QRect* rects, int rectCount)
{
    QRectF boundingRect;

    BLArray<BLRectI> blRects;
    blRects.reserve(rectCount);

    for (int i = 0; i < rectCount; ++i)
    {
        boundingRect = boundingRect.united(QRectF(rects[i]));
        blRects.append(getBLRect(rects[i]));
    }

    if (!prepareClipping(getDeviceRect(boundingRect, isStrokeActive())))
    {
        return;
    }

    if (isFillActive())
    {
        blcompat::fill_rect_array(*m_context, blRects.view());
    }

    if (isStrokeActive())
    {
        if (isStrokeOutlined())
        {
            QPainterPath path;
            for (int i = 0; i < rectCount; ++i)
            {
                path.addRect(rects[i]);
            }
            strokeDashedPath(path);
        }
        else
        {
            blcompat::stroke_rect_array(*m_context, blRects.view());
        }
    }
}

void PDFBLPaintEngine::drawRects(const QRectF* rects, int rectCount)
{
    QRectF boundingRect;

    BLArray<BLRect> blRects;
    blRects.reserve(rectCount);

    for (int i = 0; i < rectCount; ++i)
    {
        boundingRect = boundingRect.united(QRectF(rects[i]));
        blRects.append(getBLRect(rects[i]));
    }

    if (!prepareClipping(getDeviceRect(boundingRect, isStrokeActive())))
    {
        return;
    }

    if (isFillActive())
    {
        blcompat::fill_rect_array(*m_context, blRects.view());
    }

    if (isStrokeActive())
    {
        if (isStrokeOutlined())
        {
            QPainterPath path;
            for (int i = 0; i < rectCount; ++i)
            {
                path.addRect(rects[i]);
            }
            strokeDashedPath(path);
        }
        else
        {
            blcompat::stroke_rect_array(*m_context, blRects.view());
        }
    }
}

void PDFBLPaintEngine::drawLines(const QLine* lines, int lineCount)
{
    std::vector<QLineF> linesF;
    linesF.reserve(size_t(qMax(lineCount, 0)));
    for (int i = 0; i < lineCount; ++i)
    {
        linesF.push_back(lines[i].toLineF());
    }

    drawLines(linesF.data(), lineCount);
}

void PDFBLPaintEngine::drawLines(const QLineF* lines, int lineCount)
{
    if (!isStrokeActive())
    {
        return;
    }

    for (int i = 0; i < lineCount; ++i)
    {
        const QLineF& line = lines[i];
        if (!prepareClipping(getDeviceRect(QRectF(line.p1(), line.p2()).normalized(), true)))
        {
            // Only this line is not visible
            continue;
        }

        if (isStrokeOutlined())
        {
            QPainterPath path;
            path.moveTo(line.p1());
            path.lineTo(line.p2());
            strokeDashedPath(path);
        }
        else
        {
            blcompat::stroke_line(*m_context, line.x1(), line.y1(), line.x2(), line.y2());
        }
    }
}

void PDFBLPaintEngine::drawEllipse(const QRectF& r)
{
    QPainterPath path;
    path.addEllipse(r);
    drawPathImpl(path, true, true);
}

void PDFBLPaintEngine::drawEllipse(const QRect& r)
{
    QPainterPath path;
    path.addEllipse(r);
    drawPathImpl(path, true, true);
}

void PDFBLPaintEngine::drawPath(const QPainterPath& path)
{
    drawPathImpl(path, true, true);
}

void PDFBLPaintEngine::drawPathImpl(const QPainterPath& path, bool enableStroke, bool enableFill)
{
    const bool isFilled = isFillActive() && enableFill;
    const bool isStroked = isStrokeActive() && enableStroke;
    if ((!isFilled && !isStroked) || path.isEmpty())
    {
        return;
    }

    if (!prepareClipping(getDeviceRect(path.controlPointRect(), isStroked)))
    {
        return;
    }

    BLPath blPath = getBLPath(path);

    if (isFilled)
    {
        setFillRule(path.fillRule());
        blcompat::fill_path(*m_context, blPath);
    }

    if (isStroked)
    {
        if (isStrokeOutlined())
        {
            strokeDashedPath(path);
        }
        else
        {
            blcompat::stroke_path(*m_context, blPath);
        }
    }
}

void PDFBLPaintEngine::drawPoints(const QPointF* points, int pointCount)
{
    for (int i = 0; i < pointCount; ++i)
    {
        const QPointF c(points[i]);
        if (!prepareClipping(getDeviceRect(QRectF(c, QSizeF(0.0, 0.0)), true)))
        {
            continue;
        }

        m_context->save();
        blcompat::set_fill_style(*m_context, BLRgba32(m_currentPen.color().rgba()));
        BLEllipse blEllipse(c.x(), c.y(), m_currentPen.widthF() * 0.5, m_currentPen.widthF() * 0.5);
        blcompat::fill_ellipse(*m_context, blEllipse);
        m_context->restore();
    }
}

void PDFBLPaintEngine::drawPoints(const QPoint* points, int pointCount)
{
    for (int i = 0; i < pointCount; ++i)
    {
        const QPointF c(points[i]);
        if (!prepareClipping(getDeviceRect(QRectF(c, QSizeF(0.0, 0.0)), true)))
        {
            continue;
        }

        m_context->save();
        blcompat::set_fill_style(*m_context, BLRgba32(m_currentPen.color().rgba()));
        BLEllipse blEllipse(c.x(), c.y(), m_currentPen.widthF() * 0.5, m_currentPen.widthF() * 0.5);
        blcompat::fill_ellipse(*m_context, blEllipse);
        m_context->restore();
    }
}

void PDFBLPaintEngine::drawPolygon(const QPointF* points, int pointCount, PolygonDrawMode mode)
{
    QPainterPath path;
    QPolygonF polygon;
    polygon.assign(points, points + pointCount);
    path.addPolygon(polygon);
    if (mode != QPaintEngine::PolylineMode)
    {
        // A polygon has the edge from its last point to the first one, addPolygon adds an open path
        path.closeSubpath();
    }

    setPathFillMode(mode, path);

    drawPathImpl(path, true, mode != QPaintEngine::PolylineMode);
}

void PDFBLPaintEngine::drawPolygon(const QPoint* points, int pointCount, PolygonDrawMode mode)
{
    QPainterPath path;
    QPolygonF polygon;
    polygon.assign(points, points + pointCount);
    path.addPolygon(polygon);
    if (mode != QPaintEngine::PolylineMode)
    {
        path.closeSubpath();
    }

    setPathFillMode(mode, path);

    drawPathImpl(path, true, mode != QPaintEngine::PolylineMode);
}

void PDFBLPaintEngine::drawPixmap(const QRectF& r, const QPixmap& pm, const QRectF& sr)
{
    drawImage(r, pm.toImage(), sr, Qt::ImageConversionFlags());
}

void PDFBLPaintEngine::drawTextItem(const QPointF& p, const QTextItem& textItem)
{
    // We will call the base implementation, which will
    // create paths from text and draw these paths.
    QPaintEngine::drawTextItem(p, textItem);
}

void PDFBLPaintEngine::drawTiledPixmap(const QRectF& r, const QPixmap& pixmap, const QPointF& s)
{
    QImage image = pixmap.toImage();

    if (image.format() != QImage::Format_ARGB32_Premultiplied)
    {
        image.convertTo(QImage::Format_ARGB32_Premultiplied);
    }

    if (image.isNull() || !prepareClipping(getDeviceRect(r, false)))
    {
        return;
    }

    BLImage blDrawImage;
    if (!createSharedBLImage(blDrawImage, image))
    {
        return;
    }

    // The rectangle is filled by the repeated pixmap, its point s is in the left top corner of the rectangle. The size
    // of the pixmap is in the logical pixels.
    const qreal pixelRatio = pixmap.devicePixelRatio();
    BLMatrix2D patternTransform;
    patternTransform.reset(1.0 / pixelRatio, 0.0, 0.0, 1.0 / pixelRatio, r.x() - s.x(), r.y() - s.y());

    BLPattern pattern;
    pattern.create(blDrawImage, BL_EXTEND_MODE_REPEAT, patternTransform);

    blcompat::fill_rect(*m_context, getBLRect(r), pattern);
}

void PDFBLPaintEngine::drawImage(const QRectF& r, const QImage& pm, const QRectF& sr, Qt::ImageConversionFlags flags)
{
    Q_UNUSED(flags);

    if (pm.isNull() || !prepareClipping(getDeviceRect(r, false)))
    {
        return;
    }

    QImage image = pm;

    if (image.format() != QImage::Format_ARGB32_Premultiplied)
    {
        image.convertTo(QImage::Format_ARGB32_Premultiplied);
    }

    const QRect sourceRect(int(sr.x()), int(sr.y()), int(sr.width()), int(sr.height()));
    if (sourceRect != image.rect())
    {
        image = image.copy(sourceRect);
    }

    if (image.isNull())
    {
        return;
    }

    BLImage blDrawImage;
    if (!createSharedBLImage(blDrawImage, image))
    {
        return;
    }

    // Jakub Melka: the image is drawn as a pattern and not by blit_image. When the clipping
    // is a rectangle with fractional left or top edge (the crop box of a page usually is),
    // the JIT pipeline of Blend2D blits an image, which is not scaled, with a wrong offset
    // of its rows - the image is sheared and the source data can even be read out of their
    // bounds (crash). The pattern is fetched by another pipeline, which is correct.
    BLMatrix2D patternTransform;
    patternTransform.reset(r.width() / image.width(), 0.0, 0.0, r.height() / image.height(), r.x(), r.y());

    BLPattern pattern;
    pattern.create(blDrawImage, BL_EXTEND_MODE_PAD, patternTransform);

    blcompat::fill_rect(*m_context, BLRect(r.x(), r.y(), r.width(), r.height()), pattern);
}

QPaintEngine::Type PDFBLPaintEngine::type() const
{
    return User;
}

QPaintEngine::PaintEngineFeatures PDFBLPaintEngine::getStaticFeatures()
{
    return PrimitiveTransform | PixmapTransform | LinearGradientFill |
           RadialGradientFill | ConicalGradientFill | AlphaBlend |
           PorterDuff | PainterPaths | Antialiasing | ConstantOpacity |
           BlendModes | PaintOutsidePaintEvent;
}


BLMatrix2D PDFBLPaintEngine::getBLMatrix(QTransform transform)
{
    BLMatrix2D matrix;
    matrix.reset(transform.m11(), transform.m12(), transform.m21(), transform.m22(), transform.dx(), transform.dy());
    return matrix;
}

BLPoint PDFBLPaintEngine::getBLPoint(const QPointF& point)
{
    return BLPoint(point.x(), point.y());
}

BLRectI PDFBLPaintEngine::getBLRect(QRect rect)
{
    return BLRectI(rect.x(), rect.y(), rect.width(), rect.height());
}

BLRect PDFBLPaintEngine::getBLRect(QRectF rect)
{
    return BLRect(rect.x(), rect.y(), rect.width(), rect.height());
}

BLPath PDFBLPaintEngine::getBLPath(const QPainterPath& path)
{
    BLPath blPath;

    int elementCount = path.elementCount();
    int subpathStart = 0;
    for (int i = 0; i < elementCount; ++i) {
        const QPainterPath::Element& element = path.elementAt(i);

        switch (element.type)
        {
        case QPainterPath::MoveToElement:
            blcompat::move_to(blPath, element.x, element.y);
            subpathStart = i;
            break;

        case QPainterPath::LineToElement:
            blcompat::line_to(blPath, element.x, element.y);
            break;

        case QPainterPath::CurveToElement:
            if (i + 2 < elementCount)
            {
                const QPainterPath::Element& ctrlPoint1 = path.elementAt(i++);
                const QPainterPath::Element& ctrlPoint2 = path.elementAt(i++);
                const QPainterPath::Element& endPoint = path.elementAt(i);
                blcompat::cubic_to(blPath, ctrlPoint1.x, ctrlPoint1.y, ctrlPoint2.x, ctrlPoint2.y, endPoint.x, endPoint.y);
            }
            break;

        case QPainterPath::CurveToDataElement:
            Q_ASSERT(false);
            break;
        }

        // QPainterPath closes a subpath by a segment to its first point. A stroke has a join there, not two caps
        // (QPainter does the same).
        if (i - subpathStart > 1 && (i + 1 == elementCount || path.elementAt(i + 1).isMoveTo()))
        {
            const QPainterPath::Element& start = path.elementAt(subpathStart);
            const QPainterPath::Element& end = path.elementAt(i);
            if (start.x == end.x && start.y == end.y)
            {
                blPath.close();
            }
        }
    }

    return blPath;
}

void PDFBLPaintEngine::setBLPen(BLContext& context, const QPen& pen)
{
    const Qt::PenCapStyle capStyle = pen.capStyle();
    const Qt::PenJoinStyle joinStyle = pen.joinStyle();
    const QColor color = pen.color();
    const qreal width = pen.widthF();
    const qreal miterLimit = pen.miterLimit();

    // The alpha of the pen is in the color of the stroke style (below)
    blcompat::set_stroke_alpha(context, 1.0);
    blcompat::set_stroke_width(context, width);
    blcompat::set_stroke_miter_limit(context, miterLimit);

    switch (capStyle)
    {
    case Qt::FlatCap:
        blcompat::set_stroke_caps(context, BL_STROKE_CAP_BUTT);
        break;
    case Qt::SquareCap:
        blcompat::set_stroke_caps(context, BL_STROKE_CAP_SQUARE);
        break;
    case Qt::RoundCap:
        blcompat::set_stroke_caps(context, BL_STROKE_CAP_ROUND);
        break;
    default:
        Q_ASSERT(false);
        break;
    }

    switch (joinStyle)
    {
    case Qt::MiterJoin:
        blcompat::set_stroke_join(context, BL_STROKE_JOIN_MITER_CLIP);
        break;
    case Qt::BevelJoin:
        blcompat::set_stroke_join(context, BL_STROKE_JOIN_BEVEL);
        break;
    case Qt::RoundJoin:
        blcompat::set_stroke_join(context, BL_STROKE_JOIN_ROUND);
        break;
    case Qt::SvgMiterJoin:
        // A miter over the limit is replaced by a bevel
        blcompat::set_stroke_join(context, BL_STROKE_JOIN_MITER_BEVEL);
        break;
    default:
        Q_ASSERT(false);
        break;
    }

    blcompat::set_stroke_style(context, BLRgba32(color.rgba()));
}

void PDFBLPaintEngine::strokeDashedPath(const QPainterPath& path)
{
    // The outline holds every dash: a path of a hostile document with long
    // segments and tiny dashes would need billions of elements (QDashStroker
    // limits only the repetitions of one segment). Above the limit the path
    // is stroked solid (the dashes are too dense to be seen anyway).
    const bool isCosmetic = m_currentPen.isCosmetic();
    const QPainterPath strokedPath = isCosmetic ? m_currentTransform.map(path) : path;
    const bool isDashed = isStrokeDashed();
    const QList<qreal> pattern = isDashed ? m_currentPen.dashPattern() : QList<qreal>();
    const qsizetype patternSize = qMin<qsizetype>(pattern.size(), 32);
    const qreal width = m_currentPen.widthF() > 0.0 ? m_currentPen.widthF() : 1.0;
    qreal patternLength = 0.0;
    for (qsizetype i = 0; i < patternSize; ++i)
    {
        patternLength += qMax(pattern[i], qreal(0.0)) * width;
    }

    // A solid cosmetic pen (the hairlines of CAD drawings) is stroked natively in the
    // device space - its outline by QPainterPathStroker would cost much more
    const qreal dashCount = isDashed && patternLength > 0.0 ? strokedPath.length() / patternLength * qreal(patternSize / 2) : 0.0;
    if (!isDashed || !qIsFinite(dashCount) || dashCount > MAXIMUM_DASH_COUNT)
    {
        if (isCosmetic)
        {
            // Solid in the device space (the width in pixels)
            m_context->save();
            blcompat::reset_transform(*m_context);
            blcompat::set_stroke_width(*m_context, width);
            blcompat::stroke_path(*m_context, getBLPath(strokedPath));
            m_context->restore();
        }
        else
        {
            blcompat::stroke_path(*m_context, getBLPath(path));
        }
        return;
    }

    // The outline of the dashes in the user space (the stroke options of the
    // context have the transform order "after"), or in the device space for
    // a cosmetic pen, filled by the color of the pen as the stroke draws it
    QPainterPathStroker stroker(m_currentPen);
    const QPainterPath outline = stroker.createStroke(strokedPath);
    if (outline.isEmpty())
    {
        return;
    }

    m_context->save();
    if (isCosmetic)
    {
        blcompat::reset_transform(*m_context);
    }
    blcompat::set_fill_style(*m_context, BLRgba32(m_currentPen.color().rgba()));
    blcompat::set_fill_rule(*m_context, BL_FILL_RULE_NON_ZERO);
    blcompat::fill_path(*m_context, getBLPath(outline));
    m_context->restore();
}

void PDFBLPaintEngine::setBLBrush(BLContext& context, const QBrush& brush)
{
    auto setGradientStops = [](BLGradient& blGradient, const auto& qGradient)
    {
        QVector<BLGradientStop> stops;
        for (const auto& stop : qGradient.stops())
        {
            stops.append(BLGradientStop(stop.first, BLRgba32(stop.second.red(), stop.second.green(), stop.second.blue(), stop.second.alpha())));
        }
        blcompat::assign_stops(blGradient, stops.constData(), stops.size());
    };

    switch (brush.style())
    {
        default:
        case Qt::SolidPattern:
        {
            QColor color = brush.color();
            BLRgba32 blColor = BLRgba32(color.red(), color.green(), color.blue(), color.alpha());
            blcompat::set_fill_style(context, blColor);
            break;
        }
        case Qt::LinearGradientPattern:
        {
            const QGradient* gradient = brush.gradient();
            if (gradient && gradient->type() == QGradient::LinearGradient)
            {
                const QLinearGradient* linearGradient = static_cast<const QLinearGradient*>(gradient);
                BLLinearGradientValues blLinearGradient{};
                blLinearGradient.x0 = linearGradient->start().x();
                blLinearGradient.y0 = linearGradient->start().y();
                blLinearGradient.x1 = linearGradient->finalStop().x();
                blLinearGradient.y1 = linearGradient->finalStop().y();
                BLGradient blGradient(blLinearGradient);
                setGradientStops(blGradient, *gradient);
                blcompat::set_fill_style(context, blGradient);
            }
            break;
        }
        case Qt::RadialGradientPattern:
        {
            const QGradient* gradient = brush.gradient();
            if (gradient && gradient->type() == QGradient::RadialGradient)
            {
                const QRadialGradient* radialGradient = static_cast<const QRadialGradient*>(gradient);
                // Value-initialized, so a field of a newer blend2d is never left
                // uninitialized. Blend2D and Qt agree: t = 0 at the focal circle
                // (x1, y1, r1 = focal point, focal radius), t = 1 at the center circle
                // (x0, y0, r0 = center, radius).
                BLRadialGradientValues blRadialGradientValues{};
                blRadialGradientValues.x0 = radialGradient->center().x();
                blRadialGradientValues.y0 = radialGradient->center().y();
                blRadialGradientValues.x1 = radialGradient->focalPoint().x();
                blRadialGradientValues.y1 = radialGradient->focalPoint().y();
                blRadialGradientValues.r0 = radialGradient->radius();
                blcompat::set_focal_radius(blRadialGradientValues, radialGradient->focalRadius());
                BLGradient blGradient(blRadialGradientValues);
                setGradientStops(blGradient, *gradient);
                blcompat::set_fill_style(context, blGradient);
            }
            break;
        }
    }
}

BLCompOp PDFBLPaintEngine::getBLCompOp(QPainter::CompositionMode mode)
{
    switch (mode)
    {
    case QPainter::CompositionMode_SourceOver:
        return BL_COMP_OP_SRC_OVER;
    case QPainter::CompositionMode_DestinationOver:
        return BL_COMP_OP_DST_OVER;
    case QPainter::CompositionMode_Clear:
        return BL_COMP_OP_CLEAR;
    case QPainter::CompositionMode_Source:
        return BL_COMP_OP_SRC_COPY;
    case QPainter::CompositionMode_Destination:
        return BL_COMP_OP_DST_COPY;
    case QPainter::CompositionMode_SourceIn:
        return BL_COMP_OP_SRC_IN;
    case QPainter::CompositionMode_DestinationIn:
        return BL_COMP_OP_DST_IN;
    case QPainter::CompositionMode_SourceOut:
        return BL_COMP_OP_SRC_OUT;
    case QPainter::CompositionMode_DestinationOut:
        return BL_COMP_OP_DST_OUT;
    case QPainter::CompositionMode_SourceAtop:
        return BL_COMP_OP_SRC_ATOP;
    case QPainter::CompositionMode_DestinationAtop:
        return BL_COMP_OP_DST_ATOP;
    case QPainter::CompositionMode_Xor:
        return BL_COMP_OP_XOR;
    case QPainter::CompositionMode_Plus:
        return BL_COMP_OP_PLUS;
    case QPainter::CompositionMode_Multiply:
        return BL_COMP_OP_MULTIPLY;
    case QPainter::CompositionMode_Screen:
        return BL_COMP_OP_SCREEN;
    case QPainter::CompositionMode_Overlay:
        return BL_COMP_OP_OVERLAY;
    case QPainter::CompositionMode_Darken:
        return BL_COMP_OP_DARKEN;
    case QPainter::CompositionMode_Lighten:
        return BL_COMP_OP_LIGHTEN;
    case QPainter::CompositionMode_ColorDodge:
        return BL_COMP_OP_COLOR_DODGE;
    case QPainter::CompositionMode_ColorBurn:
        return BL_COMP_OP_COLOR_BURN;
    case QPainter::CompositionMode_HardLight:
        return BL_COMP_OP_HARD_LIGHT;
    case QPainter::CompositionMode_SoftLight:
        return BL_COMP_OP_SOFT_LIGHT;
    case QPainter::CompositionMode_Difference:
        return BL_COMP_OP_DIFFERENCE;
    case QPainter::CompositionMode_Exclusion:
        return BL_COMP_OP_EXCLUSION;
    default:
        break;
    }

    return BL_COMP_OP_SRC_OVER;
}

bool PDFBLPaintEngine::createSharedBLImage(BLImage& blImage, const QImage& image)
{
    Q_ASSERT(image.format() == QImage::Format_ARGB32_Premultiplied);

    // Jakub Melka: the pixels are not copied, Blend2D holds a reference to the shared data
    // of the image instead. Blend2D only reads the pixels, so the constant pixels can be
    // passed to it (the nonconstant ones would detach the image and copy them). Whoever
    // modifies the image later detaches it, so the pixels held by Blend2D never change.
    QImage* heldImage = new QImage(image);
    uchar* pixels = const_cast<uchar*>(heldImage->constBits());

    if (blcompat::create_from_data(blImage, heldImage->width(), heldImage->height(), BL_FORMAT_PRGB32, pixels, heldImage->bytesPerLine(),
                                   BL_DATA_ACCESS_READ, &PDFBLPaintEngine::destroySharedBLImage, heldImage) != BL_SUCCESS)
    {
        // Blend2D calls the destroy function only for an image, which has been created
        delete heldImage;
        return false;
    }

    return true;
}

void BL_CDECL PDFBLPaintEngine::destroySharedBLImage(void* impl, void* externalData, void* userData) noexcept
{
    Q_UNUSED(impl);
    Q_UNUSED(externalData);

    delete static_cast<QImage*>(userData);
}

void PDFBLPaintEngine::setPathFillMode(PolygonDrawMode mode, QPainterPath& path)
{
    switch (mode)
    {
    case QPaintEngine::OddEvenMode:
        path.setFillRule(Qt::OddEvenFill);
        break;
    case QPaintEngine::WindingMode:
        path.setFillRule(Qt::WindingFill);
        break;
    case QPaintEngine::ConvexMode:
        path.setFillRule(Qt::OddEvenFill);
        break;
    case QPaintEngine::PolylineMode:
        path.setFillRule(Qt::OddEvenFill);
        break;
    }
}

void PDFBLPaintEngine::updateClipping(std::optional<QRegion> clipRegion,
                                      std::optional<QPainterPath> clipPath,
                                      Qt::ClipOperation clipOperation)
{
    if (clipOperation == Qt::NoClip)
    {
        m_clip.reset();
        return;
    }

    // The path of the clip keeps its fill rule
    QPainterPath sourcePath;
    if (clipPath)
    {
        sourcePath = qMove(*clipPath);
    }
    else if (clipRegion)
    {
        sourcePath.setFillRule(Qt::WindingFill);
        sourcePath.addRegion(*clipRegion);
    }

    const PDFBLClip::NodePointer parent = clipOperation == Qt::IntersectClip ? m_clip : nullptr;
    const quint64 parentId = parent ? parent->id : 0;

    // QPainter has no clip of the engine in its saved state. When it restores a state, it sets all the clips of
    // the state again, one after another. They (and their masks) are found here.
    for (auto it = m_clipCache.rbegin(); it != m_clipCache.rend(); ++it)
    {
        const PDFBLClip::NodePointer& node = *it;
        if (node->parentId == parentId && node->sourceMatrix == m_currentTransform && node->sourcePath == sourcePath)
        {
            m_clip = node;
            return;
        }
    }

    const QRect deviceRect(QPoint(0, 0), m_qtOffscreenBuffer.size());

    std::shared_ptr<PDFBLClip::Node> node = std::make_shared<PDFBLClip::Node>();
    node->id = ++m_lastClipId;
    node->parentId = parentId;
    node->sourcePath = sourcePath;
    node->sourceMatrix = m_currentTransform;
    node->rectangle = parent ? parent->rectangle : QRectF(deviceRect);
    node->mask = parent ? parent->mask : nullptr;

    const QPainterPath path = m_currentTransform.map(sourcePath);
    const QRectF boundingRect = path.controlPointRect();
    QRectF rectangle;
    if (path.isEmpty() || !(boundingRect.width() > 0.0) || !(boundingRect.height() > 0.0))
    {
        node->rectangle = QRectF();
    }
    else if (PDFBLClip::isRectangle(path, &rectangle))
    {
        node->rectangle = node->rectangle.intersected(rectangle);
    }
    else if (!node->rectangle.isEmpty())
    {
        node->mask = std::make_shared<PDFBLClip::Mask>(path, node->mask.get(), deviceRect);
        node->rectangle = node->rectangle.intersected(QRectF(node->mask->getBounds()));
    }

    if (m_clipCache.size() >= CLIP_CACHE_SIZE)
    {
        m_clipCache.erase(m_clipCache.begin());
    }
    m_clipCache.push_back(node);
    m_clip = qMove(node);
}

void PDFBLPaintEngine::flush()
{
    if (!m_isFlushed)
    {
        m_blContext->flush(BL_CONTEXT_FLUSH_SYNC);
        m_isFlushed = true;
    }
}

void PDFBLPaintEngine::activateContext(BLContext* context)
{
    if (m_context == context)
    {
        return;
    }

    if (m_context == &m_blContext.value())
    {
        flush();
    }
    else
    {
        // The commands of the synchronous context are finished already, this only confirms it
        m_context->flush(BL_CONTEXT_FLUSH_SYNC);
    }

    m_context = context;
    blcompat::restore_clipping(*m_context);
    m_contextClipRect = QRectF();
    blcompat::set_comp_op(*m_context, getBLCompOp(m_currentCompositionMode));
    blcompat::set_global_alpha(*m_context, m_currentOpacity);
    blcompat::set_transform(*m_context, getBLMatrix(m_currentTransform));
    setBLPen(*m_context, m_currentPen);
    setBLBrush(*m_context, m_currentBrush);
}

QRectF PDFBLPaintEngine::getDeviceRect(const QRectF& rect, bool isStroked) const
{
    QRectF deviceRect = m_currentTransform.mapRect(rect);
    qreal margin = 1.0;
    if (isStroked)
    {
        const qreal scale = m_currentPen.isCosmetic() ? 1.0 : std::hypot(std::hypot(m_currentTransform.m11(), m_currentTransform.m12()), std::hypot(m_currentTransform.m21(), m_currentTransform.m22()));
        const bool isMiter = m_currentPen.joinStyle() == Qt::MiterJoin || m_currentPen.joinStyle() == Qt::SvgMiterJoin;
        const qreal extent = isMiter ? qMax(m_currentPen.miterLimit(), qreal(2.0)) : 2.0;
        margin += qMax(m_currentPen.widthF(), qreal(1.0)) * scale * extent;
    }
    return deviceRect.adjusted(-margin, -margin, margin, margin);
}

bool PDFBLPaintEngine::prepareClipping(const QRectF& deviceRect)
{
    const PDFBLClip::Node* clip = m_currentIsClipEnabled ? m_clip.get() : nullptr;
    if (!clip)
    {
        finishMask();
        activateContext(&m_blContext.value());
        if (!m_contextClipRect.isNull())
        {
            blcompat::restore_clipping(*m_context);
            m_contextClipRect = QRectF();
        }
        m_isFlushed = false;
        return true;
    }

    // The comparison is written so, that a rectangle, which is not a number, is visible
    const QRectF& clipRect = clip->rectangle;
    if (clipRect.isEmpty() || deviceRect.right() <= clipRect.left() || deviceRect.left() >= clipRect.right() || deviceRect.bottom() <= clipRect.top() || deviceRect.top() >= clipRect.bottom())
    {
        return false;
    }

    if (m_activeMask != clip->mask)
    {
        finishMask();
    }

    if (clip->mask)
    {
        // Pixels, which can be changed by the object
        QRect rect = clipRect.toAlignedRect().intersected(clip->mask->getBounds());
        const QRectF visibleRect = deviceRect.intersected(QRectF(rect));
        if (std::isfinite(visibleRect.width()) && std::isfinite(visibleRect.height()) && std::isfinite(visibleRect.left()) && std::isfinite(visibleRect.top()))
        {
            rect = visibleRect.toAlignedRect().intersected(rect);
        }
        if (rect.isEmpty())
        {
            return false;
        }

        if (!m_activeMask)
        {
            // The commands drawn before the mask must not be waiting: the pixels are read here
            flush();
            m_activeMask = clip->mask;
            m_maskObjectCount = 0;

            // A context without threads draws synchronously by itself
            if (m_isMultithreaded && !m_blMaskContext)
            {
                m_blMaskContext.emplace();
                m_blMaskBuffer.emplace();
                if (blcompat::create_from_data(*m_blMaskBuffer, m_qtOffscreenBuffer.width(), m_qtOffscreenBuffer.height(), BL_FORMAT_PRGB32, m_bufferPixels, m_bufferBytesPerLine) != BL_SUCCESS ||
                    m_blMaskContext->begin(*m_blMaskBuffer) != BL_SUCCESS)
                {
                    m_blMaskContext.reset();
                    m_blMaskBuffer.reset();
                }
            }
        }

        const bool isSynchronous = m_blMaskContext && ++m_maskObjectCount <= MAXIMUM_SYNCHRONOUS_OBJECTS;
        activateContext(isSynchronous ? &m_blMaskContext.value() : &m_blContext.value());

        const QRect bufferRect(QPoint(0, 0), m_qtOffscreenBuffer.size());
        const QPoint firstTile(rect.left() / PDFBLClip::TILE_SIZE, rect.top() / PDFBLClip::TILE_SIZE);
        const QPoint lastTile(rect.right() / PDFBLClip::TILE_SIZE, rect.bottom() / PDFBLClip::TILE_SIZE);
        const QRect tilesRect(firstTile * PDFBLClip::TILE_SIZE, (lastTile + QPoint(1, 1)) * PDFBLClip::TILE_SIZE - QPoint(1, 1));
        m_activeMask->prepare(tilesRect.intersected(m_activeMask->getBounds()));

        const int tileColumns = (bufferRect.width() + PDFBLClip::TILE_SIZE - 1) / PDFBLClip::TILE_SIZE;
        for (int tileY = firstTile.y(); tileY <= lastTile.y(); ++tileY)
        {
            for (int tileX = firstTile.x(); tileX <= lastTile.x(); ++tileX)
            {
                const int tileIndex = tileY * tileColumns + tileX;
                if (m_tileFlags[size_t(tileIndex)])
                {
                    continue;
                }
                m_tileFlags[size_t(tileIndex)] = 1;
                m_flaggedTiles.push_back(tileIndex);

                // Nothing is drawn outside of the bounds of the mask (the context is clipped by them)
                const QRect fullTileRect(tileX * PDFBLClip::TILE_SIZE, tileY * PDFBLClip::TILE_SIZE, PDFBLClip::TILE_SIZE, PDFBLClip::TILE_SIZE);
                const QRect tileRect = fullTileRect.intersected(m_activeMask->getBounds());

                bool isInside = true;
                for (int y = tileRect.top(); y <= tileRect.bottom() && isInside; ++y)
                {
                    const uint8_t* row = m_activeMask->getRow(tileRect.left(), y);
                    isInside = std::all_of(row, row + tileRect.width(), [](uint8_t value) { return value == 255; });
                }
                if (isInside)
                {
                    continue;
                }

                SavedTile tile;
                tile.rect = tileRect;
                tile.offset = m_savedPixels.size();
                m_savedPixels.resize(m_savedPixels.size() + size_t(tileRect.width()) * size_t(tileRect.height()));
                uint32_t* target = m_savedPixels.data() + tile.offset;
                for (int y = tileRect.top(); y <= tileRect.bottom(); ++y)
                {
                    std::memcpy(target, m_bufferPixels + qsizetype(y) * m_bufferBytesPerLine + qsizetype(tileRect.left()) * 4, size_t(tileRect.width()) * 4);
                    target += tileRect.width();
                }
                m_savedTiles.push_back(tile);
            }
        }
    }

    if (!clip->mask)
    {
        activateContext(&m_blContext.value());
    }

    if (m_contextClipRect != clipRect)
    {
        const BLMatrix2D matrix = blcompat::user_transform(*m_context);
        blcompat::restore_clipping(*m_context);
        blcompat::reset_transform(*m_context);
        blcompat::clip_to_rect(*m_context, getBLRect(clipRect));
        blcompat::set_transform(*m_context, matrix);
        m_contextClipRect = clipRect;
    }

    if (m_context == &m_blContext.value())
    {
        m_isFlushed = false;
    }
    return true;
}

void PDFBLPaintEngine::finishMask()
{
    if (!m_activeMask)
    {
        return;
    }

    if (!m_savedTiles.empty())
    {
        flush();
        if (m_blMaskContext)
        {
            m_blMaskContext->flush(BL_CONTEXT_FLUSH_SYNC);
        }

        for (const SavedTile& tile : m_savedTiles)
        {
            const uint32_t* saved = m_savedPixels.data() + tile.offset;
            const int width = tile.rect.width();
            for (int y = tile.rect.top(); y <= tile.rect.bottom(); ++y, saved += width)
            {
                uint32_t* pixels = reinterpret_cast<uint32_t*>(m_bufferPixels + qsizetype(y) * m_bufferBytesPerLine) + tile.rect.left();
                const uint8_t* mask = m_activeMask->getRow(tile.rect.left(), y);
                for (int x = 0; x < width;)
                {
                    // Eight pixels at once, which are completely inside or outside of the clip
                    if (x + 8 <= width)
                    {
                        uint64_t block = 0;
                        std::memcpy(&block, mask + x, sizeof(block));
                        if (block == ~uint64_t(0))
                        {
                            x += 8;
                            continue;
                        }
                        if (block == 0)
                        {
                            std::memcpy(pixels + x, saved + x, 8 * sizeof(uint32_t));
                            x += 8;
                            continue;
                        }
                    }

                    const int column = x++;
                    const uint32_t coverage = mask[column];
                    if (coverage == 255 || pixels[column] == saved[column])
                    {
                        continue;
                    }

                    // Four components at once: (drawn * coverage + saved * (255 - coverage)) / 255, rounded
                    const uint32_t inverse = 255 - coverage;
                    uint32_t low = (pixels[column] & 0x00FF00FFu) * coverage + (saved[column] & 0x00FF00FFu) * inverse + 0x00800080u;
                    uint32_t high = ((pixels[column] >> 8) & 0x00FF00FFu) * coverage + ((saved[column] >> 8) & 0x00FF00FFu) * inverse + 0x00800080u;
                    low = ((low + ((low >> 8) & 0x00FF00FFu)) >> 8) & 0x00FF00FFu;
                    high = (high + ((high >> 8) & 0x00FF00FFu)) & 0xFF00FF00u;
                    pixels[column] = low | high;
                }
            }
        }
    }

    for (const int tileIndex : m_flaggedTiles)
    {
        m_tileFlags[size_t(tileIndex)] = 0;
    }
    m_flaggedTiles.clear();
    m_savedTiles.clear();
    m_savedPixels.clear();
    m_activeMask.reset();
}

void PDFBLClip::Mask::prepare(const QRect& rect)
{
    if (rect.isEmpty() || m_preparedRect.contains(rect))
    {
        return;
    }

    // The part grows at least twice, so the shape is not drawn many times
    QRect newRect = m_preparedRect.united(rect);
    if (!m_preparedRect.isEmpty())
    {
        newRect = newRect.adjusted(-newRect.width() / 2, -newRect.height() / 2, newRect.width() / 2, newRect.height() / 2);
    }
    newRect = newRect.intersected(m_bounds);

    m_preparedRect = newRect;
    m_coverage.assign(size_t(newRect.width()) * size_t(newRect.height()), 0);

    std::vector<uint8_t> coverage;
    for (size_t i = 0; i < m_paths.size(); ++i)
    {
        const bool isFirst = i == 0;
        if (!isFirst)
        {
            coverage.assign(m_coverage.size(), 0);
        }
        std::vector<uint8_t>& target = isFirst ? m_coverage : coverage;

        // The mask is drawn synchronously by its own context
        BLImage image;
        BLContext context;
        if (blcompat::create_from_data(image, newRect.width(), newRect.height(), BL_FORMAT_A8, target.data(), intptr_t(newRect.width())) != BL_SUCCESS || context.begin(image) != BL_SUCCESS)
        {
            // Nothing is visible under such a clip
            std::fill(m_coverage.begin(), m_coverage.end(), uint8_t(0));
            return;
        }
        context.translate(-newRect.left(), -newRect.top());
        blcompat::set_fill_rule(context, m_paths[i].fillRule() == Qt::WindingFill ? BL_FILL_RULE_NON_ZERO : BL_FILL_RULE_EVEN_ODD);
        blcompat::set_fill_style(context, BLRgba32(0xFFFFFFFFu));
        blcompat::fill_path(context, PDFBLPaintEngine::getBLPath(m_paths[i]));
        context.end();

        if (!isFirst)
        {
            for (size_t j = 0; j < m_coverage.size(); ++j)
            {
                const uint32_t product = uint32_t(m_coverage[j]) * coverage[j] + 128;
                m_coverage[j] = uint8_t((product + (product >> 8)) >> 8);
            }
        }
    }
}

void PDFBLPaintEngine::setFillRule(Qt::FillRule fillRule)
{
    BLFillRule blFillRule{};

    switch (fillRule)
    {
    case Qt::OddEvenFill:
        blFillRule = BL_FILL_RULE_EVEN_ODD;
        break;

    case Qt::WindingFill:
        blFillRule = BL_FILL_RULE_NON_ZERO;
        break;

    default:
        Q_ASSERT(false);
        break;
    }

    blcompat::set_fill_rule(*m_context, blFillRule);
}

}   // namespace pdf
