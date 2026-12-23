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

#include "pdfappocrregionmodes.h"
#include "pdfappocrregions.h"
#include "pdfpainterutils.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

namespace pdf
{

/// The pure functions of the modes of the regions
class PDFAppOcrRegionModesHelper
{
public:
    PDFAppOcrRegionModesHelper() = delete;

    /// The fill of an accepted band (the page shows through)
    static constexpr int BAND_FILL_ALPHA = 30;

    /// Delete without other modifiers than the keypad
    static bool isDelete(const QKeyEvent* event)
    {
        return event && event->key() == Qt::Key_Delete && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    }

    /// The arms of the crosshair of the keyboard and its line (pixels); a wider line in the color of the surface under
    /// it keeps it visible on a dark page
    static constexpr qreal CROSSHAIR_SIZE = 12.0;
    static constexpr qreal CROSSHAIR_LINE = 2.0;
    static constexpr qreal CROSSHAIR_HALO = 5.0;

    /// The step of an arrow key in the view: KEYBOARD_STEP pixels, with Shift KEYBOARD_LARGE_STEP, with Ctrl
    /// KEYBOARD_JUMP; null for another key or other modifiers
    static QPointF getArrowStep(const QKeyEvent* event)
    {
        qreal step = 0.0;
        const Qt::KeyboardModifiers modifiers = event->modifiers() & ~Qt::KeypadModifier;
        if (modifiers == Qt::NoModifier)
        {
            step = PDFAppOcrRegionDrawMode::KEYBOARD_STEP;
        }
        else if (modifiers == Qt::ShiftModifier)
        {
            step = PDFAppOcrRegionDrawMode::KEYBOARD_LARGE_STEP;
        }
        else if (modifiers == Qt::ControlModifier)
        {
            step = PDFAppOcrRegionDrawMode::KEYBOARD_JUMP;
        }

        switch (event->key())
        {
            case Qt::Key_Left:
                return QPointF(-step, 0.0);
            case Qt::Key_Right:
                return QPointF(step, 0.0);
            case Qt::Key_Up:
                return QPointF(0.0, -step);
            case Qt::Key_Down:
                return QPointF(0.0, step);
            default:
                break;
        }
        return QPointF();
    }

    /// Enter or Space, which set a corner; Backspace, which goes back (without modifiers but the keypad)
    static bool isConfirmKey(const QKeyEvent* event)
    {
        const bool isKey = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space;
        return isKey && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    }

    static bool isBackKey(const QKeyEvent* event)
    {
        return event->key() == Qt::Key_Backspace && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    }

    /// The point inside of the bounds
    static QPointF limitPoint(const QPointF& point, const QRectF& bounds)
    {
        return bounds.isEmpty() ? point : QPointF(qBound(bounds.left(), point.x(), bounds.right()), qBound(bounds.top(), point.y(), bounds.bottom()));
    }

    /// The place of the point between the edges in percent
    static int getPercent(qreal value, qreal start, qreal length)
    {
        return length > 0.0 ? qBound(0, qRound((value - start) / length * 100.0), 100) : 0;
    }

    /// The canvas of the regions part draws again
    static void updateView(const PDFAppOcrCanvasRegions* regions)
    {
        if (PDFAppOcrCanvasPart* canvas = regions ? regions->getCanvas() : nullptr; canvas && canvas->getCanvasView())
        {
            canvas->getCanvasView()->update();
        }
    }
};

// -------------------------------------------------------------------------
// PDFAppOcrRegionDrawMode
// -------------------------------------------------------------------------

PDFAppOcrRegionDrawMode::PDFAppOcrRegionDrawMode(PDFAppOcrCanvasRegions* regions) :
    m_regions(regions),
    m_arbiter(regions ? regions->getArbiter() : nullptr)
{

}

PDFAppOcrRegionDrawMode::~PDFAppOcrRegionDrawMode()
{
    // The rule of the two sides: the arbiter forgets the mode while it is there
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->forgetMode(this);
    }
}

