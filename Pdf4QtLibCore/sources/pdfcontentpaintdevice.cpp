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

// Edit Content, stage E3: an SVG file read into paths. The contract is the head of pdfcontentpaintdevice.h.

#include "pdfcontentpaintdevice.h"

#include "pdfcontentfonts.h"
#include "pdfimagedatareader.h"
#include "pdfimagepagefactory.h"

#include <QGlyphRun>
#include <QHash>
#include <QImage>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QSvgRenderer>
#include <QTextItem>
#include <QTextLayout>
#include <QTextOption>
#include <QVarLengthArray>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace pdf
{

/// What the paint engine of the device records (a plain value of the one call of readSvg)
class PDFContentPaintDeviceRecording
{
public:
    std::vector<PDFContentVectorPath> paths;
    QSizeF size;                    ///< The size of the picture in points
    qreal scale = 1.0;              ///< The units of the render target per point
    QRectF target;                  ///< The render target in its units
    size_t segmentCount = 0;
    double tracedPixels = 0.0;      ///< The pixels of the glyph bitmaps traced so far (fonts without outlines)
    bool isOverLimit = false;       ///< A limit of the device was met: the picture is refused, never a part of it
    int droppedPictures = 0;
    int droppedTexts = 0;
    int approximatedFills = 0;
    int ignoredClips = 0;
};

/// The paint engine of the device: every painted path becomes a PDFContentVectorPath (pdfcontentpaintdevice.h, item 5)
class PDFContentPaintDeviceEngine : public QPaintEngine
{
public:
    explicit PDFContentPaintDeviceEngine(PDFContentPaintDeviceRecording* recording) :
        QPaintEngine(QPaintEngine::AllFeatures),
        m_recording(recording)
    {
    }

    virtual bool begin(QPaintDevice*) override { return true; }
    virtual bool end() override { return true; }
    virtual Type type() const override { return User; }

    virtual void updateState(const QPaintEngineState& newState) override
    {
        const QPaintEngine::DirtyFlags flags = newState.state();
        if (flags.testFlag(QPaintEngine::DirtyPen))
        {
            m_pen = newState.pen();
        }
        if (flags.testFlag(QPaintEngine::DirtyBrush))
        {
            m_brush = newState.brush();
        }
        if (flags.testFlag(QPaintEngine::DirtyTransform))
        {
            m_transform = newState.transform();
        }
        if (flags.testFlag(QPaintEngine::DirtyOpacity))
        {
            m_opacity = newState.opacity();
        }
        if (flags.testFlag(QPaintEngine::DirtyClipEnabled))
        {
            m_isClipEnabled = newState.isClipEnabled();
        }
        if (flags.testFlag(QPaintEngine::DirtyClipPath))
        {
            updateClip(newState.clipOperation(), m_transform.map(newState.clipPath()).boundingRect());
        }
        if (flags.testFlag(QPaintEngine::DirtyClipRegion))
        {
            updateClip(newState.clipOperation(), m_transform.mapRect(QRectF(newState.clipRegion().boundingRect())));
        }
    }

    virtual void drawPath(const QPainterPath& path) override
    {
        record(path, &m_brush, true, path.fillRule() == Qt::OddEvenFill);
    }

    virtual void drawPolygon(const QPointF* points, int pointCount, PolygonDrawMode mode) override
    {
        // The bound of the device before the path is built (a polygon has no bound of its points in Qt) - for a polygon,
        // which is painted at all: one without a visible fill and stroke (an opacity 0) is left out, as record leaves
        // it out
        if (m_recording->isOverLimit || !isPainted(mode != PolylineMode ? &m_brush : nullptr, true))
        {
            return;
        }
        if (m_recording->segmentCount + size_t(qMax(0, pointCount)) > PDFContentPaintDevice::MAXIMUM_SEGMENTS)
        {
            m_recording->isOverLimit = true;
            return;
        }

        QPainterPath path;
        if (pointCount > 0)
        {
            path.moveTo(points[0]);
            for (int i = 1; i < pointCount; ++i)
            {
                path.lineTo(points[i]);
            }
            if (mode != PolylineMode)
            {
                path.closeSubpath();
            }
        }
        record(path, mode != PolylineMode ? &m_brush : nullptr, true, mode == OddEvenMode);
    }

    virtual void drawPixmap(const QRectF& rectangle, const QPixmap& pixmap, const QRectF& sourceRectangle) override
    {
        Q_UNUSED(rectangle);
        Q_UNUSED(pixmap);
        Q_UNUSED(sourceRectangle);
        ++m_recording->droppedPictures;
    }

    virtual void drawImage(const QRectF& rectangle, const QImage& image, const QRectF& sourceRectangle, Qt::ImageConversionFlags flags) override
    {
        Q_UNUSED(rectangle);
        Q_UNUSED(image);
        Q_UNUSED(sourceRectangle);
        Q_UNUSED(flags);
        ++m_recording->droppedPictures;
    }

    virtual void drawTiledPixmap(const QRectF& rectangle, const QPixmap& pixmap, const QPointF& point) override
    {
        Q_UNUSED(rectangle);
        Q_UNUSED(pixmap);
        Q_UNUSED(point);
        ++m_recording->droppedPictures;
    }

    virtual void drawTextItem(const QPointF& point, const QTextItem& textItem) override
    {
        // The outlines of the glyphs are built HERE, by the public classes of the text (item 6) - never by the default
        // of QPaintEngine, which asks a color font for a bitmap of every glyph at the size of the font
        // (QPaintEngine::drawTextItem, Format_ARGB: bitmapForGlyph) and builds the outline of the whole item before
        // any bound is seen. The characters of the item are laid out again with its font; each run of glyphs has
        // the font it is really drawn with (a fallback font too), so the permission to embed is asked of that font,
        // and the outlines are added glyph by glyph up to the bound of the device.
        if (m_recording->isOverLimit)
        {
            return;
        }
        const QString text = textItem.text();
        if (text.isEmpty())
        {
            return;
        }

        // The font of the item without its capitalization. Qt laid the text of the SVG out with the fonts as FORMATS
        // of a layout (QSvgText::draw_helper), and a layout takes the capitalization only from its own font
        // (QTextEngine::itemize) - so font-variant: small-caps changed neither the characters nor the size of the
        // glyphs Qt placed. A layout with this font as its own would apply the small capitals: other glyphs of another
        // size, between neighbors Qt placed by the widths of the unchanged ones.
        QFont font = textItem.font();
        font.setCapitalization(QFont::MixedCase);

        QTextLayout layout(text, font);
        QTextOption option = layout.textOption();
        option.setWrapMode(QTextOption::NoWrap);
        option.setTextDirection(textItem.renderFlags().testFlag(QTextItem::RightToLeft) ? Qt::RightToLeft : Qt::LeftToRight);
        layout.setTextOption(option);
        layout.beginLayout();
        QTextLine line = layout.createLine();
        if (!line.isValid())
        {
            layout.endLayout();
            return;
        }
        line.setPosition(QPointF(0.0, 0.0));
        layout.endLayout();

        // The point of a text item is the left end of its base line; the positions of the glyphs of a run are
        // relative to the layout, whose line has its top at 0
        const QPointF origin(point.x(), point.y() - line.ascent());
        const size_t budget = PDFContentPaintDevice::MAXIMUM_SEGMENTS - qMin(m_recording->segmentCount, PDFContentPaintDevice::MAXIMUM_SEGMENTS);
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        bool isTextDropped = false;
        const QList<QGlyphRun> runs = layout.glyphRuns();
        for (const QGlyphRun& run : runs)
        {
            const QRawFont rawFont = run.rawFont();
            if (!rawFont.isValid() || !PDFContentFontProvider::isEmbeddingPermitted(rawFont.fontTable("OS/2")))
            {
                isTextDropped = true;
                continue;
            }
            const QList<quint32> indexes = run.glyphIndexes();
            const QList<QPointF> positions = run.positions();
            const qsizetype glyphCount = qMin(indexes.size(), positions.size());

            // A font without the tables of an outline font (the box glyphs of a platform without fonts, a raster
            // font): QRawFont::pathForGlyph has no outline to give and traces a bitmap of the glyph of the size of the
            // font (QFontEngine::addBitmapFontToPath) - the square of a number of the file in bytes and in time. Such
            // glyphs are taken only up to a size and a sum of the pixels of their boxes; beyond them the text of the
            // run is left out (the boxes are asked first: the metrics of a glyph cost no bitmap).
            if (rawFont.fontTable("head").isEmpty())
            {
                double pixels = 0.0;
                bool isTraceable = true;
                for (qsizetype i = 0; i < glyphCount && isTraceable; ++i)
                {
                    const QRectF glyphBox = rawFont.boundingRect(indexes[i]);
                    pixels += glyphBox.width() * glyphBox.height();
                    isTraceable = qMax(glyphBox.width(), glyphBox.height()) <= PDFContentPaintDevice::MAXIMUM_TRACED_FONT_SIZE &&
                                  m_recording->tracedPixels + pixels <= PDFContentPaintDevice::MAXIMUM_TRACED_PIXELS;
                }
                if (!isTraceable)
                {
                    isTextDropped = true;
                    continue;
                }
                m_recording->tracedPixels += pixels;
            }

            for (qsizetype i = 0; i < glyphCount; ++i)
            {
                QPainterPath glyph = rawFont.pathForGlyph(indexes[i]);
                if (size_t(path.elementCount()) + size_t(glyph.elementCount()) > budget)
                {
                    m_recording->isOverLimit = true;
                    return;
                }
                glyph.translate(origin + positions[i]);
                path.addPath(glyph);
            }
        }
        if (isTextDropped)
        {
            ++m_recording->droppedTexts;
        }

        // Filled by the brush of the pen, never stroked (as QPaintEngine::drawTextItem fills the outline)
        const QBrush brush = m_pen.brush();
        record(path, &brush, false, false);
    }

private:
    void updateClip(Qt::ClipOperation operation, const QRectF& clipBox)
    {
        // Only whether a clip, which does not hold the whole picture, is in effect (ignoredClips)
        if (operation == Qt::NoClip)
        {
            m_isClipping = false;
            return;
        }
        const bool isWholePicture = clipBox.contains(m_recording->target);
        m_isClipping = operation == Qt::IntersectClip ? (m_isClipping || !isWholePicture) : !isWholePicture;
    }

    /// The color of a brush: a solid color; a gradient by the color of its first stop (approximated); nothing for a
    /// texture or a pattern (approximated)
    std::optional<QColor> getBrushColor(const QBrush& brush) const
    {
        if (brush.style() != Qt::NoBrush && brush.style() != Qt::SolidPattern)
        {
            ++m_recording->approximatedFills;
        }
        return peekBrushColor(brush);
    }

    /// The color of a brush as getBrushColor gives it, without counting the approximation
    static std::optional<QColor> peekBrushColor(const QBrush& brush)
    {
        switch (brush.style())
        {
            case Qt::NoBrush:
                return std::nullopt;

            case Qt::SolidPattern:
                return brush.color();

            case Qt::LinearGradientPattern:
            case Qt::RadialGradientPattern:
            case Qt::ConicalGradientPattern:
            {
                const QGradient* gradient = brush.gradient();
                if (gradient && !gradient->stops().isEmpty())
                {
                    return gradient->stops().front().second;
                }
                return std::nullopt;
            }

            default:
                return std::nullopt;
        }
    }

    /// A path of the state would be recorded with a fill or a stroke (the test of record before its bounds)
    bool isPainted(const QBrush* fillBrush, bool isStrokeAllowed) const
    {
        const std::optional<QColor> fill = fillBrush ? peekBrushColor(*fillBrush) : std::nullopt;
        const std::optional<QColor> stroke = (isStrokeAllowed && m_pen.style() != Qt::NoPen) ? peekBrushColor(m_pen.brush()) : std::nullopt;
        return (fill && qBound(0.0, m_opacity * fill->alphaF(), 1.0) > 0.0) || (stroke && qBound(0.0, m_opacity * stroke->alphaF(), 1.0) > 0.0);
    }

    /// The scale of the lengths of the matrix (the square root of its determinant: the mean of the two axes)
    static qreal getLengthScale(const QTransform& matrix)
    {
        return std::sqrt(std::abs(matrix.m11() * matrix.m22() - matrix.m12() * matrix.m21()));
    }

    /// Records a painted path
    /// \param path The path in the units of the painter
    /// \param fillBrush The brush it is filled by; nullptr: not filled
    /// \param isStrokeAllowed It is stroked by the pen of the state
    /// \param isEvenOdd Its fill rule
    void record(const QPainterPath& path, const QBrush* fillBrush, bool isStrokeAllowed, bool isEvenOdd)
    {
        if (m_recording->isOverLimit || path.isEmpty())
        {
            return;
        }

        PDFContentVectorPath item;
        const std::optional<QColor> fill = fillBrush ? getBrushColor(*fillBrush) : std::nullopt;
        const std::optional<QColor> stroke = (isStrokeAllowed && m_pen.style() != Qt::NoPen) ? getBrushColor(m_pen.brush()) : std::nullopt;
        if (fill)
        {
            item.fillOpacity = qBound(0.0, m_opacity * fill->alphaF(), 1.0);
            if (item.fillOpacity > 0.0)
            {
                item.fillColor = QColor(fill->red(), fill->green(), fill->blue());
            }
        }
        if (stroke)
        {
            item.strokeOpacity = qBound(0.0, m_opacity * stroke->alphaF(), 1.0);
            if (item.strokeOpacity > 0.0)
            {
                item.strokeColor = QColor(stroke->red(), stroke->green(), stroke->blue());
            }
        }
        if (!item.fillColor && !item.strokeColor)
        {
            return;
        }

        // The bounds of the device: a path, which would cross one, stops the recording (the picture is refused)
        const int elementCount = path.elementCount();
        if (m_recording->paths.size() >= PDFContentPaintDevice::MAXIMUM_PATHS ||
            m_recording->segmentCount + size_t(elementCount) > PDFContentPaintDevice::MAXIMUM_SEGMENTS)
        {
            m_recording->isOverLimit = true;
            return;
        }

        // The space of the picture: the render target scaled back to points, the y axis up
        const qreal unit = 1.0 / m_recording->scale;
        const QTransform matrix = m_transform * QTransform(unit, 0.0, 0.0, -unit, 0.0, m_recording->size.height());

        PDFContentPath result;
        QPointF subpathStart;
        bool isSubpathOpen = false;
        for (int i = 0; i < elementCount; ++i)
        {
            const QPainterPath::Element& element = path.elementAt(i);
            const QPointF point = matrix.map(QPointF(element.x, element.y));
            if (!std::isfinite(point.x()) || !std::isfinite(point.y()))
            {
                return;
            }

            switch (element.type)
            {
                case QPainterPath::MoveToElement:
                    result.moveTo(point);
                    subpathStart = point;
                    isSubpathOpen = true;
                    break;

                case QPainterPath::LineToElement:
                    result.lineTo(point);
                    break;

                case QPainterPath::CurveToElement:
                {
                    if (i + 2 >= elementCount)
                    {
                        return;
                    }
                    const QPointF control2 = matrix.map(QPointF(path.elementAt(i + 1).x, path.elementAt(i + 1).y));
                    const QPointF end = matrix.map(QPointF(path.elementAt(i + 2).x, path.elementAt(i + 2).y));
                    if (!std::isfinite(control2.x()) || !std::isfinite(control2.y()) || !std::isfinite(end.x()) || !std::isfinite(end.y()))
                    {
                        return;
                    }
                    result.curveTo(point, control2, end);
                    i += 2;
                    break;
                }

                default:
                    break;
            }

            // A subpath, which returns to its start (QPainterPath::closeSubpath), is closed (h): the join of PDF
            if (result.isEmpty())
            {
                continue;
            }
            const bool isLastOfSubpath = (i + 1 >= elementCount) || path.elementAt(i + 1).type == QPainterPath::MoveToElement;
            const QPointF current = result.getSegments().back().type == PDFContentPath::SegmentType::CurveTo ? result.getSegments().back().points[2]
                                                                                                         : result.getSegments().back().points[0];
            if (isLastOfSubpath && isSubpathOpen && element.type != QPainterPath::MoveToElement && current == subpathStart)
            {
                result.close();
                isSubpathOpen = false;
            }
        }

        item.path = std::move(result);
        item.isFillEvenOdd = isEvenOdd;
        if (item.strokeColor)
        {
            // The width of the pen: of a cosmetic pen in the units of the device (1 for 0), else in the units of the
            // painter; the dash in the units of the width (as Qt gives them, item 5)
            const qreal penWidth = m_pen.widthF() > 0.0 ? m_pen.widthF() : 1.0;
            const qreal deviceWidth = m_pen.isCosmetic() ? penWidth : penWidth * getLengthScale(m_transform);
            item.lineWidth = deviceWidth * unit;
            item.lineCap = m_pen.capStyle() == Qt::RoundCap ? 1 : (m_pen.capStyle() == Qt::SquareCap ? 2 : 0);
            item.lineJoin = m_pen.joinStyle() == Qt::RoundJoin ? 1 : (m_pen.joinStyle() == Qt::BevelJoin ? 2 : 0);
            item.miterLimit = qMax(1.0, m_pen.miterLimit());
            if (m_pen.style() != Qt::SolidLine)
            {
                std::vector<PDFReal> dashes;
                for (const qreal value : m_pen.dashPattern())
                {
                    dashes.push_back(value * item.lineWidth);
                }
                item.dash = PDFLineDashPattern(std::move(dashes), m_pen.dashOffset() * item.lineWidth);
            }
        }

        if (m_isClipping && m_isClipEnabled)
        {
            ++m_recording->ignoredClips;
        }

        m_recording->segmentCount += item.path.getSegments().size();
        m_recording->paths.push_back(std::move(item));
    }

    PDFContentPaintDeviceRecording* m_recording = nullptr;
    QPen m_pen;
    QBrush m_brush;
    QTransform m_transform;
    qreal m_opacity = 1.0;
    bool m_isClipEnabled = true;
    bool m_isClipping = false;
};

/// The paint device of the render (a QPaintDevice of the size of the render target, 96 dots per inch as CSS)
class PDFContentPaintDeviceSurface : public QPaintDevice
{
public:
    explicit PDFContentPaintDeviceSurface(PDFContentPaintDeviceRecording* recording) :
        m_engine(recording),
        m_recording(recording)
    {
    }

    virtual ~PDFContentPaintDeviceSurface() override = default;

    virtual QPaintEngine* paintEngine() const override { return &m_engine; }

protected:
    virtual int metric(PaintDeviceMetric metric) const override
    {
        switch (metric)
        {
            case QPaintDevice::PdmWidth:
                return qMax(1, int(std::ceil(m_recording->target.width())));
            case QPaintDevice::PdmHeight:
                return qMax(1, int(std::ceil(m_recording->target.height())));
            case QPaintDevice::PdmWidthMM:
                return qMax(1, int(std::ceil(m_recording->target.width() * 25.4 / 96.0)));
            case QPaintDevice::PdmHeightMM:
                return qMax(1, int(std::ceil(m_recording->target.height() * 25.4 / 96.0)));
            case QPaintDevice::PdmNumColors:
                return std::numeric_limits<int>::max();
            case QPaintDevice::PdmDepth:
                return 32;
            case QPaintDevice::PdmDpiX:
            case QPaintDevice::PdmDpiY:
            case QPaintDevice::PdmPhysicalDpiX:
            case QPaintDevice::PdmPhysicalDpiY:
                return 96;
            case QPaintDevice::PdmDevicePixelRatio:
                return 1;
            case QPaintDevice::PdmDevicePixelRatioScaled:
                return int(QPaintDevice::devicePixelRatioFScale());
            case QPaintDevice::PdmDevicePixelRatioF_EncodedA:
            case QPaintDevice::PdmDevicePixelRatioF_EncodedB:
                return QPaintDevice::encodeMetricF(metric, 1.0);
            default:
                return 0;
        }
    }

private:
    mutable PDFContentPaintDeviceEngine m_engine;
    PDFContentPaintDeviceRecording* m_recording = nullptr;
};

/// One rule of a style sheet, which the check pass understands (pdfcontentpaintdevice.h, item 2): one compound
/// selector of a type ("*" or none: any element), classes and identifiers
class PDFContentPaintDeviceStyleRule
{
public:
    int type = -1;                      ///< The number of the name of the type (lower case: the names of Qt are compared without the case); -1: any element
    QVarLengthArray<int, 2> classes;    ///< The numbers of the names of its classes
    QVarLengthArray<int, 2> ids;        ///< The numbers of the names of its identifiers
    quint64 weight = 0;                 ///< The specificity x 2^20 + the order of the rule (QCss::StyleSelector::matchRule)
    int block = -1;                     ///< The index of its declarations
    int next = -1;                      ///< The next rule of the same entry of the index
};

/// The presentation properties the check pass knows (pdfcontentpaintdevice.h, item 2), by number. A declaration of
/// another name is dropped where it is read, so the properties of an element are an array of this size and setting
/// one is one step - whatever names a file invents.
class PDFContentPaintDeviceProperties
{
public:
    enum Property : int
    {
        Fill,
        FillRule,
        FillOpacity,
        Stroke,
        StrokeDashArray,
        StrokeDashOffset,
        StrokeLineCap,
        StrokeLineJoin,
        StrokeMiterLimit,
        StrokeOpacity,
        StrokeWidth,
        Color,
        ColorOpacity,
        Display,
        Visibility,
        FontFamily,
        FontSize,
        FontStyle,
        FontWeight,
        FontVariant,
        TextAnchor,
        Transform,
        VectorEffect,
        Opacity,
        Mask,               ///< The first of the effects: properties, which make Qt draw into a buffer or draw a left out element
        Filter,
        Marker,
        MarkerStart,
        MarkerMid,
        MarkerEnd,          ///< The last of the effects
        Offset,             ///< The first of the properties of a stop only
        StopColor,
        StopOpacity,
        PropertyCount
    };

    static QLatin1String getName(int property)
    {
        // The names of QSvgAttributes (qsvghandler.cpp), in the order of the enum
        static constexpr QLatin1String names[PropertyCount] = { QLatin1String("fill"), QLatin1String("fill-rule"), QLatin1String("fill-opacity"), QLatin1String("stroke"),
                                                                QLatin1String("stroke-dasharray"), QLatin1String("stroke-dashoffset"), QLatin1String("stroke-linecap"),
                                                                QLatin1String("stroke-linejoin"), QLatin1String("stroke-miterlimit"), QLatin1String("stroke-opacity"),
                                                                QLatin1String("stroke-width"), QLatin1String("color"), QLatin1String("color-opacity"), QLatin1String("display"),
                                                                QLatin1String("visibility"), QLatin1String("font-family"), QLatin1String("font-size"), QLatin1String("font-style"),
                                                                QLatin1String("font-weight"), QLatin1String("font-variant"), QLatin1String("text-anchor"), QLatin1String("transform"),
                                                                QLatin1String("vector-effect"), QLatin1String("opacity"), QLatin1String("mask"), QLatin1String("filter"),
                                                                QLatin1String("marker"), QLatin1String("marker-start"), QLatin1String("marker-mid"), QLatin1String("marker-end"),
                                                                QLatin1String("offset"), QLatin1String("stop-color"), QLatin1String("stop-opacity") };
        return names[property];
    }

    /// The number of a property; -1 for a name the check pass does not know. At most PropertyCount comparisons of
    /// names of the same length (a known name has at most 17 characters).
    static int getProperty(QStringView name, Qt::CaseSensitivity sensitivity)
    {
        const qsizetype size = name.size();
        if (size < 4 || size > 17)
        {
            return -1;
        }
        for (int property = 0; property < PropertyCount; ++property)
        {
            const QLatin1String known = getName(property);
            if (known.size() == size && name.compare(known, sensitivity) == 0)
            {
                return property;
            }
        }
        return -1;
    }

    static bool isEffect(int property) { return property >= Mask && property <= MarkerEnd; }

    /// The properties of a stop (parseStopNode) and of a node (QSvgAttributes: what becomes paths, and the effects)
    static bool isOfStop(int property) { return property == Offset || property == StopColor || property == StopOpacity || property == Color || property == ColorOpacity; }
    static bool isOfNode(int property) { return property >= 0 && property <= MarkerEnd; }

    void set(int property, const QString& value)
    {
        m_values[size_t(property)] = value;
        m_isSet[size_t(property)] = true;
    }

    void clear(int property) { m_isSet[size_t(property)] = false; }
    bool has(int property) const { return m_isSet[size_t(property)]; }
    const QString& get(int property) const { return m_values[size_t(property)]; }

private:
    std::array<QString, PropertyCount> m_values;
    std::array<bool, PropertyCount> m_isSet = { };
};

/// The declarations of a rule or of an attribute style: the number of a known property and its value, each property
/// at most once (a later declaration of a block replaces the earlier one)
using PDFContentPaintDeviceDeclarations = std::vector<std::pair<int, QString>>;

/// The style sheets read so far: their rules apply to the elements after them, as in Qt (the handler parses a style
/// sheet when it meets it). The names of the selectors (types, classes, identifiers) are numbers: a rule is matched by
/// comparing numbers, never texts. Each rule is in the list of one entry of the index: of its first identifier, else of
/// its first class, else of its type, else of the universal rules - so an element meets a rule at most once.
class PDFContentPaintDeviceStyleSheet
{
public:
    std::vector<PDFContentPaintDeviceStyleRule> rules;
    std::vector<PDFContentPaintDeviceDeclarations> blocks;
    QHash<QString, int> names;
    std::vector<int> byId;              ///< Per name: the first rule of its list; -1
    std::vector<int> byClass;
    std::vector<int> byType;
    int universal = -1;
    quint64 order = 0;

    /// The number of a name of a selector (a new one for a new name)
    int addName(const QString& name)
    {
        const auto it = names.constFind(name);
        if (it != names.cend())
        {
            return it.value();
        }
        const int number = int(names.size());
        names.insert(name, number);
        byId.push_back(-1);
        byClass.push_back(-1);
        byType.push_back(-1);
        return number;
    }

    /// The number of a name of an element; -1, when no selector has it
    int findName(const QString& name) const { return names.value(name, -1); }
};

/// The check pass of the bytes (item 2) and the helpers of readSvg
class PDFContentPaintDeviceHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFContentPaintDeviceHelper)

