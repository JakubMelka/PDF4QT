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

#include "pdfocrrun.h"
#include "pdfocrdocumentstate.h"
#include "pdfocrruntime.h"

namespace pdf
{

// Stage O2 writes this file.

PDFOCRRun::PDFOCRRun(PDFOCRDocumentState* state, PDFOCRRuntime* runtime, QObject* parent) :
    QObject(parent),
    m_state(state),
    m_runtime(runtime)
{

}

PDFOCRRun::~PDFOCRRun()
{
    // Nothing of the state or of the runtime is touched here (see the class)
}

void PDFOCRRun::abandon()
{
    // The run releases its own job - every job started for it (it is their interested object);
    // nobody else does
    if (PDFOCRRuntime* runtime = m_runtime.data())
    {
        runtime->releaseJobsOf(this);
    }
    m_job.clear();

    if (!m_isRunning)
    {
        return;
    }

    m_isRunning = false;
    PDFOCRRunReport report;
    report.outcome = PDFOCRPartOutcome{ PDFOCRPartStatus::Canceled, QString() };
    Q_EMIT finished(report);
}

PDFOCRPartOutcome PDFOCRRun::start(const PDFOCRRunPlan& plan)
{
    Q_UNUSED(plan);
    return PDFOCRPartOutcome::notBuilt("O2");
}

void PDFOCRRun::stop()
{

}

bool PDFOCRRun::isRunning() const
{
    return m_isRunning;
}

PDFOCRRunProgress PDFOCRRun::getProgress() const
{
    return PDFOCRRunProgress();
}

}   // namespace pdf

#include "moc_pdfocrrun.cpp"
