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

// Edit Content, stage E3, package P32: the rulers of the canvas (the frame -grid-rulers: strips of 18 px over the top
// and the leading edge of the view, the corner square, a major tick with its label every 100 pt and a minor one at 50
// pt at the zoom of the frame; a guide is dragged out of a ruler).

#include "pdfappeditcontentrulers.h"

#include "pdfappeditcontentcards.h"
#include "pdfappeditcontentcontext.h"
#include "pdfappeditcontentgrid.h"
#include "pdfappeditcontentregistry.h"
#include "pdfappeditcontentview.h"
#include "pdfdeferreddeletion.h"
#include "pdfthemecolors.h"
#include "pdfthemefonts.h"
#include "pdfthememanager.h"

#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QWidget>

#include <cmath>

namespace pdf
{

/// Helpers of the rulers (static functions only)
class PDFAppEditContentRulerHelper
{
public:
    PDFAppEditContentRulerHelper() = delete;

    /// The measures of the frame -grid-rulers (pixels): a major tick 12 px, a minor one 6 px, reaching the inner edge;
    /// the border 1.5 px; the label 3 px beside its tick
    static constexpr qreal MAJOR_TICK = 12.0;
    static constexpr qreal MINOR_TICK = 6.0;
    static constexpr qreal BORDER = 1.5;
    static constexpr qreal LABEL_OFFSET = 3.0;
    static constexpr int LABEL_FONT_SIZE = 8;

    /// The point of the viewport of the view under a point of another widget of the same window
    static QPointF mapToViewport(const PDFAppEditContentView* view, const QWidget* widget, const QPointF& point)
    {
        const QWidget* window = widget->window();
        const QPointF inWindow = widget->mapTo(window, point);
        return view->viewport()->mapFrom(window, inWindow);
    }

    /// The point of the page under a point of the viewport (not rounded to pixels)
    static QPointF mapToScene(const PDFAppEditContentView* view, const QPointF& viewportPoint)
    {
        const QTransform transform = view->viewportTransform();
        return transform.isInvertible() ? transform.inverted().map(viewportPoint) : QPointF();
    }

    /// A line, which is horizontal on the screen, is a line y = const of the page (Qt::Horizontal; the page is not
    /// rotated or rotated by 180 degrees), else a line x = const (Qt::Vertical)
    static Qt::Orientation getScreenHorizontalGuide(const PDFAppEditContentView* view)
    {
        const QPointF a = mapToScene(view, QPointF(0.0, 0.0));
        const QPointF b = mapToScene(view, QPointF(100.0, 0.0));
        return std::abs(b.x() - a.x()) >= std::abs(b.y() - a.y()) ? Qt::Horizontal : Qt::Vertical;
    }

    /// The value of a point of the page along the axis, measured from the origin into the page, in the units
    static qreal getValue(const QPointF& point, Qt::Orientation axis, const QPointF& origin, bool isTopOrigin, qreal factor)
    {
        if (axis == Qt::Horizontal)
        {
            return (point.x() - origin.x()) / factor;
        }
        return (isTopOrigin ? origin.y() - point.y() : point.y() - origin.y()) / factor;
    }
};

std::optional<PDFAppEditContentRulers::Scale> PDFAppEditContentRulers::getScale(const PDFAppEditContentContext* context, const QWidget* ruler, bool isTop)
{
    using H = PDFAppEditContentRulerHelper;

    const PDFAppEditContentView* view = context ? context->getView() : nullptr;
    const QRectF pageBox = PDFAppEditContentCardTools::getPageBox(context).normalized();
    if (!view || !ruler || pageBox.isEmpty())
    {
        return std::nullopt;
    }

    // The two ends of the ruler on the screen and their points of the page; the axis of the page, which changes along
    // the ruler, is the one the ruler shows (zadani_gui.md 4.15: a rotated page shows its axis horizontal on the screen)
    const qreal length = isTop ? ruler->width() : ruler->height();
    const QPointF startPixel = isTop ? QPointF(0.0, ruler->height() * 0.5) : QPointF(ruler->width() * 0.5, 0.0);
    const QPointF endPixel = isTop ? QPointF(length, ruler->height() * 0.5) : QPointF(ruler->width() * 0.5, length);
    const QPointF start = H::mapToScene(view, H::mapToViewport(view, ruler, startPixel));
    const QPointF end = H::mapToScene(view, H::mapToViewport(view, ruler, endPixel));

    const bool isTopOrigin = context->getOptions()->getValue(QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN)).toString() == QLatin1String("top-left");
    const QPointF origin(pageBox.left(), isTopOrigin ? pageBox.bottom() : pageBox.top());
    const double factor = PDFAppEditContentCardTools::getUnitFactor(context);

