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

#include "pdfapppagenumberoverlay.h"
#include "pdfapptoolpagestage.h"

#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"
#include "pdfwidgetstyle.h"

#include <QEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QStyleHints>

#include <cmath>

namespace pdf
{

PDFAppPageNumberOverlay::PDFAppPageNumberOverlay(PDFAppToolPageStage* stage) :
    BaseClass(stage),
    m_stage(stage)
{
    setObjectName(QStringLiteral("toolPageNumberOverlay"));
    setMouseTracking(true);
    setAccessibleName(tr("Number box"));
    updateFocusPolicy();
    if (stage)
    {
        stage->addOverlay(this);
    }
}

PDFAppPageNumberOverlay::~PDFAppPageNumberOverlay() = default;

void PDFAppPageNumberOverlay::setBounds(const QRectF& bounds)
{
    m_bounds = bounds.normalized();
    m_rect = bound(m_rect);
    update();
}

void PDFAppPageNumberOverlay::setMinimumSize(qreal minimumSize)
{
    m_minimumSize = qMax(qreal(0.0), minimumSize);
    m_rect = bound(m_rect);
    update();
}

void PDFAppPageNumberOverlay::setPlaced(const QRectF& rect)
{
    m_mode = Mode::Placed;
    m_rect = bound(rect.normalized());
    m_firstCorner.reset();
    m_firstClick.reset();
    m_drawPress.reset();
    m_isCornerTooClose = false;
    m_isCrossShown = false;
    m_dragPart = Part::None;
    updateCursor(Part::None);
    updateFocusPolicy();
    update();
}

void PDFAppPageNumberOverlay::setEmpty()
{
    m_mode = Mode::Empty;
    m_rect = QRectF();
    m_firstCorner.reset();
    m_firstClick.reset();
    m_drawPress.reset();
    m_isCornerTooClose = false;
    m_isCrossShown = false;
    m_dragPart = Part::None;
    updateCursor(Part::None);
    updateFocusPolicy();
    update();
}

void PDFAppPageNumberOverlay::startDrawing()
{
    if (m_mode != Mode::Drawing)
    {
        m_modeBeforeDrawing = m_mode;
    }
    m_mode = Mode::Drawing;
    m_firstCorner.reset();
    m_firstClick.reset();
    m_drawPress.reset();
    m_isCornerTooClose = false;
    m_dragPart = Part::None;
    updateFocusPolicy();
    setCursor(Qt::CrossCursor);
    if (isVisible() && !m_isInactive)
    {
        setFocus(Qt::OtherFocusReason);
    }
    update();
}

void PDFAppPageNumberOverlay::stopDrawing()
{
    if (m_mode != Mode::Drawing)
    {
        return;
    }
    m_mode = m_modeBeforeDrawing;
    m_firstCorner.reset();
    m_firstClick.reset();
    m_drawPress.reset();
    m_isCornerTooClose = false;
    m_isCrossShown = false;
    updateCursor(Part::None);
    updateFocusPolicy();
    update();
}

void PDFAppPageNumberOverlay::setInactive(bool isInactive)
{
    m_isInactive = isInactive;
    m_dragPart = Part::None;
    updateCursor(Part::None);
    updateFocusPolicy();
    update();
}

void PDFAppPageNumberOverlay::setNumber(const QString& text, const QString& family, qreal fontSize, const QColor& color, PDFContentAppenderLinePlacement::HorizontalAnchor alignment)
{
    m_text = text;
    m_family = family;
    m_fontSize = fontSize;
    m_color = color;
    m_alignment = alignment;
    update();
}

void PDFAppPageNumberOverlay::setCapHeight(qreal capHeight)
{
    m_capHeight = std::isfinite(capHeight) && capHeight > 0.0 ? capHeight : 0.0;
    update();
}

QPointF PDFAppPageNumberOverlay::getTextOrigin(qreal* scale) const
{
    // The line is measured in the reference font and scaled to the stage: the middle of the line (half of the cap
    // height above the base line - the cap height of the run, else the one of the font of the stage) in the middle of
    // the box, its start / middle / end at the left edge / the middle / the right edge of the box (PDFContentAppender,
    // contract 7)
    const QRectF box = getBoxRect();
    const qreal stageScale = m_stage ? m_stage->getScale() : 0.0;
    const qreal factor = m_fontSize * stageScale / qreal(REFERENCE_PIXEL_SIZE);
    if (scale)
    {
        *scale = factor;
    }

    QFont font(m_family);
    font.setPixelSize(REFERENCE_PIXEL_SIZE);
    const QFontMetricsF metrics(font);
    const qreal width = metrics.horizontalAdvance(m_text) * factor;
    const qreal capHeight = m_capHeight > 0.0 ? m_capHeight * REFERENCE_PIXEL_SIZE : metrics.capHeight();
    const qreal baseLine = box.center().y() + capHeight * factor * 0.5;
    switch (m_alignment)
    {
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Left:
            return QPointF(box.left(), baseLine);
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Right:
            return QPointF(box.right() - width, baseLine);
        case PDFContentAppenderLinePlacement::HorizontalAnchor::Center:
            break;
    }
    return QPointF(box.center().x() - width * 0.5, baseLine);
}

bool PDFAppPageNumberOverlay::cancelDrag()
{
    if (m_dragPart == Part::None)
    {
        return false;
    }

    // The release after it chooses nothing (no drag any more); the box of the start is back
    m_dragPart = Part::None;
    updateCursor(Part::None);
    m_rect = m_dragStartRect;
    update();

    // The last statement: a slot may delete the overlay
    Q_EMIT dragFinished();
    return true;
}

qreal PDFAppPageNumberOverlay::getDrawDistance()
{
    return qreal(QGuiApplication::styleHints()->startDragDistance());
}

bool PDFAppPageNumberOverlay::isWithinDrawDistance(const QPointF& first, const QPointF& second)
{
    const qreal distance = getDrawDistance();
    return std::abs(first.x() - second.x()) < distance && std::abs(first.y() - second.y()) < distance;
}

bool PDFAppPageNumberOverlay::isTooCloseToFirstCorner(const QPointF& position) const
{
    if (!m_firstClick || !m_stage)
    {
        return false;
    }

    // The first click as it was clicked (not bounded to the page - never a bounded point against a raw one), in the
    // pixels of the stage of now (a zoom between the clicks keeps the rule in pixels)
    return isWithinDrawDistance(m_stage->getPageToStageTransform().map(*m_firstClick), position);
}

bool PDFAppPageNumberOverlay::restartDrawing()
{
    if (m_mode != Mode::Drawing || !m_firstCorner)
    {
        return false;
    }

    m_firstCorner.reset();
    m_firstClick.reset();
    m_drawPress.reset();
    m_isCornerTooClose = false;
    update();

    // The last statement: a slot may delete the overlay
    Q_EMIT drawingChanged();
    return true;
}

bool PDFAppPageNumberOverlay::isToolDragActive() const
{
    return isDragging() || (m_mode == Mode::Drawing && m_firstCorner.has_value());
}

void PDFAppPageNumberOverlay::cancelToolDrag()
{
    // Esc of the shell: a drag returns the box, a drawing starts over (the brief of G8: "a right click or Escape
    // starts over")
    if (!cancelDrag())
    {
        restartDrawing();
    }
}

QRectF PDFAppPageNumberOverlay::bound(const QRectF& rect) const
{
    if (m_bounds.isEmpty() || rect.isNull())
    {
        return rect;
    }

    // The size first (at least the minimum, at most the bounds), then the position
    const qreal width = qBound(qMin(m_minimumSize, m_bounds.width()), rect.width(), m_bounds.width());
    const qreal height = qBound(qMin(m_minimumSize, m_bounds.height()), rect.height(), m_bounds.height());
    const qreal left = qBound(m_bounds.left(), rect.left(), m_bounds.right() - width);
    const qreal top = qBound(m_bounds.top(), rect.top(), m_bounds.bottom() - height);
    return QRectF(left, top, width, height);
}

QPointF PDFAppPageNumberOverlay::toPage(const QPointF& position) const
{
    if (!m_stage)
    {
        return QPointF();
    }
    const QPointF point = m_stage->getPageToStageTransform().inverted().map(position);
    if (m_bounds.isEmpty())
    {
        return point;
    }
    return QPointF(qBound(m_bounds.left(), point.x(), m_bounds.right()), qBound(m_bounds.top(), point.y(), m_bounds.bottom()));
}

QRectF PDFAppPageNumberOverlay::getBoxRect() const
{
    return m_stage && !m_rect.isNull() ? m_stage->getPageToStageTransform().mapRect(m_rect) : QRectF();
}

QRectF PDFAppPageNumberOverlay::getHandleRect(Part part) const
{
    const QRectF box = getBoxRect();
    QPointF center;
    switch (part)
    {
        case Part::TopLeft:
            center = box.topLeft();
            break;
        case Part::TopRight:
            center = box.topRight();
            break;
        case Part::BottomRight:
            center = box.bottomRight();
            break;
        case Part::BottomLeft:
            center = box.bottomLeft();
            break;
        default:
            return QRectF();
    }
    return QRectF(center.x() - HANDLE_SIZE * 0.5, center.y() - HANDLE_SIZE * 0.5, HANDLE_SIZE, HANDLE_SIZE);
}

PDFAppPageNumberOverlay::Part PDFAppPageNumberOverlay::getPartAt(const QPointF& position) const
{
    if (m_isInactive || !m_stage || m_mode != Mode::Placed)
    {
        return Part::None;
    }

    // The handles have a larger area for the pointer than their picture
    for (const Part part : { Part::TopLeft, Part::TopRight, Part::BottomRight, Part::BottomLeft })
    {
        if (getHandleRect(part).adjusted(-4, -4, 4, 4).contains(position))
        {
            return part;
        }
    }
    return getBoxRect().contains(position) ? Part::Inside : Part::None;
}

QRectF PDFAppPageNumberOverlay::getDraggedRect(Part part, const QRectF& start, const QPointF& delta) const
{
    QRectF rect = start;
    switch (part)
    {
        case Part::Inside:
            rect.translate(delta);
            return bound(rect);
        case Part::TopLeft:
            rect.setTopLeft(rect.topLeft() + delta);
            break;
        case Part::TopRight:
            rect.setTopRight(rect.topRight() + delta);
            break;
        case Part::BottomRight:
            rect.setBottomRight(rect.bottomRight() + delta);
            break;
        case Part::BottomLeft:
            rect.setBottomLeft(rect.bottomLeft() + delta);
            break;
        case Part::None:
            return start;
    }

    // The dragged corner stays inside of the bounds, the opposite corner stays where it is
    if (!m_bounds.isEmpty())
    {
        rect.setLeft(qMax(rect.left(), m_bounds.left()));
        rect.setTop(qMax(rect.top(), m_bounds.top()));
        rect.setRight(qMin(rect.right(), m_bounds.right()));
        rect.setBottom(qMin(rect.bottom(), m_bounds.bottom()));
    }
    const bool movesLeft = part == Part::TopLeft || part == Part::BottomLeft;
    const bool movesTop = part == Part::TopLeft || part == Part::TopRight;
    if (rect.width() < m_minimumSize)
    {
        if (movesLeft)
        {
            rect.setLeft(rect.right() - m_minimumSize);
        }
        else
        {
            rect.setRight(rect.left() + m_minimumSize);
        }
    }
    if (rect.height() < m_minimumSize)
    {
        if (movesTop)
        {
            rect.setTop(rect.bottom() - m_minimumSize);
        }
        else
        {
            rect.setBottom(rect.top() + m_minimumSize);
        }
    }
    return bound(rect);
}

QRectF PDFAppPageNumberOverlay::getDrawnRect(const QPointF& first, const QPointF& second) const
{
    // The two corners in any order; a box smaller than the minimum grows from the first corner towards the second
    QRectF rect = QRectF(first, second).normalized();
    if (rect.width() < m_minimumSize)
    {
        if (second.x() < first.x())
        {
            rect.setLeft(first.x() - m_minimumSize);
        }
        else
        {
            rect.setRight(first.x() + m_minimumSize);
        }
    }
    if (rect.height() < m_minimumSize)
    {
        if (second.y() < first.y())
        {
            rect.setTop(first.y() - m_minimumSize);
        }
        else
        {
            rect.setBottom(first.y() + m_minimumSize);
        }
    }
    return bound(rect);
}

void PDFAppPageNumberOverlay::updateCursor(Part part)
{
    if (m_mode == Mode::Drawing && !m_isInactive)
    {
        setCursor(Qt::CrossCursor);
        return;
    }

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
        case Part::Inside:
            setCursor(Qt::SizeAllCursor);
            break;
        case Part::None:
            unsetCursor();
            break;
    }
}

