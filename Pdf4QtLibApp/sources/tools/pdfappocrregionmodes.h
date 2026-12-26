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

#ifndef PDFAPPOCRREGIONMODES_H
#define PDFAPPOCRREGIONMODES_H

#include "pdfappglobal.h"
#include "pdfappocrcanvas.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"
#include "pdfocrparts.h"

#include <QPointer>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <optional>

class QKeyEvent;
class QPainter;

namespace pdf
{

class PDFAppOcrCanvasRegions;

/// ADD REGION / ADD EXCLUDED REGION (frame convert-ocr-region-drawing 26): the rubber band of a rectangle on ONE page
/// (the page and the type are set before the activation; the guard is asked by the regions part BEFORE the mode
/// starts). While it is dragged the band is checked (PDFAppOcrCanvasRegions::checkDrawnRect = checkRegion): an
/// accepted band is dashed in the color of its type (blue / red), a refused one gray and dotted, and its reason is
/// the help chip. The release hands the rectangle to the regions part (finishDrawing: one undo step, the new region
/// selected from the event loop); a refused rectangle is shown with its reason and the drawing goes on. Esc ends the
/// mode (the arbiter); a band, which the mode drops (Esc, a page change, a new revision, the retire), writes nothing.
///
/// THE KEYBOARD (stage O7): the same mode, the same guard before it, the same check of the band and the same
/// finishDrawing - no second way to a region. The point of the keyboard starts at a whole pixel of the view, so its
/// steps are places a pointer can have; it is kept in the page space (a zoom does not move it).
///  - K1 The phase None until the first key of the mode; an arrow, Enter or Space starts the phase FirstCorner with a
///    crosshair in the middle of the visible part of the page. "Add region" of the panel and of the menu gives the canvas
///    the focus.
///  - K2 The arrows move the crosshair in the direction of the view (a rotated page too), KEYBOARD_STEP pixels of the
///    view, with Shift KEYBOARD_LARGE_STEP (as the mode Edit box), with Ctrl KEYBOARD_JUMP; never outside of the crop box
///    of the page; the canvas scrolls so that the crosshair stays visible.
///  - K3 Enter or Space sets the corner: the phase OppositeCorner, the arrows move the other corner, the band is drawn
///    and checked as with the pointer (isDrawing, getBandRect, getBandOutcome answer for it too). Enter or Space then
///    calls finishDrawing: one undo step; a refused band keeps the phase and says its reason. A band under
///    QApplication::startDragDistance() in either direction adds nothing, the help chip says so.
///  - K4 Backspace goes back to FirstCorner (the crosshair at the first corner), in the phase FirstCorner to None. Esc
///    ends the mode by the arbiter as ever. A press of the pointer drops the keyboard phase and starts its own band.
///  - K5 The mode takes ONLY these keys (keyPress, isKeyWanted): R and Shift+R do nothing while a mode is active
///    (PDFAppOcrCanvasRegions::canWalkRegions), [ and ] and the zoom go on to their owners, Tab leaves the canvas; the
///    arrows of the words and of the handles belong to other modes, and only one mode is active. An arrow with other
///    modifiers than one of Shift and Ctrl, and Enter, Space, Backspace with any modifier, are not taken; the repeat of
///    a held Enter, Space or Backspace is taken and does nothing.
///  - K6 The screen reader (QAccessibleAnnouncementEvent of the canvas view, polite): the start of each phase with what
///    the keys do, the place of the corner in percent of the page (PDFAppLocale) KEYBOARD_ANNOUNCE_DELAY after the last
///    move - never one per key repeat -, the reason of a refused band, "Region added". The help chip says the same.
///
/// A member of the regions part (its owner, which outlives it); it leaves the arbiter in its destructor (the rule of
/// the two sides). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionDrawMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.regionDraw";

    /// The phase of a region drawn by the keyboard (K1 - K4)
    enum class KeyboardPhase
    {
        None,
        FirstCorner,
        OppositeCorner
    };

    static constexpr int KEYBOARD_STEP = 1;                 ///< Pixels of the view
    static constexpr int KEYBOARD_LARGE_STEP = 10;          ///< With Shift
    static constexpr int KEYBOARD_JUMP = 100;               ///< With Ctrl
    static constexpr int KEYBOARD_ANNOUNCE_DELAY = 400;     ///< Milliseconds after the last move

