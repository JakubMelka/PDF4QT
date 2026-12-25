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

#include "pdfscannertypes.h"

namespace pdf
{

QString PDFScannerDevice::cleanText(const QString& text)
{
    QString result;
    result.reserve(qMin(text.size(), qsizetype(MAXIMUM_TEXT_LENGTH)));
    for (const QChar character : text)
    {
        if (result.size() >= MAXIMUM_TEXT_LENGTH)
        {
            break;
        }

        // The marks of the direction of a text could show another name than the one of the scanner
        const bool isHidden = character.category() == QChar::Other_Control || character.category() == QChar::Other_Format || character == QChar::LineSeparator || character == QChar::ParagraphSeparator;
        result.append(isHidden ? QLatin1Char(' ') : character);
    }
    return result.simplified();
}

const PDFScanSourceCapabilities* PDFScannerCapabilities::findSource(PDFScanSource source) const
{
    for (const PDFScanSourceCapabilities& capabilities : sources)
    {
        if (capabilities.source == source)
        {
            return &capabilities;
        }
    }
    return nullptr;
}

bool PDFScannerCapabilities::isValid() const
{
    for (const PDFScanSourceCapabilities& capabilities : sources)
    {
        if (capabilities.modes.empty() || capabilities.resolutions.empty() || capabilities.maximumSize.isEmpty())
        {
            return false;
        }
    }
    return !sources.empty();
}

}   // namespace pdf
