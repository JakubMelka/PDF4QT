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

#include "pdfannotationstyle.h"
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

PDFAnnotationStyleStorage* PDFAnnotationStyleSettings::s_storage = nullptr;

PDFAnnotationStyleStorage::~PDFAnnotationStyleStorage()
{

}

PDFAnnotationStyle PDFAnnotationStyleSettings::getStyle(const QString& styleId, const PDFAnnotationStyle& defaultStyle)
{
    return boundStyle(s_storage ? s_storage->getStyle(styleId, defaultStyle) : defaultStyle, defaultStyle);
}

void PDFAnnotationStyleSettings::setStyle(const QString& styleId, const PDFAnnotationStyle& style)
{
    if (s_storage)
    {
        s_storage->setStyle(styleId, style);
    }
}

void PDFAnnotationStyleSettings::setStorage(PDFAnnotationStyleStorage* storage)
{
    s_storage = storage;
}

PDFAnnotationStyleStorage* PDFAnnotationStyleSettings::getStorage()
{
    return s_storage;
}

PDFAnnotationStyle PDFAnnotationStyleSettings::boundStyle(PDFAnnotationStyle style, const PDFAnnotationStyle& defaultStyle)
{
    if (!style.strokeColor.isValid())
    {
        style.strokeColor = defaultStyle.strokeColor.isValid() ? defaultStyle.strokeColor : QColor(Qt::red);
    }
    style.strokeColor.setAlpha(255);

    // Invalid fill color is a valid value - the shape is not filled
    if (style.fillColor.isValid())
    {
        style.fillColor.setAlpha(255);
    }

    if (!std::isfinite(style.penWidth))
    {
        style.penWidth = std::isfinite(defaultStyle.penWidth) ? defaultStyle.penWidth : 1.0;
    }
    style.penWidth = qBound(0.0, style.penWidth, MAXIMUM_PEN_WIDTH);

    return style;
}

PDFAnnotationStyleManager::PDFAnnotationStyleManager(QObject* parent,
                                                     PDFAnnotationStyle defaultStyle,
                                                     QString styleId) :
    BaseClass(parent),
    m_defaultStyle(std::move(defaultStyle)),
    m_styleId(std::move(styleId))
{
    m_style = PDFAnnotationStyleSettings::getStyle(m_styleId, m_defaultStyle);
}

void PDFAnnotationStyleManager::setStyle(PDFAnnotationStyle style)
{
    // The style comes from the application, it is bounded as a stored style
    style = PDFAnnotationStyleSettings::boundStyle(std::move(style), m_defaultStyle);

    if (m_style == style)
    {
        return;
    }

    m_style = std::move(style);
    PDFAnnotationStyleSettings::setStyle(m_styleId, m_style);

    Q_EMIT styleChanged(m_style);
}

void PDFAnnotationStyleManager::reloadStyle()
{
    PDFAnnotationStyle style = PDFAnnotationStyleSettings::getStyle(m_styleId, m_defaultStyle);

    if (m_style != style)
    {
        m_style = std::move(style);
        Q_EMIT styleChanged(m_style);
    }
}

}   // namespace pdf

#include "moc_pdfannotationstyle.cpp"
