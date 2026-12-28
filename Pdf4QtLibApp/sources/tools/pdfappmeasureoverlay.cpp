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

#include "pdfappmeasureoverlay.h"
#include "pdfapplifetimetokens.h"
#include "pdfapplocale.h"
#include "pdfapptoolpanelparts.h"

#include "pdfcatalog.h"
#include "pdfdeferreddeletion.h"
#include "pdfdocument.h"
#include "pdfdocumenttool_measure.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfpainterutils.h"
#include "pdfthememanager.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetsnapshot.h"
#include "pdfwidgetutils.h"

#include <QEvent>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <cmath>
#include <limits>

namespace pdf
{

// ------------------------------------------------------------------ PDFAppMeasureText

PDFMeasureKind PDFAppMeasureText::getKind(PDFAppMeasureDrawKind drawKind)
{
    switch (drawKind)
    {
        case PDFAppMeasureDrawKind::Perimeter:
        case PDFAppMeasureDrawKind::RectanglePerimeter:
            return PDFMeasureKind::Perimeter;
        case PDFAppMeasureDrawKind::Area:
        case PDFAppMeasureDrawKind::RectangleArea:
            return PDFMeasureKind::Area;
        case PDFAppMeasureDrawKind::Angle:
            return PDFMeasureKind::Angle;
        case PDFAppMeasureDrawKind::Horizontal:
        case PDFAppMeasureDrawKind::Vertical:
        case PDFAppMeasureDrawKind::Linear:
        case PDFAppMeasureDrawKind::Calibrate:
            break;
    }
    return PDFMeasureKind::Distance;
}

QString PDFAppMeasureText::getDrawKindId(PDFAppMeasureDrawKind drawKind)
{
    switch (drawKind)
    {
        case PDFAppMeasureDrawKind::Horizontal:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_HORIZONTAL);
        case PDFAppMeasureDrawKind::Vertical:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_VERTICAL);
        case PDFAppMeasureDrawKind::Linear:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_LINEAR);
        case PDFAppMeasureDrawKind::Perimeter:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_PERIMETER);
        case PDFAppMeasureDrawKind::RectanglePerimeter:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_RECTANGLE_PERIMETER);
        case PDFAppMeasureDrawKind::Area:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_AREA);
        case PDFAppMeasureDrawKind::RectangleArea:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_RECTANGLE_AREA);
        case PDFAppMeasureDrawKind::Angle:
            return QString::fromLatin1(PDFDocumentToolMeasure::DRAW_ANGLE);
        case PDFAppMeasureDrawKind::Calibrate:
            break;
    }
    return QString();
}

PDFAppMeasureDrawKind PDFAppMeasureText::getDrawKind(const QString& id)
{
    for (const PDFAppMeasureDrawKind kind : { PDFAppMeasureDrawKind::Horizontal, PDFAppMeasureDrawKind::Vertical, PDFAppMeasureDrawKind::Linear, PDFAppMeasureDrawKind::Perimeter,
                                              PDFAppMeasureDrawKind::RectanglePerimeter, PDFAppMeasureDrawKind::Area, PDFAppMeasureDrawKind::RectangleArea, PDFAppMeasureDrawKind::Angle })
    {
        if (getDrawKindId(kind) == id)
        {
            return kind;
        }
    }
    return PDFAppMeasureDrawKind::Linear;
}

QString PDFAppMeasureText::getDrawKindTitle(PDFAppMeasureDrawKind drawKind)
{
    switch (drawKind)
    {
        case PDFAppMeasureDrawKind::Horizontal:
            return tr("Horizontal");
        case PDFAppMeasureDrawKind::Vertical:
            return tr("Vertical");
        case PDFAppMeasureDrawKind::Linear:
            return tr("Linear");
        case PDFAppMeasureDrawKind::Perimeter:
            return tr("Perimeter");
        case PDFAppMeasureDrawKind::RectanglePerimeter:
            return tr("Rectangle Perimeter");
        case PDFAppMeasureDrawKind::Area:
            return tr("Area");
        case PDFAppMeasureDrawKind::RectangleArea:
            return tr("Rectangle Area");
        case PDFAppMeasureDrawKind::Angle:
            return tr("Angle");
        case PDFAppMeasureDrawKind::Calibrate:
            return tr("Calibrate");
    }
    return QString();
}

QString PDFAppMeasureText::getDrawKindIconName(PDFAppMeasureDrawKind drawKind)
{
    // The icons of the kinds of 471:6294
    switch (drawKind)
    {
        case PDFAppMeasureDrawKind::Horizontal:
            return QStringLiteral("measure-h");
        case PDFAppMeasureDrawKind::Vertical:
            return QStringLiteral("measure-v");
        case PDFAppMeasureDrawKind::Linear:
            return QStringLiteral("measure-line");
        case PDFAppMeasureDrawKind::Perimeter:
            return QStringLiteral("perimeter");
        case PDFAppMeasureDrawKind::RectanglePerimeter:
            return QStringLiteral("rect-perimeter");
        case PDFAppMeasureDrawKind::Area:
            return QStringLiteral("area");
        case PDFAppMeasureDrawKind::RectangleArea:
            return QStringLiteral("rect-area");
        case PDFAppMeasureDrawKind::Angle:
            return QStringLiteral("angle");
        case PDFAppMeasureDrawKind::Calibrate:
            return QStringLiteral("calibrate");
    }
    return QString();
}

QString PDFAppMeasureText::getKindIconName(PDFMeasureKind kind)
{
    switch (kind)
    {
        case PDFMeasureKind::Distance:
            return getDrawKindIconName(PDFAppMeasureDrawKind::Linear);
        case PDFMeasureKind::Perimeter:
            return getDrawKindIconName(PDFAppMeasureDrawKind::Perimeter);
        case PDFMeasureKind::Area:
            return getDrawKindIconName(PDFAppMeasureDrawKind::Area);
        case PDFMeasureKind::Angle:
            return getDrawKindIconName(PDFAppMeasureDrawKind::Angle);
    }
    return QString();
}

QString PDFAppMeasureText::formatValue(PDFReal value)
{
    if (!std::isfinite(value))
    {
        return QString();
    }
    return PDFAppLocale::getUiLocale().toString(value, 'f', PDFMeasureGeometry::VALUE_DECIMALS);
}

QString PDFAppMeasureText::formatTrimmed(PDFReal value, int decimals)
{
    if (!std::isfinite(value))
    {
        return QString();
    }

    // The value of the C locale without its trailing zeros, written by the locale of the user interface
    const QString cText = PDFMeasureUnits::formatNumber(value, decimals);
    const qsizetype dot = cText.indexOf(QLatin1Char('.'));
    return PDFAppLocale::getUiLocale().toString(cText.toDouble(), 'f', dot < 0 ? 0 : int(cText.size() - dot - 1));
}

QString PDFAppMeasureText::formatScaleNumber(PDFReal value)
{
    return formatTrimmed(value, PDFMeasureScale::VALUE_DECIMALS);
}

QString PDFAppMeasureText::formatRatio(const PDFMeasureScale& scale)
{
    if (!scale.isValid())
    {
        return QString();
    }
    return tr("%1 %2 = %3 %4", "a scale: 1 mm = 50 mm").arg(formatScaleNumber(scale.getPaperValue()),
                                                            PDFMeasureUnits::findUnit(PDFMeasureQuantity::Length, scale.getPaperUnitId()).getSymbol(),
                                                            formatScaleNumber(scale.getRealValue()),
                                                            PDFMeasureUnits::findUnit(PDFMeasureQuantity::Length, scale.getRealUnitId()).getSymbol());
}

