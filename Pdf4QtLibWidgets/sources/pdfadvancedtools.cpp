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

#include "pdfadvancedtools.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfutils.h"
#include "pdfcompiler.h"
#include "pdfwidgetformmanager.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"
#include "pdfcatalog.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>

#include <limits>
#include <algorithm>
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

/// Opacity of the fill of the created shape annotations. Fully opaque fill would
/// hide the content of the page below the annotation.
static constexpr float SHAPE_FILL_OPACITY = 0.2f;

/// Default style of the shape annotations (line, polyline, polygon, rectangle,
/// ellipse), which is used until the user selects his own style.
static PDFAnnotationStyle getDefaultShapeStyle()
{
    PDFAnnotationStyle style;
    style.strokeColor = Qt::red;
    style.fillColor = Qt::yellow;
    style.penWidth = 1.0;
    return style;
}

/// Converts the fill color of the style to the color used for the created
/// annotation. Invalid fill color means, that the shape is not filled at all -
/// in that case an invalid color is returned, too. It must not be replaced by a
/// transparent color, because the interior color of an annotation is written
/// without the alpha channel - a transparent black would be stored as an opaque
/// black fill (see PDFObjectFactory::operator<<(WrapAnnotationColor)), while a
/// missing interior color means 'not filled at all'.
static QColor getAnnotationFillColor(const PDFAnnotationStyle& style)
{
    QColor color = style.fillColor;

    if (!color.isValid())
    {
        return QColor();
    }

    color.setAlphaF(SHAPE_FILL_OPACITY);
    return color;
}

/// Returns the brush, which is used to preview the fill of the created annotation.
/// Annotation, which is not filled, is previewed using a fully transparent brush.
static QBrush getAnnotationFillBrush(const PDFAnnotationStyle& style)
{
    const QColor color = getAnnotationFillColor(style);
    return QBrush(color.isValid() ? color : QColor(Qt::transparent), Qt::SolidPattern);
}

PDFCreateStickyNoteTool::PDFCreateStickyNoteTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_icon(pdf::TextAnnotationIcon::Comment)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateStickyNoteTool::onPointPicked);
}

void PDFCreateStickyNoteTool::setIcon(TextAnnotationIcon icon)
{
    switch (icon)
    {
        case TextAnnotationIcon::Comment:
        case TextAnnotationIcon::Help:
        case TextAnnotationIcon::Insert:
        case TextAnnotationIcon::Key:
        case TextAnnotationIcon::NewParagraph:
        case TextAnnotationIcon::Note:
        case TextAnnotationIcon::Paragraph:
            m_icon = icon;
            break;

        default:
            // An invalid value from the application (database) is ignored
            break;
    }
}

void PDFCreateStickyNoteTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    const PDFPage* pickedPage = getDocument() ? getDocument()->getCatalog()->getPage(pageIndex) : nullptr;
    if (!pickedPage)
    {
        m_pickTool->resetTool();
        return;
    }

    // The application asks for the text and creates the annotation
    PDFAnnotationCreationRequest request;
    request.kind = PDFAnnotationCreationRequest::Kind::StickyNote;
    request.pageIndex = pageIndex;
    request.pageReference = pickedPage->getPageReference();
    request.point = pagePoint;
    request.icon = m_icon;

    // The tool stays active for the next note
    Q_EMIT m_toolManager->annotationCreationRequested(request);
    m_pickTool->resetTool();
}

PDFCreateHyperlinkTool::PDFCreateHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateHyperlinkTool::onRectanglePicked);
}

void PDFCreateHyperlinkTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    const PDFPage* pickedPage = getDocument() ? getDocument()->getCatalog()->getPage(pageIndex) : nullptr;
    if (!pickedPage)
    {
        return;
    }

    if (pageRectangle.isEmpty())
    {
        m_pickTool->resetTool();
        return;
    }

    // The application asks for the address and creates the annotation
    PDFAnnotationCreationRequest request;
    request.kind = PDFAnnotationCreationRequest::Kind::Hyperlink;
    request.pageIndex = pageIndex;
    request.pageReference = pickedPage->getPageReference();
    request.rectangle = pageRectangle.normalized();

    // The tool stays active for the next link
    Q_EMIT m_toolManager->annotationCreationRequested(request);
    m_pickTool->resetTool();
}