public:
    PDFContentPaintDeviceHelper() = delete;

    /// The largest number of the width and the height of the root element, and of its viewBox, which the check pass
    /// lets through: Qt converts them to int (QSvgDocument::setWidth, QSizeF::toSize of the viewBox); a length in
    /// inches is 96 times its number
    static constexpr double MAXIMUM_ROOT_LENGTH = 1.0e7;
    static constexpr double MAXIMUM_VIEW_BOX_NUMBER = 1.0e9;

    /// The smallest width and height of a viewBox the check pass takes for one (Qt takes a viewBox, whose width and
    /// height are 0, for none - and a number, whose float is not normal, for 0)
    static constexpr double MINIMUM_VIEW_BOX_SIZE = 1.0e-6;

    /// The weight of a node, which is above every limit (a saturated sum)
    static constexpr quint64 SATURATED_WEIGHT = std::numeric_limits<quint64>::max();

    /// The parts of a compound selector the check pass understands (more: the rule is left out)
    static constexpr int MAXIMUM_SELECTOR_PARTS = 8;

    /// The characters of a number the check pass writes (Qt reads at most 255 characters as one number)
    static constexpr qsizetype MAXIMUM_NUMBER_LENGTH = 64;

    /// The characters of a condition of a child of a switch (requiredFeatures, systemLanguage, ...)
    static constexpr qsizetype MAXIMUM_CONDITION_LENGTH = 1024;

    /// The elements of the path of Qt of the shapes with a fixed geometry: a line 2, a rectangle 5 (with rounded
    /// corners 17), a circle or an ellipse 13 (QPainterPath::addRect, addRoundedRect, addEllipse)
    static constexpr quint64 LINE_ELEMENTS = 2;
    static constexpr quint64 RECTANGLE_ELEMENTS = 17;
    static constexpr quint64 ELLIPSE_ELEMENTS = 13;

    /// The elements of one path Qt keeps (QSvgUtils::parsePathDataFast drops a longer path: 0x7fff, tested after each
    /// command, the longest of which adds 12)
    static constexpr quint64 MAXIMUM_PATH_ELEMENTS = 0x7fff + 12;

    /// What an element of the SVG is for the walks of Qt (computeWork)
    enum class Walk : char
    {
        Plain,          ///< svg, g, a shape, a text: drawn with its children
        Defs,           ///< Never drawn; its children are reached by a use only
        Bounded,        ///< symbol, switch: Qt computes the bounds of all its children every time it draws it
        Use,            ///< Draws its target after computing the bounds of the target
        Part            ///< tspan, tbreak, a gradient, a stop, a solid color: no node of Qt's tree of its own
    };

    /// What the walks of Qt cost (computeWork)
    struct Work
    {
        quint64 steps = 0;          ///< The weight of all the walks; SATURATED_WEIGHT for a cycle
        quint64 characters = 0;     ///< The characters of the texts Qt lays out in a draw
        int depth = 0;              ///< The nested nodes of the longest path Qt recurses along
        bool isDrawnInPart = false; ///< Qt would stop drawing nested uses (QSvgUse::drawCommand): a part of the drawing only
    };

    /// Qt's own bound of the nested uses (QSvgUse::drawCommand, qsvggraphics.cpp 600 - 628): Qt counts the uses drawn
    /// below a use of the document (the level of a use is the number of the uses being drawn around it; a use of the
    /// level 0 counts none and resets the count when it ends, a use of a higher level adds 1 when it is drawn), and a
    /// use of a level above NESTED_USE_LEVELS, which meets a count above NESTED_USE_COUNT + NESTED_USE_COUNT_PER_LEVEL
    /// x its level, is NOT drawn - silently (a debug message). A use without a target is neither checked nor counted.
    static constexpr int NESTED_USE_LEVELS = 3;
    static constexpr quint64 NESTED_USE_COUNT = 256;
    static constexpr quint64 NESTED_USE_COUNT_PER_LEVEL = 2;

    /// The walks of the bounds of the whole document, when its viewBox stays null for Qt (QSvgDocument::viewBox
    /// caches only bounds, which are not null): loadDocument (size), defaultSize (size) and the render
    /// (mapSourceToTarget) each ask for it once; size asks twice, when the width or the height is in percent
    static constexpr int DOCUMENT_BOUNDS_WALKS = 3;
    static constexpr int PERCENT_SIZE_BOUNDS_WALKS = 2;

    /// The result of the check pass
    enum class Check
    {
        Accepted,
        TooComplex,     ///< "The SVG file is too complex."
        Unreadable      ///< "The SVG file cannot be read."
    };

    static QString getText(Check check)
    {
        switch (check)
        {
            case Check::TooComplex:
                return tr("The SVG file is too complex.");
            default:
                return tr("The SVG file cannot be read.");
        }
    }

    static quint64 addSaturated(quint64 left, quint64 right)
    {
        return (left > SATURATED_WEIGHT - right) ? SATURATED_WEIGHT : left + right;
    }

    /// A character of an identifier of CSS (ASCII letters, digits, '-', '_' and the letters beyond ASCII)
    static bool isIdentifierCharacter(QChar character)
    {
        const char16_t code = character.unicode();
        return (code >= u'a' && code <= u'z') || (code >= u'A' && code <= u'Z') || (code >= u'0' && code <= u'9') || code == u'-' || code == u'_' ||
               (code >= 0x80 && character.isLetterOrNumber());
    }

    /// The text of a style sheet without its comments (/* */) and without the markers <!-- --> of HTML
    static QString removeComments(QStringView css)
    {
        QString result;
        result.reserve(css.size());
        qsizetype position = 0;
        while (position < css.size())
        {
            if (css[position] == u'/' && position + 1 < css.size() && css[position + 1] == u'*')
            {
                const qsizetype end = css.indexOf(QStringView(u"*/"), position + 2);
                if (end < 0)
                {
                    break;
                }
                result += QLatin1Char(' ');
                position = end + 2;
                continue;
            }
            result += css[position];
            ++position;
        }
        result.replace(QLatin1String("<!--"), QLatin1String(" "));
        result.replace(QLatin1String("-->"), QLatin1String(" "));
        return result;
    }

    /// The declarations "name: value; ..." of a block or of an attribute style: only the known properties (their
    /// names compared without the case), each once (a later one replaces the earlier), "!important" removed (Qt's CSS
    /// of the SVG ignores the importance), empty ones left out. One pass over the text; the result has at most
    /// PropertyCount entries.
    static PDFContentPaintDeviceDeclarations parseDeclarations(QStringView block)
    {
        using Properties = PDFContentPaintDeviceProperties;

        PDFContentPaintDeviceDeclarations declarations;
        std::array<int, Properties::PropertyCount> positions;
        positions.fill(-1);
        for (QStringView item : block.tokenize(u';'))
        {
            const qsizetype colon = item.indexOf(u':');
            if (colon < 0)
            {
                continue;
            }
            const int property = Properties::getProperty(item.first(colon).trimmed(), Qt::CaseInsensitive);
            if (property < 0)
            {
                continue;
            }
            QStringView value = item.sliced(colon + 1).trimmed();
            if (value.endsWith(QLatin1String("!important"), Qt::CaseInsensitive))
            {
                value = value.chopped(10).trimmed();
            }
            if (value.isEmpty())
            {
                continue;
            }
            if (positions[size_t(property)] >= 0)
            {
                declarations[size_t(positions[size_t(property)])].second = value.toString();
            }
            else
            {
                positions[size_t(property)] = int(declarations.size());
                declarations.emplace_back(property, value.toString());
            }
        }
        return declarations;
    }

    /// A compound selector of a type (or "*"), classes (.name) and identifiers (#name); false for anything else (a
    /// combinator, a pseudo class, an attribute selector, more than MAXIMUM_SELECTOR_PARTS parts)
    static bool parseSelector(QStringView text, PDFContentPaintDeviceStyleSheet* sheet, PDFContentPaintDeviceStyleRule* rule)
    {
        qsizetype position = 0;
        int parts = 0;
        if (text.startsWith(u'*'))
        {
            position = 1;
            ++parts;
        }
        else if (!text.isEmpty() && isIdentifierCharacter(text[0]) && !text[0].isDigit())
        {
            while (position < text.size() && isIdentifierCharacter(text[position]))
            {
                ++position;
            }
            rule->type = sheet->addName(text.first(position).toString().toLower());
            ++parts;
        }

        while (position < text.size())
        {
            const QChar marker = text[position];
            if (marker != u'.' && marker != u'#')
            {
                return false;
            }
            const qsizetype begin = ++position;
            while (position < text.size() && isIdentifierCharacter(text[position]))
            {
                ++position;
            }
            if (position == begin || ++parts > MAXIMUM_SELECTOR_PARTS)
            {
                return false;
            }
            (marker == u'.' ? rule->classes : rule->ids).append(sheet->addName(text.sliced(begin, position - begin).toString()));
        }
        return parts > 0;
    }

    /// Adds the rules of a style sheet; at-rules, nested blocks and rules of other selectors are left out.
    ///
    /// ONE forward pass: every character of the text is looked at once by the scan of the statements (a statement ends
    /// at its ';' or at the '}' of its block, the braces counted), and once more by the reading of the declarations and
    /// of the selectors of a rule - no search starts again from a statement to the end of the text. The caller counts
    /// the length of the text to the style work before the call.
    /// \param text The text of a style element
    /// \param sheet The rules read so far
    /// \param[out] leftOut Incremented by the left out rules and selectors
    /// \returns false, when the sheet would have more than MAXIMUM_STYLE_RULES rules
    static bool parseStyleSheet(QStringView text, PDFContentPaintDeviceStyleSheet* sheet, int* leftOut)
    {
        const QString css = removeComments(text);
        const QStringView view(css);
        const qsizetype size = view.size();
        qsizetype position = 0;
        while (position < size)
        {
            while (position < size && view[position].isSpace())
            {
                ++position;
            }

            // The prelude: to the '{' of the block, or to the ';' of a statement without one
            const qsizetype start = position;
            while (position < size && view[position] != u'{' && view[position] != u';' && view[position] != u'}')
            {
                ++position;
            }
            if (position >= size)
            {
                break;
            }
            if (view[position] != u'{')
            {
                // "@import ...;", a stray text or brace: left out
                if (view[position] == u';' && position > start)
                {
                    ++*leftOut;
                }
                ++position;
                continue;
            }

            // The block: to its closing brace (the end of the text without one)
            const QStringView prelude = view.sliced(start, position - start);
            const qsizetype blockStart = ++position;
            int depth = 1;
            bool isNested = false;
            while (position < size && depth > 0)
            {
                if (view[position] == u'{')
                {
                    ++depth;
                    isNested = true;
                }
                else if (view[position] == u'}')
                {
                    --depth;
                }
                ++position;
            }
            const QStringView block = view.sliced(blockStart, (depth == 0 ? position - 1 : position) - blockStart);
            if (prelude.startsWith(u'@') || isNested)
            {
                // @media, @font-face, @keyframes; a block inside of a block
                ++*leftOut;
                continue;
            }

            PDFContentPaintDeviceDeclarations declarations = parseDeclarations(block);
            if (declarations.empty())
            {
                continue;
            }

            int blockIndex = -1;
            for (QStringView selector : prelude.tokenize(u','))
            {
                PDFContentPaintDeviceStyleRule rule;
                if (!parseSelector(selector.trimmed(), sheet, &rule))
                {
                    ++*leftOut;
                    continue;
                }
                if (sheet->rules.size() >= size_t(PDFContentPaintDevice::MAXIMUM_STYLE_RULES))
                {
                    return false;
                }
                if (blockIndex < 0)
                {
                    blockIndex = int(sheet->blocks.size());
                    sheet->blocks.push_back(std::move(declarations));
                }

                // The specificity of QCss::Selector::specificity: an identifier 0x100, a class 0x10, a type 1
                const quint64 specificity = quint64(rule.ids.size()) * 0x100 + quint64(rule.classes.size()) * 0x10 + (rule.type >= 0 ? 1 : 0);
                rule.weight = specificity * 0x100000ULL + sheet->order++;
                rule.block = blockIndex;

                // The one list of the index the rule is in
                const int index = int(sheet->rules.size());
                int* head = &sheet->universal;
                if (!rule.ids.isEmpty())
                {
                    head = &sheet->byId[size_t(rule.ids.front())];
                }
                else if (!rule.classes.isEmpty())
                {
                    head = &sheet->byClass[size_t(rule.classes.front())];
                }
                else if (rule.type >= 0)
                {
                    head = &sheet->byType[size_t(rule.type)];
                }
                rule.next = *head;
                *head = index;
                sheet->rules.push_back(std::move(rule));
            }
        }
        return true;
    }

    /// The length of the number of SVG at the beginning of a text - sign? (digits+ ('.' digits*)? | '.' digits+)
    /// ([eE] sign? digits+)? - of at most MAXIMUM_NUMBER_LENGTH characters; 0 for none. Such a token is read by Qt
    /// (QSvgUtils::toDouble: sign, digits, '.', digits, exponent - the same parts in the same order, each greedy) as
    /// exactly one number, when a space follows it.
    static qsizetype getNumberLength(QStringView text)
    {
        const qsizetype size = qMin(text.size(), MAXIMUM_NUMBER_LENGTH + 1);
        qsizetype position = 0;
        if (position < size && (text[position] == u'+' || text[position] == u'-'))
        {
            ++position;
        }
        const qsizetype integerStart = position;
        while (position < size && isAsciiDigit(text[position]))
        {
            ++position;
        }
        qsizetype digits = position - integerStart;
        if (position < size && text[position] == u'.')
        {
            const qsizetype fractionStart = ++position;
            while (position < size && isAsciiDigit(text[position]))
            {
                ++position;
            }
            digits += position - fractionStart;
        }
        if (digits == 0)
        {
            return 0;
        }
        if (position < size && (text[position] == u'e' || text[position] == u'E'))
        {
            // An exponent only with its digits ("1e" is the number 1 and a text)
            qsizetype exponent = position + 1;
            if (exponent < size && (text[exponent] == u'+' || text[exponent] == u'-'))
            {
                ++exponent;
            }
            const qsizetype exponentDigits = exponent;
            while (exponent < size && isAsciiDigit(text[exponent]))
            {
                ++exponent;
            }
            if (exponent > exponentDigits)
            {
                position = exponent;
            }
        }
        return position <= MAXIMUM_NUMBER_LENGTH ? position : 0;
    }

    static bool isAsciiDigit(QChar character) { return character >= u'0' && character <= u'9'; }

    /// The position behind the white space and at most one comma between two numbers of a list of SVG
    static qsizetype skipSeparator(QStringView text, qsizetype position)
    {
        while (position < text.size() && text[position].isSpace())
        {
            ++position;
        }
        if (position < text.size() && text[position] == u',')
        {
            ++position;
            while (position < text.size() && text[position].isSpace())
            {
                ++position;
            }
        }
        return position;
    }

    /// A list of numbers (the attribute points, a dash array) as Qt reads it (parseNumbersList: numbers separated by
    /// white space and commas, to the first other character), written again from its tokens: the numbers separated by
    /// one space - the count of the result is the count Qt gets.
    /// \param text The value of the attribute
    /// \param maximumCount The numbers read at most (the rest is not read)
    /// \param[out] count The numbers written
    static QString getNumberList(QStringView text, qsizetype maximumCount, qsizetype* count)
    {
        QString result;
        *count = 0;
        qsizetype position = 0;
        while (position < text.size() && text[position].isSpace())
        {
            ++position;
        }
        while (position < text.size() && *count < maximumCount)
        {
            const qsizetype length = getNumberLength(text.sliced(position));
            if (length == 0)
            {
                break;
            }
            if (*count > 0)
            {
                result += u' ';
            }
            result += text.sliced(position, length);
            ++*count;
            position = skipSeparator(text, position + length);
        }
        return result;
    }

    /// The path data of SVG written again from their tokens, as Qt reads them (QSvgUtils::parsePathDataFast): each
    /// command letter and each number separated by one space, the flags of an arc as "0" / "1"; the data end at the
    /// first error (a letter, which is no command, a command with a part of its numbers), as SVG says. So every number
    /// the pass counts is one number of Qt, and the elements of the QPainterPath of Qt are at most the result:
    /// moveto, lineto 1 a pair, H / V 1 a number, C / S / Q / T 3 (QPainterPath::quadTo makes a cubic), an arc 12
    /// (pathArc: at most 4 curves), closepath 2 (its line and the moveto of the next subpath).
    /// \param text The value of the attribute d
    /// \param[out] elements The elements of the path at most
    static QString getPathData(QStringView text, quint64* elements)
    {
        QString result;
        result.reserve(text.size());
        *elements = 0;
        qsizetype position = 0;
        bool hasMoveTo = false;
        while (true)
        {
            while (position < text.size() && text[position].isSpace())
            {
                ++position;
            }
            if (position >= text.size())
            {
                break;
            }

            const char16_t command = text[position].unicode();
            int numbers = 0;
            quint64 weight = 0;
            switch (command)
            {
                case u'M': case u'm': case u'L': case u'l': case u'T': case u't':
                    numbers = 2;
                    weight = (command == u'T' || command == u't') ? 3 : 1;
                    break;
                case u'H': case u'h': case u'V': case u'v':
                    numbers = 1;
                    weight = 1;
                    break;
                case u'C': case u'c':
                    numbers = 6;
                    weight = 3;
                    break;
                case u'S': case u's': case u'Q': case u'q':
                    numbers = 4;
                    weight = 3;
                    break;
                case u'A': case u'a':
                    numbers = 7;
                    weight = 12;
                    break;
                case u'Z': case u'z':
                    numbers = 0;
                    weight = 2;
                    break;
                default:
                    return result;
            }
            ++position;

            // A path begins with a moveto
            if (!hasMoveTo && command != u'M' && command != u'm')
            {
                return result;
            }
            hasMoveTo = true;

            if (numbers == 0)
            {
                result += QChar(command);
                result += u' ';
                *elements += weight;
                continue;
            }

            // The groups of numbers of the command: the first one, then the repeated ones
            bool isFirstGroup = true;
            while (true)
            {
                while (position < text.size() && text[position].isSpace())
                {
                    ++position;
                }
                QVarLengthArray<QStringView, 7> tokens;
                qsizetype cursor = position;
                for (int i = 0; i < numbers; ++i)
                {
                    const QStringView rest = text.sliced(cursor);
                    const bool isFlag = numbers == 7 && (i == 3 || i == 4);
                    const qsizetype length = isFlag ? ((!rest.isEmpty() && (rest[0] == u'0' || rest[0] == u'1')) ? 1 : 0) : getNumberLength(rest);
                    if (length == 0)
                    {
                        break;
                    }
                    tokens.append(rest.first(length));
                    cursor = skipSeparator(text, cursor + length);
                }
                if (tokens.size() != numbers)
                {
                    // No number: the command is over (an error after its letter or in the middle of a group: the end)
                    if (isFirstGroup || !tokens.isEmpty())
                    {
                        return result;
                    }
                    break;
                }

                if (isFirstGroup)
                {
                    result += QChar(command);
                    result += u' ';
                }
                for (const QStringView token : tokens)
                {
                    result += token;
                    result += u' ';
                }
                *elements += weight;
                isFirstGroup = false;
                position = cursor;
            }
        }
        return result;
    }

    /// The four numbers of a viewBox as Qt reads them (parseViewBox: split at commas and white space, each part a
    /// length, whose unit is ignored), written again; empty, when it is not four numbers, a number is beyond
    /// MAXIMUM_VIEW_BOX_NUMBER, or its width or height is not within 1e-6 ... MAXIMUM_VIEW_BOX_NUMBER - then Qt may
    /// take it for no viewBox (QRectF::isNull) and compute the bounds of the document instead.
    static QString getViewBox(QStringView text)
    {
        if (text.size() > PDFContentPaintDevice::MAXIMUM_VALUE_LENGTH)
        {
            return QString();
        }

        QStringList parts;
        double values[4] = { };
        qsizetype position = 0;
        while (true)
        {
            while (position < text.size() && (text[position].isSpace() || text[position] == u','))
            {
                ++position;
            }
            if (position >= text.size())
            {
                break;
            }
            const qsizetype length = getNumberLength(text.sliced(position));
            if (length == 0 || parts.size() == 4)
            {
                return QString();
            }
            bool isNumber = false;
            const double value = text.sliced(position, length).toDouble(&isNumber);
            if (!isNumber || !std::isfinite(value) || std::abs(value) > MAXIMUM_VIEW_BOX_NUMBER)
            {
                return QString();
            }
            values[parts.size()] = value;
            parts.append(text.sliced(position, length).toString());
            position += length;

            // The unit of a length: Qt drops it
            for (const char* unit : { "%", "px", "pc", "pt", "mm", "cm", "in" })
            {
                if (text.sliced(position).startsWith(QLatin1String(unit)))
                {
                    position += qsizetype(qstrlen(unit));
                    break;
                }
            }
            if (position < text.size() && !text[position].isSpace() && text[position] != u',')
            {
                return QString();
            }
        }
        if (parts.size() != 4 || values[2] < MINIMUM_VIEW_BOX_SIZE || values[3] < MINIMUM_VIEW_BOX_SIZE)
        {
            return QString();
        }
        return parts.join(u' ');
    }

    /// The width or the height of the root element written again as Qt reads it (createSvgNode, QSvgUtils::
    /// parseLength: the unit - %, px, pc, pt, mm, cm, in - is chopped from the END of the trimmed text, then
    /// QSvgUtils::toDouble reads a number at its BEGINNING and ignores what stands between them): the number of the
    /// check pass (getNumberLength) and that unit, so Qt reads exactly the number the bound was applied to. Empty -
    /// the attribute is not written, which is the size 0 for Qt, as an attribute it cannot read - when the text does
    /// not begin with such a number or the number is not finite.
    /// \param text The value of the attribute
    /// \param[out] isValid false, when the number is beyond MAXIMUM_ROOT_LENGTH (Qt would convert it to int)
    /// \param[out] number The written number; 0 when nothing is written
    static QString getRootLength(QStringView text, bool* isValid, double* number)
    {
        *isValid = true;
        *number = 0.0;
        text = text.trimmed();
        const qsizetype length = getNumberLength(text);
        if (length == 0)
        {
            return QString();
        }

        bool isNumber = false;
        const double value = text.first(length).toDouble(&isNumber);
        if (!isNumber || !std::isfinite(value))
        {
            return QString();
        }
        if (std::abs(value) > MAXIMUM_ROOT_LENGTH)
        {
            *isValid = false;
            return QString();
        }

        *number = value;
        QString result = text.first(length).toString();
        for (const char* unit : { "%", "px", "pc", "pt", "mm", "cm", "in" })
        {
            const qsizetype unitLength = qsizetype(qstrlen(unit));
            if (text.size() >= length + unitLength && text.endsWith(QLatin1String(unit)))
            {
                result += QLatin1String(unit);
                break;
            }
        }
        return result;
    }

    /// The width, the height and the viewBox of the root element are numbers Qt converts to int without overflow
    static bool isRootSizeValid(const QXmlStreamAttributes& attributes)
    {
        for (const char* name : { "width", "height" })
        {
            bool isValid = true;
            double number = 0.0;
            getRootLength(attributes.value(QLatin1String(name)), &isValid, &number);
            if (!isValid)
            {
                return false;
            }
        }

        // The viewBox: the four numbers the check pass can write again, or a text Qt reads as numbers within the bound
        // (a part of it, which is a number at all, is looked at; the text is short)
        const QStringView viewBox = attributes.value(QLatin1String("viewBox"));
        if (viewBox.size() > PDFContentPaintDevice::MAXIMUM_VALUE_LENGTH)
        {
            return false;
        }
        qsizetype position = 0;
        while (position < viewBox.size())
        {
            const qsizetype length = getNumberLength(viewBox.sliced(position));
            if (length == 0)
            {
                ++position;
                continue;
            }
            bool isNumber = false;
            const double number = viewBox.sliced(position, length).toDouble(&isNumber);
            if (!isNumber || !std::isfinite(number) || std::abs(number) > MAXIMUM_VIEW_BOX_NUMBER)
            {
                return false;
            }
            position += length;
        }
        return true;
    }

    /// One small record per written element (the arrays have the same length)
    struct Elements
    {
        std::vector<int> parents;               ///< The written element it is in; -1 for the root
        std::vector<int> useTargets;            ///< The slot of the identifier a use draws; -1
        std::vector<int> ids;                   ///< The slot of its identifier; -1
        std::vector<Walk> walks;
        std::vector<quint64> drawWeights;       ///< Its own steps, when Qt draws it
        std::vector<quint64> boundsWeights;     ///< Its own steps, when Qt computes its bounds (a shape: with the stroker)
        std::vector<quint32> characters;        ///< The characters of its text
    };

    /// The work of the walks of Qt over the written document (pdfcontentpaintdevice.h, item 2), in the unit of their
    /// cost. Qt does not walk the document once: (qsvgnode.cpp, qsvggraphics.cpp, qsvgstructure.cpp, qsvgdocument_p.h)
    ///  - QSvgNode::draw asks shouldDrawNode first, which for a use is QSvgUse::internalBounds - the bounds of the
    ///    whole target, each shape through QPainterPathStroker - and for a symbol and a switch
    ///    QSvgStructureNode::internalBounds - the bounds of all their children; then it draws;
    ///  - a document without a viewBox computes the bounds of everything in it (QSvgDocument::viewBox);
    ///  - detectCycles walks the document with every use followed.
    /// So, for an element: bounds = its own bounds weight + the bounds of its children (+ of the target of a use);
    /// draw = its own draw weight + the draws of its children, a use + the bounds and the draw of its target, a symbol
    /// and a switch + the bounds of their children, defs only the walk of detectCycles. The target of a use are the
    /// elements of its identifier together (Qt takes one of them). The depth is the longest path of nested nodes with
    /// the targets of the uses followed - what Qt recurses along. One walk without recursion over the elements and the
    /// identifiers, each computed once; a node being computed, which is met again, is a cycle - its weight is above
    /// every limit. Saturated, never overflowing.
    /// Within the steps and the nesting, also whether Qt would draw nested uses only in part (isDrawnInPart).
    /// \param elements The written elements
    /// \param idCount The number of the slots of the identifiers
    /// \param documentBoundsWalks The walks of the bounds of the whole document (0: the root has a viewBox for Qt)
    static Work computeWork(const Elements& elements, int idCount, int documentBoundsWalks)
    {
        const std::vector<int>& parents = elements.parents;
        const std::vector<int>& useTargets = elements.useTargets;
        const std::vector<int>& idOfElement = elements.ids;
        const quint64 strokeWeight = PDFContentPaintDevice::STROKE_WEIGHT;
        Work cycle;
        cycle.steps = SATURATED_WEIGHT;

        const int elementCount = int(parents.size());
        if (elementCount == 0)
        {
            return Work();
        }

        // The children of each element and the elements of each identifier as lists of indices
        std::vector<int> firstChild(size_t(elementCount), -1);
        std::vector<int> nextSibling(size_t(elementCount), -1);
        std::vector<int> firstOfId(size_t(idCount), -1);
        std::vector<int> nextOfId(size_t(elementCount), -1);
        for (int i = elementCount - 1; i >= 0; --i)
        {
            if (parents[i] >= 0)
            {
                nextSibling[i] = firstChild[parents[i]];
                firstChild[parents[i]] = i;
            }
            if (idOfElement[i] >= 0)
            {
                nextOfId[i] = firstOfId[idOfElement[i]];
                firstOfId[idOfElement[i]] = i;
            }
        }

        // The nodes: the elements 0 ... elementCount - 1, then the identifiers
        enum Mark : char { Unvisited, Computing, Computed };
        const size_t nodeCount = size_t(elementCount) + size_t(idCount);
        std::vector<char> marks(nodeCount, Unvisited);
        std::vector<quint64> bounds(nodeCount, 0);
        std::vector<quint64> draws(nodeCount, 0);
        std::vector<quint64> characters(nodeCount, 0);
        std::vector<int> depths(nodeCount, 0);
        std::vector<quint64> uses(nodeCount, 0);        // The uses with a target Qt draws in a draw of the node
        std::vector<std::pair<int, bool>> stack;
        stack.emplace_back(0, false);

        while (!stack.empty())
        {
            const int node = stack.back().first;
            const bool isExpanded = stack.back().second;
            const bool isElement = node < elementCount;

            if (!isExpanded)
            {
                if (marks[node] == Computed)
                {
                    stack.pop_back();
                    continue;
                }
                marks[node] = Computing;
                stack.back().second = true;

                // The successors: the children (and the target of a use) of an element, the elements of an identifier
                const int first = isElement ? firstChild[node] : firstOfId[node - elementCount];
                for (int successor = first; successor >= 0; successor = isElement ? nextSibling[successor] : nextOfId[successor])
                {
                    if (marks[successor] == Computing)
                    {
                        return cycle;
                    }
                    if (marks[successor] == Unvisited)
                    {
                        stack.emplace_back(successor, false);
                    }
                }
                if (isElement && useTargets[node] >= 0)
                {
                    const int target = elementCount + useTargets[node];
                    if (marks[target] == Computing)
                    {
                        return cycle;
                    }
                    if (marks[target] == Unvisited)
                    {
                        stack.emplace_back(target, false);
                    }
                }
                continue;
            }

            if (isElement)
            {
                const Walk walk = elements.walks[size_t(node)];
                quint64 childBounds = 0;
                quint64 childDraws = 0;
                quint64 count = elements.characters[size_t(node)];
                int depth = 0;
                quint64 nestedUses = 0;
                for (int child = firstChild[node]; child >= 0; child = nextSibling[child])
                {
                    childBounds = addSaturated(childBounds, bounds[child]);
                    childDraws = addSaturated(childDraws, draws[child]);
                    count = addSaturated(count, characters[child]);
                    depth = qMax(depth, depths[child]);
                    nestedUses = addSaturated(nestedUses, uses[child]);
                }

                quint64 bound = addSaturated(elements.boundsWeights[size_t(node)], childBounds);
                quint64 draw = elements.drawWeights[size_t(node)];
                switch (walk)
                {
                    case Walk::Defs:
                        // Never drawn; detectCycles walks its children with their uses followed: at most their
                        // nodes, each of which has a bounds weight of STROKE_WEIGHT at least
                        draw = addSaturated(draw, childBounds / strokeWeight + 1);
                        nestedUses = 0;
                        break;

                    case Walk::Bounded:
                        draw = addSaturated(draw, addSaturated(childBounds, childDraws));
                        break;

                    case Walk::Use:
                        draw = addSaturated(draw, childDraws);
                        if (useTargets[node] >= 0)
                        {
                            const int target = elementCount + useTargets[node];
                            bound = addSaturated(bound, bounds[target]);
                            draw = addSaturated(draw, addSaturated(bounds[target], draws[target]));
                            count = addSaturated(count, characters[target]);
                            depth = qMax(depth, depths[target]);
                            if (firstOfId[useTargets[node]] >= 0)
                            {
                                // A use, whose identifier names no element, Qt neither checks nor counts
                                nestedUses = addSaturated(nestedUses, addSaturated(1, uses[target]));
                            }
                        }
                        break;

                    default:
                        draw = addSaturated(draw, childDraws);
                        break;
                }

                bounds[node] = bound;
                draws[node] = draw;
                characters[node] = count;
                depths[node] = depth + (walk == Walk::Part ? 0 : 1);
                uses[node] = nestedUses;
            }
            else
            {
                for (int element = firstOfId[node - elementCount]; element >= 0; element = nextOfId[element])
                {
                    bounds[node] = addSaturated(bounds[node], bounds[element]);
                    draws[node] = addSaturated(draws[node], draws[element]);
                    characters[node] = addSaturated(characters[node], characters[element]);
                    depths[node] = qMax(depths[node], depths[element]);
                    uses[node] = addSaturated(uses[node], uses[element]);
                }
            }

            marks[node] = Computed;
            stack.pop_back();
        }

        // The draw, the walk of detectCycles and - without a viewBox - the bounds of the document, which
        // QSvgDocument::viewBox computes for the size and for the render
        Work work;
        work.steps = addSaturated(draws[0], bounds[0] / strokeWeight + 1);
        work.steps = addSaturated(work.steps, quint64(elementCount) * PDFContentPaintDevice::PARSE_WEIGHT);
        for (int walk = 0; walk < documentBoundsWalks; ++walk)
        {
            work.steps = addSaturated(work.steps, bounds[0]);
        }
        work.characters = characters[0];
        work.depth = depths[0];

        // The nested uses only of a document within the steps and the nesting (else it is refused anyway): every
        // node the walk looks at is a node of the draw of Qt, so the walk is bounded by the steps
        if (work.steps <= PDFContentPaintDevice::MAXIMUM_DRAWINGS && work.depth <= PDFContentPaintDevice::MAXIMUM_NESTING)
        {
            work.isDrawnInPart = isUseDrawnInPart(elements, firstChild, nextSibling, firstOfId, nextOfId, uses);
        }
        return work;
    }

    /// Follows the draw of Qt in its order (the children of a node in the order of the document, a use into the
    /// elements of its identifier, defs never) through the nodes with a use inside only, counting the nested uses as
    /// QSvgUse::drawCommand counts them (NESTED_USE_LEVELS). The target of a use are all the elements of its identifier
    /// in their order (Qt draws one of them: the count of Qt is never larger); a switch is followed into all its
    /// children and a symbol also outside of a use (Qt draws one child, and a symbol only in a use) - so the count of
    /// the walk is never smaller than the count of Qt at the same use, and a file Qt would draw in part is found.
    /// No recursion: a stack of the nodes being followed (at most the depth of the elements and the nesting).
    /// \returns true, when Qt would leave a nested use out
    static bool isUseDrawnInPart(const Elements& elements,
                                 const std::vector<int>& firstChild,
                                 const std::vector<int>& nextSibling,
                                 const std::vector<int>& firstOfId,
                                 const std::vector<int>& nextOfId,
                                 const std::vector<quint64>& uses)
    {
        const int elementCount = int(elements.parents.size());

        // A node being followed: an element (its children) or an identifier (its elements), the next one to look at
        struct Frame
        {
            int node = -1;
            int next = -1;
            bool isUse = false;     ///< The identifier of the target of a use: the level of the uses is one more
        };

        std::vector<Frame> frames;
        frames.push_back(Frame{ 0, firstChild[0], false });
        int level = 0;
        quint64 count = 0;
        while (!frames.empty())
        {
            Frame& frame = frames.back();
            const int child = frame.next;
            if (child < 0)
            {
                // A use of the level 0 ends: the count starts again
                const bool isUse = frame.isUse;
                frames.pop_back();
                if (isUse && --level == 0)
                {
                    count = 0;
                }
                continue;
            }
            frame.next = frame.node < elementCount ? nextSibling[child] : nextOfId[child];

            // No use with a target inside (defs, which is never drawn, has none)
            if (uses[child] == 0)
            {
                continue;
            }
            const int target = elements.useTargets[size_t(child)];
            if (elements.walks[size_t(child)] != Walk::Use || target < 0 || firstOfId[target] < 0)
            {
                frames.push_back(Frame{ child, firstChild[child], false });
                continue;
            }

            if (level > NESTED_USE_LEVELS && count > NESTED_USE_COUNT + NESTED_USE_COUNT_PER_LEVEL * quint64(level))
            {
                return true;
            }
            if (level > 0)
            {
                ++count;
            }
            ++level;
            frames.push_back(Frame{ elementCount + target, firstOfId[target], true });
        }
        return false;
    }
};

