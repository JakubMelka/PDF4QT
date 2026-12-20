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
/// A member of the regions part (its owner, which outlives it); it leaves the arbiter in its destructor (the rule of
/// the two sides). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrRegionDrawMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.regionDraw";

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

    virtual QString getId() const override;
    virtual QString getHint() const override;
    virtual QString getHelpText() const override;
    virtual void activate() override;
    virtual void deactivate() override;
    virtual bool mousePress(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseMove(const PDFAppOcrCanvasPointer& pointer) override;
    virtual bool mouseRelease(const PDFAppOcrCanvasPointer& pointer) override;
    virtual void cancelPointer() override;
    virtual void paint(QPainter* painter, PDFInteger pageIndex, const QTransform& pageToView) const override;
    virtual Qt::CursorShape getCursorShape() const override;

private:
    void updateView() const;

    PDFAppOcrCanvasRegions* m_regions = nullptr;    ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    PDFInteger m_pageIndex = -1;
    PDFOCRRegionType m_type = PDFOCRRegionType::Recognize;
    std::optional<QPointF> m_start;                 ///< The press in the page space
    QPointF m_end;
    PDFOCRPartOutcome m_bandOutcome;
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
