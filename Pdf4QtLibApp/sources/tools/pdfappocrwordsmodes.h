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

#ifndef PDFAPPOCRWORDSMODES_H
#define PDFAPPOCRWORDSMODES_H

#include "pdfappglobal.h"
#include "pdfapphomedialogs.h"
#include "pdfappocrcanvas.h"
#include "pdfglobal.h"
#include "pdfocrmodel.h"

#include <QPointer>
#include <QPointF>
#include <QString>

#include <optional>

namespace pdf
{

class PDFAppOcrCanvasWords;
class PDFAppOcrWordSnippetView;
class PDFLineEdit;

/// EDIT BOX (frame convert-ocr-review-edit-box): the box of ONE word with four handles at its corners
/// (the Handle provider answers them). A drag inside of the box moves it, a drag of a handle moves
/// that corner with the opposite corner fixed - in the frame of the word (its writing direction), so
/// a rotated box stays a rotated rectangle with its order of corners. The release of a finished drag
/// writes the box: PDFOCRReviewEdits::getPageEditGuard, then ONE PDFOCRSession::setWordQuad (one undo
/// step; a refusal is shown, nothing written). The arrows move the box by a pixel of the view (Shift:
/// ten), Ctrl + the arrows move its trailing / top edge - each press one step. Enter ends the mode,
/// Esc too (the arbiter); a drag in progress, which the mode ends (Esc, a page change, a new revision,
/// the retire of the canvas) writes nothing.
///
/// A member of the words part (its owner, which outlives it); it leaves the arbiter in its destructor
/// (the rule of the two sides). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrEditBoxMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.editBox";

    explicit PDFAppOcrEditBoxMode(PDFAppOcrCanvasWords* words);
    virtual ~PDFAppOcrEditBoxMode() override;

    /// The word of the next activation (the words part sets it before it activates the mode)
    void setWord(PDFInteger pageIndex, int wordId);
    PDFInteger getPageIndex() const { return m_pageIndex; }
    int getWordId() const { return m_wordId; }

    /// The box shown now (the drag in progress, else the box of the word)
    const PDFOCRQuad& getQuad() const { return m_dragQuad ? *m_dragQuad : m_quad; }

    /// A drag of the box runs
    bool isDragging() const { return m_drag != Drag::None; }

    /// The steps written since the activation (tests)
    int getWrittenStepCount() const { return m_writtenStepCount; }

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

    /// The box with its corner \p corner (0 - 3 of PDFOCRQuad) at \p point and the opposite corner
    /// fixed, in the frame of the writing direction of \p quad; the sides at least \p minimumSize
    static PDFOCRQuad moveCorner(const PDFOCRQuad& quad, int corner, const QPointF& point, qreal minimumSize);

private:
    enum class Drag
    {
        None,
        Move,
        Corner
    };

    /// The box of the word from the session (false = the word is gone)
    bool readQuad();

    /// Writes the box (the guard, one undo step). \returns it was written
    bool writeQuad(const PDFOCRQuad& quad);

    /// The box of the drag at the point of the page, kept on the page (a move stops at the edge, a corner is held
    /// inside of the crop box)
    PDFOCRQuad getDraggedQuad(const QPointF& pagePoint) const;

    PDFAppOcrCanvasWords* m_words = nullptr;        ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    PDFInteger m_pageIndex = -1;
    int m_wordId = 0;
    QString m_wordText;
    PDFOCRQuad m_quad;
    std::optional<PDFOCRQuad> m_dragQuad;
    Drag m_drag = Drag::None;
    int m_dragCorner = -1;
    QPointF m_pressPoint;                           ///< In the page space
    QPointF m_pressViewPoint;
    qreal m_minimumSize = 0.0;                      ///< MINIMUM_DRAG_SIZE pixels in the page space (of the press)
    int m_writtenStepCount = 0;
};