/// The check pass (pdfcontentpaintdevice.h, item 2): reads the bytes once and writes the SVG Qt gets - only what Qt
/// draws as paths, the style sheets resolved into attributes, the group opacities moved to the leaves
class PDFContentPaintDeviceWriter
{
public:
    using Helper = PDFContentPaintDeviceHelper;
    using Check = PDFContentPaintDeviceHelper::Check;
    using Properties = PDFContentPaintDeviceProperties;

    explicit PDFContentPaintDeviceWriter(PDFContentSvgPurpose purpose) :
        m_isPicture(purpose == PDFContentSvgPurpose::Picture)
    {

    }

    /// The kinds of the written elements
    enum class Kind
    {
        None,           ///< Not written
        Root,           ///< svg (the first element)
        Container,      ///< g, switch, symbol
        Defs,           ///< defs
        Use,            ///< use
        Leaf,           ///< rect, circle, ellipse, line, polyline, polygon, path
        Picture,        ///< image with the bytes of a raster picture (PDFContentSvgPurpose::Picture only)
        Text,           ///< text, textArea
        Tspan,          ///< tspan
        Break,          ///< tbreak
        Gradient,       ///< linearGradient, radialGradient
        Stop,           ///< stop
        Solid           ///< solidColor
    };

    /// What happens to an element read
    enum class Action
    {
        Write,
        Transparent,    ///< a: its children belong to its parent (QSvgHandler: parseAnchorNode makes no node)
        Style,          ///< style: its text is a style sheet
        Skip            ///< Left out with everything inside of it
    };

