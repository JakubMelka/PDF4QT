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

#include "pdfocrregionedits.h"
#include "pdfocrdocumentstate.h"

namespace pdf
{

// Stage O4 writes this file.

PDFOCRRegionEdits::PDFOCRRegionEdits(PDFOCRDocumentState* state) :
    m_state(state)
{

}

PDFOCRPartOutcome PDFOCRRegionEdits::getRegionEditGuard(PDFInteger pageIndex) const
{
    Q_UNUSED(pageIndex);
    return PDFOCRPartOutcome::notBuilt("O4");
}

QStringList PDFOCRRegionEdits::getRegionConflicts(PDFInteger pageIndex) const
{
    Q_UNUSED(pageIndex);
    return QStringList();
}

bool PDFOCRRegionEdits::isPageExceptionOn(PDFInteger pageIndex) const
{
    Q_UNUSED(pageIndex);
    return false;
}

PDFOCRPartOutcome PDFOCRRegionEdits::setPageExceptionOn(PDFInteger pageIndex, bool on)
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(on);
    return PDFOCRPartOutcome::notBuilt("O4");
}

PDFOCRPartOutcome PDFOCRRegionEdits::validatePerspective(PDFInteger pageIndex, const PDFOCRQuad& corners) const
{
    Q_UNUSED(pageIndex);
    Q_UNUSED(corners);
    return PDFOCRPartOutcome::notBuilt("O4");
}

PDFOCRPartOutcome PDFOCRRegionEdits::copyPerspective(PDFInteger sourcePageIndex, int* changedPages)
{
    Q_UNUSED(sourcePageIndex);
    Q_UNUSED(changedPages);
    return PDFOCRPartOutcome::notBuilt("O4");
}

}   // namespace pdf