    explicit PDFAppOcrRegionDrawMode(PDFAppOcrCanvasRegions* regions);
    virtual ~PDFAppOcrRegionDrawMode() override;

    /// The page and the type of the next activation
    void setTarget(PDFInteger pageIndex, PDFOCRRegionType type);
    PDFInteger getPageIndex() const { return m_pageIndex; }
    PDFOCRRegionType getType() const { return m_type; }

    /// A band is dragged
    bool isDrawing() const { return m_start.has_value(); }

    /// The band in the page space (empty without a drag) and its check (Done without a drag)
    QRectF getBandRect() const;
    const PDFOCRPartOutcome& getBandOutcome() const { return m_bandOutcome; }

    KeyboardPhase getKeyboardPhase() const { return m_keyboardPhase; }

    /// The corner the arrows move, in the page space (nullopt in the phase None)
    std::optional<QPointF> getKeyboardPoint() const;

    /// The announcement of the corner after the last move: its place in percent of the page, with the reason of a band
    /// that would be refused; empty in the phase None
    QString getCornerText() const;

    virtual QString getId() const override;
    virtual QString getHint() const override;
    virtual QString getHelpText() const override;
    virtual void activate() override;
    virtual void deactivate() override;
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool isKeyWanted(const QKeyEvent* event) const override;
    virtual void paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const override;
    virtual Qt::CursorShape getCursorShape() const override;

private:
    void updateView() const;
    void paintBand(QPainter* painter, const QTransform& pageToView) const;

    /// Nothing is drawn: no band, no phase of the keyboard, no waiting announcement
    void reset();

    /// The pane of the page the keyboard draws on (the first shown one, of which something is visible) with its
    /// transform; nullopt = the page of the mode is not shown
    struct Pane
    {
        QRectF rect;
        QTransform pageToView;
    };
    std::optional<Pane> getKeyboardPane() const;

    void startKeyboard();
    void moveCorner(const QPointF& viewStep);
    void confirmCorner();
    void goBack();

    /// The corner scrolled into the visible part of the canvas
    void showCorner() const;

    PDFAppOcrCanvasRegions* m_regions = nullptr;    ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    PDFInteger m_pageIndex = -1;
    PDFOCRRegionType m_type = PDFOCRRegionType::Recognize;
    std::optional<QPointF> m_start;                 ///< The press, or the first corner set by the keyboard, in the page space
    QPointF m_end;                                  ///< The pointer, or the corner the keyboard moves
    PDFOCRPartOutcome m_bandOutcome;
    KeyboardPhase m_keyboardPhase = KeyboardPhase::None;
    bool m_isTooSmall = false;                      ///< Enter found the band under the drag distance (until the next key)
};

/// THE SELECTED REGION (frames convert-ocr-regions 24, -region-context 25): the mode is active while a region is
/// selected (PDFAppOcrCanvasRegions holds the selection; its hint is the status of frame 24, Esc deselects). It gets
/// the pointer first, so its four corner handles win over the words (the kind Handle of the arbiter is the words'): a
/// press on a handle resizes the region by that corner, a press inside of the region where no word lies moves it (a
/// word inside of the region keeps its click - the hit order); a double click opens the dialog of the region. A press
/// elsewhere is not taken: on another region its provider selects that one, on nothing the selection ends. Delete
/// removes the region. The drags are the regions part's (beginDrag, one write per finished drag); the region with its
/// handles is drawn by the canvas (PDFAppOcrCanvasRegions::paintRegions).
///
/// A member of the regions part. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionSelectMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.regionSelect";

    explicit PDFAppOcrRegionSelectMode(PDFAppOcrCanvasRegions* regions);
    virtual ~PDFAppOcrRegionSelectMode() override;

    virtual QString getId() const override;
    virtual QString getHint() const override;
    virtual void activate() override;
    virtual void deactivate() override;
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;
    virtual bool keyPress(QKeyEvent* event) override;
    virtual bool isKeyWanted(const QKeyEvent* event) const override;

private:
    PDFAppOcrCanvasRegions* m_regions = nullptr;    ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
};

}   // namespace pdf

#endif // PDFAPPOCRREGIONMODES_H
