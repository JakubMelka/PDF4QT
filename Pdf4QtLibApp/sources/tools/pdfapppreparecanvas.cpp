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

#include "pdfapppreparecanvas.h"
#include "pdfapplocale.h"
#include "pdfappocrannouncer.h"
#include "pdfappocrkeys.h"
#include "pdfapptoolgui_preparescans.h"
#include "pdfdocument.h"
#include "pdfocrcanvasimages.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrpagepreparer.h"
#include "pdfpage.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfwidgetstyle.h"

#include <QAccessible>
#include <QAccessibleWidget>
#include <QCoreApplication>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStackedLayout>
#include <QStyle>
#include <QWheelEvent>
#include <QtMath>

#include <cmath>
#include <vector>

namespace pdf
{

/// The geometry and the pictures of the page view
class PDFAppPreparePageCanvasHelper
{
public:
    PDFAppPreparePageCanvasHelper() = delete;

    using Part = PDFAppPreparePageCanvas::Part;

    /// The most grid lines drawn per direction (a grid finer than the screen is not drawn)
    static constexpr int MAXIMUM_GRID_LINES = 1000;
    static constexpr qreal MINIMUM_GRID_PIXELS = 4.0;

    /// The width of the lines of the crop and of the split
    static constexpr qreal BOX_WIDTH = 2.0;

    static bool isSplit(const PDFScanPreparationPageSettings& settings) { return settings.splitMode != PDFScanPreparationPageSettings::SplitMode::None; }
    static bool isCropPart(Part part) { return part != Part::None && part != Part::SplitLine; }

    /// The rectangle of a drag of a crop part from the rectangle at its start, bounded by the page and the smallest crop
    static QRectF getDraggedRect(Part part, const QRectF& start, const QPointF& delta, const QRectF& bounds);

    /// The chip of the size at the corner (the dark chip of the frames)
    static void paintChip(QPainter* painter, const QPointF& corner, const QString& text, Qt::LayoutDirection direction);
};

QRectF PDFAppPreparePageCanvasHelper::getDraggedRect(Part part, const QRectF& start, const QPointF& delta, const QRectF& bounds)
{
    const qreal minimum = qMin<qreal>(PDFScanPreparationSession::MINIMUM_CROP, qMin(bounds.width(), bounds.height()));
    QRectF rect = start;
    if (part == Part::Inside)
    {
        rect.translate(delta);
        const qreal left = qBound(bounds.left(), rect.left(), bounds.right() - rect.width());
        const qreal top = qBound(bounds.top(), rect.top(), bounds.bottom() - rect.height());
        rect.moveTopLeft(QPointF(left, top));
        return rect;
    }

    const bool movesLeft = part == Part::TopLeft || part == Part::Left || part == Part::BottomLeft;
    const bool movesRight = part == Part::TopRight || part == Part::Right || part == Part::BottomRight;
    const bool movesTop = part == Part::TopLeft || part == Part::Top || part == Part::TopRight;
    const bool movesBottom = part == Part::BottomLeft || part == Part::Bottom || part == Part::BottomRight;
    if (movesLeft)
    {
        rect.setLeft(qBound(bounds.left(), start.left() + delta.x(), start.right() - minimum));
    }
    if (movesRight)
    {
        rect.setRight(qBound(start.left() + minimum, start.right() + delta.x(), bounds.right()));
    }
    if (movesTop)
    {
        rect.setTop(qBound(bounds.top(), start.top() + delta.y(), start.bottom() - minimum));
    }
    if (movesBottom)
    {
        rect.setBottom(qBound(start.top() + minimum, start.bottom() + delta.y(), bounds.bottom()));
    }
    return rect;
}

void PDFAppPreparePageCanvasHelper::paintChip(QPainter* painter, const QPointF& corner, const QString& text, Qt::LayoutDirection direction)
{
    const QFont font = PDFThemeFonts::getFont(QFont::Medium, 12);
    const QSizeF size(PDFStylePainter::textWidth(text, font) + 16.0, 24.0);
    QPointF topLeft = corner;
    if (direction == Qt::RightToLeft)
    {
        topLeft.rx() -= size.width();
    }

    const QRectF chip(topLeft, size);
    PDFStylePainter::fill(painter, chip, PDFStylePainter::Radii(6), PDFThemeColors::BgScrim);
    PDFStylePainter::text(painter, chip, Qt::AlignCenter, text, font, PDFStylePainter::color(PDFThemeColors::IconOnAccent));
}

// -------------------------------------------------------------------------
// PDFAppPrepareCanvasHost
// -------------------------------------------------------------------------

PDFAppPrepareCanvasHost::PDFAppPrepareCanvasHost(QWidget* parent) :
    BaseClass(parent)
{
    m_stack = new QStackedLayout(this);
    m_stack->setContentsMargins(0, 0, 0, 0);
}

PDFAppPrepareCanvasHost::~PDFAppPrepareCanvasHost()
{

}

void PDFAppPrepareCanvasHost::setView(PDFAppPrepareViewKind kind, QWidget* view)
{
    const int index = int(kind);
    if (index < 0 || index >= VIEW_KIND_COUNT)
    {
        return;
    }

    QWidget* old = m_views[index].data();
    if (old == view)
    {
        return;
    }

    m_views[index] = view;
    if (old)
    {
        m_stack->removeWidget(old);
        PDFDeferredDeletion::retire(old);
    }
    if (view)
    {
        view->setParent(this);
        m_stack->addWidget(view);
    }

    // A current kind without a view falls back to the page; the view of the current kind is shown
    const PDFAppPrepareViewKind oldKind = m_currentKind;
    if (!hasView(m_currentKind))
    {
        m_currentKind = PDFAppPrepareViewKind::Page;
    }
    if (QWidget* current = getView(m_currentKind))
    {
        m_stack->setCurrentWidget(current);
    }

    QPointer<PDFAppPrepareCanvasHost> self(this);
    if (oldKind != m_currentKind)
    {
        Q_EMIT currentKindChanged();
    }
    if (self)
    {
        // The last statement
        Q_EMIT viewsChanged();
    }
}

QWidget* PDFAppPrepareCanvasHost::getView(PDFAppPrepareViewKind kind) const
{
    const int index = int(kind);
    return index >= 0 && index < VIEW_KIND_COUNT ? m_views[index].data() : nullptr;
}

bool PDFAppPrepareCanvasHost::setCurrentKind(PDFAppPrepareViewKind kind)
{
    QWidget* view = getView(kind);
    if (!view)
    {
        return false;
    }
    if (kind == m_currentKind)
    {
        return true;
    }

    m_currentKind = kind;
    m_stack->setCurrentWidget(view);

    // The last statement
    Q_EMIT currentKindChanged();
    return true;
}

QString PDFAppPrepareCanvasHost::getNoViewReason(PDFAppPrepareViewKind kind)
{
    switch (kind)
    {
        case PDFAppPrepareViewKind::Table:
            return tr("The table view is not available yet.");
        case PDFAppPrepareViewKind::Result:
            return tr("The result view is not available yet.");
        default:
            break;
    }
    return QString();
}

QString PDFAppPrepareCanvasHost::getViewName(PDFAppPrepareViewKind kind)
{
    switch (kind)
    {
        case PDFAppPrepareViewKind::Table:
            return tr("Table view");
        case PDFAppPrepareViewKind::Result:
            return tr("Result view");
        default:
            break;
    }
    return tr("Page view");
}

// -------------------------------------------------------------------------
// PDFAppPreparePageCanvas
// -------------------------------------------------------------------------

#if QT_CONFIG(accessibility)

/// The accessible interface of the page view: Qt's interface of the widget with a role and with the keys in the
/// description. It keeps no pointer beside the widget of Qt's interface
class PDFAppPrepareAccessibleCanvas : public QAccessibleWidgetV2
{
public:
    explicit PDFAppPrepareAccessibleCanvas(PDFAppPreparePageCanvas* canvas) :
        QAccessibleWidgetV2(canvas, QAccessible::Grouping)
    {

    }