QString PDFAppMeasureText::formatProportion(const PDFMeasureScale& scale)
{
    const std::pair<PDFReal, PDFReal> proportion = scale.getProportion();
    if (proportion.first <= 0.0)
    {
        return QString();
    }

    // "1:50" (the rows of the list 471:5975), the numbers of the locale with at most 2 places
    return tr("%1:%2", "a proportion of a scale: 1:50").arg(formatTrimmed(proportion.first, PDFMeasureScale::PROPORTION_DECIMALS),
                                                            formatTrimmed(proportion.second, PDFMeasureScale::PROPORTION_DECIMALS));
}

PDFReal PDFAppMeasureText::getUserUnit(const PDFDocument* document, PDFInteger pageIndex)
{
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return 1.0;
    }
    return catalog->getPage(size_t(pageIndex))->getEffectiveUserUnit();
}

PDFMeasureUnit PDFAppMeasureText::getUnit(PDFMeasureKind kind, const PDFMeasureDisplayUnits& units)
{
    const PDFMeasureQuantity quantity = PDFMeasureGeometry::getQuantity(kind);
    switch (quantity)
    {
        case PDFMeasureQuantity::Length:
            return PDFMeasureUnits::findUnitOrDefault(quantity, units.length);
        case PDFMeasureQuantity::Area:
            return PDFMeasureUnits::findUnitOrDefault(quantity, units.area);
        case PDFMeasureQuantity::Angle:
            return PDFMeasureUnits::findUnitOrDefault(quantity, units.angle);
    }
    return PDFMeasureUnit();
}

PDFReal PDFAppMeasureText::getValue(const PDFDocument* document, PDFInteger pageIndex, PDFMeasureKind kind, const std::vector<QPointF>& points, const PDFMeasureScale& scale,
                                    const PDFMeasureDisplayUnits& units, PDFMeasureScale* effectiveScale, QString* viewportName)
{
    // The one rule of the core: a viewport of the first point gives the scale (12.9.2), else the scale chosen
    PDFMeasureItem item;
    item.pageIndex = pageIndex;
    item.kind = kind;
    item.points = points;
    item.scale = scale;
    const PDFMeasureScale usedScale = PDFDocumentToolMeasure::getEffectiveScale(document, item, viewportName);
    if (effectiveScale)
    {
        *effectiveScale = usedScale;
    }
    return PDFMeasureGeometry::convertValue(kind, PDFMeasureGeometry::getValue(kind, points, getUserUnit(document, pageIndex)), usedScale, getUnit(kind, units));
}

QString PDFAppMeasureText::getText(const PDFDocument* document, PDFInteger pageIndex, PDFMeasureKind kind, const std::vector<QPointF>& points, const PDFMeasureScale& scale,
                                   const PDFMeasureDisplayUnits& units, PDFMeasureScale* effectiveScale)
{
    const PDFReal value = getValue(document, pageIndex, kind, points, scale, units, effectiveScale, nullptr);
    return PDFMeasureGeometry::getValueText(kind, formatValue(value), getUnit(kind, units).getSymbol());
}

// ------------------------------------------------------------------ PDFAppMeasureOverlay

/// The values of the drawing of the overlay
class PDFAppMeasureOverlayHelper
{
public:
    PDFAppMeasureOverlayHelper() = delete;

    /// Width of the lines of the measurements and of the outline of the selected one (device pixels)
    static constexpr qreal LINE_WIDTH = 1.5;
    static constexpr qreal SELECTED_WIDTH = 4.0;

    /// Half of the length of the ticks at the ends of a distance and the radius of the arc of an angle
    static constexpr qreal TICK_SIZE = 5.0;
    static constexpr qreal ARC_RADIUS = 18.0;

    /// Padding of the box of a label
    static constexpr qreal LABEL_PADDING = 3.0;

    /// The gap of a label beside its line (471:6681: a horizontal line 2 below its label, a vertical one 8 left of
    /// it; 471:5731: the line being drawn 6 above its label) and of the live label of a shape above its first edge (8)
    static constexpr qreal LABEL_GAP_ABOVE = 2.0;
    static constexpr qreal LABEL_GAP_RIGHT = 8.0;
    static constexpr qreal LABEL_GAP_BELOW = 6.0;
    static constexpr qreal SHAPE_LABEL_GAP = 8.0;

    /// The marks of the snapping (471:5731: the snapped point a square of 10; 471:6681: the first point of a shape,
    /// which closes it, a ring of 14)
    static constexpr qreal SNAP_MARK_SIZE = 10.0;
    static constexpr qreal CLOSE_MARK_SIZE = 14.0;

    /// A line is horizontal / vertical on the screen (a horizontal or vertical measurement, also on a rotated page)
    static constexpr qreal AXIS_TOLERANCE = 0.5;

    /// Most points of a shape (PDFDocumentToolMeasure::MAXIMUM_POINT_COUNT)
    static constexpr int MAXIMUM_POINTS = PDFDocumentToolMeasure::MAXIMUM_POINT_COUNT;

    /// The centroid of the corners (a closed shape repeats its first point)
    static QPointF getCenter(const std::vector<QPointF>& points)
    {
        const size_t count = (points.size() > 1 && points.front() == points.back()) ? points.size() - 1 : points.size();
        QPointF center(0.0, 0.0);
        for (size_t i = 0; i < count; ++i)
        {
            center += points[i];
        }
        return count > 0 ? center / qreal(count) : center;
    }

    /// The distance of a point from the lines of a measurement on the device (an area with the edge from its last
    /// corner to the first one)
    static qreal getDistance(const QPolygonF& polygon, bool isClosed, const QPointF& position)
    {
        qreal distance = std::numeric_limits<qreal>::infinity();
        const qsizetype count = polygon.size();
        for (qsizetype i = 0; i < count; ++i)
        {
            const QPointF start = polygon[i];
            const QPointF end = i + 1 < count ? polygon[i + 1] : (isClosed ? polygon.front() : start);
            const QPointF direction = end - start;
            const qreal lengthSquared = QPointF::dotProduct(direction, direction);
            const qreal t = lengthSquared > 0.0 ? qBound(0.0, QPointF::dotProduct(position - start, direction) / lengthSquared, 1.0) : 0.0;
            distance = qMin(distance, QLineF(position, start + direction * t).length());
        }
        return distance;
    }
};