PDFCreateLineTypeTool::PDFCreateLineTypeTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, PDFCreateLineTypeTool::Type type, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr),
    m_type(type)
{
    PDFPickTool::Mode mode = (type != Type::Rectangle) ? PDFPickTool::Mode::Points : PDFPickTool::Mode::Rectangles;
    m_pickTool = new PDFPickTool(proxy, mode, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateLineTypeTool::onPointPicked);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateLineTypeTool::onRectanglePicked);
    m_pickTool->setDrawSelectionRectangle(false);

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   getDefaultShapeStyle(),
                                                   PDFAnnotationStyleSettings::STYLE_SHAPE);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateLineTypeTool::onStyleChanged);
}

void PDFCreateLineTypeTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        // The style can be changed by another tool, which shares it
        m_styleManager->reloadStyle();
        Q_EMIT messageDisplayRequest(tr("Use key 'C' to show/hide large cross. Use key 'O' to switch on/off orthogonal mode."), 25000);
    }
}

void PDFCreateLineTypeTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    Q_UNUSED(style);
    requestRepaint();
}

void PDFCreateLineTypeTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(pagePoint);

    if (isOrthogonalMode())
    {
        m_pickTool->makeLastPointOrthogonal();
    }

    if (m_type == Type::Line && m_pickTool->getPickedPoints().size() == 2)
    {
        finishDefinition();
    }
}

void PDFCreateLineTypeTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    Q_UNUSED(pageIndex);

    m_rectOnPage = pageRectangle;

    finishDefinition();
}

bool PDFCreateLineTypeTool::hasEnoughPoints() const
{
    constexpr size_t MINIMUM_POINTS = 3;
    return m_pickTool && m_pickTool->getPickedPoints().size() >= MINIMUM_POINTS;
}

void PDFCreateLineTypeTool::finishDefinition()
{
    const std::vector<QPointF>& pickedPoints = m_pickTool->getPickedPoints();

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    const PDFReal penWidth = style.penWidth;
    const QColor strokeColor = style.strokeColor;
    const QColor fillColor = getAnnotationFillColor(style);

    switch (m_type)
    {
        case Type::Line:
        {
            if (pickedPoints.size() >= 2)
            {
                PDFDocumentModifier modifier(getDocument());

                QString author = PDFAuthorSettings::getAuthorName();
                PDFObjectReference page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex())->getPageReference();
                modifier.getBuilder()->createAnnotationLine(page, QRectF(), pickedPoints.front(), pickedPoints.back(), penWidth, fillColor, strokeColor, author, QString(), QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);
                modifier.markAnnotationsChanged();

                if (modifier.finalize())
                {
                    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                }
            }
            break;
        }

        case Type::PolyLine:
        {
            if (pickedPoints.size() >= 3)
            {
                PDFDocumentModifier modifier(getDocument());

                QPolygonF polygon;
                for (const QPointF& point : pickedPoints)
                {
                    polygon << point;
                }

                QString author = PDFAuthorSettings::getAuthorName();
                PDFObjectReference page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex())->getPageReference();
                modifier.getBuilder()->createAnnotationPolyline(page, polygon, penWidth, fillColor, strokeColor, author, QString(), QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);
                modifier.markAnnotationsChanged();

                if (modifier.finalize())
                {
                    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                }
            }
            break;
        }

        case Type::Polygon:
        {
            if (pickedPoints.size() >= 3)
            {
                PDFDocumentModifier modifier(getDocument());

                QPolygonF polygon;
                for (const QPointF& point : pickedPoints)
                {
                    polygon << point;
                }
                if (!polygon.isClosed())
                {
                    polygon << pickedPoints.front();
                }

                QString author = PDFAuthorSettings::getAuthorName();
                PDFObjectReference page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex())->getPageReference();
                PDFObjectReference annotation = modifier.getBuilder()->createAnnotationPolygon(page, polygon, penWidth, fillColor, strokeColor, author, QString(), QString());
                if (fillColor.isValid())
                {
                    modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
                }
                modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
                modifier.markAnnotationsChanged();

                if (modifier.finalize())
                {
                    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                }
            }
            break;
        }

        case Type::Rectangle:
        {
            if (!m_rectOnPage.isEmpty())
            {
                PDFDocumentModifier modifier(getDocument());

                QString author = PDFAuthorSettings::getAuthorName();
                PDFObjectReference page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex())->getPageReference();
                // A Square annotation, its border lies inside of the drawn rectangle
                PDFObjectReference annotation = modifier.getBuilder()->createAnnotationSquare(page, m_rectOnPage.normalized(), penWidth, fillColor, strokeColor, author, QString(), QString());
                if (fillColor.isValid())
                {
                    modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
                }
                modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
                modifier.markAnnotationsChanged();

                if (modifier.finalize())
                {
                    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                }
            }
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }

    // The tool stays active for the next shape
    m_pickTool->resetTool();
}