    virtual QString text(QAccessible::Text type) const override
    {
        const QString text = QAccessibleWidgetV2::text(type);
        return type == QAccessible::Description && !text.isEmpty() ? PDFAppPreparePageCanvas::tr("%1. %2").arg(text, PDFAppPreparePageCanvas::getKeysText()) : text;
    }

    /// The factory of the interface (QAccessible::installFactory)
    static QAccessibleInterface* create(const QString& className, QObject* object)
    {
        if (className != QLatin1String(PDFAppPreparePageCanvas::staticMetaObject.className()))
        {
            return nullptr;
        }

        PDFAppPreparePageCanvas* canvas = qobject_cast<PDFAppPreparePageCanvas*>(object);
        return canvas ? new PDFAppPrepareAccessibleCanvas(canvas) : nullptr;
    }
};

/// The registration of the factory: installed once, removed when the library is unloaded while the application runs
class PDFAppPrepareAccessibleCanvasRegistration
{
public:
    PDFAppPrepareAccessibleCanvasRegistration()
    {
        QAccessible::installFactory(&PDFAppPrepareAccessibleCanvas::create);
    }

    ~PDFAppPrepareAccessibleCanvasRegistration()
    {
        if (QCoreApplication::instance())
        {
            QAccessible::removeFactory(&PDFAppPrepareAccessibleCanvas::create);
        }
    }

    PDFAppPrepareAccessibleCanvasRegistration(const PDFAppPrepareAccessibleCanvasRegistration&) = delete;
    PDFAppPrepareAccessibleCanvasRegistration& operator=(const PDFAppPrepareAccessibleCanvasRegistration&) = delete;
};

#endif  // QT_CONFIG(accessibility)

PDFAppPreparePageCanvas::PDFAppPreparePageCanvas(PDFAppToolGUIPrepareScans* gui, QWidget* parent) :
    BaseClass(parent),
    PDFRetirable(this),
    m_gui(gui),
    m_session(gui ? gui->getSession() : nullptr)
{
#if QT_CONFIG(accessibility)
    static PDFAppPrepareAccessibleCanvasRegistration registration;
    Q_UNUSED(registration);
#endif

    setObjectName(QStringLiteral("preparePageCanvas"));
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(160, 160);

    // The images of the page come from the canvas images of Recognize Text over a state of their own (children)
    m_imageState = new PDFOCRDocumentState(this);
    m_images = new PDFOCRCanvasImages(m_imageState, this);
    connect(m_images, &PDFOCRCanvasImages::imageReady, this, &PDFAppPreparePageCanvas::onImageReady);

    // B-1: the scroll bars of a zoomed page (children, hidden at Fit; plain connections)
    m_horizontalBar = new QScrollBar(Qt::Horizontal, this);
    m_horizontalBar->setObjectName(QStringLiteral("preparePageHorizontalScrollBar"));
    m_horizontalBar->hide();
    m_verticalBar = new QScrollBar(Qt::Vertical, this);
    m_verticalBar->setObjectName(QStringLiteral("preparePageVerticalScrollBar"));
    m_verticalBar->hide();
    connect(m_horizontalBar.data(), &QScrollBar::valueChanged, this, &PDFAppPreparePageCanvas::onScrolled);
    connect(m_verticalBar.data(), &QScrollBar::valueChanged, this, &PDFAppPreparePageCanvas::onScrolled);

    // The GUI and the session are outside of the subtree
    if (gui)
    {
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::currentPageChanged, this, &PDFAppPreparePageCanvas::onCurrentPageChanged);
        PDFDeferredDeletion::connect(gui, &PDFAppToolGUIPrepareScans::detectionStateChanged, this, &PDFAppPreparePageCanvas::onDetectionStateChanged);
    }
    if (PDFScanPreparationSession* session = m_session.data())
    {
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::revisionChanged, this, &PDFAppPreparePageCanvas::onRevisionChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pageChanged, this, &PDFAppPreparePageCanvas::onPageChanged);
        PDFDeferredDeletion::connect(session, &PDFScanPreparationSession::pagesChanged, this, &PDFAppPreparePageCanvas::onPagesChanged);
    }

    updateImageRevision();
    updateFromSession();
}

PDFAppPreparePageCanvas::~PDFAppPreparePageCanvas()
{

}

PDFScanPreparationSession* PDFAppPreparePageCanvas::getSession() const
{
    return PDFDeferredDeletion::isRetired(this) ? nullptr : m_session.data();
}

bool PDFAppPreparePageCanvas::isDetectionLocked() const
{
    // R13c-10: the ONE predicate of the GUI (a call of the session or the gap of a chain); without the GUI the session
    const PDFScanPreparationSession* session = getSession();
    return m_gui ? m_gui->isOwnRunActive() : (session && session->isDetecting());
}

PDFInteger PDFAppPreparePageCanvas::getShownPage() const
{
    return m_shownPage;
}

QRectF PDFAppPreparePageCanvas::getPageRect() const
{
    if (m_shownPage < 0)
    {
        return QRectF();
    }

    const QSizeF pageSize = getPageSize();
    const qreal scale = getScale();
    if (pageSize.isEmpty() || !(scale > 0.0))
    {
        return QRectF();
    }

    // Fit: centered in the view; a zoomed page is centered on an axis where it fits, else placed by its scroll bar
    const QSizeF size(pageSize.width() * scale, pageSize.height() * scale);
    const QRectF viewport = getViewportRect();
    const bool isScrolledX = !m_isFitPage && m_horizontalBar && !m_horizontalBar->isHidden();
    const bool isScrolledY = !m_isFitPage && m_verticalBar && !m_verticalBar->isHidden();
    const qreal left = isScrolledX ? viewport.left() + MARGIN - m_horizontalBar->value() : viewport.center().x() - size.width() * 0.5;
    const qreal top = isScrolledY ? viewport.top() + MARGIN - m_verticalBar->value() : viewport.center().y() - size.height() * 0.5;
    return QRectF(left, top, size.width(), size.height());
}