PDFAppMeasureOverlay::PDFAppMeasureOverlay(PDFWidget* pdfWidget, QWidget* canvasArea) :
    BaseClass(canvasArea),
    m_pdfWidget(pdfWidget),
    m_canvasArea(canvasArea),
    m_proxy(pdfWidget ? pdfWidget->getDrawWidgetProxy() : nullptr),
    m_drawWidget(pdfWidget && pdfWidget->getDrawWidget() ? pdfWidget->getDrawWidget()->getWidget() : nullptr)
{
    setObjectName(QStringLiteral("measureOverlay"));

    // No area of its own: the mouse goes through to the canvas (the PDF widget gives its input to the
    // input interface below)
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFixedSize(0, 0);

    if (m_drawWidget)
    {
        m_snapper.setSnapPointPixelSize(PDFWidgetUtils::scaleDPI_x(m_drawWidget.data(), 10));
        m_snapper.setSnapPointTolerance(m_snapper.getSnapPointPixelSize());
        m_closeDistance = PDFWidgetUtils::scaleDPI_x(m_drawWidget.data(), CLOSE_DISTANCE);
        m_clickDistance = PDFWidgetUtils::scaleDPI_x(m_drawWidget.data(), CLICK_DISTANCE);
    }
    if (m_proxy)
    {
        m_drawToken = new PDFAppCanvasDrawToken(this, m_proxy.data(), this);
        PDFDeferredDeletion::connect(m_proxy.data(), &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFAppMeasureOverlay::buildSnapData);
        PDFDeferredDeletion::connect(m_proxy.data(), &PDFDrawWidgetProxy::pageImageChanged, this, &PDFAppMeasureOverlay::buildSnapData);
    }
    if (m_pdfWidget)
    {
        m_inputToken = new PDFAppCanvasInputToken(this, m_pdfWidget.data(), this);
    }
    PDFDeferredDeletion::connect(PDFThemeManager::getInstance(), &PDFThemeManager::themeChanged, this, &PDFAppMeasureOverlay::updateCanvas);
    m_cursor = QCursor(Qt::CrossCursor);

    // 471:5490 callout-blue over the canvas: it takes no mouse (the clicks go to the page under it) and no focus
    if (canvasArea)
    {
        PDFAppToolCallout* callout = new PDFAppToolCallout(PDFAccentHue::Blue, QStringLiteral("info"), QString(), QString(), canvasArea);
        callout->setObjectName(QStringLiteral("measureCanvasCallout"));
        callout->setCompactStyle();
        callout->setAttribute(Qt::WA_TransparentForMouseEvents);
        callout->setFocusPolicy(Qt::NoFocus);
        callout->hide();
        m_callout = callout;
        PDFDeferredDeletion::setOwner(callout, this);
        PDFDeferredDeletion::installEventFilter(canvasArea, this);
    }
}

PDFAppMeasureOverlay::~PDFAppMeasureOverlay()
{
    if (m_canvasArea)
    {
        m_canvasArea->removeEventFilter(this);
    }
    // The callout is a child of the canvas area, which outlives the tool
    delete m_callout.data();

    // The interfaces leave the canvas before this object is half destroyed (the tokens are children, deleted only
    // by ~QObject); after retire they are released already
    if (PDFAppCanvasInputToken* token = m_inputToken.data())
    {
        token->releaseToken();
    }
    if (PDFAppCanvasDrawToken* token = m_drawToken.data())
    {
        token->releaseToken();
    }
    if (m_drawWidget)
    {
        m_drawWidget->update();
    }
}

void PDFAppMeasureOverlay::setInput(std::optional<PDFAppMeasureDrawKind> input)
{
    if (m_input == input)
    {
        return;
    }

    m_input = input;
    m_points.clear();
    m_page = -1;
    m_cursor = input ? std::optional<QCursor>(QCursor(Qt::CrossCursor)) : std::nullopt;
    m_snapper.clearReferencePoint();
    buildSnapData();
    updateCanvas();
    updateCallout();
}

void PDFAppMeasureOverlay::setCallout(const QString& title, const QString& text)
{
    m_calloutTitle = title;
    if (m_callout)
    {
        m_callout->setTexts(title, text);
    }
    updateCallout();
}

void PDFAppMeasureOverlay::updateCallout()
{
    PDFAppToolCallout* callout = m_callout.data();
    const QWidget* canvasArea = m_canvasArea.data();
    if (!callout || !canvasArea)
    {
        return;
    }

    // 471:5490 at 20, 20 of the canvas, as wide as the canvas less its margins; 471:5731 has none after the first point
    // (nor while a finished measurement waits for its emission - the receiver sets the callout then)
    const bool isShown = !m_calloutTitle.isEmpty() && m_points.empty() && !m_isPickQueued;
    if (isShown)
    {
        const int width = qMax(0, canvasArea->width() - 2 * CALLOUT_MARGIN);
        const int height = callout->hasHeightForWidth() ? callout->heightForWidth(width) : callout->sizeHint().height();
        callout->setGeometry(CALLOUT_MARGIN, CALLOUT_MARGIN, width, qMax(height, callout->minimumSizeHint().height()));
        callout->raise();
    }
    callout->setVisible(isShown);
}

bool PDFAppMeasureOverlay::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_canvasArea && event->type() == QEvent::Resize)
    {
        updateCallout();
    }
    return BaseClass::eventFilter(watched, event);
}

QPointF PDFAppMeasureOverlay::clampToPage(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    const PDFDocument* document = m_proxy ? m_proxy->getDocument() : nullptr;
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return pagePoint;
    }

    // Review RS7CCORE L4: the measurement lies on its page (ISO 32000-2, 14.11.2: the MediaBox is the physical medium)
    const QRectF mediaBox = catalog->getPage(size_t(pageIndex))->getMediaBox().normalized();
    if (!mediaBox.isValid())
    {
        return pagePoint;
    }
    return QPointF(qBound(mediaBox.left(), pagePoint.x(), mediaBox.right()), qBound(mediaBox.top(), pagePoint.y(), mediaBox.bottom()));
}

void PDFAppMeasureOverlay::setMeasureSettings(const PDFMeasureScale& scale, const PDFMeasureDisplayUnits& units)
{
    m_scale = scale.isValid() ? scale : PDFMeasureScale::createIdentity();
    m_units = units;
    updateCanvas();
}

void PDFAppMeasureOverlay::setShapes(std::vector<PDFAppMeasureShape> shapes)
{
    m_shapes = std::move(shapes);
    updateCanvas();
}

void PDFAppMeasureOverlay::setTargets(std::vector<PDFAppMeasureTarget> targets)
{
    m_targets = std::move(targets);
}