void PDFAppPageNumberOverlay::updateFocusPolicy()
{
    // The box is reachable by Tab, when it can be moved (the crop box does the same); a drawing takes the keys too
    const bool isFocusable = !m_isInactive && m_mode != Mode::Empty;
    setFocusPolicy(isFocusable ? Qt::StrongFocus : Qt::NoFocus);
    if (!isFocusable && hasFocus())
    {
        clearFocus();
    }
}

bool PDFAppPageNumberOverlay::event(QEvent* event)
{
    switch (event->type())
    {
        case QEvent::ShortcutOverride:
        {
            // The keys of the box and of a drawing (C, as Measure) before the shortcuts of the window; Esc stays the key
            // of the shell
            if (!m_isInactive && getKeyGroup(m_mode).findKey(static_cast<const QKeyEvent*>(event)))
            {
                event->accept();
                return true;
            }
            break;
        }

        case QEvent::Leave:
            m_cursor.reset();
            update();
            break;

        default:
            break;
    }
    return BaseClass::event(event);
}

void PDFAppPageNumberOverlay::paintBox(QPainter* painter, const QRectF& box, bool isWithHandles) const
{
    // edit-page-numbers: the box dashed bg/accent, the handles bg/surface with the border bg/accent
    {
        PDFPainterStateGuard guard(painter);
        QPen pen(PDFStylePainter::color(PDFThemeColors::BgAccent), BOX_WIDTH, Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(box);
    }

    if (isWithHandles)
    {
        for (const QPointF& corner : { box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft() })
        {
            const QRectF handle(corner.x() - HANDLE_SIZE * 0.5, corner.y() - HANDLE_SIZE * 0.5, HANDLE_SIZE, HANDLE_SIZE);
            PDFStylePainter::fillRect(painter, handle, PDFThemeColors::BgSurface);
            PDFStylePainter::strokeInside(painter, handle, PDFStylePainter::Radii(0), PDFThemeColors::BgAccent, 1.0);
        }
    }
}

void PDFAppPageNumberOverlay::paintNumber(QPainter* painter) const
{
    if (m_text.isEmpty() || m_fontSize <= 0.0)
    {
        return;
    }

    // The color of the number is the color of the document (a color of the user, not of the theme)
    qreal scale = 0.0;
    const QPointF origin = getTextOrigin(&scale);
    if (scale <= 0.0)
    {
        return;
    }
    QFont font(m_family);
    font.setPixelSize(REFERENCE_PIXEL_SIZE);

    PDFPainterStateGuard guard(painter);
    painter->setFont(font);
    painter->setPen(m_color);
    painter->translate(origin);
    painter->scale(scale, scale);
    painter->drawText(QPointF(0.0, 0.0), m_text);
}

void PDFAppPageNumberOverlay::paintDrawing(QPainter* painter) const
{
    if (!m_stage)
    {
        return;
    }

    const QRectF page = m_stage->getPageToStageTransform().mapRect(m_bounds);
    if (m_cursor)
    {
        const QPointF cursor = m_stage->getPageToStageTransform().map(toPage(*m_cursor));
        PDFPainterStateGuard guard(painter);
        if (m_isCrossShown)
        {
            // The large cross (C): through the cursor over the whole stage (as Measure, 471:5731)
            painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::TextPrimary), 1.0));
            painter->drawLine(QPointF(rect().left(), cursor.y()), QPointF(rect().right(), cursor.y()));
            painter->drawLine(QPointF(cursor.x(), rect().top()), QPointF(cursor.x(), rect().bottom()));
        }
        else
        {
            // edit-page-numbers-drawing: the guide lines dashed through the cursor over the page
            painter->setPen(QPen(PDFStylePainter::color(PDFThemeColors::BorderStrong), 1.0, Qt::DashLine));
            painter->drawLine(QPointF(page.left(), cursor.y()), QPointF(page.right(), cursor.y()));
            painter->drawLine(QPointF(cursor.x(), page.top()), QPointF(cursor.x(), page.bottom()));
        }
    }

    if (m_firstCorner)
    {
        const QPointF first = m_stage->getPageToStageTransform().map(*m_firstCorner);
        if (m_cursor)
        {
            const QRectF drawn = m_stage->getPageToStageTransform().mapRect(getDrawnRect(*m_firstCorner, toPage(*m_cursor)));
            paintBox(painter, drawn, false);
        }
        PDFStylePainter::fillEllipse(painter, QRectF(first.x() - POINT_SIZE * 0.5, first.y() - POINT_SIZE * 0.5, POINT_SIZE, POINT_SIZE), PDFStylePainter::color(PDFThemeColors::BgAccent));
    }
}