    Scale scale;
    scale.axis = std::abs(end.x() - start.x()) >= std::abs(end.y() - start.y()) ? Qt::Horizontal : Qt::Vertical;
    scale.startValue = H::getValue(start, scale.axis, origin, isTopOrigin, factor);
    scale.endValue = H::getValue(end, scale.axis, origin, isTopOrigin, factor);
    scale.length = length;
    if (!std::isfinite(scale.startValue) || !std::isfinite(scale.endValue))
    {
        return std::nullopt;
    }
    return scale;
}

qreal PDFAppEditContentRulers::getMajorStep(const Scale& scale)
{
    const qreal range = std::abs(scale.endValue - scale.startValue);
    if (!(scale.length > 0.0) || !(range > 0.0) || !std::isfinite(range))
    {
        return 0.0;
    }

    // The smallest of 1, 2, 5 x 10^k, whose ticks are at least MINIMUM_MAJOR_PIXELS apart
    const qreal minimum = MINIMUM_MAJOR_PIXELS * range / scale.length;
    const qreal power = std::pow(10.0, std::floor(std::log10(minimum)));
    for (const qreal factor : { 1.0, 2.0, 5.0, 10.0 })
    {
        if (factor * power >= minimum)
        {
            return factor * power;
        }
    }
    return 10.0 * power;
}

std::vector<PDFAppEditContentRulers::Tick> PDFAppEditContentRulers::getTicks(const Scale& scale)
{
    std::vector<Tick> ticks;
    const qreal major = getMajorStep(scale);
    if (!(major > 0.0) || !std::isfinite(major))
    {
        return ticks;
    }

    // The minor ticks at the halves: at least MINIMUM_MAJOR_PIXELS / 2 apart, so the count is bounded by the length
    const qreal minor = major * 0.5;
    const qreal low = qMin(scale.startValue, scale.endValue);
    const qreal high = qMax(scale.startValue, scale.endValue);
    const qreal first = std::ceil(low / minor);
    const qreal last = std::floor(high / minor);
    const qreal range = scale.endValue - scale.startValue;
    for (qreal k = first; k <= last; k += 1.0)
    {
        Tick tick;
        tick.value = k * minor;
        tick.pixel = (tick.value - scale.startValue) / range * scale.length;
        tick.isMajor = std::fmod(std::abs(k), 2.0) < 0.5;
        ticks.push_back(tick);
    }
    return ticks;
}

/// A ruler or the corner of the rulers (a canvas widget; the frame -grid-rulers). It shows and hides itself by the option
/// SHOW_RULERS; a drag out of a ruler makes a guide of the service SNAPPING.
class PDFAppEditContentRulerWidget : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAppEditContentRulerWidget)