bool PDFCreateLineTypeTool::canHaveOrthogonalMode() const
{
    switch (m_type)
    {
    case Type::Line:
    case Type::PolyLine:
    case Type::Polygon:
        return true;

    case Type::Rectangle:
        break;
    }

    return false;
}

bool PDFCreateLineTypeTool::isOrthogonalMode() const
{
    return canHaveOrthogonalMode() && m_orthogonalMode;
}

void PDFCreateLineTypeTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_O && canHaveOrthogonalMode())
    {
        m_orthogonalMode = !m_orthogonalMode;
        requestRepaint();

        if (m_orthogonalMode)
        {
            Q_EMIT messageDisplayRequest(tr("Orthogonal mode is enabled."), 5000);
        }
        else
        {
            Q_EMIT messageDisplayRequest(tr("Orthogonal mode is disabled."), 5000);
        }
    }

    switch (m_type)
    {
        case Type::PolyLine:
        case Type::Polygon:
        {
            if (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return)
            {
                // Too few points are no shape yet: they stay, the user clicks the next one
                if (hasEnoughPoints())
                {
                    finishDefinition();
                }
                event->accept();
            }
            else
            {
                event->ignore();
            }

            break;
        }

        default:
            event->ignore();
            break;
    }

    if (!event->isAccepted())
    {
        BaseClass::keyPressEvent(widget, event);
    }
}

void PDFCreateLineTypeTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    switch (m_type)
    {
        case Type::PolyLine:
        case Type::Polygon:
        {
            if (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return)
            {
                event->accept();
            }
            else
            {
                event->ignore();
            }

            break;
        }

        default:
            event->ignore();
            break;
    }

    if (!event->isAccepted())
    {
        BaseClass::keyReleaseEvent(widget, event);
    }
}

void PDFCreateLineTypeTool::drawPage(QPainter* painter,
                                     PDFInteger pageIndex,
                                     const PDFPrecompiledPage* compiledPage,
                                     PDFTextLayoutGetter& layoutGetter,
                                     const QTransform& pagePointToDevicePointMatrix,
                                     const PDFColorConvertor& convertor,
                                     QList<PDFRenderError>& errors) const
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex())
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    QPointF snappedPoint = m_pickTool->getSnappedPoint();
    QPointF mousePoint = pagePointToDevicePointMatrix.inverted().map(snappedPoint);

    if (isOrthogonalMode())
    {
        mousePoint = m_pickTool->getOrthogonalPoint(mousePoint);
    }

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: the preview must be color adjusted exactly the same way as the created
    // annotation will be, otherwise it would change its color right after it is created
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    QBrush brush = annotationConvertor.convert(getAnnotationFillBrush(style), false, false);
    pen.setWidthF(style.penWidth);
    painter->setPen(qMove(pen));
    painter->setBrush(qMove(brush));
    painter->setRenderHint(QPainter::Antialiasing);

    switch (m_type)
    {
        case Type::Line:
        case Type::PolyLine:
        {
            for (size_t i = 1; i < points.size(); ++i)
            {
                painter->drawLine(points[i - 1], points[i]);
            }
            painter->drawLine(points.back(), mousePoint);
            break;
        }

        case Type::Polygon:
        {
            QPainterPath path;
            path.moveTo(points.front());
            for (size_t i = 1; i < points.size(); ++i)
            {
                path.lineTo(points[i]);
            }
            path.lineTo(mousePoint);
            path.closeSubpath();

            painter->drawPath(path);
            break;
        }

        case Type::Rectangle:
        {
            QPointF startPoint = points.front();
            qreal x1 = qMin(startPoint.x(), mousePoint.x());
            qreal y1 = qMin(startPoint.y(), mousePoint.y());
            qreal x2 = qMax(startPoint.x(), mousePoint.x());
            qreal y2 = qMax(startPoint.y(), mousePoint.y());

            QRectF rect(x1, y1, x2 - x1, y2 - y1);
            painter->drawRect(rect);
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }
}