    PDFContentSvgCheckResult write(const QByteArray& data);

private:
    /// An open element of the reader, which is not skipped
    struct Open
    {
        Action action = Action::Skip;
        Kind kind = Kind::None;     ///< Its kind; of the nearest written element for Transparent and Style
        int element = -1;           ///< The written element (the nearest one for Transparent and Style)
        double opacity = 1.0;       ///< The opacity of the containers around, which the leaves inside of it get
        bool isTextArea = false;    ///< The written element is a textArea or a tspan of one
        bool isSwitch = false;      ///< The written element is a switch
        bool hasStroke = false;     ///< A stroke other than none is in effect (its own, else of the containers around; not under defs)
        int text = -1;              ///< The written text or textArea it is in (itself); -1
    };

    static Kind getKind(QStringView name);
    static bool isStructure(Kind kind) { return kind == Kind::Root || kind == Kind::Container || kind == Kind::Defs; }
    static bool isNode(Kind kind) { return kind != Kind::None && kind != Kind::Gradient && kind != Kind::Stop && kind != Kind::Solid && kind != Kind::Break; }
    static bool isKnownProperty(Kind kind, int property) { return kind == Kind::Stop ? Properties::isOfStop(property) : (isNode(kind) && Properties::isOfNode(property)); }
    static const std::vector<const char*>& getGeometry(Kind kind);