public:
    enum class Kind
    {
        Top,
        Left,
        Corner
    };

    PDFAppEditContentRulerWidget(PDFAppEditContentContext* context, PDFAppEditContentCanvas* canvas, Kind kind) :
        QWidget(canvas),
        m_context(context),
        m_view(canvas ? canvas->getView() : nullptr),
        m_kind(kind)
    {
        switch (kind)
        {
            case Kind::Top:
                setObjectName(QStringLiteral("editContentRulerTop"));
                setAccessibleName(tr("Horizontal ruler"));
                setToolTip(tr("Drag a guide out of the ruler"));
                setCursor(Qt::SplitVCursor);
                break;
            case Kind::Left:
                setObjectName(QStringLiteral("editContentRulerLeft"));
                setAccessibleName(tr("Vertical ruler"));
                setToolTip(tr("Drag a guide out of the ruler"));
                setCursor(Qt::SplitHCursor);
                break;
            case Kind::Corner:
                setObjectName(QStringLiteral("editContentRulerCorner"));
                break;
        }

        if (context)
        {
            PDFDeferredDeletion::connect(context->getOptions(), &PDFAppEditContentOptions::changed, this, &PDFAppEditContentRulerWidget::onOptionChanged);
            PDFDeferredDeletion::connect(context, &PDFAppEditContentContext::pageChanged, this, &PDFAppEditContentRulerWidget::onRepaintNeeded);
        }
        if (m_view && kind != Kind::Corner)
        {
            PDFDeferredDeletion::connect(m_view.data(), &PDFAppEditContentView::viewChanged, this, &PDFAppEditContentRulerWidget::onRepaintNeeded);
        }

        // The canvas places it; it is shown by the option
        setVisible(isShownByOption());
    }

    virtual QSize sizeHint() const override { return QSize(PDFAppEditContentRulers::RULER_SIZE, PDFAppEditContentRulers::RULER_SIZE); }
    virtual QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    virtual void paintEvent(QPaintEvent* event) override
    {
        Q_UNUSED(event);
        using H = PDFAppEditContentRulerHelper;

        PDFThemeManager* theme = PDFThemeManager::getInstance();
        QPainter painter(this);
        const QRectF area = rect();
        painter.fillRect(area, theme->getColor(m_kind == Kind::Corner ? PDFThemeColors::BgSubtle : PDFThemeColors::BgSurface));

        // The border at the inner edges (toward the view)
        const bool isRightToLeft = layoutDirection() == Qt::RightToLeft;
        QPen border(theme->getColor(PDFThemeColors::BorderDivider));
        border.setWidthF(H::BORDER);
        painter.setPen(border);
        const qreal half = H::BORDER * 0.5;
        if (m_kind != Kind::Left)
        {
            painter.drawLine(QPointF(area.left(), area.bottom() + 1.0 - half), QPointF(area.right() + 1.0, area.bottom() + 1.0 - half));
        }
        if (m_kind != Kind::Top)
        {
            const qreal x = isRightToLeft ? half : area.right() + 1.0 - half;
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom() + 1.0));
        }
        if (m_kind == Kind::Corner)
        {
            return;
        }

        const std::optional<PDFAppEditContentRulers::Scale> scale = PDFAppEditContentRulers::getScale(m_context, this, m_kind == Kind::Top);
        if (!scale)
        {
            return;
        }

        const qreal major = PDFAppEditContentRulers::getMajorStep(*scale);
        const int decimals = major >= 1.0 ? 0 : int(std::ceil(-std::log10(major)));
        QPen tickPen(theme->getColor(PDFThemeColors::IconMuted));
        tickPen.setWidthF(1.0);
        const QFont font = PDFThemeFonts::getFont(QFont::Normal, H::LABEL_FONT_SIZE);
        painter.setFont(font);
        const QFontMetricsF metrics(font);
        const QColor labelColor = theme->getColor(PDFThemeColors::TextTertiary);
        const qreal inner = (m_kind == Kind::Top ? area.height() : area.width()) - H::BORDER;
        for (const PDFAppEditContentRulers::Tick& tick : PDFAppEditContentRulers::getTicks(*scale))
        {
            const qreal length = tick.isMajor ? H::MAJOR_TICK : H::MINOR_TICK;
            const qreal position = std::floor(tick.pixel) + 0.5;
            painter.setPen(tickPen);
            if (m_kind == Kind::Top)
            {
                painter.drawLine(QPointF(position, inner - length), QPointF(position, inner));
            }
            else
            {
                const qreal edge = isRightToLeft ? H::BORDER : inner;
                const qreal tip = isRightToLeft ? H::BORDER + length : inner - length;
                painter.drawLine(QPointF(tip, position), QPointF(edge, position));
            }

            if (!tick.isMajor)
            {
                continue;
            }

            // The label: right of the tick at the top of the ruler (top), above the tick at its outer edge (left)
            const QString text = PDFAppEditContentCardTools::formatReal(tick.value, decimals);
            painter.setPen(labelColor);
            if (m_kind == Kind::Top)
            {
                painter.drawText(QPointF(position + H::LABEL_OFFSET, metrics.ascent() + H::BORDER), text);
            }
            else
            {
                const qreal x = isRightToLeft ? area.width() - metrics.horizontalAdvance(text) - 1.0 : 1.0;
                painter.drawText(QPointF(x, position - H::LABEL_OFFSET), text);
            }
        }
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        // A drag out of the ruler makes a guide (a line horizontal on the screen out of the top ruler)
        PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(m_context);
        if (m_kind == Kind::Corner || event->button() != Qt::LeftButton || !snapping || !m_view)
        {
            QWidget::mousePressEvent(event);
            return;
        }

        const Qt::Orientation horizontalGuide = PDFAppEditContentRulerHelper::getScreenHorizontalGuide(m_view);
        m_guideOrientation = m_kind == Kind::Top ? horizontalGuide : (horizontalGuide == Qt::Horizontal ? Qt::Vertical : Qt::Horizontal);
        m_isDragging = true;
        event->accept();
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(m_context);
        if (!m_isDragging || !snapping || !m_view)
        {
            QWidget::mouseMoveEvent(event);
            return;
        }

        snapping->setDraggedGuide(m_guideOrientation, getGuidePosition(event->position()));
        event->accept();
    }

    virtual void mouseReleaseEvent(QMouseEvent* event) override
    {
        PDFAppEditContentSnapping* snapping = PDFAppEditContentSnapping::getInstance(m_context);
        if (!m_isDragging || event->button() != Qt::LeftButton)
        {
            QWidget::mouseReleaseEvent(event);
            return;
        }

        m_isDragging = false;
        event->accept();
        if (!snapping || !m_view)
        {
            return;
        }

        // Dropped over the view (outside of the strips of the rulers): a guide of the page; dropped back on a ruler or
        // outside of the view: nothing. The guides are shown, when a guide is made.
        const std::optional<qreal> position = isOverView(event->position()) ? getGuidePosition(event->position()) : std::nullopt;
        snapping->setDraggedGuide(m_guideOrientation, std::nullopt);
        if (position)
        {
            QPointer<PDFAppEditContentRulerWidget> guard(this);
            if (snapping->addGuide(m_guideOrientation, *position) >= 0 && guard && m_context)
            {
                m_context->getOptions()->setValue(QLatin1String(PDFAppEditContentOptions::SHOW_GUIDES), true);
            }
        }
    }