void PDFAppOcrRegionDrawMode::setTarget(PDFInteger pageIndex, PDFOCRRegionType type)
{
    m_pageIndex = pageIndex;
    m_type = type;
}

QRectF PDFAppOcrRegionDrawMode::getBandRect() const
{
    return m_start ? QRectF(*m_start, m_end).normalized() : QRectF();
}

QString PDFAppOcrRegionDrawMode::getId() const
{
    return QString::fromLatin1(MODE_ID);
}

QString PDFAppOcrRegionDrawMode::getHint() const
{
    return PDFAppOcrRegionTexts::getDrawHint(m_type);
}

QString PDFAppOcrRegionDrawMode::getHelpText() const
{
    if (m_isTooSmall)
    {
        return PDFAppOcrRegionTexts::getBandTooSmallText();
    }

    // A band, which would be refused, says why in the help chip
    if (m_start && !m_bandOutcome.isDone() && !m_bandOutcome.reason.isEmpty())
    {
        return m_bandOutcome.reason;
    }

    switch (m_keyboardPhase)
    {
        case KeyboardPhase::FirstCorner:
            return PDFAppOcrRegionTexts::getKeyboardFirstCornerHelp();

        case KeyboardPhase::OppositeCorner:
            return PDFAppOcrRegionTexts::getKeyboardOppositeCornerHelp();

        case KeyboardPhase::None:
            break;
    }
    return PDFAppOcrRegionTexts::getDrawHelp(m_type);
}

void PDFAppOcrRegionDrawMode::reset()
{
    m_start.reset();
    m_bandOutcome = PDFOCRPartOutcome::done();
    m_keyboardPhase = KeyboardPhase::None;
    m_isTooSmall = false;
    if (m_regions)
    {
        m_regions->cancelCornerAnnouncement();
    }
}

void PDFAppOcrRegionDrawMode::activate()
{
    reset();
}

void PDFAppOcrRegionDrawMode::deactivate()
{
    // The band in progress is dropped: nothing is written
    reset();
}

bool PDFAppOcrRegionDrawMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    // A press drops what the keyboard has drawn, wherever it is
    if (m_keyboardPhase != KeyboardPhase::None)
    {
        reset();
        updateView();
    }
    if (!m_regions || pointer.pageIndex < 0 || pointer.pageIndex != m_pageIndex)
    {
        return false;
    }

    m_start = pointer.pagePoint;
    m_end = pointer.pagePoint;
    m_bandOutcome = PDFOCRPartOutcome::done();
    return true;
}

bool PDFAppOcrRegionDrawMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    // The pointer over the canvas without a press does not move the corner of the keyboard
    if (!m_start || m_keyboardPhase != KeyboardPhase::None || pointer.pageIndex != m_pageIndex)
    {
        return false;
    }

    // The band is checked as it is dragged: a band, which would be refused, is drawn so
    m_end = pointer.pagePoint;
    m_bandOutcome = m_regions->checkDrawnRect(m_pageIndex, getBandRect());
    updateView();
    return true;
}

bool PDFAppOcrRegionDrawMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_start || m_keyboardPhase != KeyboardPhase::None)
    {
        return false;
    }

    // The rectangle between the press and the release (the pane of the press maps both)
    const QPointF start = *m_start;
    const QPointF startView = pointer.pageToView.map(start);
    m_start.reset();
    m_bandOutcome = PDFOCRPartOutcome::done();
    updateView();
    if (pointer.pageIndex != m_pageIndex || !m_regions)
    {
        return true;
    }

    // A click (no drag) draws nothing; the drawing goes on
    if ((pointer.viewPoint - startView).manhattanLength() < QApplication::startDragDistance())
    {
        return true;
    }

    // The last call: the region is added (one undo step) or the refusal shown
    m_regions->finishDrawing(m_pageIndex, m_type, QRectF(start, pointer.pagePoint).normalized());
    return true;
}

