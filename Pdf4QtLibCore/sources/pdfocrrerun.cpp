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

#include "pdfocrrerun.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrruntime.h"

namespace pdf
{

// Stage O3 writes this file.

PDFOCRRerun::PDFOCRRerun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runtime(runtime)
{

}

PDFOCRRerun::~PDFOCRRerun()
{

}

PDFOCRPartOutcome PDFOCRRerun::start(const PDFOCRRerunTarget& target)
{
    Q_UNUSED(target);
    return PDFOCRPartOutcome::notBuilt("O3");
}

void PDFOCRRerun::cancel()
{

}

bool PDFOCRRerun::isRunning() const
{
    return false;
}

bool PDFOCRRerun::hasCandidate() const
{
    return false;
}

PDFOCRRerunCandidate PDFOCRRerun::getCandidate() const
{
    PDFOCRRerunCandidate candidate;
    candidate.outcome = PDFOCRPartOutcome::notBuilt("O3");
    return candidate;
}

PDFOCRPartOutcome PDFOCRRerun::applyCandidate(bool accept)
{
    Q_UNUSED(accept);
    return PDFOCRPartOutcome::notBuilt("O3");
}

}   // namespace pdf

#include "moc_pdfocrrerun.cpp"
