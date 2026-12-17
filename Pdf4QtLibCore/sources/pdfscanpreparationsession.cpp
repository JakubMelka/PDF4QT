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

#include "pdfscanpreparationsession.h"

namespace pdf
{

// Stage O8 writes this file.

PDFScanPreparationSession::PDFScanPreparationSession(QObject* parent) :
    QObject(parent)
{

}

PDFScanPreparationSession::~PDFScanPreparationSession()
{

}

PDFOCRPartOutcome PDFScanPreparationSession::setRevision(PDFOCRRevisionEnvironmentPointer environment)
{
    Q_UNUSED(environment);
    return PDFOCRPartOutcome::notBuilt("O8");
}

PDFOCRPartOutcome PDFScanPreparationSession::startProposals()
{
    return PDFOCRPartOutcome::notBuilt("O8");
}

void PDFScanPreparationSession::cancel()
{

}

bool PDFScanPreparationSession::isRunning() const
{
    return false;
}

PDFScanPreparationForecast PDFScanPreparationSession::getForecast() const
{
    PDFScanPreparationForecast forecast;
    forecast.outcome = PDFOCRPartOutcome::notBuilt("O8");
    return forecast;
}

}   // namespace pdf

#include "moc_pdfscanpreparationsession.cpp"