const PDFAppMeasureTarget* PDFAppMeasureOverlay::findTarget(const QPointF& position) const
{
    if (!m_proxy || m_targets.empty())
    {
        return nullptr;
    }

    const PDFAppMeasureTarget* nearest = nullptr;
    const PDFAppMeasureTarget* around = nullptr;
    qreal nearestDistance = m_clickDistance;
    qreal aroundArea = std::numeric_limits<qreal>::infinity();
    const PDFWidgetSnapshot snapshot = m_proxy->getSnapshot();
    for (const PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
    {
        for (const PDFAppMeasureTarget& target : m_targets)
        {
            if (target.pageIndex != item.pageIndex || target.points.empty())
            {
                continue;
            }

            QPolygonF polygon;
            polygon.reserve(qsizetype(target.points.size()));
            for (const QPointF& point : target.points)
            {
                polygon << item.pageToDeviceMatrix.map(point);
            }
            const bool isArea = target.kind == PDFMeasureKind::Area;
            const qreal distance = PDFAppMeasureOverlayHelper::getDistance(polygon, isArea, position);
            if (distance <= nearestDistance)
            {
                // The last one of the same distance is drawn over the others
                nearest = &target;
                nearestDistance = distance;
            }
            else if (isArea && polygon.containsPoint(position, Qt::OddEvenFill))
            {
                const QRectF box = polygon.boundingRect();
                if (box.width() * box.height() <= aroundArea)
                {
                    around = &target;
                    aroundArea = box.width() * box.height();
                }
            }
        }
    }
    return nearest ? nearest : around;
}

void PDFAppMeasureOverlay::setShown(bool isShown)
{
    m_isShown = isShown;
    updateCanvas();
}

void PDFAppMeasureOverlay::setCrossShown(bool isCrossShown)
{
    m_isCrossShown = isCrossShown;
    updateCanvas();
}

void PDFAppMeasureOverlay::setLabelStyle(const PDFAppMeasureLabelStyle& style)
{
    m_style = style;
    updateCanvas();
}

QString PDFAppMeasureOverlay::getPreviewText() const
{
    if (!m_input || m_page < 0 || !m_proxy)
    {
        return QString();
    }

    const std::vector<QPointF> points = getPreviewPoints();
    const PDFMeasureKind kind = PDFAppMeasureText::getKind(*m_input);
    const PDFDocument* document = m_proxy->getDocument();

    if (*m_input == PDFAppMeasureDrawKind::Calibrate)
    {
        // 471:7363 "Picked distance: 224.0 mm on the paper"
        if (points.size() < 2)
        {
            return QString();
        }
        const PDFReal length = PDFMeasureGeometry::getValue(PDFMeasureKind::Distance, points, PDFAppMeasureText::getUserUnit(document, m_page));
        return tr("Picked distance: %1 mm on the paper").arg(PDFAppLocale::getUiLocale().toString(length * PDF_POINT_TO_MM, 'f', 1));
    }

    switch (kind)
    {
        case PDFMeasureKind::Distance:
            return points.size() >= 2 ? PDFAppMeasureText::getText(document, m_page, kind, { points.front(), points.back() }, m_scale, m_units, nullptr) : QString();

        case PDFMeasureKind::Perimeter:
        {
            if (const std::optional<std::vector<QPointF>> normalized = PDFMeasureGeometry::normalizePoints(kind, points, PDFAppMeasureOverlayHelper::MAXIMUM_POINTS))
            {
                return PDFAppMeasureText::getText(document, m_page, kind, *normalized, m_scale, m_units, nullptr);
            }
            return points.size() >= 2 ? PDFAppMeasureText::getText(document, m_page, PDFMeasureKind::Distance, points, m_scale, m_units, nullptr) : QString();
        }

        case PDFMeasureKind::Area:
        {
            const std::optional<std::vector<QPointF>> normalized = PDFMeasureGeometry::normalizePoints(kind, points, PDFAppMeasureOverlayHelper::MAXIMUM_POINTS);
            return normalized ? PDFAppMeasureText::getText(document, m_page, kind, *normalized, m_scale, m_units, nullptr) : QString();
        }

        case PDFMeasureKind::Angle:
        {
            const std::optional<std::vector<QPointF>> normalized = PDFMeasureGeometry::normalizePoints(kind, points, PDFAppMeasureOverlayHelper::MAXIMUM_POINTS);
            return normalized ? PDFAppMeasureText::getText(document, m_page, kind, *normalized, m_scale, m_units, nullptr) : QString();
        }
    }
    return QString();
}

QString PDFAppMeasureOverlay::getPreviewLabelText() const
{
    const QString value = getPreviewText();
    if (value.isEmpty() || !canCloseShape())
    {
        return value;
    }

    // 471:6681 "Click the first point to close · A = 22.25 sq. m": a shape of at least 3 picked corners can be closed;
    // the text names the key too (owner 2026-12-24, a deliberate deviation from the frame)
    return tr("Click the first point or press Enter to close · %1").arg(value);
}

bool PDFAppMeasureOverlay::isShapeInput() const
{
    return m_input && (*m_input == PDFAppMeasureDrawKind::Perimeter || *m_input == PDFAppMeasureDrawKind::Area);
}

bool PDFAppMeasureOverlay::canCloseShape() const
{
    return isShapeInput() && m_page >= 0 && PDFMeasureGeometry::normalizePoints(PDFAppMeasureText::getKind(*m_input), m_points, PDFAppMeasureOverlayHelper::MAXIMUM_POINTS).has_value();
}

bool PDFAppMeasureOverlay::isCloseSnapped() const
{
    if (!m_hasMousePosition || !canCloseShape())
    {
        return false;
    }

    // The place of the corner by the page as it is shown now: no snap data to be rebuilt after a click, a scroll or a zoom
    const std::optional<QPointF> firstPoint = mapToDevice(m_page, m_points.front());
    return firstPoint && QLineF(*firstPoint, m_mousePosition).length() <= m_closeDistance;
}

QPointF PDFAppMeasureOverlay::getSnappedPosition() const
{
    if (isCloseSnapped())
    {
        if (const std::optional<QPointF> firstPoint = mapToDevice(m_page, m_points.front()))
        {
            return *firstPoint;
        }
    }
    return m_snapper.getSnappedPoint();
}

QPointF PDFAppMeasureOverlay::adjustPoint(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    if (!m_input || m_points.empty() || (*m_input != PDFAppMeasureDrawKind::Horizontal && *m_input != PDFAppMeasureDrawKind::Vertical))
    {
        return pagePoint;
    }

    const PDFDocument* document = m_proxy ? m_proxy->getDocument() : nullptr;
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return pagePoint;
    }

    // R7-12 (a): inside a viewport the axes of its /BBox (the axes of the page - a normalized rectangle of the
    // default user space), outside of it the axes as the page is shown (/Rotate 90 or 270 swaps them)
    const PDFPage* page = catalog->getPage(size_t(pageIndex));
    const QPointF first = m_points.front();
    const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(&document->getStorage(), page->getViewports(&document->getStorage()));
    const bool isInViewport = PDFMeasureGeometry::findScaleViewport(viewports, first, page->getEffectiveUserUnit(), nullptr) != nullptr;
    const bool isRotated = !isInViewport && (page->getPageRotation() == PageRotation::Rotate90 || page->getPageRotation() == PageRotation::Rotate270);
    const bool isHorizontal = (*m_input == PDFAppMeasureDrawKind::Horizontal) != isRotated;

    QPointF result = pagePoint;
    if (isHorizontal)
    {
        result.setY(first.y());
    }
    else
    {
        result.setX(first.x());
    }
    return result;
}

std::vector<QPointF> PDFAppMeasureOverlay::getPreviewPoints() const
{
    std::vector<QPointF> points = m_points;
    if (!m_input || m_page < 0 || !m_hasMousePosition || isPlacing())
    {
        return points;
    }

    if (isCloseSnapped())
    {
        // Exactly the first corner (the way over the device rounds): the preview is the closed shape
        points.push_back(points.front());
        return points;
    }

    const std::optional<QPointF> cursorPoint = mapToPage(m_page, m_snapper.getSnappedPoint());
    if (!cursorPoint)
    {
        return points;
    }

    const QPointF point = adjustPoint(m_page, clampToPage(m_page, *cursorPoint));
    if ((*m_input == PDFAppMeasureDrawKind::RectanglePerimeter || *m_input == PDFAppMeasureDrawKind::RectangleArea) && points.size() == 1)
    {
        // Two opposite corners make the rectangle
        const QRectF rectangle = QRectF(points.front(), point).normalized();
        return { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft(), rectangle.topLeft() };
    }
    points.push_back(point);
    return points;
}

bool PDFAppMeasureOverlay::isComplete(const std::vector<QPointF>& points) const
{
    if (!m_input)
    {
        return false;
    }

    switch (*m_input)
    {
        case PDFAppMeasureDrawKind::RectanglePerimeter:
        case PDFAppMeasureDrawKind::RectangleArea:
            return points.size() == 5;
        case PDFAppMeasureDrawKind::Calibrate:
            return points.size() == 2;
        default:
            return PDFMeasureGeometry::isComplete(PDFAppMeasureText::getKind(*m_input), points);
    }
}