void PDFAppOcrRegionDrawMode::cancelPointer()
{
    reset();
    updateView();
}

std::optional<QPointF> PDFAppOcrRegionDrawMode::getKeyboardPoint() const
{
    return m_keyboardPhase != KeyboardPhase::None ? std::optional<QPointF>(m_end) : std::nullopt;
}

std::optional<PDFAppOcrRegionDrawMode::Pane> PDFAppOcrRegionDrawMode::getKeyboardPane() const
{
    const PDFAppOcrCanvasPart* canvas = m_regions ? m_regions->getCanvas() : nullptr;
    if (!canvas || m_pageIndex < 0 || canvas->getShownPage() != m_pageIndex)
    {
        return std::nullopt;
    }

    // At most two panes (Side by side): the first one, of which something is visible, else the first one
    const QRectF visible(canvas->getVisibleViewRect());
    std::optional<Pane> first;
    for (const PDFAppOcrCanvasPart::ImageKind kind : canvas->getShownKinds())
    {
        const std::optional<QTransform> pageToView = canvas->getPageToView(kind);
        if (!pageToView || !pageToView->isInvertible())
        {
            continue;
        }

        const Pane pane{ canvas->getPaneRect(kind), *pageToView };
        if (pane.rect.intersects(visible))
        {
            return pane;
        }
        if (!first)
        {
            first = pane;
        }
    }
    return first;
}

QString PDFAppOcrRegionDrawMode::getCornerText() const
{
    const std::optional<Pane> pane = m_keyboardPhase != KeyboardPhase::None ? getKeyboardPane() : std::nullopt;
    if (!pane)
    {
        return QString();
    }

    using H = PDFAppOcrRegionModesHelper;
    const QPointF viewPoint = pane->pageToView.map(m_end);
    const QString place = PDFAppOcrRegionTexts::getCornerPlaceText(H::getPercent(viewPoint.x(), pane->rect.left(), pane->rect.width()),
                                                                   H::getPercent(viewPoint.y(), pane->rect.top(), pane->rect.height()));
    const bool isRefused = m_start && !m_bandOutcome.isDone() && !m_bandOutcome.reason.isEmpty();
    return isRefused ? QStringLiteral("%1. %2").arg(place, m_bandOutcome.reason) : place;
}

bool PDFAppOcrRegionDrawMode::isKeyWanted(const QKeyEvent* event) const
{
    using H = PDFAppOcrRegionModesHelper;
    if (!event || !getKeyboardPane())
    {
        return false;
    }

    // Backspace goes back only where the keyboard draws
    return !H::getArrowStep(event).isNull() || H::isConfirmKey(event) || (m_keyboardPhase != KeyboardPhase::None && H::isBackKey(event));
}

bool PDFAppOcrRegionDrawMode::keyPress(QKeyEvent* event)
{
    if (!isKeyWanted(event))
    {
        return false;
    }

    // A band of the pointer is not mixed with the keyboard; a held Enter does not set both corners
    using H = PDFAppOcrRegionModesHelper;
    const QPointF viewStep = H::getArrowStep(event);
    const bool isPointerBand = m_start && m_keyboardPhase == KeyboardPhase::None;
    if (isPointerBand || (viewStep.isNull() && event->isAutoRepeat()))
    {
        return true;
    }

    // Each of them is the last call
    if (H::isBackKey(event))
    {
        goBack();
    }
    else if (m_keyboardPhase == KeyboardPhase::None)
    {
        startKeyboard();
    }
    else if (!viewStep.isNull())
    {
        moveCorner(viewStep);
    }
    else
    {
        confirmCorner();
    }
    return true;
}