    Action decide(QStringView name, const QXmlStreamAttributes& attributes, const Open& parent, Kind* kind);
    bool readPicture(const QXmlStreamAttributes& attributes);
    bool checkEntities(const QXmlStreamReader& reader, const QByteArray& data) const;
    bool countStyleWork(quint64 steps);
    bool applyRules(const QString& type, const QString& id, QStringView classes, Properties* properties);
    bool writeElement(QStringView name, Kind kind, const QXmlStreamAttributes& attributes, const Open& parent, Open* open);
    void writeText(QStringView text);
    int getIdSlot(const QString& id);
    bool isGradientChainBounded() const;
    bool isOverLimit() const { return m_output.size() > PDFContentPaintDevice::MAXIMUM_WRITTEN_SIZE || m_styleWork > PDFContentPaintDevice::MAXIMUM_STYLE_WORK; }

    QByteArray m_output;
    const bool m_isPicture;             ///< The bytes are drawn by a painter, not read into paths
    std::unique_ptr<QXmlStreamWriter> m_writer;
    PDFContentPaintDeviceStyleSheet m_sheet;
    std::vector<Open> m_open;
    QString m_styleText;
    int m_skipDepth = 0;
    size_t m_elementCount = 0;
    quint64 m_styleWork = 0;
    int m_leftPictures = 0;
    int m_leftEffects = 0;
    int m_leftTextStrokes = 0;
    int m_strokedText = -1;             ///< The written text last counted in m_leftTextStrokes (a text is counted once)
    bool m_hasViewBox = false;          ///< The root got a viewBox written from four numbers
    bool m_hasPercentSize = false;      ///< The width or the height of the root is written in percent
    int m_stoppedGradient = -1;         ///< The written gradient, which has a stop (gradients do not nest)
    int m_stopCount = 0;                ///< The stops of m_stoppedGradient
    QString m_pictureAddress;           ///< The data URL of the image being written (readPicture)
    qint64 m_picturePixels = 0;         ///< The pixels of the image being written
    qint64 m_allPicturePixels = 0;      ///< The pixels of all images read so far

    // What the walks of Qt are computed from (computeWork), and the gradients: the slot of the identifier each one
    // refers to (xlink:href; -1) and the first gradient of each slot
    Helper::Elements m_elements;
    QHash<QString, int> m_idSlots;
    std::vector<int> m_gradientTargets;
    QHash<int, int> m_gradientOfSlot;
};

PDFContentPaintDeviceWriter::Kind PDFContentPaintDeviceWriter::getKind(QStringView name)
{
    // The names of the factories of QSvgHandler (findGroupFactory, findGraphicsFactory, findStyleFactoryMethod,
    // findStyleUtilFactoryMethod, findUtilFactory), compared as Qt compares them: with the case
    if (name == QLatin1String("g") || name == QLatin1String("switch") || name == QLatin1String("symbol"))
    {
        return Kind::Container;
    }
    if (name == QLatin1String("defs"))
    {
        return Kind::Defs;
    }
    if (name == QLatin1String("use"))
    {
        return Kind::Use;
    }
    if (name == QLatin1String("rect") || name == QLatin1String("circle") || name == QLatin1String("ellipse") || name == QLatin1String("line") ||
        name == QLatin1String("polyline") || name == QLatin1String("polygon") || name == QLatin1String("path"))
    {
        return Kind::Leaf;
    }
    if (name == QLatin1String("text") || name == QLatin1String("textArea"))
    {
        return Kind::Text;
    }
    if (name == QLatin1String("tspan"))
    {
        return Kind::Tspan;
    }
    if (name == QLatin1String("tbreak"))
    {
        return Kind::Break;
    }
    if (name == QLatin1String("linearGradient") || name == QLatin1String("radialGradient"))
    {
        return Kind::Gradient;
    }
    if (name == QLatin1String("stop"))
    {
        return Kind::Stop;
    }
    if (name == QLatin1String("solidColor"))
    {
        return Kind::Solid;
    }
    return Kind::None;
}