QRectF PDFAppPreparePageCanvas::getViewportRect() const
{
    QRectF viewport(rect());
    if (m_verticalBar && !m_verticalBar->isHidden())
    {
        if (layoutDirection() == Qt::RightToLeft)
        {
            viewport.setLeft(viewport.left() + m_verticalBar->width());
        }
        else
        {
            viewport.setRight(viewport.right() - m_verticalBar->width());
        }
    }
    if (m_horizontalBar && !m_horizontalBar->isHidden())
    {
        viewport.setBottom(viewport.bottom() - m_horizontalBar->height());
    }
    return viewport;
}

qreal PDFAppPreparePageCanvas::getScale() const
{
    const QSizeF pageSize = getPageSize();
    if (pageSize.isEmpty())
    {
        return 0.0;
    }
    if (!m_isFitPage)
    {
        return m_zoom * ACTUAL_DPI / 72.0;
    }

    // Fit: the whole page in the widget with MARGIN around (no scroll bar at Fit)
    const QRectF available = QRectF(rect()).adjusted(MARGIN, MARGIN, -MARGIN, -MARGIN);
    if (available.isEmpty())
    {
        return 0.0;
    }
    return qMin(available.width() / pageSize.width(), available.height() / pageSize.height());
}

qreal PDFAppPreparePageCanvas::getZoom() const
{
    return m_isFitPage ? getScale() * 72.0 / ACTUAL_DPI : m_zoom;
}

qreal PDFAppPreparePageCanvas::getMaximumZoom() const
{
    // Every size is bounded before it becomes an int (the ranges of the scroll bars)
    const QSizeF pageSize = getPageSize();
    const qreal side = pageSize.isEmpty() ? 0.0 : qMax(pageSize.width(), pageSize.height());
    if (!(side > 0.0))
    {
        return MAXIMUM_ZOOM;
    }
    return qMin(MAXIMUM_ZOOM, MAXIMUM_PAGE_PIXELS * 72.0 / (ACTUAL_DPI * side));
}

qreal PDFAppPreparePageCanvas::getMinimumZoom() const
{
    return qMin(MINIMUM_ZOOM, getMaximumZoom());
}

void PDFAppPreparePageCanvas::setZoom(qreal zoom)
{
    applyZoom(zoom, getViewportRect().center());
}

void PDFAppPreparePageCanvas::zoomIn()
{
    zoomAt(ZOOM_STEP, getViewportRect().center());
}

void PDFAppPreparePageCanvas::zoomOut()
{
    zoomAt(1.0 / ZOOM_STEP, getViewportRect().center());
}

void PDFAppPreparePageCanvas::zoomActualSize()
{
    setZoom(1.0);
}

void PDFAppPreparePageCanvas::zoomAt(qreal factor, const QPointF& widgetPosition)
{
    if (std::isfinite(factor) && factor > 0.0)
    {
        // The last call
        applyZoom(getZoom() * factor, widgetPosition);
    }
}

void PDFAppPreparePageCanvas::fitPage()
{
    const qreal oldZoom = getZoom();
    const bool wasFit = m_isFitPage;
    m_isFitPage = true;

    // The last call
    finishZoomChange(oldZoom, wasFit);
}

void PDFAppPreparePageCanvas::applyZoom(qreal zoom, const QPointF& anchor)
{
    const QSizeF pageSize = getPageSize();
    if (pageSize.isEmpty() || !std::isfinite(zoom) || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // The point of the page under the anchor before the change
    const qreal oldZoom = getZoom();
    const bool wasFit = m_isFitPage;
    const QTransform oldTransform = getPageToWidget();
    const QPointF pagePoint = oldTransform.isInvertible() ? oldTransform.inverted().map(anchor) : QPointF(pageSize.width() * 0.5, pageSize.height() * 0.5);

    m_zoom = qBound(getMinimumZoom(), zoom, getMaximumZoom());
    m_isFitPage = false;
    updateScrollBars();

    // The scroll bars put that point under the anchor again (as far as their ranges allow)
    const qreal scale = getScale();
    const QRectF viewport = getViewportRect();
    if (m_horizontalBar && !m_horizontalBar->isHidden())
    {
        m_horizontalBar->setValue(qRound(qBound(-1.0e9, viewport.left() + MARGIN + pagePoint.x() * scale - anchor.x(), 1.0e9)));
    }
    if (m_verticalBar && !m_verticalBar->isHidden())
    {
        m_verticalBar->setValue(qRound(qBound(-1.0e9, viewport.top() + MARGIN + pagePoint.y() * scale - anchor.y(), 1.0e9)));
    }

    // The last call
    finishZoomChange(oldZoom, wasFit);
}

void PDFAppPreparePageCanvas::finishZoomChange(qreal oldZoom, bool wasFit)
{
    updateScrollBars();
    update();
    requestImage();
    if (wasFit != m_isFitPage || !qFuzzyCompare(oldZoom, getZoom()))
    {
        // The last statement
        Q_EMIT zoomChanged();
    }
}

void PDFAppPreparePageCanvas::updateScrollBars()
{
    if (!m_horizontalBar || !m_verticalBar)
    {
        return;
    }

    // The values of the program change no picture by themselves (update below)
    const QSignalBlocker horizontalBlocker(m_horizontalBar.data());
    const QSignalBlocker verticalBlocker(m_verticalBar.data());
    const QSizeF pageSize = getPageSize();
    if (m_isFitPage || pageSize.isEmpty())
    {
        m_horizontalBar->hide();
        m_verticalBar->hide();
        m_horizontalBar->setValue(0);
        m_verticalBar->setValue(0);
        return;
    }

    // The zoomed page with its margins against the widget; a bar of one axis narrows the other one
    const int extent = style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, this);
    const qreal scale = getScale();
    const QSizeF content(pageSize.width() * scale + 2.0 * MARGIN, pageSize.height() * scale + 2.0 * MARGIN);
    bool isHorizontal = content.width() > width();
    bool isVertical = content.height() > height();
    if (isHorizontal && !isVertical)
    {
        isVertical = content.height() > height() - extent;
    }
    if (isVertical && !isHorizontal)
    {
        isHorizontal = content.width() > width() - extent;
    }

    const int viewportWidth = qMax(1, width() - (isVertical ? extent : 0));
    const int viewportHeight = qMax(1, height() - (isHorizontal ? extent : 0));
    const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
    m_horizontalBar->setRange(0, isHorizontal ? qMax(0, int(std::ceil(qMin(content.width() - viewportWidth, MAXIMUM_PAGE_PIXELS)))) : 0);
    m_horizontalBar->setPageStep(viewportWidth);
    m_horizontalBar->setSingleStep(20);
    m_horizontalBar->setGeometry(isRightToLeft && isVertical ? extent : 0, height() - extent, viewportWidth, extent);
    m_horizontalBar->setVisible(isHorizontal);
    m_verticalBar->setRange(0, isVertical ? qMax(0, int(std::ceil(qMin(content.height() - viewportHeight, MAXIMUM_PAGE_PIXELS)))) : 0);
    m_verticalBar->setPageStep(viewportHeight);
    m_verticalBar->setSingleStep(20);
    m_verticalBar->setGeometry(isRightToLeft ? 0 : width() - extent, 0, extent, viewportHeight);
    m_verticalBar->setVisible(isVertical);
}