void PDFAppPageNumberOverlay::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    if (!m_stage)
    {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    if (m_mode == Mode::Drawing && !m_isInactive)
    {
        paintDrawing(&painter);
        return;
    }
    if (m_mode != Mode::Placed || m_rect.isNull())
    {
        return;
    }

    const QRectF box = getBoxRect();
    paintNumber(&painter);
    paintBox(&painter, box, !m_isInactive);

    // The focus ring around the box (after the keyboard only)
    if (hasFocus() && PDFWidgetStyle::isFocusRingVisible(this))
    {
        PDFStylePainter::strokeInside(&painter, box.adjusted(-4, -4, 4, 4), PDFStylePainter::Radii(2), PDFThemeColors::BorderFocus, 2.0);
    }
}

void PDFAppPageNumberOverlay::mousePressEvent(QMouseEvent* event)
{
    if (m_isInactive || !m_stage)
    {
        event->ignore();
        return;
    }

    if (m_mode == Mode::Drawing)
    {
        event->accept();
        if (event->button() == Qt::RightButton)
        {
            // A right click starts over (the last call)
            restartDrawing();
            return;
        }
        if (event->button() != Qt::LeftButton)
        {
            return;
        }

        const QPointF point = toPage(event->position());
        if (!m_firstCorner)
        {
            // The first corner (bounded to the page) and the click as it was; its release may give the opposite corner
            // (a press-drag-release)
            m_firstCorner = point;
            m_firstClick = m_stage->getPageToStageTransform().inverted().map(event->position());
            m_drawPress = event->position();
            m_isCornerTooClose = false;
            update();

            // The last statement: a slot may delete the overlay
            Q_EMIT drawingChanged();
            return;
        }

        // A second click within the drag distance of the platform from the first click (both as they were clicked, the
        // corners are bounded afterwards) would give a box much smaller than the number: ignored, the drawing waits
        // (the status of the tool says why). A long flat box (a click far away on the same line) stays allowed
        if (isTooCloseToFirstCorner(event->position()))
        {
            m_isCornerTooClose = true;
            update();

            // The last statement: a slot may delete the overlay
            Q_EMIT drawingChanged();
            return;
        }

        // The second corner: the box is placed (one undo step of the tool; the last statement)
        const QRectF rect = getDrawnRect(*m_firstCorner, point);
        setPlaced(rect);
        Q_EMIT rectChosen(m_rect);
        return;
    }

    const Part part = event->button() == Qt::LeftButton ? getPartAt(event->position()) : Part::None;
    if (part == Part::None)
    {
        event->ignore();
        return;
    }

    setFocus(Qt::MouseFocusReason);
    m_dragPart = part;
    m_dragStart = m_stage->getPageToStageTransform().inverted().map(event->position());
    m_dragStartRect = m_rect;
    event->accept();
}