void PDFAppOcrRegionDrawMode::startKeyboard()
{
    const std::optional<Pane> pane = getKeyboardPane();
    if (!pane)
    {
        return;
    }

    // The middle of the visible part of the page, at a whole pixel of the view
    const QRectF visible = pane->rect.intersected(QRectF(m_regions->getCanvas()->getVisibleViewRect()));
    const QPointF viewPoint = (visible.isEmpty() ? pane->rect : visible).center().toPoint();
    m_keyboardPhase = KeyboardPhase::FirstCorner;
    m_end = PDFAppOcrRegionModesHelper::limitPoint(pane->pageToView.inverted().map(viewPoint), m_regions->getPageBounds(m_pageIndex));
    updateView();
    m_regions->announce(getHelpText());
    m_regions->announce(getCornerText());
}

void PDFAppOcrRegionDrawMode::moveCorner(const QPointF& viewStep)
{
    const std::optional<Pane> pane = getKeyboardPane();
    if (!pane)
    {
        return;
    }

    // In the direction of the view (a rotated page too), held inside of the crop box
    const QPointF point = pane->pageToView.inverted().map(pane->pageToView.map(m_end) + viewStep);
    m_end = PDFAppOcrRegionModesHelper::limitPoint(point, m_regions->getPageBounds(m_pageIndex));
    m_isTooSmall = false;
    if (m_start)
    {
        m_bandOutcome = m_regions->checkDrawnRect(m_pageIndex, getBandRect());
    }
    updateView();
    m_regions->queueCornerAnnouncement();
    showCorner();
}

void PDFAppOcrRegionDrawMode::confirmCorner()
{
    const std::optional<Pane> pane = getKeyboardPane();
    if (!pane)
    {
        return;
    }

    m_regions->cancelCornerAnnouncement();
    if (m_keyboardPhase == KeyboardPhase::FirstCorner)
    {
        // The band starts empty; it is checked with the first move
        m_start = m_end;
        m_bandOutcome = PDFOCRPartOutcome::done();
        m_keyboardPhase = KeyboardPhase::OppositeCorner;
        updateView();
        m_regions->announce(PDFAppOcrRegionTexts::getFirstCornerSetText());
        m_regions->announce(getHelpText());
        return;
    }

    // As a click of the pointer: a band under the drag distance is not meant as a region
    const QPointF size = pane->pageToView.map(m_end) - pane->pageToView.map(*m_start);
    const qreal minimumSize = QApplication::startDragDistance();
    if (qAbs(size.x()) < minimumSize || qAbs(size.y()) < minimumSize)
    {
        m_isTooSmall = true;
        updateView();
        m_regions->announce(getHelpText());
        return;
    }

    // One undo step, or a refusal, which the regions part shows and says; the phase stays then. The regions part (the
    // owner of the mode) may go in the slots of the write.
    const QPointer<PDFAppOcrCanvasRegions> regions(m_regions);
    const PDFOCRPartOutcome outcome = m_regions->finishDrawing(m_pageIndex, m_type, getBandRect());
    if (!regions || !outcome.isDone())
    {
        return;
    }
    reset();
    updateView();
    regions->announce(PDFAppOcrRegionTexts::getRegionAddedText());
}

void PDFAppOcrRegionDrawMode::goBack()
{
    if (m_keyboardPhase == KeyboardPhase::OppositeCorner)
    {
        // The crosshair at the first corner again
        m_end = *m_start;
        m_start.reset();
        m_bandOutcome = PDFOCRPartOutcome::done();
        m_isTooSmall = false;
        m_keyboardPhase = KeyboardPhase::FirstCorner;
        m_regions->cancelCornerAnnouncement();
        updateView();
        m_regions->announce(getHelpText());
        m_regions->announce(getCornerText());
        showCorner();
        return;
    }

    reset();
    updateView();
    m_regions->announce(getHelpText());
}