PDFCreateEllipseTool::PDFCreateEllipseTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr),
    m_styleManager(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setDrawSelectionRectangle(false);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCreateEllipseTool::onRectanglePicked);

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   getDefaultShapeStyle(),
                                                   PDFAnnotationStyleSettings::STYLE_SHAPE);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateEllipseTool::onStyleChanged);
}

void PDFCreateEllipseTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        // The style can be changed by another tool, which shares it
        m_styleManager->reloadStyle();
    }
}

void PDFCreateEllipseTool::onStyleChanged(const PDFAnnotationStyle& style)
{
    Q_UNUSED(style);
    requestRepaint();
}

void PDFCreateEllipseTool::drawPage(QPainter* painter,
                                    PDFInteger pageIndex,
                                    const PDFPrecompiledPage* compiledPage,
                                    PDFTextLayoutGetter& layoutGetter,
                                    const QTransform& pagePointToDevicePointMatrix,
                                    const PDFColorConvertor& convertor,
                                    QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex())
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    QPointF mousePoint = pagePointToDevicePointMatrix.inverted().map(m_pickTool->getSnappedPoint());

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    QBrush brush = annotationConvertor.convert(getAnnotationFillBrush(style), false, false);
    pen.setWidthF(style.penWidth);
    painter->setPen(qMove(pen));
    painter->setBrush(qMove(brush));
    painter->setRenderHint(QPainter::Antialiasing);

    QPointF point = points.front();
    qreal xMin = qMin(point.x(), mousePoint.x());
    qreal xMax = qMax(point.x(), mousePoint.x());
    qreal yMin = qMin(point.y(), mousePoint.y());
    qreal yMax = qMax(point.y(), mousePoint.y());
    qreal width = xMax - xMin;
    qreal height = yMax - yMin;

    if (!qFuzzyIsNull(width) && !qFuzzyIsNull(height))
    {
        QRectF rect(xMin, yMin, width, height);
        painter->drawEllipse(rect);
    }
}

void PDFCreateEllipseTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());

    QString author = PDFAuthorSettings::getAuthorName();
    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    const QColor fillColor = getAnnotationFillColor(style);
    PDFObjectReference annotation = modifier.getBuilder()->createAnnotationCircle(page, pageRectangle, style.penWidth, fillColor, style.strokeColor, author, QString(), QString());
    if (fillColor.isValid())
    {
        modifier.getBuilder()->setAnnotationFillOpacity(annotation, fillColor.alphaF());
    }
    modifier.getBuilder()->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    // The tool stays active for the next ellipse
    m_pickTool->resetTool();
}

PDFCreateFreehandCurveTool::PDFCreateFreehandCurveTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_styleManager(nullptr),
    m_pageIndex(-1)
{
    PDFAnnotationStyle defaultStyle;
    defaultStyle.strokeColor = Qt::red;
    defaultStyle.fillColor = QColor();
    defaultStyle.penWidth = 1.0;

    m_styleManager = new PDFAnnotationStyleManager(this,
                                                   defaultStyle,
                                                   PDFAnnotationStyleSettings::STYLE_FREEHAND);
    connect(m_styleManager, &PDFAnnotationStyleManager::styleChanged, this, &PDFCreateFreehandCurveTool::onStyleChanged);
}

void PDFCreateFreehandCurveTool::onStyleChanged()
{
    requestRepaint();
}

void PDFCreateFreehandCurveTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        // The style can be changed by another tool, which shares it
        m_styleManager->reloadStyle();
    }
}

