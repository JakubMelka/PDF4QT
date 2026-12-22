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
        arbiter->removeMode(this);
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

PDFOCRPartOutcome PDFAppOcrRegionDrawMode::getKeyboardOutcome()
{
    return PDFOCRPartOutcome::notBuilt("O7");
}

QString PDFAppOcrRegionDrawMode::getHint() const
{
    return PDFAppOcrRegionTexts::getDrawHint(m_type);
}

QString PDFAppOcrRegionDrawMode::getHelpText() const
{
    // A band, which would be refused, says why in the help chip
    if (m_start && !m_bandOutcome.isDone() && !m_bandOutcome.reason.isEmpty())
    {
        return m_bandOutcome.reason;
    }
    return PDFAppOcrRegionTexts::getDrawHelp(m_type);
}

void PDFAppOcrRegionDrawMode::activate()
{
    m_start.reset();
    m_bandOutcome = PDFOCRPartOutcome::done();
}

void PDFAppOcrRegionDrawMode::deactivate()
{
    // The band in progress is dropped: nothing is written
    m_start.reset();
    m_bandOutcome = PDFOCRPartOutcome::done();
}

bool PDFAppOcrRegionDrawMode::mousePress(const PDFAppOcrCanvasPointer& pointer)
{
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
    if (!m_start || pointer.pageIndex != m_pageIndex)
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
    if (!m_start)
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
    m_start.reset();
    m_bandOutcome = PDFOCRPartOutcome::done();
    updateView();
}

void PDFAppOcrRegionDrawMode::paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const
{
    if (!painter || pageIndex != m_pageIndex || !m_start)
    {
        return;
    }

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
        arbiter->removeMode(this);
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
