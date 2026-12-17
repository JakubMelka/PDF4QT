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

#include "pdfocrcompressionpreview.h"
#include "pdfocrdocumentstate.h"

namespace pdf
{

// Stage O4 writes this file.

PDFOCRCompressionPreview::PDFOCRCompressionPreview(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state)
{

}

PDFOCRCompressionPreview::~PDFOCRCompressionPreview()
{

}

PDFOCRPartOutcome PDFOCRCompressionPreview::requestEstimate(const PDFOCRCompressionSettings& settings)
{
    Q_UNUSED(settings);
    return PDFOCRPartOutcome::notBuilt("O4");
}

PDFOCRPartOutcome PDFOCRCompressionPreview::requestPreview(const PDFOCRCompressionSettings& settings, PDFInteger pageIndex)
{
    Q_UNUSED(settings);
    Q_UNUSED(pageIndex);
    return PDFOCRPartOutcome::notBuilt("O4");
}

void PDFOCRCompressionPreview::cancel()
{

}

PDFOCRCompressionEstimate PDFOCRCompressionPreview::getEstimate() const
{
    PDFOCRCompressionEstimate estimate;
    estimate.outcome = PDFOCRPartOutcome::notBuilt("O4");
    return estimate;
}

PDFOCRCompressionPagePreview PDFOCRCompressionPreview::getPreview() const
{
    PDFOCRCompressionPagePreview preview;
    preview.outcome = PDFOCRPartOutcome::notBuilt("O4");
    return preview;
}

PDFOCRPartOutcome PDFOCRCompressionPreview::confirm(const PDFOCRCompressionSettings& settings)
{
    Q_UNUSED(settings);
    return PDFOCRPartOutcome::notBuilt("O4");
}

bool PDFOCRCompressionPreview::isConfirmed(const PDFOCRCompressionSettings& settings) const
{
    // Not built: nothing lossy is ever confirmed
    Q_UNUSED(settings);
    return false;
}

}   // namespace pdf

#include "moc_pdfocrcompressionpreview.cpp"