void PDFCreateFreehandCurveTool::drawPage(QPainter* painter,
                                          PDFInteger pageIndex,
                                          const PDFPrecompiledPage* compiledPage,
                                          PDFTextLayoutGetter& layoutGetter,
                                          const QTransform& pagePointToDevicePointMatrix,
                                          const PDFColorConvertor& convertor,
                                          QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pageIndex || m_pickedPoints.empty())
    {
        return;
    }

    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);

    // Jakub Melka: see the comment in PDFCreateLineTypeTool::drawPage
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);

    const PDFAnnotationStyle& style = m_styleManager->getStyle();
    QPen pen = annotationConvertor.convert(QPen(style.strokeColor), false, false);
    pen.setWidthF(style.penWidth);
    painter->setRenderHint(QPainter::Antialiasing);

    // The preview is the Ink, which is created: the same points, the same smooth
    // stroke with round ends and joins (PDFInkAnnotation::draw)
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(qMove(pen));
    painter->setBrush(Qt::NoBrush);

    // The repaints of the widget without a new position of the mouse (other pages,
    // scrolling, the cursor) reuse the stroke; the size of a pixel comes from the
    // matrix of the page (the same as of its snapshot - the result is the same)
    const PDFReal pixelSize = getPixelSize(pagePointToDevicePointMatrix);
    if (m_previewPointCount != m_pickedPoints.size() || m_previewPixelSize != pixelSize)
    {
        m_previewPath = PDFGeometryUtils::createSmoothCurve(getStrokePoints(pixelSize));
        m_previewPointCount = m_pickedPoints.size();
        m_previewPixelSize = pixelSize;
    }
    painter->drawPath(m_previewPath);
}

void PDFCreateFreehandCurveTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        // Try to perform pick point
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex != -1 &&    // We have picked some point on page
                (m_pageIndex == -1 || m_pageIndex == pageIndex)) // We are under current page
        {
            m_pageIndex = pageIndex;
            m_pickedPoints.push_back(pagePoint);
        }
    }
    else if (event->button() == Qt::RightButton)
    {
        resetTool();
    }

    requestRepaint();
}

void PDFCreateFreehandCurveTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        // Try to perform pick point
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex != -1 &&    // We have picked some point on page
                (m_pageIndex == pageIndex)) // We are under current page
        {
            m_pageIndex = pageIndex;
            m_pickedPoints.push_back(pagePoint);

            // The Ink needs a stroke of two points at least, which leaves the drag
            // distance - a click (also with the jitter of the hand) creates nothing
            // (owner 2026-10-25)
            const PDFReal pixelSize = getPixelSize();
            const std::vector<QPointF> strokePoints = getStrokePoints(pixelSize);
            if (!isClickStroke(strokePoints, pixelSize))
            {
                PDFDocumentModifier modifier(getDocument());

                QPolygonF polygon;
                for (const QPointF& point : strokePoints)
                {
                    polygon << point;
                }

                QString author = PDFAuthorSettings::getAuthorName();
                PDFObjectReference page = getDocument()->getCatalog()->getPage(m_pageIndex)->getPageReference();
                const PDFAnnotationStyle& style = m_styleManager->getStyle();
                // A freehand scribble is an Ink annotation (one stroke)
                modifier.getBuilder()->createAnnotationInk(page, polygon, style.penWidth, style.strokeColor, author, QString(), QString());
                modifier.markAnnotationsChanged();

                if (modifier.finalize())
                {
                    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
                }
            }
        }

        resetTool();
    }

    requestRepaint();
}

void PDFCreateFreehandCurveTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();

    if (event->buttons() & Qt::LeftButton && m_pageIndex != -1)
    {
        // Try to add point to the path
        QPointF pagePoint;
        PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
        if (pageIndex == m_pageIndex)
        {
            m_pickedPoints.push_back(pagePoint);
        }

        requestRepaint();
    }
}

void PDFCreateFreehandCurveTool::resetTool()
{
    m_pageIndex = -1;
    m_pickedPoints.clear();
    m_previewPath = QPainterPath();
    m_previewPointCount = 0;
    m_previewPixelSize = 0.0;
}

std::vector<QPointF> PDFCreateFreehandCurveTool::getStrokePoints(PDFReal pixelSize) const
{
    // The mouse gives whole pixels: a smooth curve through every position has a
    // small arc at every step of a slow movement
    return PDFGeometryUtils::simplifyHandDrawnPolyline(m_pickedPoints, pixelSize);
}