void PDFAppOcrRegionDrawMode::showCorner() const
{
    const std::optional<Pane> pane = getKeyboardPane();
    PDFAppOcrCanvasPart* canvas = m_regions ? m_regions->getCanvas() : nullptr;
    if (pane && canvas)
    {
        const qreal size = PDFAppOcrRegionModesHelper::CROSSHAIR_SIZE;
        canvas->ensureVisible(QRectF(pane->pageToView.map(m_end) - QPointF(size, size), QSizeF(2.0 * size, 2.0 * size)));
    }
}

void PDFAppOcrRegionDrawMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    if (!painter || pageIndex != m_pageIndex)
    {
        return;
    }

    if (m_start)
    {
        paintBand(painter, pageToView);
    }

    // The crosshair of the keyboard over the band, with a line in the color of the surface around it
    if (m_keyboardPhase != KeyboardPhase::None)
    {
        using H = PDFAppOcrRegionModesHelper;
        const QPointF center = pageToView.map(m_end);
        const PDFThemeColors::Color token = m_type == PDFOCRRegionType::Exclude ? PDFThemeColors::AccentRedIcon : PDFThemeColors::AccentBlueIcon;
        PDFPainterStateGuard guard(painter);
        for (const bool isHalo : { true, false })
        {
            QPen pen(PDFStylePainter::color(isHalo ? PDFThemeColors::BgSurface : token), isHalo ? H::CROSSHAIR_HALO : H::CROSSHAIR_LINE);
            pen.setCosmetic(true);
            painter->setPen(pen);
            painter->drawLine(center - QPointF(H::CROSSHAIR_SIZE, 0.0), center + QPointF(H::CROSSHAIR_SIZE, 0.0));
            painter->drawLine(center - QPointF(0.0, H::CROSSHAIR_SIZE), center + QPointF(0.0, H::CROSSHAIR_SIZE));
        }
    }
}

void PDFAppOcrRegionDrawMode::paintBand(QPainter* painter, const QTransform& pageToView) const
{
    // The rubber band: dashed in the color of its type; a band, which would be refused, gray and dotted
    const QPolygonF polygon = pageToView.map(QPolygonF(getBandRect()));
    PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, true);
    if (m_bandOutcome.isDone())
    {
        const PDFThemeColors::Color token = m_type == PDFOCRRegionType::Exclude ? PDFThemeColors::AccentRedIcon : PDFThemeColors::AccentBlueIcon;
        QPen pen(PDFStylePainter::color(token), 1.5, Qt::DashLine);
        pen.setCosmetic(true);
        QColor fill = PDFStylePainter::color(token);
        fill.setAlpha(PDFAppOcrRegionModesHelper::BAND_FILL_ALPHA);
        painter->setPen(pen);
        painter->setBrush(fill);
    }
    else
    {
        QPen pen(PDFStylePainter::color(PDFThemeColors::AccentNeutralIcon), 1.5, Qt::DotLine);
        pen.setCosmetic(true);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
    }
    painter->drawPolygon(polygon);
}

Qt::CursorShape PDFAppOcrRegionDrawMode::getCursorShape() const
{
    return Qt::CrossCursor;
}

void PDFAppOcrRegionDrawMode::updateView() const
{
    PDFAppOcrRegionModesHelper::updateView(m_regions);
}

// -------------------------------------------------------------------------
// PDFAppOcrRegionSelectMode
// -------------------------------------------------------------------------

PDFAppOcrRegionSelectMode::PDFAppOcrRegionSelectMode(PDFAppOcrCanvasRegions* regions) :
    m_regions(regions),
    m_arbiter(regions ? regions->getArbiter() : nullptr)
{

}

PDFAppOcrRegionSelectMode::~PDFAppOcrRegionSelectMode()
{
    if (PDFAppOcrCanvasArbiter* arbiter = m_arbiter.data())
    {
        arbiter->forgetMode(this);
    }
}

QString PDFAppOcrRegionSelectMode::getId() const
{
    return QString::fromLatin1(MODE_ID);
}