void PDFAppPageNumberOverlay::mouseMoveEvent(QMouseEvent* event)
{
    m_cursor = event->position();
    if (m_mode == Mode::Drawing)
    {
        update();
        event->accept();
        return;
    }

    if (m_dragPart == Part::None || !m_stage)
    {
        updateCursor(getPartAt(event->position()));
        event->ignore();
        return;
    }

    const QPointF position = m_stage->getPageToStageTransform().inverted().map(event->position());
    const QRectF rect = getDraggedRect(m_dragPart, m_dragStartRect, position - m_dragStart);
    event->accept();
    if (rect != m_rect)
    {
        m_rect = rect;
        update();

        // The last statement: a slot may delete the overlay
        Q_EMIT rectChanged(m_rect);
    }
}

void PDFAppPageNumberOverlay::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragPart == Part::None || event->button() != Qt::LeftButton)
    {
        // A drawing takes its clicks at the press; the release of the press of the first corner beyond the drag
        // distance of the platform from the press (both in the pixels of the stage, as they were) is the opposite
        // corner (a press-drag-release draws the box too); a closer one is a click. Nothing else waits for a release
        if (m_mode == Mode::Drawing && !m_isInactive)
        {
            event->accept();
            const bool isDragged = event->button() == Qt::LeftButton && m_firstCorner && m_drawPress && !isWithinDrawDistance(*m_drawPress, event->position());
            m_drawPress.reset();
            if (isDragged)
            {
                // One undo step of the tool; the last statement
                setPlaced(getDrawnRect(*m_firstCorner, toPage(event->position())));
                Q_EMIT rectChosen(m_rect);
            }
            return;
        }
        event->ignore();
        return;
    }

    const bool isChanged = m_rect != m_dragStartRect;
    m_dragPart = Part::None;
    event->accept();
    if (isChanged)
    {
        // One undo step of the tool; the last statement
        Q_EMIT rectChosen(m_rect);
    }
    else
    {
        // A drag back to its start: nothing is chosen, the box is as before (the last statement)
        Q_EMIT dragFinished();
    }
}