bool PDFCreateFreehandCurveTool::isClickStroke(const std::vector<QPointF>& strokePoints, PDFReal pixelSize) const
{
    if (strokePoints.size() < 2)
    {
        return true;
    }

    // Without the size of a pixel (no snapshot of the page) only the count decides
    if (!(pixelSize > 0.0) || !std::isfinite(pixelSize))
    {
        return false;
    }

    const PDFReal dragDistance = QApplication::startDragDistance() * pixelSize;
    for (const QPointF& point : strokePoints)
    {
        if (QLineF(strokePoints.front(), point).length() >= dragDistance)
        {
            return false;
        }
    }
    return true;
}

PDFReal PDFCreateFreehandCurveTool::getPixelSize() const
{
    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    if (const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(m_pageIndex))
    {
        return getPixelSize(item->pageToDeviceMatrix);
    }
    return 0.0;
}

PDFReal PDFCreateFreehandCurveTool::getPixelSize(const QTransform& pagePointToDevicePointMatrix)
{
    const PDFReal scale = std::sqrt(std::abs(pagePointToDevicePointMatrix.determinant()));
    return (std::isfinite(scale) && scale > 0.0) ? 1.0 / scale : 0.0;
}

PDFCreateStampTool::PDFCreateStampTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_pageIndex(-1),
    m_toolManager(toolManager),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFCreateStampTool::onPointPicked);

    m_stampAnnotation.setStrokingOpacity(0.5);
    m_stampAnnotation.setFillingOpacity(0.5);
}

void PDFCreateStampTool::drawPage(QPainter* painter,
                                  PDFInteger pageIndex,
                                  const PDFPrecompiledPage* compiledPage,
                                  PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const PDFColorConvertor& convertor,
                                  QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(pagePointToDevicePointMatrix);
    Q_UNUSED(errors);

    if (pageIndex != m_pageIndex)
    {
        return;
    }

    const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
    QRectF rectangle = m_stampAnnotation.getRectangle();
    QTransform matrix = getProxy()->getAnnotationManager()->prepareTransformations(pagePointToDevicePointMatrix, painter->device(), m_stampAnnotation.getFlags(), page, rectangle);
    painter->setWorldTransform(getUprightTransform(page, m_stampAnnotation.getRectangle().topLeft()) * matrix, true);

    AnnotationDrawParameters parameters;
    parameters.painter = painter;
    parameters.annotation = const_cast<PDFStampAnnotation*>(&m_stampAnnotation);
    parameters.key.first = PDFAppeareanceStreams::Appearance::Normal;
    parameters.colorConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), parameters.colorConvertor);

    m_stampAnnotation.draw(parameters);
}

void PDFCreateStampTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mouseMoveEvent(widget, event);

    // Try to add point to the path
    QPointF pagePoint;
    m_pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);
    if (m_pageIndex != -1)
    {
        m_stampAnnotation.setRectangle(QRectF(pagePoint, QSizeF(0, 0)));
    }
}

QTransform PDFCreateStampTool::getUprightTransform(const PDFPage* page, const QPointF& point)
{
    qreal angle = 0.0;
    switch (page->getPageRotation())
    {
        case PageRotation::Rotate90:
            angle = 90.0;
            break;
        case PageRotation::Rotate180:
            angle = 180.0;
            break;
        case PageRotation::Rotate270:
            angle = 270.0;
            break;
        default:
            return QTransform();
    }
    return QTransform().translate(point.x(), point.y()).rotate(angle).translate(-point.x(), -point.y());
}

void PDFCreateStampTool::setStamp(Stamp stamp)
{
    const int value = static_cast<int>(stamp);
    if (value >= static_cast<int>(Stamp::Approved) && value <= static_cast<int>(Stamp::TopSecret))
    {
        m_stampAnnotation.setStamp(stamp);
        requestRepaint();
    }
}

void PDFCreateStampTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    if (!getDocument() || !getDocument()->getCatalog()->getPage(pageIndex))
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());

    QString author = PDFAuthorSettings::getAuthorName();
    PDFObjectReference page = getDocument()->getCatalog()->getPage(pageIndex)->getPageReference();
    const PDFObjectReference annotation = modifier.getBuilder()->createAnnotationStamp(page, QRectF(pagePoint, QSizeF(0, 0)), m_stampAnnotation.getStamp(), author, QString(), QString());
    const QTransform uprightTransform = getUprightTransform(getDocument()->getCatalog()->getPage(pageIndex), pagePoint);
    if (!uprightTransform.isIdentity())
    {
        PDFAnnotationManipulator::transformAnnotation(modifier.getBuilder(), annotation, uprightTransform);
    }
    modifier.markAnnotationsChanged();

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    // The tool stays active for the next stamp
    m_pickTool->resetTool();
}

