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

#include "pdfappocrsnippet.h"
#include "pdfstylepainter.h"
#include "pdfthemecolors.h"

#include <QPainter>
#include <QPaintEvent>
#include <QPen>

#include <cmath>

namespace pdf
{

PDFAppOcrWordSnippetView::PDFAppOcrWordSnippetView(int height, QWidget* parent) :
    BaseClass(parent),
    m_height(qMax(1, height))
{
    setObjectName(QStringLiteral("ocrWordSnippet"));
    setFixedHeight(m_height);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
}

PDFAppOcrWordSnippetView::~PDFAppOcrWordSnippetView()
{

}

void PDFAppOcrWordSnippetView::setSnippet(const PDFOCRCanvasSnippet& snippet)
{
    m_image = snippet.image;
    m_markRect = snippet.image.isNull() ? QRectF() : snippet.markRect;
    update();
}

void PDFAppOcrWordSnippetView::clear()
{
    if (!m_image.isNull() || !m_markRect.isNull())
    {
        m_image = QImage();
        m_markRect = QRectF();
        update();
    }
}

QSize PDFAppOcrWordSnippetView::getRequestSize() const
{
    // The device pixels of the widget (before it is shown and laid out: the widest one)
    const qreal ratio = qMax<qreal>(1.0, devicePixelRatioF());
    const int logicalWidth = qBound(1, isVisible() && width() > 1 ? width() : MAXIMUM_WIDTH, MAXIMUM_WIDTH);
    return QSize(qMax(1, int(std::lround(logicalWidth * ratio))), qMax(1, int(std::lround(m_height * ratio))));
}

QRectF PDFAppOcrWordSnippetView::getWordArea(const QRectF& wordRect, const QSizeF& shape)
{
    if (wordRect.isEmpty() || shape.isEmpty())
    {
        return QRectF();
    }

    // The height of two boxes; the width in the shape of the widget, at least the word with a box on each side
    const qreal height = wordRect.height() * 2.0;
    const qreal width = qMax(height * shape.width() / shape.height(), wordRect.width() + wordRect.height() * 2.0);
    return QRectF(wordRect.center().x() - width * 0.5, wordRect.center().y() - height * 0.5, width, height);
}

QRectF PDFAppOcrWordSnippetView::getRectangleArea(const QRectF& rect)
{
    if (rect.isEmpty())
    {
        return QRectF();
    }

    const qreal margin = rect.height() * 0.25;
    return rect.adjusted(-margin, -margin, margin, margin);
}

QSize PDFAppOcrWordSnippetView::sizeHint() const
{
    return QSize(MAXIMUM_WIDTH / 2, m_height);
}

QRectF PDFAppOcrWordSnippetView::getImageRect() const
{
    const QRectF bounds(rect());
    if (m_image.isNull() || bounds.isEmpty())
    {
        return QRectF();
    }

    // The shape of the image kept, at most twice its logical pixels (a small image is not blown up)
    const qreal ratio = qMax<qreal>(1.0, m_image.devicePixelRatio());
    const QSizeF logical(m_image.width() / ratio, m_image.height() / ratio);
    const qreal factor = qMin(qMin(bounds.width() / logical.width(), bounds.height() / logical.height()), 2.0);
    const QSizeF size(logical.width() * factor, logical.height() * factor);
    return QRectF(bounds.center().x() - size.width() * 0.5, bounds.center().y() - size.height() * 0.5, size.width(), size.height());
}

void PDFAppOcrWordSnippetView::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF bounds(rect());
    const PDFStylePainter::Radii radii(4);

    // The placeholder, and the frame of a snippet: the subtle area of the card
    PDFStylePainter::fill(&painter, bounds, radii, PDFThemeColors::BgSubtle);
    const QRectF imageRect = getImageRect();
    if (!imageRect.isEmpty())
    {
        painter.drawImage(imageRect, m_image);

        // The mark of the word (frame 59: the accent box), mapped from the pixels of the image
        if (!m_markRect.isEmpty())
        {
            const qreal scaleX = imageRect.width() / qMax(1, m_image.width());
            const qreal scaleY = imageRect.height() / qMax(1, m_image.height());
            const QRectF mark(imageRect.x() + m_markRect.x() * scaleX, imageRect.y() + m_markRect.y() * scaleY, m_markRect.width() * scaleX, m_markRect.height() * scaleY);
            QPen pen(PDFStylePainter::color(PDFThemeColors::BorderFocus), 1.5);
            pen.setCosmetic(true);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(mark.adjusted(-1.0, -1.0, 1.0, 1.0));
        }
    }
    PDFStylePainter::strokeInside(&painter, bounds, radii, PDFThemeColors::BorderDefault);
}

}   // namespace pdf

#include "moc_pdfappocrsnippet.cpp"