private:
    bool isShownByOption() const
    {
        return m_context && m_context->getOptions()->getBool(QLatin1String(PDFAppEditContentOptions::SHOW_RULERS));
    }

    /// The position of the dragged guide at a point of this widget (the coordinate of the page across the guide)
    std::optional<qreal> getGuidePosition(const QPointF& point) const
    {
        using H = PDFAppEditContentRulerHelper;
        const QPointF scenePoint = H::mapToScene(m_view, H::mapToViewport(m_view, this, point));
        const qreal position = m_guideOrientation == Qt::Vertical ? scenePoint.x() : scenePoint.y();
        return std::isfinite(position) ? std::optional<qreal>(position) : std::nullopt;
    }

    /// The point of this widget lies over the viewport of the view and outside of the strips of the rulers
    bool isOverView(const QPointF& point) const
    {
        const QPointF viewportPoint = PDFAppEditContentRulerHelper::mapToViewport(m_view, this, point);
        const QPointF viewPoint = m_view->viewport()->mapTo(m_view.data(), viewportPoint);
        if (!m_view->viewport()->rect().contains(viewportPoint.toPoint()))
        {
            return false;
        }
        const int leading = m_view->getRulerLeadingMargin();
        const bool isOverLeading = m_view->layoutDirection() == Qt::RightToLeft ? viewPoint.x() >= m_view->width() - leading : viewPoint.x() < leading;
        return viewPoint.y() >= m_view->getRulerTopMargin() && !isOverLeading;
    }

    void onOptionChanged(const QString& name)
    {
        if (name == QLatin1String(PDFAppEditContentOptions::SHOW_RULERS))
        {
            // The canvas follows the Show / Hide event and places the strips again
            const bool isShown = isShownByOption();
            if (isShown == isHidden())
            {
                setVisible(isShown);
            }
            return;
        }
        if (name == QLatin1String(PDFAppEditContentOptions::UNITS) || name == QLatin1String(PDFAppEditContentOptions::GRID_ORIGIN))
        {
            update();
        }
    }

    void onRepaintNeeded()
    {
        update();
    }

    QPointer<PDFAppEditContentContext> m_context;
    QPointer<PDFAppEditContentView> m_view;
    Kind m_kind = Kind::Top;
    bool m_isDragging = false;
    Qt::Orientation m_guideOrientation = Qt::Horizontal;
};

/// The entries of the rulers (the canvas widget entries of the places TopRuler, LeftRuler, RulerCorner)
class PDFAppEditContentRulerEntry : public PDFAppEditContentCanvasWidgetEntry
{
public:
    PDFAppEditContentRulerEntry(const char* id, Place place, PDFAppEditContentRulerWidget::Kind kind) :
        m_id(id),
        m_place(place),
        m_kind(kind)
    {
    }

    virtual QString getId() const override { return QString::fromLatin1(m_id); }
    virtual Place getPlace() const override { return m_place; }

    virtual QWidget* createWidget(PDFAppEditContentContext* context, PDFAppEditContentCanvas* canvas) const override
    {
        return new PDFAppEditContentRulerWidget(context, canvas, m_kind);
    }

private:
    const char* m_id;
    Place m_place;
    PDFAppEditContentRulerWidget::Kind m_kind;
};

void PDFAppEditContentRulers::registerParts(PDFAppEditContentRegistry* registry)
{
    using Place = PDFAppEditContentCanvasWidgetEntry::Place;
    using Kind = PDFAppEditContentRulerWidget::Kind;
    registry->addCanvasWidget(std::make_unique<PDFAppEditContentRulerEntry>("edit-content.ruler.top", Place::TopRuler, Kind::Top));
    registry->addCanvasWidget(std::make_unique<PDFAppEditContentRulerEntry>("edit-content.ruler.left", Place::LeftRuler, Kind::Left));
    registry->addCanvasWidget(std::make_unique<PDFAppEditContentRulerEntry>("edit-content.ruler.corner", Place::RulerCorner, Kind::Corner));
}

}   // namespace pdf