PDFDeleteAnnotationTool::PDFDeleteAnnotationTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QObject* parent) :
    BaseClass(proxy, parent),
    m_toolManager(toolManager),
    m_selectionPageIndex(-1),
    m_currentPageIndex(-1),
    m_isCursorOverAnnotation(false)
{
}

void PDFDeleteAnnotationTool::drawPage(QPainter* painter,
                                       PDFInteger pageIndex,
                                       const PDFPrecompiledPage* compiledPage,
                                       PDFTextLayoutGetter& layoutGetter,
                                       const QTransform& pagePointToDevicePointMatrix,
                                       const PDFColorConvertor& convertor,
                                       QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    const std::vector<AnnotationInfo> markedAnnotations = getMarkedAnnotations();

    painter->save();
    painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix), true);
    painter->setRenderHint(QPainter::Antialiasing);

    // Mark the annotations, which will be deleted
    // Jakub Melka: these are just UI markers, not a preview of an annotation,
    // so the colors are adjusted always (the same way as the selection
    // rectangle of the pick tool, see PDFPickTool::getSelectionRectangleColor).
    QColor markColor = convertor.convert(QColor(Qt::red), false, true);
    QPen markPen(markColor);
    markPen.setWidthF(0.0);
    markPen.setCosmetic(true);

    QColor fillColor = markColor;
    fillColor.setAlphaF(0.2f);

    painter->setPen(markPen);
    painter->setBrush(QBrush(fillColor));

    for (const AnnotationInfo& annotationInfo : markedAnnotations)
    {
        if (annotationInfo.pageIndex == pageIndex)
        {
            painter->drawRect(annotationInfo.rectangle);
        }
    }

    // Draw the selection rectangle
    const QRectF selectionRectangle = getSelectionRectangle();
    if (selectionRectangle.isValid() && m_selectionPageIndex == pageIndex)
    {
        QPen selectionPen(convertor.convert(QColor(Qt::blue), false, true));
        selectionPen.setCosmetic(true);
        selectionPen.setStyle(Qt::DashLine);
        painter->setPen(selectionPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(selectionRectangle);
    }

    painter->restore();
}

void PDFDeleteAnnotationTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);

        if (pageIndex != -1)
        {
            m_selectionPageIndex = pageIndex;
            m_selectionStartPoint = pagePoint;
            m_currentPageIndex = pageIndex;
            m_currentPagePoint = pagePoint;
            event->accept();
        }
        else
        {
            resetTool();
        }

        requestRepaint();
    }
}

void PDFDeleteAnnotationTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton && m_selectionPageIndex != -1)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);

        std::vector<AnnotationInfo> markedAnnotations;
        if (pageIndex == m_selectionPageIndex)
        {
            m_currentPagePoint = pagePoint;
            markedAnnotations = getMarkedAnnotations();
        }

        resetTool();
        event->accept();
        updateCursor();
        requestRepaint();

        // The change of the document is announced last, when the tool waits for the next annotation
        deleteAnnotations(markedAnnotations);
    }
}

void PDFDeleteAnnotationTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position(), &pagePoint);

    m_currentPageIndex = pageIndex;
    m_currentPagePoint = pagePoint;

    const std::vector<AnnotationInfo> markedAnnotations = getMarkedAnnotations();
    m_isCursorOverAnnotation = !markedAnnotations.empty();

    if (m_selectionPageIndex != -1)
    {
        event->accept();
    }

    updateCursor();
    requestRepaint();
}

void PDFDeleteAnnotationTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click on an annotation to delete it. Drag a rectangle to delete all annotations inside it."), 15000);
    }
    else
    {
        resetTool();
    }

    updateCursor();
}