QString PDFAppPreparePageCanvas::getZoomText() const
{
    return tr("%1 %").arg(PDFAppLocale::formatNumber(qint64(qRound64(getZoom() * 100.0))));
}

void PDFAppPreparePageCanvas::onScrolled()
{
    // A scroll moves the page under a drag too: the drag keeps its points of the page
    if (!PDFDeferredDeletion::isRetired(this))
    {
        update();
    }
}

QSizeF PDFAppPreparePageCanvas::getPageSize() const
{
    // The visible size of the session; without it the rotated crop box of the revision; at most a sane size
    QSizeF size = m_facts.visibleSize;
    if ((size.isEmpty() || !std::isfinite(size.width()) || !std::isfinite(size.height())) && m_gui)
    {
        const PDFOCRRevisionEnvironmentPointer& environment = m_gui->getEnvironment();
        const PDFDocument* document = environment ? environment->getDocument() : nullptr;
        const PDFPage* page = document && m_shownPage >= 0 ? document->getCatalog()->getPage(size_t(m_shownPage)) : nullptr;
        size = page ? QSizeF(PDFOCRPagePreparer::getRasterSize(page, 72.0)) : QSizeF();
    }
    if (size.isEmpty() || !std::isfinite(size.width()) || !std::isfinite(size.height()))
    {
        return QSizeF();
    }
    return size;
}

QTransform PDFAppPreparePageCanvas::getPageToWidget() const
{
    const QRectF pageRect = getPageRect();
    const QSizeF pageSize = getPageSize();
    if (pageRect.isEmpty() || pageSize.isEmpty())
    {
        return QTransform();
    }

    QTransform transform;
    transform.translate(pageRect.left(), pageRect.top());
    transform.scale(pageRect.width() / pageSize.width(), pageRect.height() / pageSize.height());
    return transform;
}

QRectF PDFAppPreparePageCanvas::getCropRect() const
{
    using Helper = PDFAppPreparePageCanvasHelper;
    const QSizeF pageSize = getPageSize();
    if (pageSize.isEmpty() || Helper::isSplit(m_shownSettings))
    {
        return QRectF();
    }

    // The candidate of a drag, a manual rectangle, the output rectangle of the session, else the whole page (the
    // handles of a new manual crop)
    if (m_shownSettings.cropMode == PDFScanPreparationPageSettings::CropMode::Manual && m_shownSettings.manualCrop.isValid())
    {
        return m_shownSettings.manualCrop;
    }
    if (m_facts.isCropped && m_facts.outputRects[0].isValid())
    {
        return m_facts.outputRects[0];
    }
    return QRectF(QPointF(0.0, 0.0), pageSize);
}

QRectF PDFAppPreparePageCanvas::getHandleRect(Part part, const QRectF& box) const
{
    QPointF center;
    switch (part)
    {
        case Part::TopLeft:
            center = box.topLeft();
            break;
        case Part::Top:
            center = QPointF(box.center().x(), box.top());
            break;
        case Part::TopRight:
            center = box.topRight();
            break;
        case Part::Right:
            center = QPointF(box.right(), box.center().y());
            break;
        case Part::BottomRight:
            center = box.bottomRight();
            break;
        case Part::Bottom:
            center = QPointF(box.center().x(), box.bottom());
            break;
        case Part::BottomLeft:
            center = box.bottomLeft();
            break;
        case Part::Left:
            center = QPointF(box.left(), box.center().y());
            break;
        default:
            return QRectF();
    }
    return QRectF(center.x() - HANDLE_SIZE * 0.5, center.y() - HANDLE_SIZE * 0.5, HANDLE_SIZE, HANDLE_SIZE);
}

PDFAppPreparePageCanvas::Part PDFAppPreparePageCanvas::getPartAt(const QPointF& position) const
{
    using Helper = PDFAppPreparePageCanvasHelper;
    const QTransform pageToWidget = getPageToWidget();
    const QSizeF pageSize = getPageSize();
    if (m_shownPage < 0 || pageSize.isEmpty())
    {
        return Part::None;
    }

    if (Helper::isSplit(m_shownSettings))
    {
        // The split line with the tolerance of the pointer
        const bool isVertical = m_shownSettings.splitMode == PDFScanPreparationPageSettings::SplitMode::SideBySide;
        const QPointF linePoint = pageToWidget.map(isVertical ? QPointF(m_shownSettings.splitPosition, 0.0) : QPointF(0.0, m_shownSettings.splitPosition));
        const QRectF pageRect = getPageRect();
        const qreal distance = isVertical ? std::abs(position.x() - linePoint.x()) : std::abs(position.y() - linePoint.y());
        const bool isInside = isVertical ? (position.y() >= pageRect.top() && position.y() <= pageRect.bottom())
                                         : (position.x() >= pageRect.left() && position.x() <= pageRect.right());
        return isInside && distance <= HIT_TOLERANCE + HANDLE_SIZE * 0.5 ? Part::SplitLine : Part::None;
    }

    const QRectF box = pageToWidget.mapRect(getCropRect());
    for (const Part part : { Part::TopLeft, Part::TopRight, Part::BottomRight, Part::BottomLeft, Part::Top, Part::Right, Part::Bottom, Part::Left })
    {
        if (getHandleRect(part, box).adjusted(-HIT_TOLERANCE, -HIT_TOLERANCE, HIT_TOLERANCE, HIT_TOLERANCE).contains(position))
        {
            return part;
        }
    }

    // The rectangle moves only when it is smaller than the page
    const QRectF wholePage(QPointF(0.0, 0.0), pageSize);
    return box.contains(position) && getCropRect() != wholePage ? Part::Inside : Part::None;
}

bool PDFAppPreparePageCanvas::cancelDrag()
{
    if (m_dragPart == Part::None)
    {
        return false;
    }

    // Nothing is written: the settings of the session are shown again
    m_dragPart = Part::None;
    m_shownSettings = m_settings;
    updateCursor(Part::None);
    update();
    updateAccessibility();
    return true;
}

bool PDFAppPreparePageCanvas::isImageAwaited() const
{
    return m_images && m_images->isRunning();
}

QString PDFAppPreparePageCanvas::getSizeText(const QSizeF& size)
{
    // "198 × 285 mm": whole millimeters (PDFAppLocale)
    const qint64 width = qRound64(size.width() / POINTS_PER_MILLIMETER);
    const qint64 height = qRound64(size.height() / POINTS_PER_MILLIMETER);
    return tr("%1 × %2 mm").arg(PDFAppLocale::formatNumber(width), PDFAppLocale::formatNumber(height));
}

double PDFAppPreparePageCanvas::getSteppedAngle(double angle, int steps)
{
    const double step = PDFScanPreparationSession::ANGLE_STEP;
    const double value = std::isfinite(angle) ? angle + double(steps) * step : double(steps) * step;
    return std::round(value / step) * step;
}

