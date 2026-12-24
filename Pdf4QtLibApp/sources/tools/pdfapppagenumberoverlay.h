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

#ifndef PDFAPPPAGENUMBEROVERLAY_H
#define PDFAPPPAGENUMBEROVERLAY_H

#include "pdfappglobal.h"
#include "pdfapptooldragsource.h"
#include "pdfapptoolkeys.h"

#include "pdfcontentappender.h"

#include <QColor>
#include <QPointer>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>

#include <optional>

namespace pdf
{

class PDFAppToolPageStage;

/// The box of the page number over the page of the stage of Add Page Numbers (edit-page-numbers,
/// -empty, -drawing): the box dashed in bg/accent with four corner handles and the number of the
/// page drawn inside of it by its alignment, vertically in the middle of the box (the middle of the
/// line is half of the cap height above its base line - the rule of PDFContentAppender, contract 7).
///
/// Modes: Empty - nothing is shown, no input (the box is not placed yet); Drawing - two clicks give
/// the corners of a new box (or a press at one corner, a drag and the release at the other one; a
/// second click within getDrawDistance of the first one is ignored, isCornerTooClose), the guide
/// lines go through the cursor, a right click starts over, the key C switches the large cross over
/// the whole stage; Placed - a drag inside moves the box, a drag
/// of a corner changes its size; the arrows move the box by a unit (Ctrl: 10 units), Shift + the
/// arrows change its size (the right and the bottom side). An inactive overlay shows the box and the
/// number and takes no input (the run, the result dialog).
///
/// Contract:
///  - The rectangles are in the coordinates of the page of the stage (units, the origin at the top
///    left corner of the page as shown, PDFAppToolPageStage::getPageToStageTransform); the box never
///    leaves its bounds and is never smaller than getMinimumSize; never mirrored for right-to-left.
///  - Ownership: a child of its stage (PDFAppToolPageStage::addOverlay); the GUI of the tool holds it
///    by a QPointer, the overlay holds the stage by a QPointer.
///  - rectChanged during a drag (no undo step); rectChosen at the end of a drag, by a key and by the
///    second corner of a drawing (one undo step of the tool); dragFinished at the end of a drag, which
///    changed nothing (Esc, a release at its start); drawingChanged when the first corner is placed or
///    forgotten, a second corner is ignored or the cross is switched. Every signal is the last call (a
///    slot may delete the overlay); the setters never emit. Thread: GUI only.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPageNumberOverlay : public QWidget, public IPDFAppToolDragSource
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// edit-page-numbers: the handles 7 x 7 at the corners, the dashed box of 1 px, the first corner
    /// of a drawing a dot of 8
    static constexpr int HANDLE_SIZE = 7;
    static constexpr qreal BOX_WIDTH = 1.0;
    static constexpr qreal POINT_SIZE = 8.0;

    /// The pixel size of the font, in which the number is measured (the painter scales it)
    static constexpr int REFERENCE_PIXEL_SIZE = 100;

    /// The drag distance of the platform (QStyleHints::startDragDistance, pixels of the stage): a release of the
    /// press of the first corner closer to the press than it in both directions is a click, a farther one is the
    /// second corner; a second click closer to the first click than it in both directions is ignored. Both
    /// points as they were clicked (raw positions, never bounded to the page)
    static qreal getDrawDistance();

    enum class Mode
    {
        Empty,      ///< No box (not placed yet)
        Drawing,    ///< Two clicks give the corners of the box
        Placed      ///< The box with its handles and the number
    };

    enum class Part
    {
        None,
        Inside,
        TopLeft,
        TopRight,
        BottomRight,
        BottomLeft
    };

    /// \param stage The stage, over whose page the box lies (the parent)
    explicit PDFAppPageNumberOverlay(PDFAppToolPageStage* stage);
    virtual ~PDFAppPageNumberOverlay() override;

    /// The keys of the overlay in the mode (its handler and the list of the dialog Keyboard shortcuts): of the placed
    /// box, of a drawing; Empty has none
    static PDFAppToolKeyGroup getKeyGroup(Mode mode);

    Mode getMode() const { return m_mode; }

    /// The area, which the box never leaves (the page)
    void setBounds(const QRectF& bounds);
    const QRectF& getBounds() const { return m_bounds; }

    /// The smallest width and height of the box (units of the page)
    void setMinimumSize(qreal minimumSize);
    qreal getMinimumSize() const { return m_minimumSize; }

    /// The placed box (mode Placed, no signal; a drawing in progress ends)
    void setPlaced(const QRectF& rect);

    /// No box (mode Empty, no signal)
    void setEmpty();

    /// Starts a new drawing (mode Drawing, no signal): the overlay takes the focus; the box placed
    /// before is shown again by stopDrawing
    void startDrawing();

    /// Ends the drawing without a box (no signal): the mode before it comes back
    void stopDrawing();

    /// The first corner of a drawing (none before the first click)
    const std::optional<QPointF>& getFirstCorner() const { return m_firstCorner; }

    /// The last second corner of the drawing was too close to the first one and was ignored
    bool isCornerTooClose() const { return m_isCornerTooClose; }

    /// The number is drawn with its base line \p capHeight / 2 x the font size below the middle of the box
    /// (the cap height of the run, PDFDocumentToolPageNumberPlacement::line.capHeight, a part of the font
    /// size); 0 = the cap height of the font of the stage (QFontMetricsF::capHeight)
    void setCapHeight(qreal capHeight);
    qreal getCapHeight() const { return m_capHeight; }