bool PDFAppMeasureOverlay::isPlacing() const
{
    return m_isPlacementEnabled && m_input && *m_input != PDFAppMeasureDrawKind::Calibrate &&
           PDFAppMeasureText::getKind(*m_input) == PDFMeasureKind::Distance && m_points.size() == 2;
}

PDFReal PDFAppMeasureOverlay::getLeaderLineAt(const QPointF& pagePoint) const
{
    const PDFReal leaderLine = PDFMeasureGeometry::getLeaderLine(m_points, pagePoint);
    const std::vector<QPointF> line = PDFMeasureGeometry::getDimensionLine(PDFMeasureKind::Distance, m_points, leaderLine);
    const std::optional<QPointF> start = mapToDevice(m_page, m_points.front());
    const std::optional<QPointF> end = mapToDevice(m_page, line.front());
    const qreal directDistance = m_closeDistance * DIRECT_DISTANCE / CLOSE_DISTANCE;
    if (start && end && QLineF(*start, *end).length() <= directDistance)
    {
        return 0.0;
    }
    return leaderLine;
}

void PDFAppMeasureOverlay::placeLine(const QPointF& pagePoint)
{
    if (isPlacing())
    {
        m_leaderLine = getLeaderLineAt(clampToPage(m_page, pagePoint));
        finishDrawing();
    }
}

void PDFAppMeasureOverlay::addPoint(PDFInteger pageIndex, const QPointF& pagePoint)
{
    if (!m_input || pageIndex < 0 || !std::isfinite(pagePoint.x()) || !std::isfinite(pagePoint.y()))
    {
        return;
    }

    if (isPlacing())
    {
        // The third click
        placeLine(pagePoint);
        return;
    }

    QPointF point = pagePoint;
    if (m_points.empty())
    {
        // The measurement lies on the page of its first point (12.9.2 NOTE 1, FM-9 cancelled: each
        // measurement on one page, the measurements on any pages)
        m_page = pageIndex;
        point = clampToPage(m_page, point);
    }
    else
    {
        // A click beyond the edge of the page is a point on its edge (the clamp first: the aligned coordinate of a
        // horizontal / vertical drawing is the one of the first point, which lies on the page)
        point = adjustPoint(m_page, clampToPage(m_page, point));
        if (point == m_points.back())
        {
            // A second click on the same point (a double click) adds nothing
            return;
        }
        if (isShapeInput() && point == m_points.front())
        {
            // The first corner closes the shape, it is never a new corner of it; a shape, which cannot be closed yet,
            // stays as it is
            closeShape();
            return;
        }
    }

    const bool isRectangle = *m_input == PDFAppMeasureDrawKind::RectanglePerimeter || *m_input == PDFAppMeasureDrawKind::RectangleArea;
    if (isRectangle && m_points.size() == 1)
    {
        const QRectF rectangle = QRectF(m_points.front(), point).normalized();
        m_points = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft(), rectangle.topLeft() };
    }
    else
    {
        if (int(m_points.size()) >= PDFAppMeasureOverlayHelper::MAXIMUM_POINTS)
        {
            // A shape of the most corners can still be closed
            return;
        }
        m_points.push_back(point);
    }

    if (isComplete(m_points) && !isPlacing())
    {
        finishDrawing();
        return;
    }

    // The snap data are built again: the projections of the last point on the lines of the page belong to them
    m_snapper.setReferencePoint(m_page, m_points.back());
    buildSnapData();
    updateCanvas();
    updateCallout();
}

bool PDFAppMeasureOverlay::closeShape()
{
    if (!canCloseShape())
    {
        return false;
    }
    m_points.push_back(m_points.front());
    finishDrawing();
    return true;
}

void PDFAppMeasureOverlay::finishDrawing()
{
    Pick pick;
    pick.pageIndex = m_page;
    pick.isCalibration = *m_input == PDFAppMeasureDrawKind::Calibrate;
    pick.kind = PDFAppMeasureText::getKind(*m_input);
    const std::optional<std::vector<QPointF>> normalized = PDFMeasureGeometry::normalizePoints(pick.kind, m_points, PDFAppMeasureOverlayHelper::MAXIMUM_POINTS);
    if (normalized || pick.isCalibration)
    {
        pick.isValid = true;
        pick.points = normalized ? *normalized : m_points;
        pick.leaderLine = pick.kind == PDFMeasureKind::Distance && !pick.isCalibration ? m_leaderLine : 0.0;
    }
    m_leaderLine = 0.0;

    m_points.clear();
    m_page = -1;
    m_snapper.clearReferencePoint();
    buildSnapData();

    if (pick.isValid)
    {
        // The measurement is made from the event loop, never inside of the dispatch of the input
        m_pick = std::move(pick);
        if (!m_isPickQueued)
        {
            m_isPickQueued = true;
            QMetaObject::invokeMethod(this, &PDFAppMeasureOverlay::emitPick, Qt::QueuedConnection);
        }
    }
    updateCanvas();
    updateCallout();
}

void PDFAppMeasureOverlay::restart()
{
    const bool hadPoints = !m_points.empty();
    m_points.clear();
    m_page = -1;
    m_snapper.clearReferencePoint();
    buildSnapData();
    updateCanvas();
    updateCallout();
    if (hadPoints)
    {
        // The last call (queued by the receiver)
        Q_EMIT drawingChanged();
    }
}

void PDFAppMeasureOverlay::emitPick()
{
    m_isPickQueued = false;
    Pick pick = std::move(m_pick);
    m_pick = Pick();
    if (!pick.isValid)
    {
        updateCallout();
        return;
    }

    if (pick.isCalibration)
    {
        const PDFDocument* document = m_proxy ? m_proxy->getDocument() : nullptr;
        const PDFReal length = PDFMeasureGeometry::getValue(PDFMeasureKind::Distance, pick.points, PDFAppMeasureText::getUserUnit(document, pick.pageIndex));
        Q_EMIT calibrationPicked(pick.pageIndex, length);
        return;
    }
    m_pickedLeaderLine = pick.leaderLine;
    Q_EMIT measurementPicked(pick.pageIndex, pick.kind, std::move(pick.points));
}