const std::vector<const char*>& PDFContentPaintDeviceWriter::getGeometry(Kind kind)
{
    // The attributes the factories of QSvgHandler read besides the presentation properties: lengths, numbers and
    // key words, each read once by a linear reader of Qt (QSvgUtils::parseLength, toDouble, a comparison) and written
    // only up to MAXIMUM_VALUE_LENGTH characters. The width, the height and the viewBox of the root, the attributes
    // of a symbol, points and d are written by writeElement from the tokens of the check pass. (The root has no
    // preserveAspectRatio: Qt reads that attribute of a symbol only.)
    static const std::vector<const char*> root = { };
    static const std::vector<const char*> container = { };
    static const std::vector<const char*> use = { "x", "y" };
    static const std::vector<const char*> leaf = { "x", "y", "width", "height", "rx", "ry", "cx", "cy", "r", "x1", "y1", "x2", "y2" };
    static const std::vector<const char*> box = { "x", "y", "width", "height" };
    static const std::vector<const char*> gradient = { "x1", "y1", "x2", "y2", "cx", "cy", "r", "fx", "fy", "fr", "gradientUnits", "gradientTransform",
                                                       "spreadMethod", "color", "color-opacity" };
    static const std::vector<const char*> solid = { "solid-color", "solid-opacity" };
    static const std::vector<const char*> none;

    switch (kind)
    {
        case Kind::Root:
            return root;
        case Kind::Container:
            return container;
        case Kind::Use:
            return use;
        case Kind::Leaf:
            return leaf;
        case Kind::Picture:
        case Kind::Text:
        case Kind::Tspan:
            return box;
        case Kind::Gradient:
            return gradient;
        case Kind::Solid:
            return solid;
        default:
            return none;
    }
}

int PDFContentPaintDeviceWriter::getIdSlot(const QString& id)
{
    auto it = m_idSlots.find(id);
    if (it == m_idSlots.end())
    {
        it = m_idSlots.insert(id, int(m_idSlots.size()));
    }
    return it.value();
}

bool PDFContentPaintDeviceWriter::countStyleWork(quint64 steps)
{
    // Counted BEFORE the steps are done; saturated
    m_styleWork = Helper::addSaturated(m_styleWork, steps);
    return m_styleWork <= PDFContentPaintDevice::MAXIMUM_STYLE_WORK;
}

bool PDFContentPaintDeviceWriter::isGradientChainBounded() const
{
    // QSvgGradientStyle::resolveStops_helper follows the references of the gradients by recursion (and looks every
    // name up in the list of the visited ones): no chain is longer than MAXIMUM_GRADIENT_CHAIN. Each gradient is
    // followed for at most that many steps, so a cycle is found as a chain, which is too long.
    for (size_t i = 0; i < m_gradientTargets.size(); ++i)
    {
        int target = m_gradientTargets[i];
        for (int steps = 0; target >= 0; ++steps)
        {
            if (steps >= PDFContentPaintDevice::MAXIMUM_GRADIENT_CHAIN)
            {
                return false;
            }
            const auto it = m_gradientOfSlot.constFind(target);
            target = it != m_gradientOfSlot.cend() ? m_gradientTargets[size_t(it.value())] : -1;
        }
    }
    return true;
}

PDFContentPaintDeviceWriter::Action PDFContentPaintDeviceWriter::decide(QStringView name, const QXmlStreamAttributes& attributes, const Open& parent, Kind* kind)
{
    *kind = Kind::None;
    if (parent.action == Action::Style)
    {
        return Action::Skip;
    }

    // (a), (h): every picture, an address or a data URL - Qt never sees it. For a painter a raster picture of a data
    // URL, which was decoded here, is written; an image Qt accepts nowhere in this place is left out as Qt does it
    if (name == QLatin1String("image"))
    {
        if (!m_isPicture)
        {
            ++m_leftPictures;
            return Action::Skip;
        }
        *kind = Kind::Picture;
        return isStructure(parent.kind) && readPicture(attributes) ? Action::Write : Action::Skip;
    }

    // (f), (h): the elements Qt draws into buffers or multiplies
    if (name == QLatin1String("pattern") || name == QLatin1String("mask") || name == QLatin1String("filter") || name == QLatin1String("marker") ||
        name == QLatin1String("font") || name == QLatin1String("font-face"))
    {
        ++m_leftEffects;
        return Action::Skip;
    }

    if (name == QLatin1String("a"))
    {
        return Action::Transparent;
    }

    if (name == QLatin1String("style"))
    {
        // parseStyleNode: a style sheet of the type text/css or of no type
        const QStringView type = attributes.value(QLatin1String("type"));
        return (type.isNull() || type.compare(QLatin1String("text/css"), Qt::CaseInsensitive) == 0) ? Action::Style : Action::Skip;
    }

    // Where the handler of Qt accepts the element (startElement: a group or a graphics node under a structure node, a
    // tspan in a text, a tbreak in a textArea, a gradient at a node, a stop in a gradient)
    const Kind elementKind = getKind(name);
    bool isAccepted = false;
    switch (elementKind)
    {
        case Kind::Container:
        case Kind::Defs:
        case Kind::Use:
        case Kind::Leaf:
        case Kind::Text:
            isAccepted = isStructure(parent.kind);
            break;
        case Kind::Tspan:
            isAccepted = parent.kind == Kind::Text;
            break;
        case Kind::Break:
            isAccepted = parent.kind == Kind::Text && parent.isTextArea;
            break;
        case Kind::Gradient:
        case Kind::Solid:
            isAccepted = isNode(parent.kind);
            break;
        case Kind::Stop:
            // Only the FIRST stop of a gradient: the device paints a gradient by the color of its first stop (item
            // 5), and Qt adds every stop by a search and a copy of all the stops before it (parseStopNode,
            // QGradient::setColorAt) - a gradient of n stops would cost n x n. A painter paints the whole gradient:
            // its first MAXIMUM_GRADIENT_STOPS stops.
            if (parent.kind == Kind::Gradient)
            {
                if (parent.element != m_stoppedGradient)
                {
                    m_stoppedGradient = parent.element;
                    m_stopCount = 0;
                }
                isAccepted = m_stopCount < (m_isPicture ? PDFContentPaintDevice::MAXIMUM_GRADIENT_STOPS : 1);
                if (isAccepted)
                {
                    ++m_stopCount;
                }
                else if (m_isPicture)
                {
                    ++m_leftEffects;
                }
            }
            break;
        default:
            break;
    }

    // A nested svg, title, desc, metadata, animations, scripts, foreignObject, unknown elements: Qt draws nothing of
    // them as paths; left out silently
    *kind = elementKind;
    return isAccepted ? Action::Write : Action::Skip;
}

bool PDFContentPaintDeviceWriter::readPicture(const QXmlStreamAttributes& attributes)
{
    m_pictureAddress.clear();
    m_picturePixels = 0;

    // The address as Qt takes it (createImageNode): xlink:href, else href
    QString address = attributes.value(QLatin1String("xlink:href")).toString().trimmed();
    if (address.isEmpty())
    {
        address = attributes.value(QLatin1String("href")).toString().trimmed();
    }
    if (address.isEmpty())
    {
        return false;
    }

    // Everything else than a data URL is a file for Qt
    const qsizetype comma = address.indexOf(u',');
    if (!address.startsWith(QLatin1String("data:"), Qt::CaseInsensitive) || comma < 0)
    {
        ++m_leftPictures;
        return false;
    }

    QByteArray data = QByteArray::fromPercentEncoding(QStringView(address).sliced(comma + 1).toLatin1());
    if (QStringView(address).first(comma).trimmed().endsWith(QLatin1String(";base64"), Qt::CaseInsensitive))
    {
        data = QByteArray::fromBase64(data);
    }

    // The picture is decoded here first: Qt opens a FILE with the text of an address, whose data it cannot decode. A
    // picture, which cannot be decoded, is left out silently (Qt draws nothing of it); an SVG inside of the SVG and
    // pictures over the limit are counted.
    QImage image;
    QByteArray format;
    const qint64 before = m_allPicturePixels;
    switch (PDFImageDataReader::readRaster(data, { }, PDFContentPaintDevice::MAXIMUM_PICTURE_PIXELS - m_allPicturePixels, &image, &format, &m_allPicturePixels))
    {
        case PDFImageDataReader::RasterStatus::Read:
            break;

        case PDFImageDataReader::RasterStatus::Damaged:
            return false;

        case PDFImageDataReader::RasterStatus::NotAllowed:
            ++m_leftPictures;
            return false;
    }

    m_picturePixels = m_allPicturePixels - before;
    m_pictureAddress = QStringLiteral("data:image/") + QString::fromLatin1(format) + QStringLiteral(";base64,") + QString::fromLatin1(data.toBase64());
    return true;
}

bool PDFContentPaintDeviceWriter::checkEntities(const QXmlStreamReader& reader, const QByteArray& data) const
{
    // Every reference "&" of the bytes may expand to the longest internal entity (or, for an entity naming others, to
    // the expansion limit of the reader): the bound is known before the content is read
    const QXmlStreamEntityDeclarations entities = reader.entityDeclarations();
    if (entities.isEmpty())
    {
        return true;
    }

    quint64 longest = 0;
    bool isNested = false;
    for (const QXmlStreamEntityDeclaration& entity : entities)
    {
        longest = qMax(longest, quint64(entity.value().size()));
        isNested = isNested || entity.value().contains(u'&');
    }
    const quint64 perReference = isNested ? qMax(longest, quint64(qMax(0, reader.entityExpansionLimit()))) : longest;
    const quint64 references = quint64(data.count('&'));
    return perReference == 0 || references <= PDFContentPaintDevice::MAXIMUM_ENTITY_CHARACTERS / perReference;
}

bool PDFContentPaintDeviceWriter::applyRules(const QString& type, const QString& id, QStringView classes, Properties* properties)
{
    // Every step is counted to the style work before it is done: a class of the element read, a rule looked at, a
    // declaration applied. The names are numbers (the names of the element are looked up once, a name no selector
    // has matches nothing), the classes of the element are made unique first, and each rule is in one list of the
    // index - so a rule is looked at once for an element and no list grows beyond the rules.
    if (m_sheet.rules.empty())
    {
        return true;
    }

    const int typeNumber = type.isEmpty() ? -1 : m_sheet.findName(type);
    const int idNumber = id.isEmpty() ? -1 : m_sheet.findName(id);

    // The classes of the element: its words, each read for one step
    std::vector<int> classNumbers;
    qsizetype position = 0;
    while (position < classes.size())
    {
        while (position < classes.size() && classes[position].isSpace())
        {
            ++position;
        }
        const qsizetype start = position;
        while (position < classes.size() && !classes[position].isSpace())
        {
            ++position;
        }
        if (position > start)
        {
            if (!countStyleWork(1))
            {
                return false;
            }
            const int number = m_sheet.findName(classes.sliced(start, position - start).toString());
            if (number >= 0)
            {
                classNumbers.push_back(number);
            }
        }
    }
    std::sort(classNumbers.begin(), classNumbers.end());
    classNumbers.erase(std::unique(classNumbers.begin(), classNumbers.end()), classNumbers.end());

    // The lists of the index the element meets, and their rules
    std::vector<int> heads;
    heads.reserve(classNumbers.size() + 3);
    if (idNumber >= 0)
    {
        heads.push_back(m_sheet.byId[size_t(idNumber)]);
    }
    for (const int number : classNumbers)
    {
        heads.push_back(m_sheet.byClass[size_t(number)]);
    }
    if (typeNumber >= 0)
    {
        heads.push_back(m_sheet.byType[size_t(typeNumber)]);
    }
    heads.push_back(m_sheet.universal);

    std::vector<std::pair<quint64, int>> matched;
    for (const int head : heads)
    {
        for (int index = head; index >= 0; index = m_sheet.rules[size_t(index)].next)
        {
            if (!countStyleWork(1))
            {
                return false;
            }
            const PDFContentPaintDeviceStyleRule& rule = m_sheet.rules[size_t(index)];
            bool isMatch = rule.type < 0 || rule.type == typeNumber;
            for (const int number : rule.classes)
            {
                isMatch = isMatch && std::binary_search(classNumbers.cbegin(), classNumbers.cend(), number);
            }
            for (const int number : rule.ids)
            {
                isMatch = isMatch && number == idNumber;
            }
            if (isMatch)
            {
                matched.emplace_back(rule.weight, rule.block);
            }
        }
    }

    // In the order of Qt: the specificity, then the order of the rules; a later declaration wins
    std::sort(matched.begin(), matched.end());
    for (const std::pair<quint64, int>& item : matched)
    {
        const PDFContentPaintDeviceDeclarations& declarations = m_sheet.blocks[size_t(item.second)];
        if (!countStyleWork(declarations.size()))
        {
            return false;
        }
        for (const std::pair<int, QString>& declaration : declarations)
        {
            properties->set(declaration.first, declaration.second);
        }
    }
    return true;
}

