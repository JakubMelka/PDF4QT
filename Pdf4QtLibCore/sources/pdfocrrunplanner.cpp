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

#include "pdfocrrunplanner.h"

namespace pdf
{

// Stage O2 writes this file.

PDFOCRRunPlan PDFOCRRunPlanner::plan(const PDFOCRRunPlanInput& input)
{
    PDFOCRRunPlan plan;
    plan.ticket = input.ticket;
    plan.configuration = input.configuration;
    plan.policy = input.policy;
    plan.errors << PDFOCRPartOutcome::notBuilt("O2").reason;
    return plan;
}

PDFOCRRunPlanInput PDFOCRRunPlanner::createInput(const PDFOCRDocumentState* state, const std::vector<PDFInteger>& pages, const PDFOCRRunPolicy& policy)
{
    Q_UNUSED(pages);

    PDFOCRRunPlanInput input;
    input.policy = policy;
    if (state)
    {
        input.ticket = state->createPlanTicket();
        input.configuration = state->getSession()->getConfiguration();
    }
    return input;
}

}   // namespace pdf