void PDFAppMeasureOverlay::buildSnapData()
{
    if (!m_input || !m_proxy)
    {
        m_snapper.clear();
        return;
    }

    // The corners and edges of the drawing (the content of the pages) and the points of the annotations
    const PDFWidgetSnapshot snapshot = m_proxy->getSnapshot();
    m_snapper.buildSnapPoints(snapshot);
    if (PDFWidgetAnnotationManager* annotationManager = m_proxy->getAnnotationManager())
    {
        for (const PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
        {
            m_snapper.addSnapInfo(item.pageIndex, item.pageToDeviceMatrix, annotationManager->getSnapInfo(item.pageIndex));
        }
    }
    if (m_hasMousePosition)
    {
        m_snapper.updateSnappedPoint(m_mousePosition);
    }
}

std::optional<QPointF> PDFAppMeasureOverlay::mapToPage(PDFInteger pageIndex, const QPointF& position) const
{
    if (!m_proxy)
    {
        return std::nullopt;
    }

    const PDFWidgetSnapshot snapshot = m_proxy->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
    if (!item || !item->pageToDeviceMatrix.isInvertible())
    {
        return std::nullopt;
    }
    return item->pageToDeviceMatrix.inverted().map(position);
}

std::optional<QPointF> PDFAppMeasureOverlay::mapToDevice(PDFInteger pageIndex, const QPointF& pagePoint) const
{
    if (!m_proxy)
    {
        return std::nullopt;
    }

    const PDFWidgetSnapshot snapshot = m_proxy->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
    if (!item)
    {
        return std::nullopt;
    }
    return item->pageToDeviceMatrix.map(pagePoint);
}

void PDFAppMeasureOverlay::drawPage(QPainter* painter,
                                    pdf::PDFInteger pageIndex,
                                    const PDFPrecompiledPage* compiledPage,
                                    PDFTextLayoutGetter& layoutGetter,
                                    const QTransform& pagePointToDevicePointMatrix,
                                    const PDFColorConvertor& convertor,
                                    QList<PDFRenderError>& errors) const
{
    // Everything is drawn over the annotations of the view (drawPostRendering)
    Q_UNUSED(painter);
    Q_UNUSED(pageIndex);
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(pagePointToDevicePointMatrix);
    Q_UNUSED(convertor);
    Q_UNUSED(errors);
}

void PDFAppMeasureOverlay::drawPostRendering(QPainter* painter, QRect rect) const
{
    if (!m_proxy)
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = m_proxy->getSnapshot();
    for (const PDFWidgetSnapshot::SnapshotItem& item : snapshot.items)
    {
        PDFPainterStateGuard guard(painter);
        painter->setClipRect(item.rect, Qt::IntersectClip);
        drawPageGraphics(painter, item.pageIndex, item.pageToDeviceMatrix);
    }

    if (m_input)
    {
        const PDFThemeManager* manager = PDFThemeManager::getInstance();
        PDFPainterStateGuard guard(painter);
        drawSnapMarks(painter);

        if (m_isCrossShown && m_hasMousePosition)
        {
            // The big cross (C, 471:5731): through the snapped point over the whole canvas
            const QPointF point = getSnappedPosition();
            painter->setPen(QPen(manager->getColor(PDFThemeColors::TextPrimary), 1.0));
            painter->drawLine(QPointF(rect.left(), point.y()), QPointF(rect.right(), point.y()));
            painter->drawLine(QPointF(point.x(), rect.top()), QPointF(point.x(), rect.bottom()));
        }
    }
}

std::vector<QRectF> PDFAppMeasureOverlay::getSnapMarks() const
{
    using H = PDFAppMeasureOverlayHelper;

    std::vector<QRectF> marks;
    if (!m_input || isPlacing())
    {
        return marks;
    }

    // 471:6681 first-point: the first corner of a shape, which closes it (a ring)
    if (isShapeInput() && m_points.size() >= 2)
    {
        if (const std::optional<QPointF> firstPoint = mapToDevice(m_page, m_points.front()))
        {
            QRectF ring(0.0, 0.0, H::CLOSE_MARK_SIZE, H::CLOSE_MARK_SIZE);
            ring.moveCenter(*firstPoint);
            marks.push_back(ring);
        }
    }

    // 471:5731 snap-point: the point, which the cursor snaps to (a square); the first corner has its ring
    if (m_hasMousePosition && !isCloseSnapped() && m_snapper.isSnapped())
    {
        QRectF square(0.0, 0.0, H::SNAP_MARK_SIZE, H::SNAP_MARK_SIZE);
        square.moveCenter(m_snapper.getSnappedPoint());
        marks.push_back(square);
    }
    return marks;
}

void PDFAppMeasureOverlay::drawSnapMarks(QPainter* painter) const
{
    using H = PDFAppMeasureOverlayHelper;

    // Review RS7CFIGMA L2: only the snapped point is marked (471:5731 snap-point), never every snap point of the page
    const PDFThemeManager* manager = PDFThemeManager::getInstance();
    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(QPen(manager->getColor(PDFThemeColors::BorderFocus), 1.5));
    const bool isClosing = isCloseSnapped();
    for (const QRectF& mark : getSnapMarks())
    {
        if (qFuzzyCompare(mark.width(), H::CLOSE_MARK_SIZE))
        {
            // An empty ring is the first corner, a filled one says that a click closes the shape now
            painter->setBrush(isClosing ? QBrush(manager->getColor(PDFThemeColors::BgAccent)) : QBrush(Qt::NoBrush));
            painter->drawEllipse(mark);
        }
        else
        {
            painter->setBrush(manager->getColor(PDFThemeColors::BgSurface));
            painter->drawRect(mark);
        }
    }
}

void PDFAppMeasureOverlay::drawPageGraphics(QPainter* painter, PDFInteger pageIndex, const QTransform& matrix) const
{
    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);

    for (const PDFAppMeasureShape& shape : m_shapes)
    {
        if (shape.pageIndex != pageIndex || (shape.isAnnotation && !shape.isSelected) || (!m_isShown && !shape.isSelected && !shape.isAnnotation))
        {
            continue;
        }
        drawShape(painter, shape, matrix, false);
    }

    // The measurement being drawn (471:5731: the accent line and the value in an accent box)
    if (m_input && m_page == pageIndex && !m_points.empty())
    {
        PDFAppMeasureShape preview;
        preview.pageIndex = pageIndex;
        preview.kind = PDFAppMeasureText::getKind(*m_input);
        preview.points = getPreviewPoints();
        preview.text = getPreviewLabelText();
        if (isPlacing() && m_hasMousePosition)
        {
            // The dimension line follows the cursor
            if (const std::optional<QPointF> position = mapToPage(m_page, m_mousePosition))
            {
                const PDFReal leaderLine = getLeaderLineAt(clampToPage(m_page, *position));
                preview.leaderLines = PDFMeasureGeometry::getLeaderLines(preview.kind, preview.points, leaderLine);
                preview.points = PDFMeasureGeometry::getDimensionLine(preview.kind, preview.points, leaderLine);
            }
        }
        drawShape(painter, preview, matrix, true);
    }
}

