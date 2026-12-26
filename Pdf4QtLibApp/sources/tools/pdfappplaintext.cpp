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

#include "pdfappplaintext.h"

#include <QChar>
#include <QTextDocument>

namespace pdf
{

QString PDFAppPlainText::toToolTip(const QString& text)
{
    if (!Qt::mightBeRichText(text))
    {
        return text;
    }

    // As the page title of the workspace (pdfappworkspace.cpp): white-space:pre-wrap keeps the line breaks and the
    // runs of spaces of the text, toHtmlEscaped turns '<', '>', '&' and '"' into entities
    return QStringLiteral("<p style=\"white-space:pre-wrap\">%1</p>").arg(text.toHtmlEscaped());
}

QString PDFAppPlainText::isolate(const QString& text)
{
    if (text.isEmpty())
    {
        return text;
    }

    return QChar(0x2068) + text + QChar(0x2069);
}

}   // namespace pdf