QString PDFAppOcrRegionSelectMode::getHint() const
{
    // Frame 24: the status of the selected region
    return m_regions ? m_regions->getStatusText() : QString();
}

void PDFAppOcrRegionSelectMode::activate()
{

}

void PDFAppOcrRegionSelectMode::deactivate()
{
    // A drag in progress is dropped: nothing is written (the regions part forgets the selection with the mode)
    if (m_regions)
    {
        m_regions->cancelDrag();
    }
}

bool PDFAppOcrRegionSelectMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_regions)
    {
        return false;
    }

    const PDFAppOcrRegionSelection selection = m_regions->getSelectedRegion();
    const PDFOCRRegion* region = selection.isValid() && pointer.pageIndex == selection.pageIndex ? m_regions->getShownRegion(selection.regionId) : nullptr;
    if (region)
    {
        // A handle (above everything: the press reaches the mode first) resizes the region by its corner
        const int corner = m_regions->hitHandle(pointer);
        if (corner >= 0)
        {
            m_regions->beginDrag(pointer, corner);
            return true;
        }

        // Inside of the region: a word keeps its click (the hit order); elsewhere the press moves the region, the second
        // click of a double click opens its dialog
        const qreal grow = qMax<qreal>(0.0, pointer.tolerance);
        if (region->rect.normalized().adjusted(-grow, -grow, grow, grow).contains(pointer.pagePoint))
        {
            const PDFAppOcrCanvasArbiter* arbiter = m_regions->getArbiter();
            const PDFAppOcrCanvasHitProvider* words = arbiter ? arbiter->getHitProvider(PDFAppOcrHitKind::Word) : nullptr;
            if (words && words->hitTestNear(pointer.pageIndex, pointer.pagePoint, pointer.tolerance).kind == PDFAppOcrHitKind::Word)
            {
                return false;
            }

            if (pointer.isDoubleClick)
            {
                m_regions->queueCommand(PDFAppOcrCanvasRegions::Command::Properties, PDFAppOcrMenuTarget{ selection.pageIndex, 0, 0, selection.regionId });
                return true;
            }
            m_regions->beginDrag(pointer, -1);
            return true;
        }
    }

    // Another region: its provider selects it; nothing (the page, the track around it): the selection ends - the press
    // goes on to the hit order either way
    if (pointer.pageIndex < 0 || m_regions->hitRegion(pointer.pageIndex, pointer.pagePoint, pointer.tolerance).kind != PDFAppOcrHitKind::Region)
    {
        m_regions->clearSelection();
    }
    return false;
}

bool PDFAppOcrRegionSelectMode::mouseMove(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_regions || !m_regions->isDragging())
    {
        return false;
    }

    m_regions->dragTo(pointer);
    return true;
}

bool PDFAppOcrRegionSelectMode::mouseRelease(const PDFAppOcrCanvasPointer& pointer)
{
    if (!m_regions)
    {
        return false;
    }

    // The last call: one write of a finished drag
    m_regions->finishDrag(pointer);
    return true;
}

void PDFAppOcrRegionSelectMode::cancelPointer()
{
    if (m_regions)
    {
        m_regions->cancelDrag();
    }
}

bool PDFAppOcrRegionSelectMode::isKeyWanted(const QKeyEvent* event) const
{
    return m_regions && m_regions->getSelectedRegion().isValid() && PDFAppOcrRegionModesHelper::isDelete(event);
}

bool PDFAppOcrRegionSelectMode::keyPress(QKeyEvent* event)
{
    if (!isKeyWanted(event))
    {
        return false;
    }

    // Delete removes the selected region (one undo step; a refusal is shown); the last call
    const PDFAppOcrRegionSelection selection = m_regions->getSelectedRegion();
    m_regions->executeCommand(PDFAppOcrCanvasRegions::Command::Remove, PDFAppOcrMenuTarget{ selection.pageIndex, 0, 0, selection.regionId });
    return true;
}

}   // namespace pdf