void PDFAppMeasureOverlay::drawShape(QPainter* painter, const PDFAppMeasureShape& shape, const QTransform& matrix, bool isPreview) const
{
    using H = PDFAppMeasureOverlayHelper;

    if (shape.points.empty())
    {
        return;
    }

    const PDFThemeManager* manager = PDFThemeManager::getInstance();
    QPolygonF polygon;
    for (const QPointF& point : shape.points)
    {
        polygon << matrix.map(point);
    }

    PDFPainterStateGuard guard(painter);
    if (shape.isSelected)
    {
        // FM-28: the selected row of the list is outlined on the page (border/focus)
        QPen outline(manager->getColor(PDFThemeColors::BorderFocus), H::SELECTED_WIDTH);
        outline.setJoinStyle(Qt::RoundJoin);
        outline.setCapStyle(Qt::RoundCap);
        painter->setPen(outline);
        painter->setBrush(Qt::NoBrush);
        if (shape.kind == PDFMeasureKind::Area)
        {
            painter->drawPolygon(polygon);
        }
        else
        {
            painter->drawPolyline(polygon);
        }
        if (shape.isAnnotation)
        {
            // The annotation itself is drawn by the view
            return;
        }
    }

    const QColor lineColor = isPreview ? manager->getColor(PDFThemeColors::BorderFocus) : m_style.textColor;
    QPen pen(lineColor, H::LINE_WIDTH);
    if (isPreview || shape.kind == PDFMeasureKind::Perimeter)
    {
        pen.setStyle(Qt::DashLine);
    }
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    for (const QLineF& leader : shape.leaderLines)
    {
        painter->drawLine(matrix.map(leader));
    }

    switch (shape.kind)
    {
        case PDFMeasureKind::Distance:
        {
            painter->drawPolyline(polygon);
            if (polygon.size() >= 2)
            {
                const QLineF line(polygon.front(), polygon.back());
                if (!line.isNull())
                {
                    const QLineF normal = line.normalVector().unitVector();
                    const QPointF tick = (normal.p2() - normal.p1()) * H::TICK_SIZE;
                    painter->setPen(QPen(lineColor, H::LINE_WIDTH));
                    painter->drawLine(line.p1() - tick, line.p1() + tick);
                    painter->drawLine(line.p2() - tick, line.p2() + tick);
                }
            }
            break;
        }

        case PDFMeasureKind::Perimeter:
            painter->drawPolyline(polygon);
            break;

        case PDFMeasureKind::Area:
            if (polygon.size() >= 3)
            {
                painter->setBrush(isPreview ? manager->getColor(PDFThemeColors::BgAccentSubtle) : m_style.backgroundColor);
                painter->drawPolygon(polygon, Qt::OddEvenFill);
            }
            else
            {
                painter->drawPolyline(polygon);
            }
            break;

        case PDFMeasureKind::Angle:
        {
            painter->drawPolyline(polygon);
            if (polygon.size() == 3)
            {
                const QLineF arm1(polygon[1], polygon[0]);
                const QLineF arm2(polygon[1], polygon[2]);
                qreal sweep = arm1.angleTo(arm2);
                if (sweep > 180.0)
                {
                    sweep -= 360.0;
                }
                const qreal radius = qMin(H::ARC_RADIUS, qMin(arm1.length(), arm2.length()));
                const QRectF arc(polygon[1].x() - radius, polygon[1].y() - radius, 2.0 * radius, 2.0 * radius);
                painter->drawArc(arc, qRound(arm1.angle() * 16.0), qRound(sweep * 16.0));
            }
            break;
        }
    }

    // The ends of the points of a drawing (471:5731)
    if (isPreview)
    {
        painter->setPen(QPen(lineColor, 6.0, Qt::SolidLine, Qt::RoundCap));
        for (const QPointF& point : polygon)
        {
            painter->drawPoint(point);
        }
    }

    if (!shape.text.isEmpty())
    {
        drawLabel(painter, shape.text, getLabelRect(shape, matrix, isPreview).center(), isPreview);
    }
}

QRectF PDFAppMeasureOverlay::getLabelRect(const PDFAppMeasureShape& shape, const QTransform& matrix, bool isPreview) const
{
    using H = PDFAppMeasureOverlayHelper;

    QPolygonF polygon;
    for (const QPointF& point : shape.points)
    {
        polygon << matrix.map(point);
    }
    if (polygon.isEmpty() || shape.text.isEmpty())
    {
        return QRectF();
    }

    // A shape has its label on the centroid of its corners (471:5975)
    QPointF position = H::getCenter(std::vector<QPointF>(polygon.cbegin(), polygon.cend()));
    QRectF box = getLabelBox(shape.text, position);
    const bool isShapeDrawing = isPreview && isShapeInput();

    if (shape.kind == PDFMeasureKind::Distance && polygon.size() >= 2 && !isShapeDrawing)
    {
        // Review RS7CFIGMA L3: the label of a horizontal line lies beside it - above (471:6681), the one of the line
        // being drawn below (471:5731, 471:7363) - and of a vertical line at its right (471:6681); a slanted line has
        // its label on its middle (471:5975)
        const QLineF line(polygon.front(), polygon.back());
        position = line.center();
        if (qAbs(line.dy()) <= H::AXIS_TOLERANCE && qAbs(line.dx()) > H::AXIS_TOLERANCE)
        {
            position.ry() += isPreview ? H::LABEL_GAP_BELOW + box.height() * 0.5 : -(H::LABEL_GAP_ABOVE + box.height() * 0.5);
        }
        else if (qAbs(line.dx()) <= H::AXIS_TOLERANCE && qAbs(line.dy()) > H::AXIS_TOLERANCE)
        {
            position.rx() += H::LABEL_GAP_RIGHT + box.width() * 0.5;
        }
    }
    else if (isShapeDrawing && polygon.size() >= 2)
    {
        // Review RS7CFIGMA L4, 471:6681: the live label of a shape lies above the middle of its first edge
        const QLineF edge(polygon[0], polygon[1]);
        position = edge.center();
        position.ry() -= H::SHAPE_LABEL_GAP + box.height() * 0.5;
    }
    else if (shape.kind == PDFMeasureKind::Angle && polygon.size() == 3)
    {
        // On the bisector of the arc, beyond it
        const QLineF arm1(polygon[1], polygon[0]);
        const QLineF arm2(polygon[1], polygon[2]);
        qreal sweep = arm1.angleTo(arm2);
        if (sweep > 180.0)
        {
            sweep -= 360.0;
        }
        const qreal radius = qMin(H::ARC_RADIUS, qMin(arm1.length(), arm2.length()));
        QLineF bisector = arm1;
        bisector.setAngle(arm1.angle() + sweep * 0.5);
        bisector.setLength(radius + 16.0);
        position = bisector.p2();
    }

    box.moveCenter(position);
    return box;
}

QRectF PDFAppMeasureOverlay::getLabelBox(const QString& text, const QPointF& position) const
{
    using H = PDFAppMeasureOverlayHelper;

    const QFontMetricsF metrics(getLabelFont());
    QRectF box(0.0, 0.0, metrics.horizontalAdvance(text) + 2.0 * H::LABEL_PADDING, metrics.height() + H::LABEL_PADDING);
    box.moveCenter(position);
    return box;
}

QFont PDFAppMeasureOverlay::getLabelFont() const
{
    // In pixels, so that the metrics and every painter (its device may have another resolution) agree
    QFont font = m_style.font;
    const qreal pointSize = font.pointSizeF() > 0.0 ? font.pointSizeF() : 10.0;
    const int logicalDpi = m_pdfWidget ? m_pdfWidget->logicalDpiY() : 96;
    font.setPixelSize(qMax(6, qRound(pointSize * qMax(1, logicalDpi) / 72.0)));
    return font;
}

void PDFAppMeasureOverlay::drawLabel(QPainter* painter, const QString& text, const QPointF& position, bool isAccent) const
{
    // The label of the panel Labels (its font, its colors); a label of the drawing is the accent box
    PDFPainterStateGuard guard(painter);
    painter->setFont(getLabelFont());
    const QRectF box = getLabelBox(text, position);

    const PDFThemeManager* manager = PDFThemeManager::getInstance();
    painter->setPen(Qt::NoPen);
    painter->setBrush(isAccent ? manager->getColor(PDFThemeColors::BgAccent) : m_style.backgroundColor);
    painter->drawRoundedRect(box, 2.0, 2.0);
    painter->setPen(isAccent ? manager->getColor(PDFThemeColors::IconOnAccent) : m_style.textColor);
    painter->drawText(box, Qt::AlignCenter, text);
}

void PDFAppMeasureOverlay::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    // Esc and Ctrl+Enter stay the keys of the shell
    if (getActiveKey(event))
    {
        event->accept();
    }
}

