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

#ifndef PDFAPPOCRSNIPPET_H
#define PDFAPPOCRSNIPPET_H

#include "pdfappglobal.h"
#include "pdfocrcanvasimages.h"

#include <QImage>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QWidget>

class QPaintEvent;

namespace pdf
{

/// THE IMAGE OF A WORD IN ITS LINE (stage O3, builds B3 and B7): the snippet of the image of the canvas in the card of
/// the tab Review (frames convert-ocr-review 59, -review-word 63, -review-corrected 64: the word in an accent box) and
/// in the dialog Add text line (frame convert-ocr-text-line 73: the drawn area). It only draws: its owner asks
/// PDFOCRCanvasSnippets for the snippet and gives it here (setSnippet); without one the placeholder (a muted area)
/// is drawn. The snippet is shown whole, scaled down to the widget, never enlarged beyond twice its pixels. GUI thread.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppOcrWordSnippetView : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// The height of the snippet of the card of a word (frame 59) and of the dialog (frame 73)
    static constexpr int WORD_HEIGHT = 44;
    static constexpr int AREA_HEIGHT = 48;

    /// The widest snippet asked for (pixels; the card of the panel is narrower)
    static constexpr int MAXIMUM_WIDTH = 420;

    explicit PDFAppOcrWordSnippetView(int height, QWidget* parent);
    virtual ~PDFAppOcrWordSnippetView() override;

    /// The snippet to draw (an empty image: the placeholder)
    void setSnippet(const PDFOCRCanvasSnippet& snippet);
    void clear();

    bool hasImage() const { return !m_image.isNull(); }
    const QImage& getImage() const { return m_image; }
    const QRectF& getMarkRect() const { return m_markRect; }

    /// The size of the snippet to ask for (the pixels of the widget on its screen, at most MAXIMUM_WIDTH wide)
    QSize getRequestSize() const;

    /// The area of the page a snippet of a word shows: the box of the word in the middle, the area in the shape of
    /// \p shape (width / height) with the height of two boxes, at least the word and one box of room on each side
    static QRectF getWordArea(const QRectF& wordRect, const QSizeF& shape);

    /// The area of a drawn rectangle: the rectangle with a margin of a quarter of its height around
    static QRectF getRectangleArea(const QRectF& rect);

    virtual QSize sizeHint() const override;

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    /// The rectangle of the widget the image is drawn into (the shape of the image kept, centered)
    QRectF getImageRect() const;

    QImage m_image;
    QRectF m_markRect;
    int m_height = WORD_HEIGHT;
};

}   // namespace pdf

#endif // PDFAPPOCRSNIPPET_H
