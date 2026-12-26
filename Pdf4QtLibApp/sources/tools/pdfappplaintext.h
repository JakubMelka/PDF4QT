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

#ifndef PDFAPPPLAINTEXT_H
#define PDFAPPPLAINTEXT_H

#include "pdfappglobal.h"

#include <QString>

namespace pdf
{

/// A text the tool did not write (a file name, a page label, a model name, a text of a server or of a
/// catalog, a reason of the core that quotes one) shown as it is.
///
/// The tooltip of Qt (QToolTip, and so PDFToolTip and the help event of the item views) shows a text
/// for which Qt::mightBeRichText is true as HTML: "Invoice &lt;b&gt;.pdf" would read "Invoice <b>.pdf",
/// a tag would format the tooltip or load a picture. toToolTip gives such a text as an escaped
/// paragraph (the pattern of the page title of the workspace), every other text unchanged. A label
/// is made plain by Qt::PlainText (PDFAppPageWidgets::createLabel), not by this class.
class PDF4QTLIBAPPSHARED_EXPORT PDFAppPlainText
{
public:
    PDFAppPlainText() = delete;

    /// The text for Qt::ToolTipRole or setToolTip: rendered as Qt renders a tooltip, it gives
    /// \p text back character for character (line breaks and spaces kept)
    static QString toToolTip(const QString& text);

    /// \p text isolated by FIRST STRONG ISOLATE (U+2068) and POP DIRECTIONAL ISOLATE (U+2069), for a
    /// name put into a sentence: a bidirectional control in the name (U+202E) or a name of the other
    /// direction does not reorder the rest of the sentence. An empty text stays empty.
    static QString isolate(const QString& text);
};

}   // namespace pdf

#endif // PDFAPPPLAINTEXT_H