QString PDFAppPreparePageCanvas::getSizeChipText() const
{
    using Helper = PDFAppPreparePageCanvasHelper;
    if (m_shownPage < 0)
    {
        return QString();
    }

    // A split page: the first output page (frame -split "148 × 210 mm"); else the crop rectangle shown
    if (Helper::isSplit(m_shownSettings))
    {
        return m_facts.outputRects[0].isValid() ? getSizeText(m_facts.outputRects[0].size()) : QString();
    }
    const QRectF crop = getCropRect();
    return crop.isValid() ? getSizeText(crop.size()) : QString();
}

QString PDFAppPreparePageCanvas::getStateDescription() const
{
    using Helper = PDFAppPreparePageCanvasHelper;
    if (m_shownPage < 0)
    {
        return tr("No page");
    }

    const QLocale locale = PDFAppLocale::getUiLocale();
    QStringList parts;
    if (m_shownSettings.isDeskewOn)
    {
        parts << tr("straightened by %1°").arg(locale.toString(m_shownSettings.deskewAngle, 'f', 2));
    }
    else
    {
        parts << tr("not straightened");
    }

    if (Helper::isSplit(m_shownSettings))
    {
        const QString position = locale.toString(m_shownSettings.splitPosition / POINTS_PER_MILLIMETER, 'f', 0);
        parts << (m_shownSettings.splitMode == PDFScanPreparationPageSettings::SplitMode::SideBySide ? tr("split side by side at %1 mm").arg(position)
                                                                                                    : tr("split one above another at %1 mm").arg(position));
    }
    else
    {
        parts << tr("not split");
    }

    const QRectF crop = getCropRect();
    const bool isCropped = m_shownSettings.cropMode != PDFScanPreparationPageSettings::CropMode::None && crop.isValid();
    parts << (isCropped ? tr("cropped to %1").arg(getSizeText(crop.size())) : tr("not cropped"));
    return parts.join(QStringLiteral(" · "));
}

QString PDFAppPreparePageCanvas::getKeysText()
{
    return tr("Plus and minus zoom, 0 fits the page. The square brackets turn the page by a step, with Shift by ten steps. The arrow keys move a manual crop, with Shift they resize it. "
              "The split line has its field in the right panel.");
}

void PDFAppPreparePageCanvas::setRefusalText(const QString& text)
{
    if (m_refusalText == text)
    {
        return;
    }

    m_refusalText = text;

    // The status bar is not read by a screen reader (an empty text says nothing)
    if (PDFAppOcrAnnouncer* announcer = PDFAppOcrAnnouncer::get(this))
    {
        announcer->announce(text);
    }

    // The last statement
    Q_EMIT refusalChanged();
}

void PDFAppPreparePageCanvas::updateFromSession()
{
    const PDFScanPreparationSession* session = getSession();
    const PDFInteger page = m_gui ? m_gui->getCurrentPage() : -1;
    const bool isPageChanged = page != m_shownPage;
    m_shownPage = session && page >= 0 && page < session->getPageCount() ? page : -1;
    m_settings = m_shownPage >= 0 ? session->getPageSettings(m_shownPage) : PDFScanPreparationPageSettings();
    m_facts = m_shownPage >= 0 ? session->getPageFacts(m_shownPage) : PDFScanPreparationPageFacts();
    if (m_dragPart == Part::None)
    {
        m_shownSettings = m_settings;
    }

    // The zoom stays over another page; its size may differ (the scroll bars follow)
    updateScrollBars();
    if (isPageChanged)
    {
        requestImage();
    }
    update();
    updateAccessibility();
}

void PDFAppPreparePageCanvas::updateImageRevision()
{
    const PDFOCRRevisionEnvironmentPointer environment = m_gui ? m_gui->getEnvironment() : PDFOCRRevisionEnvironmentPointer();
    if (environment.get() == m_imageEnvironment)
    {
        return;
    }

    // The state of the images holds the revision of the tool (its revisionChanged drops the image of the old one)
    m_imageEnvironment = environment.get();
    m_requestedPage = -1;
    if (environment)
    {
        m_imageState->setRevision(environment, m_gui->getFacts());
    }
    else
    {
        m_images->cancel();
    }
}