bool PDFContentPaintDeviceWriter::writeElement(QStringView name, Kind kind, const QXmlStreamAttributes& attributes, const Open& parent, Open* open)
{
    // EVERY value written here is one of: a text of at most MAXIMUM_VALUE_LENGTH characters, which Qt reads once by a
    // linear reader; numbers the check pass wrote again from its own tokens (the viewBox, points, d, a dash array),
    // whose count is therefore the count of Qt; or a text of the check pass itself. A longer value is left out.
    // The nodes Qt keeps: each written element is an object of its tree (about 1 KB) for the whole render
    if (m_elements.parents.size() >= PDFContentPaintDevice::MAXIMUM_WRITTEN_ELEMENTS)
    {
        return false;
    }

    QXmlStreamAttributes written;
    const qsizetype maximumLength = PDFContentPaintDevice::MAXIMUM_VALUE_LENGTH;
    const bool isSymbol = name == QLatin1String("symbol");
    const bool isSwitch = name == QLatin1String("switch");

    // The identifier as Qt takes it (someId: id, else xml:id); a longer one than a value names nothing
    QString id = attributes.value(QLatin1String("id")).toString();
    if (id.isEmpty())
    {
        id = attributes.value(QLatin1String("xml:id")).toString();
    }
    if (id.size() > maximumLength)
    {
        id.clear();
    }
    if (!id.isEmpty())
    {
        written.append(QStringLiteral("id"), id);
    }

    const auto copyValue = [this, &attributes, &written, maximumLength](const char* attribute)
    {
        const QStringView value = attributes.value(QLatin1String(attribute));
        if (value.isNull())
        {
            return;
        }
        if (value.size() > maximumLength)
        {
            ++m_leftEffects;
            return;
        }
        written.append(QString::fromLatin1(attribute), value.toString());
    };

    for (const char* attribute : getGeometry(kind))
    {
        copyValue(attribute);
    }
    if (isNode(kind) || kind == Kind::Break)
    {
        copyValue("xml:space");
    }

    // The geometry, which is a list of numbers: written again from the tokens of the check pass and weighed by the
    // elements of the path Qt makes of it
    quint64 geometry = 0;
    if (kind == Kind::Root)
    {
        // The width and the height: the number the bound was applied to (isRootSizeValid) and the unit
        bool hasSize = true;
        for (const char* attribute : { "width", "height" })
        {
            bool isValid = true;
            double number = 0.0;
            const QString length = Helper::getRootLength(attributes.value(QLatin1String(attribute)), &isValid, &number);
            if (isValid && !length.isEmpty())
            {
                written.append(QString::fromLatin1(attribute), length);
                m_hasPercentSize = m_hasPercentSize || length.endsWith(u'%');
            }
            hasSize = hasSize && std::abs(number) >= Helper::MINIMUM_VIEW_BOX_SIZE;
        }

        // Four numbers: Qt has a viewBox and never computes the bounds of the document for one. Anything else is
        // written as it is (its length and its numbers are bounded by isRootSizeValid) and weighed as no viewBox.
        // Without the attribute Qt makes the viewBox of the width and the height, when neither is 0 (createSvgNode) -
        // of the numbers written above.
        const QStringView viewBox = attributes.value(QLatin1String("viewBox"));
        if (!viewBox.isEmpty())
        {
            const QString numbers = Helper::getViewBox(viewBox);
            m_hasViewBox = !numbers.isEmpty();
            written.append(QStringLiteral("viewBox"), m_hasViewBox ? numbers : viewBox.toString());
        }
        else
        {
            m_hasViewBox = hasSize;
        }
    }
    else if (isSymbol)
    {
        // A symbol ALWAYS gets four numbers of a viewBox with a width and a height: without them Qt
        // (parseSymbolLikeAttributes) asks the document for its viewBox - for a document without one the bounds of
        // everything read so far, once for every such symbol - and a symbol whose viewBox is null gets no node at all
        // (its children would be drawn in its place). A symbol without a viewBox is drawn unscaled (its width and
        // height are then its viewBox: the scale is 1), which the unit viewBox without a size gives too.
        const QString numbers = Helper::getViewBox(attributes.value(QLatin1String("viewBox")));
        if (!numbers.isEmpty())
        {
            written.append(QStringLiteral("viewBox"), numbers);
            for (const char* attribute : { "x", "y", "width", "height", "preserveAspectRatio", "overflow" })
            {
                copyValue(attribute);
            }
        }
        else
        {
            written.append(QStringLiteral("viewBox"), QStringLiteral("0 0 1 1"));
            written.append(QStringLiteral("overflow"), QStringLiteral("visible"));
        }
    }
    else if (kind == Kind::Leaf)
    {
        if (name == QLatin1String("path"))
        {
            const QString data = Helper::getPathData(attributes.value(QLatin1String("d")), &geometry);
            geometry = qMin(geometry, Helper::MAXIMUM_PATH_ELEMENTS);
            if (!data.isEmpty())
            {
                written.append(QStringLiteral("d"), data);
            }
        }
        else if (name == QLatin1String("polyline") || name == QLatin1String("polygon"))
        {
            qsizetype count = 0;
            const QString points = Helper::getNumberList(attributes.value(QLatin1String("points")), std::numeric_limits<qsizetype>::max(), &count);
            if (count >= 4)
            {
                written.append(QStringLiteral("points"), points);
                geometry = quint64(count) / 2 + 1;
            }
        }
        else if (name == QLatin1String("line"))
        {
            geometry = Helper::LINE_ELEMENTS;
        }
        else if (name == QLatin1String("rect"))
        {
            geometry = Helper::RECTANGLE_ELEMENTS;
        }
        else
        {
            geometry = Helper::ELLIPSE_ELEMENTS;
        }
    }
    else if (kind == Kind::Picture)
    {
        written.append(QStringLiteral("xlink:href"), m_pictureAddress);
        m_pictureAddress.clear();
    }

    // The conditions of a child of a switch (QSvgSwitch::childToRender reads them at every draw of the switch, each
    // a list split at its commas): short ones as they are, their characters weighed; a child with a longer one is
    // never chosen
    quint64 conditions = 0;
    if (isNode(kind) && parent.isSwitch)
    {
        bool isTooLong = false;
        QXmlStreamAttributes conditionAttributes;
        for (const char* attribute : { "requiredFeatures", "requiredExtensions", "requiredFormats", "requiredFonts", "systemLanguage" })
        {
            const QStringView value = attributes.value(QLatin1String(attribute));
            if (!value.isNull())
            {
                isTooLong = isTooLong || value.size() > Helper::MAXIMUM_CONDITION_LENGTH;
                conditions += quint64(qMin(value.size(), Helper::MAXIMUM_CONDITION_LENGTH));
                conditionAttributes.append(QString::fromLatin1(attribute), value.toString());
            }
        }
        if (isTooLong)
        {
            ++m_leftEffects;
            conditions = 1;
            written.append(QStringLiteral("requiredFormats"), QStringLiteral("x"));
        }
        else
        {
            written.append(conditionAttributes);
        }
    }

    // A reference to an element of this document only: use reads xlink:href, else href; a gradient xlink:href
    QString reference = attributes.value(QLatin1String("xlink:href")).toString();
    if (reference.isEmpty() && kind == Kind::Use)
    {
        reference = attributes.value(QLatin1String("href")).toString();
    }
    const bool hasReference = (kind == Kind::Use || kind == Kind::Gradient) && reference.startsWith(u'#') && reference.size() <= maximumLength;
    if (hasReference)
    {
        written.append(QStringLiteral("xlink:href"), reference);
    }

    // The presentation properties: the attributes, the rules of the style sheets, the attribute style (QSvgHandler,
    // parseStyle: a later one wins)
    Properties properties;
    for (const QXmlStreamAttribute& attribute : attributes)
    {
        const int property = Properties::getProperty(attribute.qualifiedName(), Qt::CaseSensitive);
        if (property >= 0 && isKnownProperty(kind, property))
        {
            properties.set(property, attribute.value().toString());
        }
    }
    if (isNode(kind) || kind == Kind::Stop)
    {
        // A stop is matched by its identifier and its classes only (parseStopNode: a dummy node without a type)
        const QString type = kind == Kind::Stop ? QString() : name.toString().toLower();
        Properties ruleProperties;
        if (!applyRules(type, id, attributes.value(QLatin1String("class")), &ruleProperties))
        {
            return false;
        }
        for (int property = 0; property < Properties::PropertyCount; ++property)
        {
            if (ruleProperties.has(property) && isKnownProperty(kind, property))
            {
                properties.set(property, ruleProperties.get(property));
            }
        }
        for (const std::pair<int, QString>& item : Helper::parseDeclarations(attributes.value(QLatin1String("style"))))
        {
            if (isKnownProperty(kind, item.first))
            {
                properties.set(item.first, item.second);
            }
        }
    }

    // The opacity (f): of a container moved to the leaves inside of it, of a leaf multiplied by the containers around
    double ownOpacity = 1.0;
    open->opacity = parent.opacity;
    if (properties.has(Properties::Opacity))
    {
        bool isNumber = false;
        const double value = QStringView(properties.get(Properties::Opacity)).trimmed().toDouble(&isNumber);
        ownOpacity = isNumber && std::isfinite(value) ? qBound(0.0, value, 1.0) : 1.0;
        properties.clear(Properties::Opacity);
    }
    for (int property = 0; property < Properties::PropertyCount; ++property)
    {
        if (!properties.has(property))
        {
            continue;
        }
        const QString value = properties.get(property);
        bool isLeftOut = Properties::isEffect(property) || value.size() > maximumLength ||
                         (property == Properties::FontFamily && value.size() > PDFContentPaintDevice::MAXIMUM_FONT_FAMILY_LENGTH);
        if (!isLeftOut && property == Properties::StrokeDashArray && QStringView(value).trimmed() != QLatin1String("inherit"))
        {
            // The numbers Qt reads (parseNumbersList), written again: their count is the count of Qt. No number:
            // Qt draws a solid line, as for "none"
            qsizetype count = 0;
            const QString numbers = Helper::getNumberList(value, PDFContentPaintDevice::MAXIMUM_DASH_ENTRIES + 1, &count);
            isLeftOut = count > PDFContentPaintDevice::MAXIMUM_DASH_ENTRIES;
            properties.set(property, count > 0 ? numbers : QStringLiteral("none"));
        }
        if (isLeftOut)
        {
            ++m_leftEffects;
            properties.clear(property);
        }
    }

    // The stroke of a text is never given to Qt (contract 4, item 6): Qt builds the outline of the glyphs of a stroked
    // text itself (QTextLine::draw: QFontEngine::addOutlineToPath) and the device gets a path, not a text - the
    // permission of the font to be embedded could not be asked for it. A text and a textArea get stroke="none", which
    // overrides a stroke of a container or of a use around them; a tspan gets no stroke property at all. A text with a
    // stroke - its own, of a tspan in it, or of a container around it in the file (a stroke of a use is not known
    // here: the use may come later) - is counted once. A painter draws the text into a page as Qt does it everywhere:
    // the stroke stays.
    const int textElement = kind == Kind::Text ? int(m_elements.parents.size()) : (kind == Kind::Tspan ? parent.text : -1);
    open->hasStroke = kind != Kind::Defs && parent.hasStroke;
    if (kind != Kind::Defs && properties.has(Properties::Stroke))
    {
        const QStringView stroke = QStringView(properties.get(Properties::Stroke)).trimmed();
        if (stroke != QLatin1String("inherit"))
        {
            open->hasStroke = stroke != QLatin1String("none");
        }
    }
    if (!m_isPicture && (kind == Kind::Text || kind == Kind::Tspan))
    {
        if (open->hasStroke && textElement != m_strokedText)
        {
            ++m_leftTextStrokes;
            m_strokedText = textElement;
        }
        for (int property = Properties::Stroke; property <= Properties::StrokeWidth; ++property)
        {
            properties.clear(property);
        }
        if (kind == Kind::Text)
        {
            properties.set(Properties::Stroke, QStringLiteral("none"));
        }
    }

    switch (kind)
    {
        case Kind::Root:
        case Kind::Container:
            open->opacity = parent.opacity * ownOpacity;
            if (ownOpacity < 1.0)
            {
                ++m_leftEffects;
            }
            break;

        case Kind::Defs:
            // Qt never draws defs: the targets inside are drawn by their uses, without it
            open->opacity = 1.0;
            break;

        case Kind::Use:
            if (ownOpacity < 1.0)
            {
                ++m_leftEffects;
            }
            break;

        case Kind::Leaf:
        case Kind::Picture:
        case Kind::Text:
        case Kind::Tspan:
        {
            const double opacity = (kind == Kind::Tspan ? 1.0 : parent.opacity) * ownOpacity;
            if (opacity < 1.0)
            {
                properties.set(Properties::Opacity, QString::number(opacity, 'g', 9));
            }
            break;
        }

        default:
            break;
    }

    for (int property = 0; property < Properties::PropertyCount; ++property)
    {
        if (properties.has(property))
        {
            written.append(QString(Properties::getName(property)), properties.get(property));
        }
    }

    // The element recorded for the walks of Qt (Helper::computeWork). Qt names a node by its identifier, when it adds
    // it to a structure node (QSvgStructureNode::addChild) - a tspan and the parts of a style have no name a use finds
    Helper::Walk walk = Helper::Walk::Plain;
    switch (kind)
    {
        case Kind::Defs:
            walk = Helper::Walk::Defs;
            break;
        case Kind::Use:
            walk = Helper::Walk::Use;
            break;
        case Kind::Container:
            walk = (isSymbol || isSwitch) ? Helper::Walk::Bounded : Helper::Walk::Plain;
            break;
        case Kind::Tspan:
        case Kind::Break:
        case Kind::Gradient:
        case Kind::Stop:
        case Kind::Solid:
            walk = Helper::Walk::Part;
            break;
        default:
            break;
    }

    const int index = int(m_elements.parents.size());
    const bool isNamed = !id.isEmpty() && isNode(kind) && kind != Kind::Tspan;
    m_elements.parents.push_back(parent.element);
    // Qt drops the first character of the reference ("#") and looks up the rest as an identifier (d)
    m_elements.useTargets.push_back((kind == Kind::Use && hasReference) ? getIdSlot(reference.mid(1)) : -1);
    m_elements.ids.push_back(isNamed ? getIdSlot(id) : -1);
    m_elements.walks.push_back(walk);
    // A text and a tspan: their fonts (QSvgText asks for the metrics of a font before the draw and before the bounds; a
    // font of another size or family is loaded)
    const quint64 fonts = (kind == Kind::Text || kind == Kind::Tspan) ? PDFContentPaintDevice::TEXT_WEIGHT : 0;
    // A line break of a textArea is a paragraph of Qt (QSvgText::draw_helper: a QTextLayout of its own, of one space
    // for an empty one), laid out at every draw and at every computation of the bounds: it is weighed and counted as
    // one character
    const quint64 lineBreak = kind == Kind::Break ? PDFContentPaintDevice::CHARACTER_WEIGHT : 0;
    // A picture is drawn by its pixels; its bounds are its rectangle
    const quint64 pixels = kind == Kind::Picture ? quint64(m_picturePixels) / PDFContentPaintDevice::PICTURE_PIXELS_PER_STEP : 0;
    m_elements.drawWeights.push_back(1 + geometry + conditions + fonts + lineBreak + pixels);
    m_elements.boundsWeights.push_back((walk == Helper::Walk::Part ? fonts : PDFContentPaintDevice::STROKE_WEIGHT * (1 + geometry) + fonts) + lineBreak);
    m_elements.characters.push_back(kind == Kind::Break ? 1 : 0);

    if (kind == Kind::Gradient)
    {
        // The first gradient of an identifier is the one Qt finds (QSvgDocument::addNamedStyle)
        const int gradient = int(m_gradientTargets.size());
        m_gradientTargets.push_back(hasReference ? getIdSlot(reference.mid(1)) : -1);
        if (!id.isEmpty())
        {
            const int slot = getIdSlot(id);
            if (!m_gradientOfSlot.contains(slot))
            {
                m_gradientOfSlot.insert(slot, gradient);
            }
        }
    }

    m_writer->writeStartElement(name.toString());
    if (kind == Kind::Root)
    {
        m_writer->writeAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.w3.org/2000/svg"));
        m_writer->writeAttribute(QStringLiteral("xmlns:xlink"), QStringLiteral("http://www.w3.org/1999/xlink"));
    }
    m_writer->writeAttributes(written);

    open->action = Action::Write;
    open->kind = kind;
    open->element = index;
    open->isTextArea = name == QLatin1String("textArea") || (kind == Kind::Tspan && parent.isTextArea);
    open->isSwitch = isSwitch;
    open->text = textElement;
    return !isOverLimit();
}

