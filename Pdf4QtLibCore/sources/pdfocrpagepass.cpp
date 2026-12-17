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

#include "pdfocrpagepass.h"

namespace pdf
{

// Stage O2 writes this file. Until then the pass answers NotBuilt and knows no page.

PDFOCRPagePass::PDFOCRPagePass(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state)
{

}

PDFOCRPagePass::~PDFOCRPagePass() = default;

PDFOCRPartOutcome PDFOCRPagePass::start()
{
    return PDFOCRPartOutcome::notBuilt("O2");
}

void PDFOCRPagePass::cancel()
{

}

bool PDFOCRPagePass::isRunning() const
{
    return false;
}

PDFInteger PDFOCRPagePass::getVisitedPages() const
{
    return 0;
}

void PDFOCRPagePass::setVisiblePages(const std::vector<PDFInteger>& pages, QSize thumbnailSize)
{
    Q_UNUSED(pages);
    Q_UNUSED(thumbnailSize);
}

QImage PDFOCRPagePass::getThumbnail(PDFInteger pageIndex) const
{
    Q_UNUSED(pageIndex);
    return QImage();
}

PDFOCRPageFacts PDFOCRPagePass::getPageFacts(PDFInteger pageIndex) const
{
    // Only what the state knows without a pass
    PDFOCRPageFacts facts;
    facts.pageIndex = pageIndex;
    if (m_state)
    {
        facts.match = m_state->getResultMatch(pageIndex);
        if (const PDFOCRPageResult* result = m_state->getSession()->getPage(pageIndex))
        {
            facts.state = result->state;
            facts.hasResult = result->hasResult();
            facts.isReviewOnly = result->reviewOnly;
        }
    }
    return facts;
}

std::set<PDFInteger> PDFOCRPagePass::select(Selection selection) const
{
    Q_UNUSED(selection);
    return std::set<PDFInteger>();
}

PDFOCRWorkEstimate PDFOCRPagePass::estimate(const std::set<PDFInteger>& pages) const
{
    Q_UNUSED(pages);
    return PDFOCRWorkEstimate();
}

}   // namespace pdf

#include "moc_pdfocrpagepass.cpp"