void PDFAppPreparePageCanvas::requestImage()
{
    if (!m_images || PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    const QRectF pageRect = getPageRect();
    if (m_shownPage < 0 || pageRect.isEmpty() || m_imageState->getRevision() == 0 || m_shownPage >= m_imageState->getPageCount())
    {
        return;
    }

    // In the size the page is shown in (device pixels), at most MaximumImagePixels (a zoomed page larger than that is
    // drawn from the bounded image: the same size for every larger zoom, so no request per step); a request again only
    // for another page, revision or size
    const qreal ratio = devicePixelRatioF();
    double imageWidth = qMax(1.0, pageRect.width() * ratio);
    double imageHeight = qMax(1.0, pageRect.height() * ratio);
    const double maximumPixels = double(PDFOCRCanvasImages::MaximumImagePixels);
    if (imageWidth * imageHeight > maximumPixels)
    {
        const double shrink = std::sqrt(maximumPixels / (imageWidth * imageHeight));
        imageWidth *= shrink;
        imageHeight *= shrink;
    }
    const QSize size(qMax(1, int(std::floor(imageWidth))), qMax(1, int(std::floor(imageHeight))));
    if (m_requestedPage == m_shownPage && m_requestedRevision == m_imageState->getRevision() && m_requestedSize == size)
    {
        return;
    }

    PDFOCRCanvasImageRequest request;
    request.pageIndex = m_shownPage;
    request.kind = PDFOCRCanvasImageRequest::Kind::Original;
    request.maximumSize = size;
    if (m_images->request(request).isDone())
    {
        m_requestedPage = m_shownPage;
        m_requestedRevision = m_imageState->getRevision();
        m_requestedSize = size;
    }
}

const PDFOCRCanvasImage* PDFAppPreparePageCanvas::getShownImage() const
{
    const PDFOCRCanvasImage& image = m_images->getImage();
    const bool isShown = image.outcome.isDone() && !image.image.isNull() && image.request.pageIndex == m_shownPage && m_imageState->isCurrentRevision(image.revision);
    return isShown ? &image : nullptr;
}

void PDFAppPreparePageCanvas::updateAccessibility()
{
    const QString name = m_shownPage >= 0 && m_session ? tr("Page %1 of %2").arg(PDFAppLocale::formatNumber(m_shownPage + 1), PDFAppLocale::formatNumber(m_session->getPageCount()))
                                                       : tr("No page");
    const QString description = getStateDescription();
    if (accessibleName() != name)
    {
        setAccessibleName(name);
    }
    if (accessibleDescription() != description)
    {
        setAccessibleDescription(description);
        if (QAccessible::isActive())
        {
            QAccessibleEvent event(this, QAccessible::DescriptionChanged);
            QAccessible::updateAccessibility(&event);
        }
    }
}

PDFScanPreparationPageSettings PDFAppPreparePageCanvas::getDraggedSettings(const QPointF& pagePoint) const
{
    using Helper = PDFAppPreparePageCanvasHelper;
    PDFScanPreparationPageSettings settings = m_dragStartSettings;
    const QPointF delta = pagePoint - m_dragStart;
    if (m_dragPart == Part::SplitLine)
    {
        const bool isVertical = settings.splitMode == PDFScanPreparationPageSettings::SplitMode::SideBySide;
        settings.splitPosition = m_dragStartSettings.splitPosition + (isVertical ? delta.x() : delta.y());
        settings.isSplitEdited = true;
        return settings;
    }

    if (Helper::isCropPart(m_dragPart))
    {
        // A drag of the crop makes it manual (the session refuses Manual for a split page and says why)
        const QRectF bounds(QPointF(0.0, 0.0), getPageSize());
        settings.cropMode = PDFScanPreparationPageSettings::CropMode::Manual;
        settings.manualCrop = Helper::getDraggedRect(m_dragPart, m_dragStartCrop, delta, bounds);
        settings.isCropEdited = true;
    }
    return settings;
}

void PDFAppPreparePageCanvas::commitSettings(const PDFScanPreparationPageSettings& settings)
{
    PDFScanPreparationSession* session = getSession();
    if (!session || m_shownPage < 0)
    {
        return;
    }

    // One undo step of the session; its pageChanged shows the settings it took. A refused value snaps back.
    QPointer<PDFAppPreparePageCanvas> self(this);
    const PDFInteger page = m_shownPage;
    const PDFOCRPartOutcome outcome = session->setPageSettings(page, settings);
    if (!self || !getSession())
    {
        return;
    }

    if (!outcome.isDone())
    {
        m_settings = session->getPageSettings(page);
        m_shownSettings = m_settings;
        update();
        updateAccessibility();

        // The last statement
        setRefusalText(outcome.reason);
        return;
    }

    // The last statement
    setRefusalText(QString());
}

void PDFAppPreparePageCanvas::updateCursor(Part part)
{
    switch (part)
    {
        case Part::TopLeft:
        case Part::BottomRight:
            setCursor(Qt::SizeFDiagCursor);
            break;
        case Part::TopRight:
        case Part::BottomLeft:
            setCursor(Qt::SizeBDiagCursor);
            break;
        case Part::Top:
        case Part::Bottom:
            setCursor(Qt::SizeVerCursor);
            break;
        case Part::Left:
        case Part::Right:
            setCursor(Qt::SizeHorCursor);
            break;
        case Part::Inside:
            setCursor(Qt::SizeAllCursor);
            break;
        case Part::SplitLine:
            setCursor(m_shownSettings.splitMode == PDFScanPreparationPageSettings::SplitMode::SideBySide ? Qt::SplitHCursor : Qt::SplitVCursor);
            break;
        case Part::None:
            unsetCursor();
            break;
    }
}

void PDFAppPreparePageCanvas::onRevisionChanged()
{
    if (PDFDeferredDeletion::isRetired(this))
    {
        return;
    }

    // Nothing of the old revision is written: a drag ends without a write; B-1: the page fits again
    cancelDrag();
    const qreal oldZoom = getZoom();
    const bool wasFit = m_isFitPage;
    m_isFitPage = true;
    updateImageRevision();
    m_requestedPage = -1;
    updateFromSession();

    // The last call
    finishZoomChange(oldZoom, wasFit);
}

void PDFAppPreparePageCanvas::onPageChanged(qint64 pageIndex)
{
    if (!PDFDeferredDeletion::isRetired(this) && pageIndex == m_shownPage)
    {
        updateFromSession();
    }
}

void PDFAppPreparePageCanvas::onPagesChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        updateFromSession();
    }
}

void PDFAppPreparePageCanvas::onCurrentPageChanged()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        cancelDrag();
        updateFromSession();

        // The last call
        setRefusalText(QString());
    }
}

void PDFAppPreparePageCanvas::onDetectionStateChanged()
{
    // A detection changes the pages under a drag: the drag ends without a write (R13c-10: the one predicate)
    if (getSession() && isDetectionLocked())
    {
        cancelDrag();
    }
}

void PDFAppPreparePageCanvas::onImageReady()
{
    if (!PDFDeferredDeletion::isRetired(this))
    {
        update();
        updateAccessibility();
    }
}

void PDFAppPreparePageCanvas::retire()
{
    // Nothing waits: the image work is superseded, the drag ends without a write
    if (m_images)
    {
        m_images->cancel();
    }
    m_dragPart = Part::None;
}

void PDFAppPreparePageCanvas::resizeEvent(QResizeEvent* event)
{
    BaseClass::resizeEvent(event);
    updateScrollBars();
    requestImage();
}

bool PDFAppPreparePageCanvas::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange)
    {
        requestImage();
    }
    else if (event->type() == QEvent::WindowDeactivate)
    {
        // R13c-7: a release given to another window never comes - the drag ends without a write
        cancelDrag();
    }
    return BaseClass::event(event);
}

void PDFAppPreparePageCanvas::focusOutEvent(QFocusEvent* event)
{
    // R13c-7: a dialog or another widget took the focus during a drag - it ends without a write
    cancelDrag();
    BaseClass::focusOutEvent(event);
}

void PDFAppPreparePageCanvas::wheelEvent(QWheelEvent* event)
{
    const QPoint angle = event->angleDelta();
    if (event->modifiers().testFlag(Qt::ControlModifier))
    {
        // Ctrl+wheel zooms at the pointer (a step of ZOOM_STEP per notch of 120)
        event->accept();
        if (angle.y() != 0)
        {
            // The last call
            zoomAt(std::pow(ZOOM_STEP, qBound(-10.0, double(angle.y()) / 120.0, 10.0)), event->position());
        }
        return;
    }

    // The wheel scrolls a page larger than the view (Shift: sideways); otherwise the event goes on
    const bool isSideways = event->modifiers().testFlag(Qt::ShiftModifier) || (angle.y() == 0 && angle.x() != 0);
    QScrollBar* bar = isSideways ? m_horizontalBar.data() : m_verticalBar.data();
    const int delta = isSideways ? (angle.x() != 0 ? angle.x() : angle.y()) : angle.y();
    if (bar && !bar->isHidden() && delta != 0)
    {
        event->accept();
        bar->setValue(bar->value() - delta);
        return;
    }
    BaseClass::wheelEvent(event);
}