PDFAppToolKeyGroup PDFAppMeasureOverlay::getKeyGroup()
{
    PDFAppToolKeyGroup group(tr("On the page"), tr("Click the page first"), PDFAppToolKeyGroup::Place::Canvas);
    group.add(KeyCloseShape, tr("Close the shape"), { QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter) });
    group.add(KeyCross, tr("Show or hide the large cross"), { QKeySequence(Qt::Key_C) });
    group.add(KeyRemove, tr("Remove the selected measurement"), { QKeySequence(Qt::Key_Delete) });
    return group;
}

PDFAppToolKeyGroup PDFAppMeasureOverlay::getCurrentKeyGroup() const
{
    PDFAppToolKeyGroup group = getKeyGroup();
    for (PDFAppToolKey& key : group.keys)
    {
        switch (key.id)
        {
            case KeyCloseShape:
                key.setAvailable(canCloseShape(), isShapeInput() ? tr("Click at least 3 corners") : tr("Choose Perimeter or Area first"));
                break;
            case KeyCross:
                key.setAvailable(m_input.has_value(), tr("Choose what to measure first"));
                break;
            case KeyRemove:
                key.setAvailable(m_isRemovalAvailable && m_points.empty(), m_points.empty() ? tr("Select a measurement first") : tr("Finish the drawing first"));
                break;
            default:
                break;
        }
    }
    return group;
}

std::optional<PDFAppMeasureOverlay::KeyId> PDFAppMeasureOverlay::getActiveKey(const QKeyEvent* event) const
{
    const PDFAppToolKeyGroup group = getKeyGroup();
    const PDFAppToolKey* key = group.findKey(event);
    if (!key)
    {
        return std::nullopt;
    }

    bool isActive = false;
    switch (key->id)
    {
        case KeyCloseShape:
            // Without a shape being drawn Enter stays the key of the others
            isActive = (isShapeInput() && !m_points.empty()) || isPlacing();
            break;
        case KeyCross:
            isActive = m_input.has_value();
            break;
        case KeyRemove:
            isActive = m_isRemovalAvailable && m_points.empty();
            break;
        default:
            break;
    }
    return isActive ? std::make_optional(KeyId(key->id)) : std::nullopt;
}

void PDFAppMeasureOverlay::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    const std::optional<KeyId> key = getActiveKey(event);
    if (key == KeyCross)
    {
        // The big cross while measuring (the old pick tool)
        m_isCrossShown = !m_isCrossShown;
        event->accept();
        updateCanvas();

        // The toolbar follows (queued by the receiver, the last call)
        Q_EMIT drawingChanged();
        return;
    }

    if (key == KeyCloseShape)
    {
        // Owner 2026-12-24: Enter joins the last corner with the first one, the place of the cursor is no corner. With
        // too few corners the key does nothing (the status text says what is missing); the annotations and the forms
        // under the drawing do not get it.
        event->accept();
        if (isPlacing())
        {
            // Enter measures directly
            finishDrawing();
            Q_EMIT drawingChanged();
            return;
        }
        if (closeShape())
        {
            // The status text (queued by the receiver, the last call)
            Q_EMIT drawingChanged();
        }
        return;
    }

    if (key == KeyRemove)
    {
        // Owner 2026-12-24: Delete removes the selected measurement (queued by the receiver, the last call)
        event->accept();
        Q_EMIT removalRequested();
    }
}

void PDFAppMeasureOverlay::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFAppMeasureOverlay::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (!m_input && m_proxy && event->button() == Qt::LeftButton)
    {
        // Owner 2026-12-24: nothing is drawn - a click on a measurement selects its row, elsewhere the click is the
        // view's (a drag pans the page)
        m_isTargetPressed = false;
        if (const PDFAppMeasureTarget* target = findTarget(event->position()))
        {
            const quint64 id = target->id;
            const PDFObjectReference annotation = target->annotation;
            m_isTargetPressed = true;
            event->accept();

            // Queued by the receiver, the last call
            Q_EMIT targetClicked(id, annotation);
        }
        return;
    }

    if (!m_input || !m_proxy)
    {
        return;
    }

    if (event->button() == Qt::RightButton)
    {
        // The right button starts again (471:5490 "Right-click starts over")
        event->accept();
        restart();
        return;
    }

    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    m_mousePosition = event->position();
    m_hasMousePosition = true;
    m_snapper.updateSnappedPoint(m_mousePosition);
    if (isPlacing())
    {
        // The place of the dimension line is free, it does not snap
        if (const std::optional<QPointF> position = mapToPage(m_page, m_mousePosition))
        {
            event->accept();
            placeLine(*position);

            // The status text (queued by the receiver, the last call)
            Q_EMIT drawingChanged();
        }
        return;
    }
    if (isCloseSnapped())
    {
        // A click beside the first corner closes the shape by exactly this corner
        event->accept();
        closeShape();

        // The status text (queued by the receiver, the last call)
        Q_EMIT drawingChanged();
        return;
    }
    const QPointF snappedPoint = m_snapper.getSnappedPoint();

    QPointF pagePoint;
    PDFInteger pageIndex = m_proxy->getPageUnderPoint(snappedPoint, &pagePoint);
    if (!m_points.empty())
    {
        // The next points belong to the page of the first one, also over its edge
        const std::optional<QPointF> point = mapToPage(m_page, snappedPoint);
        if (!point)
        {
            return;
        }
        pageIndex = m_page;
        pagePoint = *point;
    }
    if (pageIndex < 0)
    {
        return;
    }

    event->accept();
    addPoint(pageIndex, pagePoint);

    // The status text of the next point (queued by the receiver, the last call)
    Q_EMIT drawingChanged();
}

void PDFAppMeasureOverlay::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    // A double click while measuring is no selection of a word of the view
    if (m_input)
    {
        event->accept();
        if (event->button() == Qt::LeftButton && isPlacing())
        {
            // A double click on the second point measures directly
            finishDrawing();
            Q_EMIT drawingChanged();
        }
    }
}

void PDFAppMeasureOverlay::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    const bool isTargetRelease = m_isTargetPressed && event->button() == Qt::LeftButton;
    if (isTargetRelease)
    {
        m_isTargetPressed = false;
    }
    if (isTargetRelease || (m_input && (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)))
    {
        event->accept();
    }
}

void PDFAppMeasureOverlay::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (!m_input)
    {
        // The cursor says, that a click selects the measurement
        m_cursor = findTarget(event->position()) ? std::optional<QCursor>(QCursor(Qt::PointingHandCursor)) : std::nullopt;
        if (m_isTargetPressed)
        {
            // A press on a measurement never becomes a drag of the page
            event->accept();
        }
        return;
    }

    m_mousePosition = event->position();
    m_hasMousePosition = true;
    m_snapper.updateSnappedPoint(m_mousePosition);
    updateCanvas();
    event->accept();

    if (!m_points.empty())
    {
        // The value of the status text follows the cursor (queued by the receiver, the last call)
        Q_EMIT drawingChanged();
    }
}

void PDFAppMeasureOverlay::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

QString PDFAppMeasureOverlay::getTooltip() const
{
    return QString();
}

const std::optional<QCursor>& PDFAppMeasureOverlay::getCursor() const
{
    return m_cursor;
}

int PDFAppMeasureOverlay::getInputPriority() const
{
    // Before the tools of the view (the selection of the text, the magnifier)
    return ToolPriority - 1;
}

void PDFAppMeasureOverlay::updateCanvas()
{
    if (m_drawWidget)
    {
        m_drawWidget->update();
    }
}

}   // namespace pdf

#include "moc_pdfappmeasureoverlay.cpp"
