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

#include "pdfocrexportjob.h"
#include "pdfocrdocumentstate.h"

namespace pdf
{

// Stage O4 writes this file.

PDFOCRExportJob::PDFOCRExportJob(PDFOCRDocumentState* state, QObject* parent) :
    QObject(parent),
    m_state(state)
{

}

PDFOCRExportJob::~PDFOCRExportJob()
{

}

PDFOCRPartOutcome PDFOCRExportJob::start(const PDFOCRExportRequest& request)
{
    Q_UNUSED(request);
    return PDFOCRPartOutcome::notBuilt("O4");
}

void PDFOCRExportJob::cancel()
{

}

bool PDFOCRExportJob::isRunning() const
{
    return false;
}

qint64 PDFOCRExportJob::getDone() const
{
    return 0;
}

qint64 PDFOCRExportJob::getTotal() const
{
    return 0;
}

}   // namespace pdf

#include "moc_pdfocrexportjob.cpp"