/// ADD TEXT LINE (frames convert-ocr-text-line-drawing, -text-line): the rubber band (accent, dashed)
/// of a rectangle of the view on ONE page; its release hands the rectangle (its corners mapped to
/// the page: bottom-left, bottom-right, top-right, top-left of the view, so the line reads along the
/// screen) to the words part, which asks for the text (the dialog). A rectangle smaller than
/// MINIMUM_DRAG_SIZE pixels is dropped and the drawing goes on. The guard is asked by the words
/// part BEFORE the mode starts.
///
/// A member of the words part (its owner, which outlives it). GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrTextLineMode : public PDFAppOcrCanvasMode
{
public:
    static constexpr const char* MODE_ID = "ocr.textLine";

    explicit PDFAppOcrTextLineMode(PDFAppOcrCanvasWords* words);
    virtual ~PDFAppOcrTextLineMode() override;

    void setPage(PDFInteger pageIndex) { m_pageIndex = pageIndex; }
    PDFInteger getPageIndex() const { return m_pageIndex; }

    /// The band is drawn (a drag runs) / the band waits for the text of its line
    bool isDrawing() const { return m_start.has_value(); }

    /// The rectangle waiting for its text (the dialog is open), in the page space
    const std::optional<PDFOCRQuad>& getPendingQuad() const { return m_pendingQuad; }
    void setPendingQuad(const std::optional<PDFOCRQuad>& quad) { m_pendingQuad = quad; }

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

    /// The quad of the rectangle of the view (corners mapped back to the page); invalid for a
    /// transform, which cannot be inverted
    static PDFOCRQuad createQuad(const QRectF& viewRect, const QTransform& pageToView);

private:
    PDFAppOcrCanvasWords* m_words = nullptr;        ///< The owner
    QPointer<PDFAppOcrCanvasArbiter> m_arbiter;
    PDFInteger m_pageIndex = -1;
    std::optional<QPointF> m_start;                 ///< The press in the page space
    QPointF m_end;
    std::optional<PDFOCRQuad> m_pendingQuad;
};

/// INSERT A WORD AFTER (frame convert-ocr-review-insert-word, w 460, blue): "Insert a word after
/// “deve1oped”", the line and the block of the word, the field "Text of the missing word", Cancel |
/// Insert Word (Primary, plus; enabled for one valid word without a space). Accepted, the words part
/// inserts the word (its box estimated). Opened by PDFAppDialogAnswer::show (no nested event loop).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrInsertWordDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 460;

    /// \param lineNumber, blockNumber The line in its block and the block, from 1
    explicit PDFAppOcrInsertWordDialog(const QString& wordText, int lineNumber, int blockNumber, QWidget* parent);
    virtual ~PDFAppOcrInsertWordDialog() override;

    /// The text typed (trimmed)
    QString getText() const;

    /// The text is one word the session takes
    static bool isValidWord(const QString& text);

    PDFLineEdit* getField() const { return m_field.data(); }
    QPushButton* getInsertButton() const { return m_insertButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

private:
    void onTextChanged();
    void onInsertClicked();

    QPointer<PDFLineEdit> m_field;
    QPointer<QPushButton> m_insertButton;
    QPointer<QPushButton> m_cancelButton;
};

/// ADD TEXT LINE (frame convert-ocr-text-line, w 460, blue): "Add text line", the page of the drawn
/// rectangle, the image snippet of the drawn area (stage O3 B7: cut from the image of the canvas by the
/// words part, the placeholder until it is there), the field "Text of the line", Cancel | Add Line
/// (Primary, plus; enabled for a valid text). Accepted, the words part adds the line
/// (PDFOCRReviewEdits::addTextLine).
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrTextLineDialog : public PDFAppCardDialog
{
    Q_OBJECT

private:
    using BaseClass = PDFAppCardDialog;

public:
    static constexpr int WIDTH = 460;

    explicit PDFAppOcrTextLineDialog(PDFInteger pageIndex, QWidget* parent);
    virtual ~PDFAppOcrTextLineDialog() override;

    /// The text typed (simplified)
    QString getText() const;

    /// The text is a line the session takes
    static bool isValidLine(const QString& text);

    PDFLineEdit* getField() const { return m_field.data(); }
    QPushButton* getAddButton() const { return m_addButton.data(); }
    QPushButton* getCancelButton() const { return m_cancelButton.data(); }

    /// The image of the drawn area (B7)
    PDFAppOcrWordSnippetView* getSnippetView() const;

private:
    void onTextChanged();
    void onAddClicked();

    QPointer<PDFLineEdit> m_field;
    QPointer<QPushButton> m_addButton;
    QPointer<QPushButton> m_cancelButton;
    QPointer<PDFAppOcrWordSnippetView> m_snippetView;
};

}   // namespace pdf

#endif // PDFAPPOCRWORDSMODES_H