PDFAppToolKeyGroup PDFAppPageNumberOverlay::getKeyGroup(Mode mode)
{
    switch (mode)
    {
        case Mode::Placed:
        {
            PDFAppToolKeyGroup group(tr("On the box"), tr("Click the box first"), PDFAppToolKeyGroup::Place::Part);
            group.add(KeyMove, tr("Move the box"), PDFAppToolKey::getArrows());
            group.add(KeyMoveMore, tr("Move the box by ten times larger steps"), PDFAppToolKey::getArrows(Qt::ControlModifier));
            group.add(KeyResize, tr("Change the width and the height"), PDFAppToolKey::getArrows(Qt::ShiftModifier));
            group.add(KeyResizeMore, tr("Change the size by larger steps"), PDFAppToolKey::getArrows(Qt::ControlModifier | Qt::ShiftModifier));
            return group;
        }

        case Mode::Drawing:
        {
            // startDrawing gives the overlay the focus
            PDFAppToolKeyGroup group(tr("While you draw on the page"), QString(), PDFAppToolKeyGroup::Place::Part);
            group.add(KeyCross, tr("Show or hide the large cross"), { QKeySequence(Qt::Key_C) });
            return group;
        }

        case Mode::Empty:
            break;
    }
    return PDFAppToolKeyGroup();
}