void PDFContentPaintDeviceWriter::writeText(QStringView text)
{
    const Open& top = m_open.back();
    if (top.action == Action::Style)
    {
        m_styleText += text;
        return;
    }

    // The characters of a text (QSvgHandler::characters: of a text, a textArea, a tspan): each one is shaped and
    // turned into an outline, when Qt draws the text and when it computes its bounds (QSvgText::internalBounds lays
    // the text out)
    if ((top.kind == Kind::Text || top.kind == Kind::Tspan) && top.element >= 0)
    {
        m_writer->writeCharacters(text.toString());
        // The characters of a textArea cost more: Qt breaks them into the lines of its width
        const size_t element = size_t(top.element);
        const quint64 weight = quint64(text.size()) * (top.isTextArea ? PDFContentPaintDevice::AREA_CHARACTER_WEIGHT : PDFContentPaintDevice::CHARACTER_WEIGHT);
        m_elements.characters[element] = quint32(qMin<quint64>(quint64(m_elements.characters[element]) + quint64(text.size()), std::numeric_limits<quint32>::max()));
        m_elements.drawWeights[element] = Helper::addSaturated(m_elements.drawWeights[element], weight);
        m_elements.boundsWeights[element] = Helper::addSaturated(m_elements.boundsWeights[element], weight);
    }
}

PDFContentSvgCheckResult PDFContentPaintDeviceWriter::write(const QByteArray& data)
{
    PDFContentSvgCheckResult result;
    const auto refuse = [&result](Check check)
    {
        result.data.clear();
        result.errorText = Helper::getText(check);
        return result;
    };

    m_writer = std::make_unique<QXmlStreamWriter>(&m_output);
    m_writer->setAutoFormatting(false);
    m_writer->writeStartDocument();

    QXmlStreamReader reader(data);
    reader.setNamespaceProcessing(false);
    bool hasRoot = false;
    while (!reader.atEnd())
    {
        const QXmlStreamReader::TokenType token = reader.readNext();
        switch (token)
        {
            case QXmlStreamReader::Invalid:
                return refuse(Check::Unreadable);

            case QXmlStreamReader::DTD:
                if (!checkEntities(reader, data))
                {
                    return refuse(Check::TooComplex);
                }
                break;

            case QXmlStreamReader::ProcessingInstruction:
                // (b): the style sheet of a file is never written (no instruction is)
                if (reader.processingInstructionTarget() == QLatin1String("xml-stylesheet"))
                {
                    ++m_leftEffects;
                }
                break;

            case QXmlStreamReader::StartElement:
            {
                if (++m_elementCount > PDFContentPaintDevice::MAXIMUM_ELEMENTS || m_open.size() + size_t(m_skipDepth) >= size_t(PDFContentPaintDevice::MAXIMUM_DEPTH))
                {
                    return refuse(Check::TooComplex);
                }
                if (m_skipDepth > 0)
                {
                    ++m_skipDepth;
                    break;
                }

                const QStringView name = reader.name();
                const QXmlStreamAttributes attributes = reader.attributes();
                Open open;
                if (!hasRoot)
                {
                    if (name != QLatin1String("svg") || !Helper::isRootSizeValid(attributes))
                    {
                        return refuse(Check::Unreadable);
                    }
                    hasRoot = true;
                    if (!writeElement(name, Kind::Root, attributes, Open(), &open))
                    {
                        return refuse(Check::TooComplex);
                    }
                    m_open.push_back(open);
                    break;
                }
                if (m_open.empty())
                {
                    // A second root: no XML
                    return refuse(Check::Unreadable);
                }

                const Open parent = m_open.back();
                Kind kind = Kind::None;
                const Action action = decide(name, attributes, parent, &kind);
                switch (action)
                {
                    case Action::Write:
                        if (!writeElement(name, kind, attributes, parent, &open))
                        {
                            return refuse(Check::TooComplex);
                        }
                        m_open.push_back(open);
                        break;

                    case Action::Transparent:
                    case Action::Style:
                        open = parent;
                        open.action = action;
                        m_open.push_back(open);
                        break;

                    case Action::Skip:
                        m_skipDepth = 1;
                        break;
                }
                break;
            }

            case QXmlStreamReader::EndElement:
            {
                if (m_skipDepth > 0)
                {
                    --m_skipDepth;
                    break;
                }
                if (m_open.empty())
                {
                    return refuse(Check::Unreadable);
                }
                const Open open = m_open.back();
                m_open.pop_back();
                if (open.action == Action::Write)
                {
                    m_writer->writeEndElement();
                }
                else if (open.action == Action::Style)
                {
                    // The rules apply to the elements after the style sheet, as in Qt. The characters of the text are
                    // counted to the style work before they are read
                    if (!countStyleWork(quint64(m_styleText.size())) || !Helper::parseStyleSheet(m_styleText, &m_sheet, &m_leftEffects))
                    {
                        return refuse(Check::TooComplex);
                    }
                    m_styleText.clear();
                }
                break;
            }

            case QXmlStreamReader::Characters:
                if (m_skipDepth == 0 && !m_open.empty())
                {
                    writeText(reader.text());
                    if (isOverLimit())
                    {
                        return refuse(Check::TooComplex);
                    }
                }
                break;

            default:
                // Comments, entity references of no internal entity (an external one is never resolved): not written
                break;
        }
    }

    if (reader.hasError() || !hasRoot || !m_open.empty())
    {
        return refuse(Check::Unreadable);
    }
    m_writer->writeEndDocument();
    if (isOverLimit())
    {
        return refuse(Check::TooComplex);
    }

    // What Qt will do with the written bytes, in the unit of its cost: the steps of its walks, the depth of its
    // recursion, the characters it lays out, the chains of its gradients
    const int documentBoundsWalks = m_hasViewBox ? 0 : Helper::DOCUMENT_BOUNDS_WALKS + (m_hasPercentSize ? Helper::PERCENT_SIZE_BOUNDS_WALKS : 0);
    const Helper::Work work = Helper::computeWork(m_elements, int(m_idSlots.size()), documentBoundsWalks);
    if (work.steps > PDFContentPaintDevice::MAXIMUM_DRAWINGS || work.depth > PDFContentPaintDevice::MAXIMUM_NESTING ||
        work.characters > PDFContentPaintDevice::MAXIMUM_TEXT_CHARACTERS || !isGradientChainBounded() || work.isDrawnInPart)
    {
        return refuse(Check::TooComplex);
    }

    result.data = std::move(m_output);
    result.leftPictures = m_leftPictures;
    result.leftEffects = m_leftEffects;
    result.leftTextStrokes = m_leftTextStrokes;
    return result;
}

PDFContentSvgCheckResult PDFContentPaintDevice::checkSvg(const QByteArray& data, PDFContentSvgPurpose purpose)
{
    using Helper = PDFContentPaintDeviceHelper;

    // 1. The limits of the bytes; gzip is never inflated (c)
    PDFContentSvgCheckResult result;
    if (data.isEmpty())
    {
        result.errorText = Helper::getText(Helper::Check::Unreadable);
        return result;
    }
    if (data.size() > MAXIMUM_SIZE)
    {
        result.errorText = tr("The SVG file is larger than %1 MB.").arg(MAXIMUM_SIZE / (1024 * 1024));
        return result;
    }
    if (data.size() >= 2 && uchar(data[0]) == 0x1F && uchar(data[1]) == 0x8B)
    {
        result.errorText = tr("A compressed SVG file cannot be placed. Unpack it and choose the .svg file.");
        return result;
    }

    // 2. The bytes Qt gets
    PDFContentPaintDeviceWriter writer(purpose);
    return writer.write(data);
}

bool PDFContentPaintDevice::loadSvg(QSvgRenderer* renderer, const QByteArray& data)
{
    const PDFContentSvgCheckResult check = checkSvg(data, PDFContentSvgPurpose::Picture);
    if (check.data.isEmpty())
    {
        return false;
    }

    renderer->setOptions(QtSvg::Options(QtSvg::DisableSMILAnimations | QtSvg::DisableCSSAnimations));
    renderer->setAnimationEnabled(false);
    return renderer->load(check.data);
}

PDFContentVectorPicturePointer PDFContentPaintDevice::readSvg(const QByteArray& data, const QString& fileName, QString* errorText)
{
    using Helper = PDFContentPaintDeviceHelper;

    QString dummy;
    QString& error = errorText ? *errorText : dummy;

    // 1., 2. The limits of the bytes and the check pass: Qt gets only the bytes it writes
    const PDFContentSvgCheckResult check = checkSvg(data);
    if (check.data.isEmpty())
    {
        error = check.errorText;
        return nullptr;
    }

    // 3. The render of the written bytes: never a trusted source (the nesting limit of Qt stays), no animation
    QSvgRenderer renderer;
    renderer.setOptions(QtSvg::Options(QtSvg::DisableSMILAnimations | QtSvg::DisableCSSAnimations));
    renderer.setAnimationEnabled(false);
    if (!renderer.load(check.data))
    {
        error = Helper::getText(Helper::Check::Unreadable);
        return nullptr;
    }

    // 4. The size: the pixels of CSS (96 a inch) as points, within the limits of a page side; the render target has
    //    the longer side RENDER_SIZE
    PDFContentPaintDeviceRecording recording;
    const QSize defaultSize = renderer.defaultSize();
    recording.size = PDFImagePageFactory::getBoundedSize(QSizeF(defaultSize.width() * 72.0 / 96.0, defaultSize.height() * 72.0 / 96.0));
    recording.scale = RENDER_SIZE / qMax(recording.size.width(), recording.size.height());
    recording.target = QRectF(0.0, 0.0, recording.size.width() * recording.scale, recording.size.height() * recording.scale);

    // 5. The device records the paths
    {
        PDFContentPaintDeviceSurface surface(&recording);
        QPainter painter(&surface);
        renderer.render(&painter, recording.target);
        painter.end();
    }

    if (recording.isOverLimit)
    {
        error = Helper::getText(Helper::Check::TooComplex);
        return nullptr;
    }
    if (recording.paths.empty())
    {
        error = tr("The SVG file draws nothing, which can be placed.");
        return nullptr;
    }

    std::shared_ptr<PDFContentVectorPicture> picture = std::make_shared<PDFContentVectorPicture>();
    picture->paths = std::move(recording.paths);
    picture->size = recording.size;
    picture->fileName = fileName;
    picture->droppedPictures = check.leftPictures + recording.droppedPictures;
    picture->droppedTexts = recording.droppedTexts;
    picture->approximatedFills = recording.approximatedFills;
    picture->ignoredClips = recording.ignoredClips;
    picture->droppedEffects = check.leftEffects;
    picture->droppedTextStrokes = check.leftTextStrokes;
    return picture;
}

}   // namespace pdf