    /// The large cross of the drawing (the key C)
    bool isCrossShown() const { return m_isCrossShown; }

    /// The box is shown and takes no input
    void setInactive(bool isInactive);
    bool isInactive() const { return m_isInactive; }

    /// The box (units of the page)
    const QRectF& getRect() const { return m_rect; }

    /// The number drawn in the box: its text, the font family, the font size (units of the page), the
    /// color and the horizontal anchor of the line in the box
    void setNumber(const QString& text, const QString& family, qreal fontSize, const QColor& color, PDFContentAppenderLinePlacement::HorizontalAnchor alignment);
    const QString& getText() const { return m_text; }
    const QString& getFamily() const { return m_family; }
    qreal getFontSize() const { return m_fontSize; }
    const QColor& getColor() const { return m_color; }
    PDFContentAppenderLinePlacement::HorizontalAnchor getAlignment() const { return m_alignment; }

    /// The start of the base line of the number in the coordinates of the overlay and the scale of
    /// the reference font (REFERENCE_PIXEL_SIZE) to the font on the stage
    QPointF getTextOrigin(qreal* scale) const;

    /// A drag of the box or of its handle is in progress
    bool isDragging() const { return m_dragPart != Part::None; }

    /// Esc during a drag: the box returns, nothing is chosen. \returns false without a drag
    bool cancelDrag();

    /// A right click or Esc in a drawing: the first corner is forgotten (drawingChanged is the last call)
    bool restartDrawing();

    // IPDFAppToolDragSource: a drag of the box, or a drawing with its first corner
    virtual bool isToolDragActive() const override;
    virtual void cancelToolDrag() override;

    /// The box and the handles in the coordinates of the overlay
    QRectF getBoxRect() const;
    QRectF getHandleRect(Part part) const;

    /// The part of the box at a position of the overlay
    Part getPartAt(const QPointF& position) const;

    /// The box bounded by the bounds and the minimum size
    QRectF bound(const QRectF& rect) const;

    /// A point of the overlay in the coordinates of the page, bounded by the bounds
    QPointF toPage(const QPointF& position) const;

Q_SIGNALS:
    /// The box moves or changes its size during a drag
    void rectChanged(const QRectF& rect);

    /// The user has finished a change of the box (the end of a drag, a key, the second click)
    void rectChosen(const QRectF& rect);

    /// A drawing has its first corner, has forgotten it, has ignored a second corner, or the cross is switched
    void drawingChanged();

    /// A drag has ended without a change of the box: Esc (cancelDrag) or a release at its start
    void dragFinished();

protected:
    virtual bool event(QEvent* event) override;
    virtual void paintEvent(QPaintEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseMoveEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void keyPressEvent(QKeyEvent* event) override;
    virtual void focusInEvent(QFocusEvent* event) override;
    virtual void focusOutEvent(QFocusEvent* event) override;

private:
    /// Ids of the keys of getKeyGroup
    enum KeyId
    {
        KeyMove,
        KeyMoveMore,
        KeyResize,
        KeyResizeMore,
        KeyCross
    };

    /// The box after a drag of \p part by \p delta (units of the page) from \p start
    QRectF getDraggedRect(Part part, const QRectF& start, const QPointF& delta) const;

    /// The box of the two corners of a drawing (at least the minimum size)
    QRectF getDrawnRect(const QPointF& first, const QPointF& second) const;

    /// Two positions of the overlay are closer than getDrawDistance in both directions
    static bool isWithinDrawDistance(const QPointF& first, const QPointF& second);

    /// A position of the overlay is within getDrawDistance of the first click (as it was clicked)
    bool isTooCloseToFirstCorner(const QPointF& position) const;

    void updateCursor(Part part);
    void updateFocusPolicy();
    void paintBox(QPainter* painter, const QRectF& box, bool isWithHandles) const;
    void paintNumber(QPainter* painter) const;
    void paintDrawing(QPainter* painter) const;

    QPointer<PDFAppToolPageStage> m_stage;
    Mode m_mode = Mode::Empty;
    Mode m_modeBeforeDrawing = Mode::Empty;
    QRectF m_bounds;
    QRectF m_rect;
    qreal m_minimumSize = 3.0;
    bool m_isInactive = false;
    bool m_isCrossShown = false;

    QString m_text;
    QString m_family;
    qreal m_fontSize = 12.0;
    QColor m_color = QColor(0, 0, 0);
    PDFContentAppenderLinePlacement::HorizontalAnchor m_alignment = PDFContentAppenderLinePlacement::HorizontalAnchor::Center;

    qreal m_capHeight = 0.0;

    std::optional<QPointF> m_firstCorner;   ///< The first corner of a drawing (page coordinates, bounded to the page)
    std::optional<QPointF> m_firstClick;    ///< The first corner as it was clicked (page coordinates, not bounded)
    std::optional<QPointF> m_drawPress;     ///< The press of the first corner, until its release (overlay coordinates)
    bool m_isCornerTooClose = false;
    std::optional<QPointF> m_cursor;        ///< The cursor over the overlay (its coordinates)

    Part m_dragPart = Part::None;
    QPointF m_dragStart;                    ///< The position of the press (page coordinates)
    QRectF m_dragStartRect;
};

}   // namespace pdf

#endif // PDFAPPPAGENUMBEROVERLAY_H