std::vector<PDFDeleteAnnotationTool::AnnotationInfo> PDFDeleteAnnotationTool::getDeletableAnnotations(PDFInteger pageIndex) const
{
    std::vector<AnnotationInfo> result;

    const PDFDocument* document = getDocument();
    PDFWidget* widget = getProxy()->getWidget();

    if (pageIndex == -1 || !document || !widget)
    {
        return result;
    }

    PDFWidgetAnnotationManager* annotationManager = widget->getAnnotationManager();
    if (!annotationManager)
    {
        return result;
    }

    const PDFPage* page = document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return result;
    }

    const PDFAnnotationManager::PageAnnotations& pageAnnotations = annotationManager->getPageAnnotations(pageIndex);
    for (const PDFAnnotationManager::PageAnnotation& pageAnnotation : pageAnnotations.annotations)
    {
        const PDFAnnotation* annotation = pageAnnotation.annotation.get();

        // Popup annotations and replies are not deleted directly - they are
        // deleted together with the annotation, which owns them.
        if (!annotation || annotation->isReplyTo() || annotation->getType() == AnnotationType::Popup)
        {
            continue;
        }

        // Use the same permissions and visibility checks as the Delete shortcut.
        if (!annotationManager->canDeleteAnnotation(pageAnnotation))
        {
            continue;
        }

        AnnotationInfo annotationInfo;
        annotationInfo.pageIndex = pageIndex;
        annotationInfo.pageReference = page->getPageReference();
        annotationInfo.annotationReference = annotation->getSelfReference();
        annotationInfo.rectangle = annotation->getRectangle().normalized();

        if (annotationInfo.annotationReference.isValid() && annotationInfo.rectangle.isValid())
        {
            result.push_back(annotationInfo);
        }
    }

    return result;
}

std::vector<PDFDeleteAnnotationTool::AnnotationInfo> PDFDeleteAnnotationTool::getMarkedAnnotations() const
{
    std::vector<AnnotationInfo> result;

    const PDFInteger pageIndex = (m_selectionPageIndex != -1) ? m_selectionPageIndex : m_currentPageIndex;
    if (pageIndex == -1)
    {
        return result;
    }

    const QRectF selectionRectangle = getSelectionRectangle();

    for (const AnnotationInfo& annotationInfo : getDeletableAnnotations(pageIndex))
    {
        const bool isMarked = selectionRectangle.isValid() ? selectionRectangle.intersects(annotationInfo.rectangle)
                                                           : annotationInfo.rectangle.contains(m_currentPagePoint);

        if (isMarked)
        {
            result.push_back(annotationInfo);
        }
    }

    return result;
}

void PDFDeleteAnnotationTool::deleteAnnotations(const std::vector<AnnotationInfo>& annotations)
{
    if (annotations.empty())
    {
        return;
    }

    PDFDocumentModifier modifier(getDocument());
    modifier.markAnnotationsChanged();

    for (const AnnotationInfo& annotationInfo : annotations)
    {
        modifier.getBuilder()->removeAnnotation(annotationInfo.pageReference, annotationInfo.annotationReference);
    }

    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

QRectF PDFDeleteAnnotationTool::getSelectionRectangle() const
{
    if (m_selectionPageIndex == -1 || m_currentPageIndex != m_selectionPageIndex)
    {
        return QRectF();
    }

    const QRectF rectangle = QRectF(m_selectionStartPoint, m_currentPagePoint).normalized();

    // A very small rectangle means, that the user just clicked on an annotation.
    // In that case we do not use the rectangle selection at all, because a click
    // must delete the annotation under the cursor, even if the annotation is
    // larger than the (almost empty) rectangle.
    const qreal minimalSize = 2.0;
    if (rectangle.width() < minimalSize && rectangle.height() < minimalSize)
    {
        return QRectF();
    }

    return rectangle;
}

void PDFDeleteAnnotationTool::resetTool()
{
    m_selectionPageIndex = -1;
    m_selectionStartPoint = QPointF();
    m_currentPageIndex = -1;
    m_currentPagePoint = QPointF();
    m_isCursorOverAnnotation = false;
}

void PDFDeleteAnnotationTool::updateCursor()
{
    if (isActive())
    {
        setCursor(QCursor(m_isCursorOverAnnotation ? Qt::PointingHandCursor : Qt::ArrowCursor));
    }
}

} // namespace pdf

#include "moc_pdfadvancedtools.cpp"
