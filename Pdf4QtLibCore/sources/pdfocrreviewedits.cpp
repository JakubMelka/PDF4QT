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

#include "pdfocrreviewedits.h"
#include "pdfocrdocumentstate.h"

namespace pdf
{

// Stage O3 writes this file.

PDFOCRReviewEdits::PDFOCRReviewEdits(PDFOCRDocumentState* state) :
    m_state(state)
{

}

PDFOCRPartOutcome PDFOCRReviewEdits::getPageEditGuard(PDFInteger pageIndex) const
{
    Q_UNUSED(pageIndex);
    return PDFOCRPartOutcome::notBuilt("O3");
}

PDFOCRPartOutcome PDFOCRReviewEdits::addTextLine(PDFInteger pageIndex, const QString& text, const PDFOCRQuad& quad, int* newLineId)
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(text);
    Q_UNUSED(quad);
    Q_UNUSED(newLineId);
    return PDFOCRPartOutcome::notBuilt("O3");
}

PDFOCRPartOutcome PDFOCRReviewEdits::addUserWord(const QString& word)
{
    Q_UNUSED(word);
    return PDFOCRPartOutcome::notBuilt("O3");
}

}   // namespace pdf