void PDFAppPageNumberOverlay::keyPressEvent(QKeyEvent* event)
{
    const PDFAppToolKeyGroup keyGroup = getKeyGroup(m_mode);
    const PDFAppToolKey* key = m_isInactive ? nullptr : keyGroup.findKey(event);
    if (!key)
    {
        BaseClass::keyPressEvent(event);
        return;
    }

    if (key->id == KeyCross)
    {
        m_isCrossShown = !m_isCrossShown;
        event->accept();
        update();

        // The last statement: a slot may delete the overlay
        Q_EMIT drawingChanged();
        return;
    }

    // The arrows in the picture of the page (not mirrored); Shift changes the size
    const qreal step = key->id == KeyMoveMore || key->id == KeyResizeMore ? 10.0 : 1.0;
    const bool isResize = key->id == KeyResize || key->id == KeyResizeMore;
    QPointF delta;
    switch (event->key())
    {
        case Qt::Key_Left:
            delta = QPointF(-step, 0.0);
            break;
        case Qt::Key_Right:
            delta = QPointF(step, 0.0);
            break;
        case Qt::Key_Up:
            delta = QPointF(0.0, -step);
            break;
        case Qt::Key_Down:
            delta = QPointF(0.0, step);
            break;
        default:
            break;
    }

    event->accept();
    const QRectF rect = getDraggedRect(isResize ? Part::BottomRight : Part::Inside, m_rect, delta);
    if (rect != m_rect)
    {
        m_rect = rect;
        update();

        // One undo step of the tool; the last statement
        Q_EMIT rectChosen(m_rect);
    }
}

void PDFAppPageNumberOverlay::focusInEvent(QFocusEvent* event)
{
    BaseClass::focusInEvent(event);
    update();
}

void PDFAppPageNumberOverlay::focusOutEvent(QFocusEvent* event)
{
    BaseClass::focusOutEvent(event);
    update();
}

}   // namespace pdf

#include "moc_pdfapppagenumberoverlay.cpp"