void PDFAppPreparePageCanvas::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    using Helper = PDFAppPreparePageCanvasHelper;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    PDFStylePainter::fillRect(&painter, QRectF(rect()), PDFThemeColors::BgCanvas);

    const QRectF pageRect = getPageRect();
    const QSizeF pageSize = getPageSize();
    if (pageRect.isEmpty() || pageSize.isEmpty())
    {
        return;
    }

    // The page ends before the scroll bars: nothing of it lies below them
    painter.setClipRect(getViewportRect());

    const QTransform pageToWidget = getPageToWidget();
    const Qt::LayoutDirection direction = layoutDirection();

    // The page turned by the applied angle (the content is rotated by the opposite angle)
    {
        PDFPainterStateGuard guard(&painter);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (m_shownSettings.isDeskewOn && std::isfinite(m_shownSettings.deskewAngle) && m_shownSettings.deskewAngle != 0.0)
        {
            painter.translate(pageRect.center());
            painter.rotate(-m_shownSettings.deskewAngle);
            painter.translate(-pageRect.center());
        }

        if (const PDFOCRCanvasImage* image = getShownImage())
        {
            painter.drawImage(pageRect, image->image);
        }
        else
        {
            PDFStylePainter::fill(&painter, pageRect, PDFStylePainter::Radii(0), PDFThemeColors::ReadingPaperPage);
        }
        PDFStylePainter::strokeInside(&painter, pageRect, PDFStylePainter::Radii(0), PDFThemeColors::BorderDefault);
    }

    // The grid of the defaults (frame -grid): dashed, at most MAXIMUM_GRID_LINES lines per direction
    const PDFScanPreparationSession* session = getSession();
    const PDFScanPreparationDefaults defaults = session ? session->getDefaults() : PDFScanPreparationDefaults();
    const qreal scale = pageRect.width() / pageSize.width();
    if (defaults.isGridShown && std::isfinite(defaults.gridSpacing) && defaults.gridSpacing > 0.0 && defaults.gridSpacing * scale >= Helper::MINIMUM_GRID_PIXELS)
    {
        PDFPainterStateGuard guard(&painter);
        painter.setClipRect(pageRect, Qt::IntersectClip);
        painter.setPen(QPen(PDFStylePainter::color(PDFThemeColors::BorderStrong), 1.0, Qt::DashLine));
        int lines = 0;
        for (double x = defaults.gridSpacing; x < pageSize.width() && lines < Helper::MAXIMUM_GRID_LINES; x += defaults.gridSpacing, ++lines)
        {
            painter.drawLine(pageToWidget.map(QLineF(x, 0.0, x, pageSize.height())));
        }
        lines = 0;
        for (double y = defaults.gridSpacing; y < pageSize.height() && lines < Helper::MAXIMUM_GRID_LINES; y += defaults.gridSpacing, ++lines)
        {
            painter.drawLine(pageToWidget.map(QLineF(0.0, y, pageSize.width(), y)));
        }
    }

    const QColor cropColor = PDFStylePainter::color(PDFThemeColors::AccentGreenBorderStrong);
    if (Helper::isSplit(m_shownSettings))
    {
        // The output pages of the split, the gutter band with the dashed line (frame -split)
        std::vector<QRectF> outputs;
        for (int i = 0; i < m_facts.outputPageCount && i < 2; ++i)
        {
            if (m_facts.outputRects[i].isValid())
            {
                outputs.push_back(pageToWidget.mapRect(m_facts.outputRects[i]));
            }
        }
        if (!outputs.empty() && m_facts.isCropped)
        {
            QPainterPath dimmed;
            dimmed.addRect(pageRect);
            for (const QRectF& output : outputs)
            {
                QPainterPath inner;
                inner.addRect(output);
                dimmed = dimmed.subtracted(inner);
            }
            painter.fillPath(dimmed, PDFStylePainter::color(PDFThemeColors::BgScrim));
        }
        for (const QRectF& output : outputs)
        {
            PDFPainterStateGuard guard(&painter);
            painter.setPen(QPen(cropColor, Helper::BOX_WIDTH));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(output);
        }

        const bool isVertical = m_shownSettings.splitMode == PDFScanPreparationPageSettings::SplitMode::SideBySide;
        const double position = m_shownSettings.splitPosition;
        const double gutter = std::isfinite(m_shownSettings.gutterWidth) ? qMax(0.0, m_shownSettings.gutterWidth) : 0.0;
        if (std::isfinite(position))
        {
            PDFPainterStateGuard guard(&painter);
            painter.setClipRect(pageRect, Qt::IntersectClip);
            const QRectF band = isVertical ? QRectF(position - gutter * 0.5, 0.0, gutter, pageSize.height()) : QRectF(0.0, position - gutter * 0.5, pageSize.width(), gutter);
            if (gutter > 0.0)
            {
                painter.fillRect(pageToWidget.mapRect(band), PDFStylePainter::color(PDFThemeColors::AccentAmberBg));
            }
            const QLineF line = isVertical ? QLineF(position, 0.0, position, pageSize.height()) : QLineF(0.0, position, pageSize.width(), position);
            painter.setPen(QPen(PDFStylePainter::color(PDFThemeColors::AccentAmberBorderStrong), Helper::BOX_WIDTH, Qt::DashLine));
            painter.drawLine(pageToWidget.map(line));
        }
    }
    else
    {
        // The crop rectangle with its 8 handles; the outside darkened when the page is cropped
        const QRectF crop = getCropRect();
        const QRectF box = pageToWidget.mapRect(crop);
        const bool isCropped = crop != QRectF(QPointF(0.0, 0.0), pageSize);
        if (isCropped)
        {
            QPainterPath dimmed;
            dimmed.addRect(pageRect);
            QPainterPath inner;
            inner.addRect(box);
            painter.fillPath(dimmed.subtracted(inner), PDFStylePainter::color(PDFThemeColors::BgScrim));
        }
        {
            PDFPainterStateGuard guard(&painter);
            painter.setPen(QPen(cropColor, Helper::BOX_WIDTH));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(box);
        }
        for (const Part part : { Part::TopLeft, Part::Top, Part::TopRight, Part::Right, Part::BottomRight, Part::Bottom, Part::BottomLeft, Part::Left })
        {
            const QRectF handle = getHandleRect(part, box);
            PDFStylePainter::fillRect(&painter, handle, PDFThemeColors::BgSurface);
            PDFStylePainter::strokeInside(&painter, handle, PDFStylePainter::Radii(0), cropColor, 1.0);
        }
    }

    // The size chip at the corner of the first output rectangle
    const QString chip = getSizeChipText();
    if (!chip.isEmpty())
    {
        const QRectF first = Helper::isSplit(m_shownSettings) ? pageToWidget.mapRect(m_facts.outputRects[0]) : pageToWidget.mapRect(getCropRect());
        const QPointF corner = direction == Qt::RightToLeft ? first.topRight() + QPointF(-8.0, 8.0) : first.topLeft() + QPointF(8.0, 8.0);
        PDFPainterStateGuard guard(&painter);
        Helper::paintChip(&painter, corner, chip, direction);
    }

    // The focus ring of the keyboard around the page
    if (hasFocus() && PDFWidgetStyle::isFocusRingVisible(this))
    {
        PDFStylePainter::strokeInside(&painter, pageRect.adjusted(-4, -4, 4, 4), PDFStylePainter::Radii(2), PDFThemeColors::BorderFocus, 2.0);
    }
}

void PDFAppPreparePageCanvas::mousePressEvent(QMouseEvent* event)
{
    // R13c-10: no drag while the detection of the tool runs (also between two calls of its chain)
    const PDFScanPreparationSession* session = getSession();
    const Part part = event->button() == Qt::LeftButton && session && !isDetectionLocked() ? getPartAt(event->position()) : Part::None;
    setFocus(Qt::MouseFocusReason);
    if (part == Part::None)
    {
        event->ignore();
        return;
    }

    m_dragPart = part;
    m_dragStart = getPageToWidget().inverted().map(event->position());
    m_dragStartSettings = m_settings;
    m_dragStartCrop = getCropRect();
    m_dragRevision = session->getRevision();
    updateCursor(part);
    event->accept();
    setRefusalText(QString());
}

void PDFAppPreparePageCanvas::mouseMoveEvent(QMouseEvent* event)
{
    const PDFScanPreparationSession* session = getSession();
    if (m_dragPart == Part::None || !session)
    {
        updateCursor(getPartAt(event->position()));
        event->ignore();
        return;
    }

    event->accept();
    if (session->getRevision() != m_dragRevision)
    {
        cancelDrag();
        return;
    }

    // R13c-7: the button is no longer held (its release went to a dialog or another window) - the drag ends without a
    // write, the pointer only hovers again
    if (!event->buttons().testFlag(Qt::LeftButton))
    {
        cancelDrag();
        updateCursor(getPartAt(event->position()));
        return;
    }

    // Every candidate is checked; a refused one keeps the last accepted one shown and says why
    const PDFScanPreparationPageSettings candidate = getDraggedSettings(getPageToWidget().inverted().map(event->position()));
    const PDFOCRPartOutcome outcome = session->checkPageSettings(m_shownPage, candidate);
    if (outcome.isDone())
    {
        m_shownSettings = candidate;
        update();
        updateAccessibility();

        // The last statement
        setRefusalText(QString());
        return;
    }

    // The last statement
    setRefusalText(outcome.reason);
}

void PDFAppPreparePageCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragPart == Part::None || event->button() != Qt::LeftButton)
    {
        event->ignore();
        return;
    }

    event->accept();
    const PDFScanPreparationSession* session = getSession();
    const PDFScanPreparationPageSettings settings = m_shownSettings;
    const bool isSameRevision = session && session->getRevision() == m_dragRevision;

    // R13c-8: a drag that ends where it began (the line, the rectangle of its start) is no step: no undo step, the crop
    // mode stays
    const bool isMoved = m_dragPart == Part::SplitLine ? settings.splitPosition != m_dragStartSettings.splitPosition
                                                       : !(settings.cropMode == PDFScanPreparationPageSettings::CropMode::Manual && settings.manualCrop == m_dragStartCrop);
    m_dragPart = Part::None;
    updateCursor(getPartAt(event->position()));
    if (!isSameRevision || !isMoved || settings == m_settings)
    {
        // A click, a drag back to its start, or a drag of an older revision: nothing is written
        m_shownSettings = m_settings;
        update();
        return;
    }

    // One undo step per drag; the last call
    commitSettings(settings);
}

void PDFAppPreparePageCanvas::keyPressEvent(QKeyEvent* event)
{
    const PDFScanPreparationSession* session = getSession();
    if (!session || m_shownPage < 0)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    if (event->key() == Qt::Key_Escape && m_dragPart != Part::None)
    {
        event->accept();
        cancelDrag();
        return;
    }

    // B-1: "+" / "−" zoom, "0" fits the page (the view changes, the page does not: also during the detection; not with
    // Ctrl or Alt - those are shortcuts of the application)
    // Without Shift, which some keyboards need for a digit or a "+" ("=" is the key "+" without it)
    const Qt::KeyboardModifiers modifiers = event->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier);
    const PDFAppToolKeyGroup group = PDFAppOcrKeys::getKeyGroup(PDFAppOcrKeys::Part::PreparePage);
    if (m_dragPart == Part::None && modifiers == Qt::NoModifier)
    {
        const PDFAppToolKey* zoomKey = group.findKey(QKeySequence(event->key() == Qt::Key_Equal ? Qt::Key_Plus : Qt::Key(event->key())));
        switch (zoomKey ? zoomKey->id : -1)
        {
            case PDFAppOcrKeys::ZoomIn:
                event->accept();
                zoomIn();
                return;
            case PDFAppOcrKeys::ZoomOut:
                event->accept();
                zoomOut();
                return;
            case PDFAppOcrKeys::FitPage:
                event->accept();
                fitPage();
                return;
            default:
                break;
        }
    }

    // R13c-10: no key writes while the detection of the tool runs (also between two calls of its chain)
    if (isDetectionLocked() || m_dragPart != Part::None)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    // "[" and "]" turn the page by a step, with Shift by ten steps ("{" and "}" are the same keys with Shift; some
    // keyboards write them with other modifiers: the characters decide)
    const bool isShift = event->modifiers().testFlag(Qt::ShiftModifier);
    int steps = 0;
    switch (event->key())
    {
        case Qt::Key_BracketLeft:
            steps = isShift ? -10 : -1;
            break;
        case Qt::Key_BraceLeft:
            steps = -10;
            break;
        case Qt::Key_BracketRight:
            steps = isShift ? 10 : 1;
            break;
        case Qt::Key_BraceRight:
            steps = 10;
            break;
        default:
            break;
    }

    if (steps != 0)
    {
        event->accept();
        PDFScanPreparationPageSettings settings = m_settings;
        settings.isDeskewOn = true;
        settings.deskewAngle = getSteppedAngle(m_settings.isDeskewOn ? m_settings.deskewAngle : 0.0, steps);
        settings.isDeskewEdited = true;

        // One undo step; the last call
        commitSettings(settings);
        return;
    }

    // The arrows move a manual crop by a point, with Shift they resize it (the right panel has its fields too)
    const PDFAppToolKey* cropKey = group.findKey(event);
    if (!cropKey || (cropKey->id != PDFAppOcrKeys::Move && cropKey->id != PDFAppOcrKeys::Resize))
    {
        BaseClass::keyPressEvent(event);
        return;
    }
    QPointF delta;
    switch (event->key())
    {
        case Qt::Key_Left:
            delta = QPointF(-1.0, 0.0);
            break;
        case Qt::Key_Right:
            delta = QPointF(1.0, 0.0);
            break;
        case Qt::Key_Up:
            delta = QPointF(0.0, -1.0);
            break;
        case Qt::Key_Down:
            delta = QPointF(0.0, 1.0);
            break;
        default:
            break;
    }

    if (m_settings.cropMode != PDFScanPreparationPageSettings::CropMode::Manual || !m_settings.manualCrop.isValid())
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    event->accept();
    PDFScanPreparationPageSettings settings = m_settings;
    const QRectF bounds(QPointF(0.0, 0.0), getPageSize());
    settings.manualCrop = PDFAppPreparePageCanvasHelper::getDraggedRect(cropKey->id == PDFAppOcrKeys::Resize ? Part::BottomRight : Part::Inside, m_settings.manualCrop, delta, bounds);
    settings.isCropEdited = true;
    if (settings != m_settings)
    {
        // One undo step; the last call
        commitSettings(settings);
    }
}

}   // namespace pdf

#include "moc_pdfapppreparecanvas.cpp"
